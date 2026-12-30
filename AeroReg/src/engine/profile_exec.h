#pragma once

#include <string>
#include <vector>
#include "engine_types.h"

namespace aeroreg {

class ProfileEngine {
public:
    ProfileEngine(
        const ICatalogRepository& catalog,
        const IRegistryInspector& inspector,
        IJournalRepository& journal,
        IRegistryBackend& registry,
        const ISafetyPolicy& safetyPolicy
    );

    bool ApplySingleKey(
        const KeyItem& key,
        bool preserveUserCustom,
        const std::wstring* overrideValue = nullptr
    );

    ApplyBatchResult ApplyBatch(
        const std::vector<ApplySelectionItem>& items,
        bool preserveUserCustom
    );

    void ComputeApplyPreview(
        const std::vector<ApplySelectionItem>& selection,
        bool preserveUserCustom,
        std::vector<ApplyPreviewRow>& outRows
    ) const;

    static bool PreviewNeedsElevation(const std::vector<ApplyPreviewRow>& rows);

    bool ParseProfileFile(
        const std::wstring& filePath,
        ParsedProfile& outProfile
    ) const;

    bool SaveProfileFile(
        const std::wstring& filePath,
        const std::vector<ApplySelectionItem>& items
    ) const;

    int ExecuteProfileFile(
        const std::wstring& filePath,
        bool preserveUserCustom,
        int& outFailedCount,
        std::vector<std::wstring>* outUnrecognizedLines = nullptr
    );

    std::wstring AnalyzeExternalRegFile(
        const std::wstring& regFilePath,
        int& outSafeKeys,
        int& outBlockedKeys
    ) const;

private:
    static std::wstring FormatRuleFullPath(const RegRule& rule);

    const ICatalogRepository& catalog;
    const IRegistryInspector& inspector;
    IJournalRepository& journal;
    IRegistryBackend& registry;
    const ISafetyPolicy& safetyPolicy;
};

}
