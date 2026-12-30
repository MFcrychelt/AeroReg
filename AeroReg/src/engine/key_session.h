#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>
#include "engine_types.h"
#include "presets.h"

namespace aeroreg {

class KeySession {
public:
    KeySession(
        const ICatalogRepository& catalog,
        const IRegistryInspector& inspector,
        const IJournalRepository& journal,
        const IRegistryBackend& registry
    );

    bool IsQueued(const std::wstring& keyId) const;
    bool QueueValue(const KeyItem& key, const std::wstring& target);
    void Unqueue(const std::wstring& keyId);
    void ClearQueue();
    const std::wstring* PendingOverrideFor(const KeyItem& key) const;
    const std::map<std::wstring, std::wstring>& PendingMap() const { return pending; }
    size_t PendingCount() const { return pending.size(); }

    void MarkApplied(const KeyItem& key);
    void UnmarkApplied(const std::wstring& keyId);
    void ClearAppliedSession();
    const std::set<std::wstring>& AppliedSessionIds() const { return appliedSession; }
    int AppliedRebootCount() const { return appliedRebootCount; }

    int ApplyPreset(const KeyPreset& preset);
    int ApplyPreset(PresetKind presetKind);
    void SelectAllVisible(const std::vector<CatalogRowSnapshot>& visibleRows);
    void DeselectAllVisible(const std::vector<CatalogRowSnapshot>& visibleRows);

    std::vector<ApplySelectionItem> BuildQueuedSelection() const;
    std::wstring BuildQueuedRegPreview() const;
    bool ExportQueuedRollbackReg(const std::wstring& filePath, size_t& outRuleCount) const;

    DashboardMetrics RefreshSnapshot(
        const std::wstring& categoryId,
        int filterIndex,
        const std::wstring& searchQuery,
        std::vector<CatalogRowSnapshot>& outVisibleRows
    ) const;

private:
    const ICatalogRepository& catalog;
    const IRegistryInspector& inspector;
    const IJournalRepository& journal;
    const IRegistryBackend& registry;
    std::map<std::wstring, std::wstring> pending;
    std::set<std::wstring> appliedSession;
    int appliedRebootCount{ 0 };
};

}
