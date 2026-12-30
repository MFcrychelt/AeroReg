#include "journal_db.h"
#include "engine_utils.h"
#include "exporters.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#include <windows.h>
#include <shlobj_core.h>
#endif

namespace aeroreg {

namespace {
using json = nlohmann::json;
constexpr const wchar_t* BackupFile = L"aeroreg_backup.json";
constexpr const wchar_t* JournalFile = L"aeroreg_journal.json";

json ReadJsonArray(const std::wstring& path)
{
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    if (!in.is_open()) return json::array();
    try {
        json j;
        in >> j;
        return j.is_array() ? j : json::array();
    } catch (...) {
        return json::array();
    }
}

bool WriteJson(const std::wstring& path, const json& data)
{
    const std::wstring tmp = path + L".tmp";
    std::ofstream out(std::filesystem::path(tmp), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    const std::string text = data.dump(2);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    return out.good() && ReplaceFileAtomically(tmp, path);
}

bool SameRegistryTarget(const BackupEntry& b, const std::wstring& hive, const std::wstring& keyPath, const std::wstring& val)
{
    return EqualsIgnoreCase(b.hive, hive) && EqualsIgnoreCase(b.keyPath, keyPath) && EqualsIgnoreCase(b.valueName, val);
}
}

// Инициализация хранилища и загрузка базы резервных копий
FileJournalStore::FileJournalStore(IRegistryBackend& registry, std::wstring dataDir)
    : registry(registry), dataDir(std::move(dataDir))
{
    if (!this->dataDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(this->dataDir), ec);
    }
    LoadBackups();
}

std::wstring FileJournalStore::DefaultDataDir()
{
    std::wstring baseDir = L".";
#ifdef _WIN32
    wchar_t base[MAX_PATH] = { 0 };
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) > 0 ||
        SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, base))) {
        if (base[0] != L'\0') baseDir = base;
    }
#endif
    const auto dir = std::filesystem::path(baseDir) / L"AeroReg";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.wstring();
}

std::wstring FileJournalStore::DataFilePath(const wchar_t* fileName) const
{
    return (std::filesystem::path(dataDir) / (fileName ? fileName : L"")).wstring();
}

void FileJournalStore::LoadBackups()
{
    backups.clear();
    for (const auto& j : ReadJsonArray(DataFilePath(BackupFile))) {
        backups.push_back({
            Utf8ToWide(j.value("keyId", std::string{})),
            Utf8ToWide(j.value("hive", std::string{})),
            Utf8ToWide(j.value("keyPath", std::string{})),
            Utf8ToWide(j.value("valueName", std::string{})),
            j.value("valueType", std::string{ "DWORD" }) == "SZ" ? RegValueType::String : RegValueType::Dword,
            j.value("existedBefore", false),
            Utf8ToWide(j.value("originalValue", std::string{}))
        });
    }
}

bool FileJournalStore::SaveBackups() const
{
    json arr = json::array();
    for (const auto& b : backups) {
        arr.push_back({
            { "keyId", WideToUtf8(b.keyId) }, { "hive", WideToUtf8(b.hive) },
            { "keyPath", WideToUtf8(b.keyPath) }, { "valueName", WideToUtf8(b.valueName) },
            { "valueType", b.valueType == RegValueType::String ? "SZ" : "DWORD" },
            { "existedBefore", b.existedBefore }, { "originalValue", WideToUtf8(b.originalValue) }
        });
    }
    return WriteJson(DataFilePath(BackupFile), arr);
}

std::set<std::wstring> FileJournalStore::GetBackedUpKeyIds() const
{
    std::set<std::wstring> ids;
    for (const auto& b : backups) {
        if (!b.keyId.empty()) ids.insert(b.keyId);
    }
    return ids;
}

// Сохранение резервных копий и ведение журнала операций (JSON)
bool FileJournalStore::SaveBackupBeforeWrite(const std::wstring& keyId, const RegRule& rule)
{
    for (const auto& b : backups) {
        if (SameRegistryTarget(b, rule.hive, rule.keyPath, rule.valueName)) return true;
    }

    BackupEntry entry{ keyId, rule.hive, rule.keyPath, rule.valueName, rule.valueType, false, L"" };
    if (rule.valueType == RegValueType::Dword) {
        std::uint32_t val = 0;
        if (registry.ReadDword(rule.hive, rule.keyPath, rule.valueName, val) == RegistryReadStatus::Found) {
            entry.existedBefore = true;
            entry.originalValue = std::to_wstring(val);
        }
    } else if (std::wstring s; registry.ReadString(rule.hive, rule.keyPath, rule.valueName, s) == RegistryReadStatus::Found) {
        entry.existedBefore = true;
        entry.originalValue = std::move(s);
    }

    backups.push_back(std::move(entry));
    return SaveBackups();
}

