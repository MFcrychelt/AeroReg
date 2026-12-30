#pragma once

#include "engine_types.h"

namespace aeroreg {

class RegistryInspector : public IRegistryInspector {
public:
    explicit RegistryInspector(const IRegistryBackend& registry);

    KeyState InspectRule(const RegRule& rule, std::wstring& outDisplayValue) const override;
    KeyState InspectKey(const KeyItem& key, std::wstring& outCurrentSummary) const override;
    const wchar_t* StateToText(KeyState state) const override;

    bool ReadRuleRawValue(const RegRule& rule, std::wstring& outValue) const override;
    bool AreRuleValuesEqual(const RegRule& rule, const std::wstring& a, const std::wstring& b) const override;
    bool BuildRuleValueList(
        const RegRule& rule,
        const std::wstring& currentValue,
        std::vector<RegChoice>& outList,
        bool& outIsToggle
    ) const override;
    bool IsAllowedRuleValue(const RegRule& rule, const std::wstring& value) const override;

    int CalculateSecurityScore(const std::vector<KeyCategory>& categories) const override;
    std::wstring GenerateRegCodePreview(
        const KeyItem& key,
        const std::wstring* overrideValue = nullptr
    ) const override;

private:
    const IRegistryBackend& registry;
};

class DefaultSafetyPolicy : public ISafetyPolicy {
public:
    explicit DefaultSafetyPolicy(const IRegistryInspector& inspector);

    bool IsSafeRegistryPath(const std::wstring& keyPath) const override;
    bool ValidateOverrideValue(const RegRule& rule, const std::wstring& value) const override;

private:
    const IRegistryInspector& inspector;
};

}
