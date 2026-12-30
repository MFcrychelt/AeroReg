#include "profile_exec.h"
#include "engine_utils.h"
#include "exporters.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace aeroreg {

namespace {

RegValueType ParseJsonRegType(const std::string& typeStr)
{
    if (typeStr == "REG_SZ") return RegValueType::String;
    if (typeStr == "REG_EXPAND_SZ") return RegValueType::ExpandString;
    return RegValueType::Dword;
}

bool RulesMatchCatalog(const KeyItem& catalogItem, const std::vector<RegRule>& fileRules)
{
    if (fileRules.empty()) return true;
    if (catalogItem.rules.size() != fileRules.size()) return false;
    for (size_t i = 0; i < fileRules.size(); ++i) {
        if (!EqualsIgnoreCase(catalogItem.rules[i].hive, fileRules[i].hive) ||
            !EqualsIgnoreCase(catalogItem.rules[i].keyPath, fileRules[i].keyPath) ||
            !EqualsIgnoreCase(catalogItem.rules[i].valueName, fileRules[i].valueName)) {
            return false;
        }
    }
    return true;
}

}

ProfileEngine::ProfileEngine(
    const ICatalogRepository& catalog, const IRegistryInspector& inspector,
    IJournalRepository& journal, IRegistryBackend& registry, const ISafetyPolicy& safetyPolicy)
    : catalog(catalog), inspector(inspector), journal(journal), registry(registry), safetyPolicy(safetyPolicy)
{
}

std::wstring ProfileEngine::FormatRuleFullPath(const RegRule& rule)
{
    return rule.valueName.empty() ? (rule.hive + L"\\" + rule.keyPath)
                                  : (rule.hive + L"\\" + rule.keyPath + L" : " + rule.valueName);
}

// Применение ключей с откатом при частичном сбое
bool ProfileEngine::ApplySingleKey(const KeyItem& key, bool preserveUserCustom, const std::wstring* overrideValue)
{
    const bool hasOverride = (overrideValue != nullptr && !overrideValue->empty());
    bool allOk = true;
    std::vector<const RegRule*> written;

    for (const auto& rule : key.rules) {
        const std::wstring target = hasOverride ? *overrideValue : rule.expectedData;

        if ((hasOverride && !safetyPolicy.ValidateOverrideValue(rule, target)) ||
            !safetyPolicy.IsSafeRegistryPath(rule.keyPath)) {
            journal.AppendLog(L"BLOCKED", key.id, rule.keyPath, rule.valueName, L"-", target, false);
            allOk = false;
            continue;
        }

        std::wstring displayCurrent, rawCurrent;
        const KeyState state = inspector.InspectRule(rule, displayCurrent);
        inspector.ReadRuleRawValue(rule, rawCurrent);
        if (inspector.AreRuleValuesEqual(rule, rawCurrent, target)) continue;

        if (state == KeyState::UserCustomized && preserveUserCustom && !hasOverride) {
            journal.AppendLog(L"SKIP_CUSTOM", key.id, rule.keyPath, rule.valueName, displayCurrent, target, true);
            continue;
        }

        journal.SaveBackupBeforeWrite(key.id, rule);

        bool ok = false;
        if (rule.valueType == RegValueType::Dword) {
            std::uint32_t num = 0;
            ok = ParseDwordValue(target, num) && registry.WriteDword(rule.hive, rule.keyPath, rule.valueName, num);
        } else {
            ok = registry.WriteString(rule.hive, rule.keyPath, rule.valueName, target);
        }

        if (ok) written.push_back(&rule);
        else allOk = false;
        journal.AppendLog(L"APPLY", key.id, rule.keyPath, rule.valueName, displayCurrent, target, ok);
    }

    // Компенсация: если ключ с несколькими правилами упал посередине, откатываем уже записанные значения
    if (!allOk && !written.empty()) {
        bool compOk = true;
        for (size_t i = written.size(); i-- > 0;) {
            compOk &= journal.RestoreBackupEntryByPath(written[i]->hive, written[i]->keyPath, written[i]->valueName);
        }
        journal.AppendLog(L"PARTIAL_APPLIED", key.id, L"", L"",
                            L"сбой записи ключа", compOk ? L"изменения отменены" : L"отмена неполная", compOk);
    }
    return allOk;
}

