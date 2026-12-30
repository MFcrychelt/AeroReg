#pragma once

#include <memory>
#include "engine_types.h"

namespace aeroreg {

class KeyPreset {
public:
    virtual ~KeyPreset() = default;

    virtual const wchar_t* DisplayName() const = 0;
    virtual bool MatchesCategory(const KeyCategory& category) const = 0;

    virtual bool MatchesKey(const KeyItem& key) const;
};

class SecurityPreset final : public KeyPreset {
public:
    const wchar_t* DisplayName() const override { return L"Безопасность"; }
    bool MatchesCategory(const KeyCategory& category) const override;
};

class PerformancePreset final : public KeyPreset {
public:
    const wchar_t* DisplayName() const override { return L"Производительность"; }
    bool MatchesCategory(const KeyCategory& category) const override;
};

class PrivacyPreset final : public KeyPreset {
public:
    const wchar_t* DisplayName() const override { return L"Приватность"; }
    bool MatchesCategory(const KeyCategory& category) const override;
};

std::unique_ptr<KeyPreset> CreatePreset(PresetKind kind);

}
