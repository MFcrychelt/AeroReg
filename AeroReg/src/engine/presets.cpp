#include "presets.h"

namespace aeroreg {

// Профили
bool KeyPreset::MatchesKey(const KeyItem& key) const
{
    return !key.rules.empty();
}

bool SecurityPreset::MatchesCategory(const KeyCategory& category) const
{
    return category.isSecurityBlock;
}

bool PerformancePreset::MatchesCategory(const KeyCategory& category) const
{
    return !category.isSecurityBlock;
}

bool PrivacyPreset::MatchesCategory(const KeyCategory& category) const
{
    static const wchar_t* PrivacyCategories[] = {
        L"sec_privacy", L"sec_network", L"sec_autorun", L"sec_apps"
    };
    for (const wchar_t* id : PrivacyCategories) {
        if (category.id == id) return true;
    }
    return false;
}

// Фабрика профилей
std::unique_ptr<KeyPreset> CreatePreset(PresetKind kind)
{
    switch (kind) {
    case PresetKind::Security: return std::make_unique<SecurityPreset>();
    case PresetKind::Performance: return std::make_unique<PerformancePreset>();
    case PresetKind::Privacy: return std::make_unique<PrivacyPreset>();
    default: return std::make_unique<SecurityPreset>();
    }
}

}