void FileJournalStore::AppendLog(
    const std::wstring& operation, const std::wstring& keyId,
    const std::wstring& keyPath, const std::wstring& valueName,
    const std::wstring& oldValue, const std::wstring& newValue, bool success)
{
    const std::wstring fullKey = keyPath.empty() ? valueName : (valueName.empty() ? keyPath : keyPath + L"\\" + valueName);
    const std::wstring path = DataFilePath(JournalFile);
    json arr = ReadJsonArray(path);
    arr.push_back({
        { "timestamp", WideToUtf8(FormatCurrentTimestamp()) }, { "operation", WideToUtf8(operation) },
        { "keyId", WideToUtf8(keyId) }, { "keyName", WideToUtf8(fullKey) },
        { "oldValue", WideToUtf8(oldValue) }, { "newValue", WideToUtf8(newValue) },
        { "status", success ? "OK" : "ERROR" }
    });
    WriteJson(path, arr);
}

std::vector<JournalRecord> FileJournalStore::LoadRecords() const
{
    std::vector<JournalRecord> records;
    for (const auto& j : ReadJsonArray(DataFilePath(JournalFile))) {
        records.push_back({
            Utf8ToWide(j.value("timestamp", std::string{})), Utf8ToWide(j.value("operation", std::string{})),
            Utf8ToWide(j.value("keyId", std::string{})), Utf8ToWide(j.value("keyName", std::string{})),
            Utf8ToWide(j.value("oldValue", std::string{})), Utf8ToWide(j.value("newValue", std::string{})),
            Utf8ToWide(j.value("status", std::string{}))
        });
    }
    return records;
}

void FileJournalStore::ClearLogs() { WriteJson(DataFilePath(JournalFile), json::array()); }

// Откат параметров и экспорт .reg-файла восстановления
bool FileJournalStore::RestoreSingleEntry(const BackupEntry& entry)
{
    if (!entry.existedBefore) {
        const bool ok = registry.DeleteValue(entry.hive, entry.keyPath, entry.valueName);
        AppendLog(L"ROLLBACK", entry.keyId, entry.keyPath, entry.valueName, L"установлено", L"удалено (не было)", ok);
        return ok;
    }

    bool ok = false;
    if (entry.valueType == RegValueType::Dword) {
        std::uint32_t oldVal = 0;
        ok = ParseDwordValue(entry.originalValue, oldVal) &&
             registry.WriteDword(entry.hive, entry.keyPath, entry.valueName, oldVal);
    } else {
        ok = registry.WriteString(entry.hive, entry.keyPath, entry.valueName, entry.originalValue);
    }
    AppendLog(L"ROLLBACK", entry.keyId, entry.keyPath, entry.valueName, L"изменено", entry.originalValue, ok);
    return ok;
}

bool FileJournalStore::RestoreBackupEntryByPath(const std::wstring& hive, const std::wstring& keyPath, const std::wstring& valueName)
{
    for (auto it = backups.begin(); it != backups.end(); ++it) {
        if (SameRegistryTarget(*it, hive, keyPath, valueName)) {
            if (!RestoreSingleEntry(*it)) return false;
            backups.erase(it);
            return SaveBackups();
        }
    }
    return false;
}

bool FileJournalStore::RollbackSingleKey(const std::wstring& keyId)
{
    std::vector<BackupEntry> remaining;
    bool allOk = true, foundAny = false;
    for (const auto& item : backups) {
        if (item.keyId == keyId) {
            foundAny = true;
            if (!RestoreSingleEntry(item)) { allOk = false; remaining.push_back(item); }
        } else {
            remaining.push_back(item);
        }
    }
    if (foundAny) { backups = std::move(remaining); SaveBackups(); }
    return foundAny && allOk;
}

int FileJournalStore::RollbackAllKeys()
{
    std::vector<BackupEntry> failed;
    int restored = 0;
    for (const auto& item : backups) {
        if (RestoreSingleEntry(item)) ++restored;
        else failed.push_back(item);
    }
    backups = std::move(failed);
    SaveBackups();
    return restored;
}

bool FileJournalStore::ExportRollbackRegFile(const std::wstring& filePath, int* outCount) const
{
    if (outCount) *outCount = static_cast<int>(backups.size());
    if (backups.empty()) return false;

    RegFileExporter exporter(L"; Файл отката AeroReg\r\n; Записей: " + std::to_wstring(backups.size()));
    for (const auto& e : backups) {
        exporter.AddEntry({ e.hive, e.keyPath, e.valueName, e.valueType, !e.existedBefore, false, e.originalValue, L"" });
    }
    return exporter.ExportToFile(filePath);
}

}
