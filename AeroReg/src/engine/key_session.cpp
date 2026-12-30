#include "key_session.h"
#include "engine_utils.h"
#include "exporters.h"

#include <algorithm>

namespace aeroreg {

namespace {

bool MatchesFilter(
    const KeyCategory& cat, const KeyItem& key, KeyState state,
    const std::wstring& categoryId, int filterIndex, const std::wstring& lowerQuery)
{
    const bool catMatch =
        (categoryId == L"ALL") ||
        (categoryId == L"BLOCK_SEC" && key.isSecurityBlock) ||
        (categoryId == L"BLOCK_PERF" && !key.isSecurityBlock) ||
        (cat.id == categoryId);
    if (!catMatch) return false;

    if (filterIndex == 1 && state != KeyState::SafeToApply) return false;
    if (filterIndex == 2 && state != KeyState::AlreadyApplied) return false;
    if (filterIndex == 3 && state != KeyState::UserCustomized) return false;
    if (filterIndex == 4 && key.severity < 2) return false;

    if (!lowerQuery.empty()) {
        std::wstring hay = key.name + L" " + key.description + L" " + key.id;
        if (!key.rules.empty()) hay += L" " + key.rules[0].keyPath + L" " + key.rules[0].valueName;
        if (ToLowerCopy(std::move(hay)).find(lowerQuery) == std::wstring::npos) return false;
    }
    return true;
}

}

KeySession::KeySession(
    const ICatalogRepository& catalog, const IRegistryInspector& inspector,
    const IJournalRepository& journal, const IRegistryBackend& registry)
    : catalog(catalog), inspector(inspector), journal(journal), registry(registry)
{
}

// Управление очередью изменений и состоянием сессии
bool KeySession::IsQueued(const std::wstring& keyId) const { return pending.contains(keyId); }

const std::wstring* KeySession::PendingOverrideFor(const KeyItem& key) const
{
    if (key.rules.empty()) return nullptr;
    auto it = pending.find(key.id);
    if (it == pending.end() || it->second.empty()) return nullptr;
    return inspector.AreRuleValuesEqual(key.rules[0], it->second, key.rules[0].expectedData) ? nullptr : &it->second;
}

bool KeySession::QueueValue(const KeyItem& key, const std::wstring& target)
{
    if (key.rules.empty() || target.empty()) return false;
    std::wstring current;
    if (inspector.ReadRuleRawValue(key.rules[0], current) &&
        inspector.AreRuleValuesEqual(key.rules[0], target, current)) {
        pending.erase(key.id);
        return false;
    }
    pending[key.id] = target;
    return true;
}

void KeySession::Unqueue(const std::wstring& keyId) { pending.erase(keyId); }
void KeySession::ClearQueue() { pending.clear(); }

void KeySession::MarkApplied(const KeyItem& key)
{
    pending.erase(key.id);
    appliedSession.insert(key.id);
    if (key.requiresReboot) ++appliedRebootCount;
}

void KeySession::UnmarkApplied(const std::wstring& keyId)
{
    pending.erase(keyId);
    appliedSession.erase(keyId);
}

void KeySession::ClearAppliedSession()
{
    appliedSession.clear();
    appliedRebootCount = 0;
}

// Применение профилей и массовый выбор
int KeySession::ApplyPreset(const KeyPreset& preset)
{
    pending.clear();
    int queued = 0;
    for (const auto& cat : catalog.Categories()) {
        if (!preset.MatchesCategory(cat)) continue;
        for (const auto& key : cat.keys) {
            if (preset.MatchesKey(key) && !key.rules.empty() && QueueValue(key, key.rules[0].expectedData)) ++queued;
        }
    }
    return queued;
}

int KeySession::ApplyPreset(PresetKind presetKind) { return ApplyPreset(*CreatePreset(presetKind)); }

void KeySession::SelectAllVisible(const std::vector<CatalogRowSnapshot>& visibleRows)
{
    for (const auto& row : visibleRows) {
        if (row.key && !row.key->rules.empty()) QueueValue(*row.key, row.key->rules[0].expectedData);
    }
}

void KeySession::DeselectAllVisible(const std::vector<CatalogRowSnapshot>& visibleRows)
{
    for (const auto& row : visibleRows) {
        if (row.key) pending.erase(row.key->id);
    }
}

// Формирование плана применения и превью .reg
std::vector<ApplySelectionItem> KeySession::BuildQueuedSelection() const
{
    std::vector<ApplySelectionItem> items;
    for (const auto& cat : catalog.Categories()) {
        for (const auto& key : cat.keys) {
            if (!IsQueued(key.id)) continue;
            const std::wstring* ov = PendingOverrideFor(key);
            items.push_back({ &key, ov ? *ov : L"" });
        }
    }
    return items;
}

std::wstring KeySession::BuildQueuedRegPreview() const
{
    RegFileExporter exporter(L"; Файл создан программой AeroReg\r\n; Выбрано параметров: " + std::to_wstring(pending.size()));
    for (const auto& cat : catalog.Categories()) {
        for (const auto& key : cat.keys) {
            if (IsQueued(key.id)) exporter.AddKeyPreview(key, inspector, PendingOverrideFor(key));
        }
    }
    return exporter.BuildContent();
}

bool KeySession::ExportQueuedRollbackReg(const std::wstring& filePath, size_t& outRuleCount) const
{
    std::vector<RegRule> queuedRules;
    for (const auto& cat : catalog.Categories()) {
        for (const auto& key : cat.keys) {
            if (IsQueued(key.id)) queuedRules.insert(queuedRules.end(), key.rules.begin(), key.rules.end());
        }
    }
    outRuleCount = queuedRules.size();
    if (queuedRules.empty()) return false;

    RegFileExporter exporter(L"; Снимок текущих значений веток из очереди AeroReg для отката");
    exporter.AddCurrentSnapshot(queuedRules, registry, true);
    return exporter.ExportToFile(filePath);
}

// Аудит каталога и расчёт метрик дашборда
DashboardMetrics KeySession::RefreshSnapshot(
    const std::wstring& categoryId, int filterIndex, const std::wstring& searchQuery,
    std::vector<CatalogRowSnapshot>& outVisibleRows) const
{
    outVisibleRows.clear();
    DashboardMetrics m{};
    m.backupCount = journal.GetBackupCount();

    const auto backedUpIds = journal.GetBackedUpKeyIds();
    const std::wstring lowerQuery = ToLowerCopy(searchQuery);
    const auto& categories = catalog.Categories();

    int totalSecW = 0, earnedSecW = 0, gainedSecW = 0, queuedPerf = 0;

    for (size_t cIdx = 0; cIdx < categories.size(); ++cIdx) {
        const auto& cat = categories[cIdx];
        for (size_t tIdx = 0; tIdx < cat.keys.size(); ++tIdx) {
            const auto& key = cat.keys[tIdx];
            ++m.totalCount;

            std::wstring summary, rawValue;
            const KeyState state = inspector.InspectKey(key, summary);
            const RegRule* rule = key.rules.empty() ? nullptr : &key.rules[0];
            const bool stateKnown = rule && inspector.ReadRuleRawValue(*rule, rawValue);

            const auto pendingIt = pending.find(key.id);
            const bool queued = (pendingIt != pending.end());
            const bool queuedOptimal = queued && rule && inspector.AreRuleValuesEqual(*rule, pendingIt->second, rule->expectedData);

            if (key.isSecurityBlock) {
                ++m.totalSecCount;
                const int w = key.severity + 1;
                totalSecW += w;
                if (state == KeyState::AlreadyApplied) { ++m.appliedCount; ++m.appliedSecCount; earnedSecW += w; }
                else if (queuedOptimal) { gainedSecW += w; }
            } else {
                ++m.totalPerfCount;
                if (state == KeyState::AlreadyApplied) { ++m.appliedCount; ++m.appliedPerfCount; }
                else if (queuedOptimal) { ++queuedPerf; }
            }

            if (state == KeyState::UserCustomized) ++m.customCount;
            if (key.requiresReboot && queued) ++m.rebootQueuedCount;
            if (!MatchesFilter(cat, key, state, categoryId, filterIndex, lowerQuery)) continue;

            const bool pendingChange = queued && rule && !inspector.AreRuleValuesEqual(*rule, pendingIt->second, rawValue);
            const std::wstring displayValue = (rule && queued) ? pendingIt->second
                                                               : (rule && stateKnown ? rawValue : (rule ? rule->expectedData : L""));
            outVisibleRows.push_back({
                cIdx, tIdx, &key, state, std::move(summary), rawValue,
                stateKnown, queued, pendingChange, backedUpIds.contains(key.id), displayValue
            });
        }
    }

    m.securityScore = (totalSecW == 0) ? 100 : (earnedSecW * 100) / totalSecW;
    if (totalSecW > 0 && gainedSecW > 0) m.queuedSecGain = std::min(100 - m.securityScore, std::max(1, (gainedSecW * 100) / totalSecW));
    m.optPct = (m.totalPerfCount > 0) ? (m.appliedPerfCount * 100) / m.totalPerfCount : 0;
    if (m.totalPerfCount > 0 && queuedPerf > 0) m.queuedOptGain = std::min(100 - m.optPct, std::max(1, (queuedPerf * 100) / m.totalPerfCount));
    return m;
}

}
