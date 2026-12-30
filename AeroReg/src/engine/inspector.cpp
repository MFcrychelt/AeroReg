#include "inspector.h"
#include "engine_utils.h"
#include "exporters.h"

#include <cstdio>
#include <cwchar>

namespace aeroreg {

namespace {

bool IsHexLiteral(const std::wstring& s)
{
    return s.size() > 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X');
}

std::wstring FormatDword(const RegRule& rule, std::uint32_t value)
{
    if (IsHexLiteral(rule.expectedData) || IsHexLiteral(rule.defaultData)) {
        wchar_t buf[24] = { 0 };
        std::swprintf(buf, 24, L"0x%llX", static_cast<unsigned long long>(value));
        return buf;
    }
    return std::to_wstring(value);
}

bool IsRealValue(const std::wstring& v)
{
    return !v.empty() && v != L"отсутствует" && v != L"нет доступа" && v != L"ошибка чтения";
}

}

// Аудит параметров реестра и подсчёт индекса защищённости
RegistryInspector::RegistryInspector(const IRegistryBackend& registry)
    : registry(registry)
{
}

KeyState RegistryInspector::InspectRule(const RegRule& rule, std::wstring& outDisplayValue) const
{
    outDisplayValue = L"не задано";

    if (rule.valueType == RegValueType::Dword) {
        std::uint32_t expectedVal = 0, currentVal = 0;
        if (!ParseDwordValue(rule.expectedData, expectedVal)) return KeyState::AccessError;

        const auto status = registry.ReadDword(rule.hive, rule.keyPath, rule.valueName, currentVal);
        if (status == RegistryReadStatus::NotFound) { outDisplayValue = L"отсутствует (по умолчанию)"; return KeyState::SafeToApply; }
        if (status != RegistryReadStatus::Found) { outDisplayValue = L"ошибка чтения"; return KeyState::AccessError; }

        outDisplayValue = std::to_wstring(currentVal);
        if (currentVal == expectedVal) return KeyState::AlreadyApplied;

        std::uint32_t defaultVal = 0;
        if (!rule.defaultData.empty() && ParseDwordValue(rule.defaultData, defaultVal) && currentVal != defaultVal) {
            return KeyState::UserCustomized;
        }
        return KeyState::SafeToApply;
    }

    if (rule.valueType == RegValueType::String || rule.valueType == RegValueType::ExpandString) {
        std::wstring currentStr;
        const auto status = registry.ReadString(rule.hive, rule.keyPath, rule.valueName, currentStr);
        if (status == RegistryReadStatus::NotFound) { outDisplayValue = L"отсутствует (по умолчанию)"; return KeyState::SafeToApply; }
        if (status != RegistryReadStatus::Found) { outDisplayValue = L"ошибка чтения"; return KeyState::AccessError; }

        outDisplayValue = currentStr;
        if (EqualsIgnoreCase(currentStr, rule.expectedData)) return KeyState::AlreadyApplied;
        if (!rule.defaultData.empty() && !EqualsIgnoreCase(currentStr, rule.defaultData)) return KeyState::UserCustomized;
        return KeyState::SafeToApply;
    }

    return KeyState::AccessError;
}

KeyState RegistryInspector::InspectKey(const KeyItem& key, std::wstring& outCurrentSummary) const
{
    outCurrentSummary.clear();
    if (key.rules.empty()) return KeyState::SafeToApply;

    bool allApplied = true, hasCustom = false, hasError = false;
    for (size_t i = 0; i < key.rules.size(); ++i) {
        std::wstring valText;
        const KeyState st = InspectRule(key.rules[i], valText);
        if (i == 0) outCurrentSummary = key.rules[i].valueName + L" = " + valText;
        if (st != KeyState::AlreadyApplied) allApplied = false;
        if (st == KeyState::UserCustomized) hasCustom = true;
        if (st == KeyState::AccessError) hasError = true;
    }

    if (hasError) return KeyState::AccessError;
    if (allApplied) return KeyState::AlreadyApplied;
    if (hasCustom) return KeyState::UserCustomized;
    return KeyState::SafeToApply;
}

const wchar_t* RegistryInspector::StateToText(KeyState state) const
{
    switch (state) {
    case KeyState::AlreadyApplied: return L"Применено (Норма)";
    case KeyState::UserCustomized: return L"Изменено вручную";
    case KeyState::SafeToApply: return L"По умолчанию";
    default: return L"Нет доступа";
    }
}

bool RegistryInspector::AreRuleValuesEqual(const RegRule& rule, const std::wstring& a, const std::wstring& b) const
{
    if (a == b) return true;
    if (rule.valueType == RegValueType::Dword) {
        std::uint32_t da = 0, db = 0;
        return ParseDwordValue(a, da) && ParseDwordValue(b, db) && (da == db);
    }
    return EqualsIgnoreCase(a, b);
}

bool RegistryInspector::ReadRuleRawValue(const RegRule& rule, std::wstring& outValue) const
{
    if (rule.valueType == RegValueType::Dword) {
        std::uint32_t raw = 0;
        const auto st = registry.ReadDword(rule.hive, rule.keyPath, rule.valueName, raw);
        if (st == RegistryReadStatus::NotFound) { outValue = L"отсутствует"; return true; }
        if (st != RegistryReadStatus::Found) { outValue = L"нет доступа"; return false; }
        outValue = FormatDword(rule, raw);
        return true;
    }

    std::wstring rawStr;
    const auto st = registry.ReadString(rule.hive, rule.keyPath, rule.valueName, rawStr);
    if (st == RegistryReadStatus::NotFound) { outValue = L"отсутствует"; return true; }
    if (st != RegistryReadStatus::Found) { outValue = L"нет доступа"; return false; }
    outValue = std::move(rawStr);
    return true;
}

bool RegistryInspector::BuildRuleValueList(
    const RegRule& rule, const std::wstring& currentValue,
    std::vector<RegChoice>& outList, bool& outIsToggle) const
{
    outList.clear();
    outIsToggle = false;

    auto addUnique = [&](const std::wstring& value, const std::wstring& label) {
        if (!IsRealValue(value)) return;
        for (const auto& existing : outList) {
            if (AreRuleValuesEqual(rule, existing.value, value)) return;
        }
        outList.push_back({ value, label });
    };

    auto labelFor = [&](const std::wstring& val) -> std::wstring {
        for (const auto& ch : rule.choices) {
            if (AreRuleValuesEqual(rule, ch.value, val)) return ch.label;
        }
        return L"";
    };

    addUnique(rule.expectedData, labelFor(rule.expectedData));
    addUnique(rule.defaultData, labelFor(rule.defaultData));
    for (const auto& ch : rule.choices) addUnique(ch.value, ch.label);
    addUnique(currentValue, labelFor(currentValue));

    if (outList.empty()) return false;

    // отображение DWORD (0/1) без списка вариантов как ToggleSwitch
    if (rule.choices.empty() && rule.valueType == RegValueType::Dword) {
        std::uint32_t exp = 0, def = 0, cur = 0;
        const bool okExp = ParseDwordValue(rule.expectedData, exp) && exp <= 1;
        const bool okDef = rule.defaultData.empty() || (ParseDwordValue(rule.defaultData, def) && def <= 1);
        const bool okCur = !IsRealValue(currentValue) || (ParseDwordValue(currentValue, cur) && cur <= 1);
        if (okExp && okDef && okCur) {
            outIsToggle = true;
            addUnique(exp == 0 ? L"1" : L"0", L"");
        }
    }
    return true;
}

bool RegistryInspector::IsAllowedRuleValue(const RegRule& rule, const std::wstring& value) const
{
    if (!IsRealValue(value)) return false;
    std::wstring current;
    ReadRuleRawValue(rule, current);
    std::vector<RegChoice> list;
    bool isToggle = false;
    if (!BuildRuleValueList(rule, current, list, isToggle)) return false;

    for (const auto& ch : list) {
        if (AreRuleValuesEqual(rule, ch.value, value)) return true;
    }
    return false;
}

int RegistryInspector::CalculateSecurityScore(const std::vector<KeyCategory>& categories) const
{
    int totalWeight = 0, earnedWeight = 0;
    for (const auto& cat : categories) {
        if (!cat.isSecurityBlock) continue;
        for (const auto& key : cat.keys) {
            const int w = key.severity + 1;
            totalWeight += w;
            std::wstring dummy;
            if (InspectKey(key, dummy) == KeyState::AlreadyApplied) earnedWeight += w;
        }
    }
    return (totalWeight == 0) ? 100 : (earnedWeight * 100) / totalWeight;
}

std::wstring RegistryInspector::GenerateRegCodePreview(const KeyItem& key, const std::wstring* overrideValue) const
{
    RegFileExporter exporter(L"; Ключ: " + key.name + L"\r\n; Описание: " + key.description);
    exporter.AddKeyPreview(key, *this, overrideValue);
    return exporter.BuildContent();
}

// Политика безопасности (фильтр запрещённых веток реестра)
DefaultSafetyPolicy::DefaultSafetyPolicy(const IRegistryInspector& inspector)
    : inspector(inspector)
{
}

bool DefaultSafetyPolicy::IsSafeRegistryPath(const std::wstring& keyPath) const
{
    if (keyPath.empty()) return false;
    static const wchar_t* BlockedPaths[] = {
        L"image file execution options", L"winlogon", L"appinit_dlls", L"currentversion\\windows",
        L"currentcontrolset\\services\\storahci", L"currentcontrolset\\services\\stornvme", L"sam\\sam"
    };
    const std::wstring lower = ToLowerCopy(keyPath);
    for (const wchar_t* bad : BlockedPaths) {
        if (lower.find(bad) != std::wstring::npos) return false;
    }
    return true;
}

bool DefaultSafetyPolicy::ValidateOverrideValue(const RegRule& rule, const std::wstring& value) const
{
    return inspector.IsAllowedRuleValue(rule, value);
}

}
