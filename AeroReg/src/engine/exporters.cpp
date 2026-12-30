#include "exporters.h"
#include "engine_utils.h"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>

namespace aeroreg {

namespace {

const char* RegTypeToJsonString(RegValueType t)
{
    if (t == RegValueType::String) return "REG_SZ";
    if (t == RegValueType::ExpandString) return "REG_EXPAND_SZ";
    return "REG_DWORD";
}

}

// Базовый шаблонный метод экспорта
bool ReportExporter::ExportToFile(const std::wstring& filePath, bool atomic) const
{
    const std::wstring content = BuildContent();
    if (!atomic) return WriteEncoded(filePath, content);

    const std::wstring tmpPath = filePath + L".tmp";
    if (!WriteEncoded(tmpPath, content)) {
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(tmpPath), ec);
        return false;
    }
    return ReplaceFileAtomically(tmpPath, filePath);
}

bool ReportExporter::WriteEncoded(const std::wstring& filePath, const std::wstring& content) const
{
    return WriteUtf8File(filePath, content, false);
}

// Экспорт в формат .reg (Windows Registry Editor 5.00)
RegFileExporter::RegFileExporter(std::wstring headerComment)
    : headerComment(std::move(headerComment))
{
}

void RegFileExporter::AddEntry(RegExportEntry entry) { entries.push_back(std::move(entry)); }

void RegFileExporter::AddKeyPreview(
    const KeyItem& key, const IRegistryInspector& inspector, const std::wstring* overrideValue)
{
    for (const RegRule& rule : key.rules) {
        std::wstring currentVal;
        inspector.InspectRule(rule, currentVal);
        entries.push_back({
            rule.hive, rule.keyPath, rule.valueName, rule.valueType, false, false,
            overrideValue ? *overrideValue : rule.expectedData,
            L"; " + key.name + L" (сейчас: " + currentVal + L")"
        });
    }
}

void RegFileExporter::AddCurrentSnapshot(
    const std::vector<RegRule>& rules, const IRegistryBackend& registry, bool removeIfMissing)
{
    for (const RegRule& rule : rules) {
        RegExportEntry entry{ rule.hive, rule.keyPath, rule.valueName, rule.valueType, false, false, L"", L"" };
        bool found = false;

        if (rule.valueType == RegValueType::Dword) {
            std::uint32_t raw = 0;
            found = (registry.ReadDword(rule.hive, rule.keyPath, rule.valueName, raw) == RegistryReadStatus::Found);
            if (found) entry.value = std::to_wstring(raw);
        } else {
            found = (registry.ReadString(rule.hive, rule.keyPath, rule.valueName, entry.value) == RegistryReadStatus::Found);
        }

        if (!found) {
            if (removeIfMissing) entry.removeValue = true;
            else { entry.commentOnly = true; entry.comment = L"; параметр \"" + rule.valueName + L"\" отсутствовал"; }
        }
        entries.push_back(std::move(entry));
    }
}

std::wstring RegFileExporter::EscapeRegString(const std::wstring& raw)
{
    std::wstring out;
    out.reserve(raw.size() + 8);
    for (wchar_t ch : raw) {
        if (ch == L'\\') out += L"\\\\";
        else if (ch == L'\"') out += L"\\\"";
        else if (static_cast<unsigned int>(ch) < 0x20u) out.push_back(L' ');
        else out.push_back(ch);
    }
    return out;
}

std::wstring RegFileExporter::FormatValueName(const std::wstring& valueName)
{
    return valueName.empty() ? L"@" : (L"\"" + EscapeRegString(valueName) + L"\"");
}

std::wstring RegFileExporter::FormatEntryLine(const RegExportEntry& e)
{
    if (e.commentOnly) return e.comment;
    const std::wstring name = FormatValueName(e.valueName);
    if (e.removeValue) return name + L"=-";

    if (e.valueType == RegValueType::Dword) {
        std::uint32_t num = 0;
        ParseDwordValue(e.value, num);
        wchar_t buf[32] = { 0 };
        std::swprintf(buf, 32, L"dword:%08x", static_cast<unsigned int>(num));
        return name + L"=" + buf;
    }
    return name + L"=\"" + EscapeRegString(e.value) + L"\"";
}