ApplyBatchResult ProfileEngine::ApplyBatch(const std::vector<ApplySelectionItem>& items, bool preserveUserCustom)
{
    ApplyBatchResult res;
    res.itemOk.assign(items.size(), false);
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i].key) continue;
        const std::wstring* ov = items[i].overrideValue.empty() ? nullptr : &items[i].overrideValue;
        const bool ok = ApplySingleKey(*items[i].key, preserveUserCustom, ov);
        res.itemOk[i] = ok;
        if (ok) ++res.appliedCount;
        else ++res.failedCount;
    }
    return res;
}

// Предпросмотр изменений
void ProfileEngine::ComputeApplyPreview(
    const std::vector<ApplySelectionItem>& selection, bool preserveUserCustom, std::vector<ApplyPreviewRow>& outRows) const
{
    outRows.clear();
    for (const auto& item : selection) {
        if (!item.key) continue;
        const bool hasOverride = !item.overrideValue.empty();

        for (const auto& rule : item.key->rules) {
            ApplyPreviewRow row{ item.key->id, item.key->name, FormatRuleFullPath(rule), L"—",
                                 hasOverride ? item.overrideValue : rule.expectedData, ApplyRowState::Blocked };

            if (!safetyPolicy.IsSafeRegistryPath(rule.keyPath) ||
                (hasOverride && !safetyPolicy.ValidateOverrideValue(rule, item.overrideValue))) {
                outRows.push_back(std::move(row));
                continue;
            }

            std::wstring rawCurrent, displayCurrent;
            if (!inspector.ReadRuleRawValue(rule, rawCurrent)) {
                row.currentValue = L"нет доступа";
                row.state = ApplyRowState::AccessError;
            } else {
                row.currentValue = rawCurrent;
                if (inspector.AreRuleValuesEqual(rule, rawCurrent, row.targetValue)) {
                    row.state = ApplyRowState::NoChange;
                } else {
                    const KeyState st = inspector.InspectRule(rule, displayCurrent);
                    row.state = (st == KeyState::UserCustomized && preserveUserCustom && !hasOverride)
                        ? ApplyRowState::SkipCustom : ApplyRowState::Change;
                }
            }
            outRows.push_back(std::move(row));
        }
    }
}

bool ProfileEngine::PreviewNeedsElevation(const std::vector<ApplyPreviewRow>& rows)
{
    for (const auto& row : rows) {
        if ((row.state == ApplyRowState::Change || row.state == ApplyRowState::AccessError ||
             row.state == ApplyRowState::SkipCustom) &&
            StartsWithIgnoreCase(row.ruleFull, L"HKLM\\")) {
            return true;
        }
    }
    return false;
}

// Импорт, экспорт и выполнение профилей .pbook
bool ProfileEngine::ParseProfileFile(const std::wstring& filePath, ParsedProfile& outProfile) const
{
    outProfile = {};
    std::ifstream file(std::filesystem::path(filePath), std::ios::binary);
    if (!file.is_open()) return false;

    nlohmann::json root;
    try {
        file >> root;
    } catch (...) {
        return false;
    }
    if (!root.is_object()) return false;

    outProfile.name = Utf8ToWide(root.value("name", std::string{}));
    outProfile.author = Utf8ToWide(root.value("author", std::string{}));

    auto processKeyJson = [&](const nlohmann::json& jsonKey) {
        if (!jsonKey.is_object()) return;

        const std::wstring id = Utf8ToWide(jsonKey.value("id", std::string{}));
        std::vector<RegRule> parsedRules;

        if (jsonKey.contains("rules") && jsonKey["rules"].is_array()) {
            for (const auto& jRule : jsonKey["rules"]) {
                if (!jRule.is_object()) continue;
                RegRule r;
                r.hive = Utf8ToWide(jRule.value("hive", std::string{}));
                r.keyPath = Utf8ToWide(jRule.value("keyPath", std::string{}));
                r.valueName = Utf8ToWide(jRule.value("valueName", std::string{}));
                r.valueType = ParseJsonRegType(jRule.value("valueType", std::string{ "REG_DWORD" }));
                r.expectedData = Utf8ToWide(jRule.value("expectedData", std::string{}));
                r.defaultData = Utf8ToWide(jRule.value("defaultData", std::string{}));
                if (!r.hive.empty() && !r.keyPath.empty()) {
                    parsedRules.push_back(std::move(r));
                }
            }
        }

        if (const KeyItem* catalogItem = catalog.FindById(id);
            catalogItem != nullptr && RulesMatchCatalog(*catalogItem, parsedRules)) {
            std::wstring overrideVal;
            if (!parsedRules.empty() && !catalogItem->rules.empty() &&
                !inspector.AreRuleValuesEqual(catalogItem->rules[0], parsedRules[0].expectedData, catalogItem->rules[0].expectedData)) {
                overrideVal = parsedRules[0].expectedData;
            }
            outProfile.items.push_back({ catalogItem, std::move(overrideVal), false });
            return;
        }

        // Если параметра нет в проверенном каталоге, то создаётся кастомный ключ от автора профиля
        if (!parsedRules.empty()) {
            KeyItem custom;
            custom.id = id.empty() ? (L"custom_" + std::to_wstring(outProfile.customKeys.size() + 1)) : id;
            custom.name = Utf8ToWide(jsonKey.value("name", std::string{}));
            if (custom.name.empty()) custom.name = custom.id;
            custom.description = Utf8ToWide(jsonKey.value("description", std::string{}));
            custom.categoryId = L"custom_profile";
            custom.isSecurityBlock = jsonKey.value("isSecurityBlock", false);
            custom.severity = jsonKey.value("severity", 1);
            custom.requiresReboot = jsonKey.value("requiresReboot", false);
            custom.rules = std::move(parsedRules);

            outProfile.customKeys.push_back(std::move(custom));
            outProfile.items.push_back({ &outProfile.customKeys.back(), L"", true });
            return;
        }

        outProfile.unrecognizedLines.push_back(id.empty() ? L"(пустая запись без rules)" : id);
    };

    if (root.contains("keys") && root["keys"].is_array()) {
        for (const auto& jsonKey : root["keys"]) processKeyJson(jsonKey);
    }
    if (root.contains("categories") && root["categories"].is_array()) {
        for (const auto& jCat : root["categories"]) {
            if (jCat.is_object() && jCat.contains("keys") && jCat["keys"].is_array()) {
                for (const auto& jsonKey : jCat["keys"]) processKeyJson(jsonKey);
            }
        }
    }
    return true;
}