std::wstring RegFileExporter::BuildContent() const
{
    std::map<std::wstring, std::map<std::wstring, const RegExportEntry*>> grouped;
    for (const auto& e : entries) grouped[ExpandHiveName(e.hive) + L"\\" + e.keyPath][e.valueName] = &e;

    std::wostringstream oss;
    oss << L"Windows Registry Editor Version 5.00\r\n";
    if (!headerComment.empty()) oss << headerComment << L"\r\n";
    oss << L"\r\n";

    for (const auto& [section, items] : grouped) {
        oss << L"[" << section << L"]\r\n";
        for (const auto& [_, ptr] : items) {
            if (!ptr->commentOnly && !ptr->comment.empty()) oss << ptr->comment << L"\r\n";
            oss << FormatEntryLine(*ptr) << L"\r\n";
        }
        oss << L"\r\n";
    }
    return oss.str();
}

bool RegFileExporter::WriteEncoded(const std::wstring& filePath, const std::wstring& content) const
{
    return WriteUtf16LeFile(filePath, content);
}

// Экспорт HTML-отчёта аудита
HtmlAuditReportExporter::HtmlAuditReportExporter(
    const std::vector<KeyCategory>& categories, const IRegistryInspector& inspector, int securityScore)
    : categories(categories), inspector(inspector), securityScore(securityScore)
{
}

std::wstring HtmlAuditReportExporter::BuildContent() const
{
    std::wostringstream out;
    out << L"<!DOCTYPE html><html lang=\"ru\"><head><meta charset=\"UTF-8\"><title>Отчёт AeroReg</title><style>"
        << L"body{background:#091524;color:#e9ecf8;font-family:'Segoe UI',sans-serif;padding:32px}"
        << L"table{width:100%;border-collapse:collapse;margin-top:16px}"
        << L"th,td{border:1px solid rgba(255,255,255,.12);padding:10px 12px;text-align:left}"
        << L"th{background:#060b1a}.ok{color:#4ade80;font-weight:bold}.warn{color:#fbbf24}.def{color:#9399b8}"
        << L"</style></head><body><h1>Отчёт аудита AeroReg</h1>"
        << L"<p>Время: " << FormatCurrentTimestamp() << L" | Индекс безопасности: <b>" << securityScore << L" / 100</b></p>"
        << L"<table><thead><tr><th>Категория</th><th>Параметр</th><th>Ключ</th><th>Статус</th></tr></thead><tbody>\n";

    for (const auto& cat : categories) {
        for (const auto& key : cat.keys) {
            std::wstring summary;
            const KeyState st = inspector.InspectKey(key, summary);
            const wchar_t* cls = (st == KeyState::AlreadyApplied) ? L"ok" : (st == KeyState::UserCustomized ? L"warn" : L"def");
            out << L"<tr><td>" << cat.name << L"</td><td>" << key.name << L"</td><td><code>" << summary
                << L"</code></td><td class=\"" << cls << L"\">" << inspector.StateToText(st) << L"</td></tr>\n";
        }
    }
    out << L"</tbody></table></body></html>\n";
    return out.str();
}

// Экспорт профиля .pbook в формате JSON
ProfileFileExporter::ProfileFileExporter(
    std::vector<ApplySelectionItem> items, std::wstring profileName, std::wstring author)
    : items(std::move(items)), name(std::move(profileName)), author(std::move(author))
{
}

std::wstring ProfileFileExporter::BuildContent() const
{
    using json = nlohmann::json;
    json keysArr = json::array();

    for (const auto& item : items) {
        if (!item.key) continue;
        const KeyItem& key = *item.key;

        json rulesArr = json::array();
        for (size_t idx = 0; idx < key.rules.size(); ++idx) {
            const RegRule& r = key.rules[idx];
            const std::wstring& expected = (idx == 0 && !item.overrideValue.empty()) ? item.overrideValue : r.expectedData;
            rulesArr.push_back({
                { "hive", WideToUtf8(r.hive) },
                { "keyPath", WideToUtf8(r.keyPath) },
                { "valueName", WideToUtf8(r.valueName) },
                { "valueType", RegTypeToJsonString(r.valueType) },
                { "expectedData", WideToUtf8(expected) },
                { "defaultData", WideToUtf8(r.defaultData) }
            });
        }

        keysArr.push_back({
            { "id", WideToUtf8(key.id) },
            { "name", WideToUtf8(key.name) },
            { "description", WideToUtf8(key.description) },
            { "categoryId", WideToUtf8(key.categoryId) },
            { "isSecurityBlock", key.isSecurityBlock },
            { "severity", key.severity },
            { "requiresReboot", key.requiresReboot },
            { "rules", std::move(rulesArr) }
        });
    }

    json root = {
        { "name", WideToUtf8(name) },
        { "author", WideToUtf8(author) },
        { "keys", std::move(keysArr) }
    };
    return Utf8ToWide(root.dump(2));
}

}