bool ProfileEngine::SaveProfileFile(const std::wstring& filePath, const std::vector<ApplySelectionItem>& items) const
{
    return ProfileFileExporter(items).ExportToFile(filePath);
}

int ProfileEngine::ExecuteProfileFile(
    const std::wstring& filePath, bool preserveUserCustom, int& outFailedCount, std::vector<std::wstring>* outUnrecognizedLines)
{
    outFailedCount = 0;
    ParsedProfile pb;
    if (!ParseProfileFile(filePath, pb)) {
        if (outUnrecognizedLines) outUnrecognizedLines->clear();
        outFailedCount = 1;
        return 0;
    }
    if (outUnrecognizedLines) *outUnrecognizedLines = std::move(pb.unrecognizedLines);

    const ApplyBatchResult res = ApplyBatch(pb.items, preserveUserCustom);
    outFailedCount = res.failedCount;
    return res.appliedCount;
}

// Анализ безопасности сторонних .reg файлов
std::wstring ProfileEngine::AnalyzeExternalRegFile(const std::wstring& regFilePath, int& outSafeKeys, int& outBlockedKeys) const
{
    outSafeKeys = outBlockedKeys = 0;
    std::wstring content;
    if (!ReadTextFileAuto(regFilePath, content)) return L"Не удалось открыть выбранный .reg файл.";

    std::wstringstream ss(content);
    std::wostringstream report;
    report << L"АНАЛИЗ БЕЗОПАСНОСТИ ВНЕШНЕГО .REG ФАЙЛА\r\nФайл: " << regFilePath << L"\r\n\r\n";

    for (std::wstring line; std::getline(ss, line);) {
        while (!line.empty() && (line.back() == L'\r' || line.back() == L' ')) line.pop_back();
        if (line.empty() || line[0] == L';') continue;

        if (line.front() == L'[' && line.back() == L']') {
            const std::wstring section = line.substr(1, line.size() - 2);
            const bool safe = safetyPolicy.IsSafeRegistryPath(section);
            (safe ? outSafeKeys : outBlockedKeys)++;
            report << (safe ? L"[РАЗРЕШЕНО] Раздел: " : L"[ЗАБЛОКИРОВАНО!] Опасный раздел: ") << section << L"\r\n";
        } else if (line.find(L'=') != std::wstring::npos) {
            report << L"    Параметр: " << line << L"\r\n";
        }
    }
    report << L"\r\nИтог: разрешено " << outSafeKeys << L" | заблокировано " << outBlockedKeys << L"\r\n";
    return report.str();
}

}
