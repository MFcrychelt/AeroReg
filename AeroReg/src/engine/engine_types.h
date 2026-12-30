#pragma once

#include <cstdint>
#include <deque>
#include <set>
#include <string>
#include <vector>

namespace aeroreg {

// Модели данных (DTO)
enum class RegValueType : std::uint32_t {
    String = 1,
    ExpandString = 2,
    Dword = 4
};

enum class RegistryReadStatus {
    NotFound = 0,
    Found = 1,
    AccessError = 2
};

enum class KeyState {
    SafeToApply = 0,
    AlreadyApplied = 1,
    UserCustomized = 2,
    AccessError = 3
};

struct RegChoice {
    std::wstring value;
    std::wstring label;
};

struct RegRule {
    std::wstring hive;
    std::wstring keyPath;
    std::wstring valueName;
    RegValueType valueType{ RegValueType::Dword };
    std::wstring expectedData;
    std::wstring defaultData;
    std::vector<RegChoice> choices;
};

struct KeyItem {
    std::wstring id;
    std::wstring name;
    std::wstring description;
    std::wstring docsUrl;
    std::wstring categoryId;
    bool isSecurityBlock{ false };
    int severity{ 0 };
    bool requiresReboot{ false };
    std::vector<RegRule> rules;
};

struct KeyCategory {
    std::wstring id;
    std::wstring name;
    bool isSecurityBlock{ false };
    std::vector<KeyItem> keys;
};

enum class SecurityComponentState {
    Unknown = 0,
    Enabled = 1,
    Disabled = 2
};

struct WindowsSecurityStatus {
    SecurityComponentState uac{ SecurityComponentState::Unknown };
    SecurityComponentState smartScreen{ SecurityComponentState::Unknown };
    SecurityComponentState defender{ SecurityComponentState::Unknown };
    SecurityComponentState firewall{ SecurityComponentState::Unknown };
};

struct JournalRecord {
    std::wstring timestamp;
    std::wstring operation;
    std::wstring keyId;
    std::wstring keyName;
    std::wstring oldValue;
    std::wstring newValue;
    std::wstring status;
};

struct BackupEntry {
    std::wstring keyId;
    std::wstring hive;
    std::wstring keyPath;
    std::wstring valueName;
    RegValueType valueType{ RegValueType::Dword };
    bool existedBefore{ false };
    std::wstring originalValue;
};

enum class ApplyRowState {
    Change = 0,
    NoChange = 1,
    SkipCustom = 2,
    AccessError = 3,
    Blocked = 4
};

struct ApplyPreviewRow {
    std::wstring keyId;
    std::wstring keyName;
    std::wstring ruleFull;
    std::wstring currentValue;
    std::wstring targetValue;
    ApplyRowState state{ ApplyRowState::NoChange };
};

struct ApplySelectionItem {
    const KeyItem* key{ nullptr };
    std::wstring overrideValue;
    bool isCustom{ false };
};

struct ParsedProfile {
    std::wstring name;
    std::wstring author;
    std::deque<KeyItem> customKeys;
    std::vector<ApplySelectionItem> items;
    std::vector<std::wstring> unrecognizedLines;
};

struct ApplyBatchResult {
    int appliedCount{ 0 };
    int failedCount{ 0 };
    std::vector<bool> itemOk;
};

struct CatalogRowSnapshot {
    size_t categoryIndex{ 0 };
    size_t keyIndex{ 0 };
    const KeyItem* key{ nullptr };
    KeyState state{ KeyState::SafeToApply };
    std::wstring summaryValue;
    std::wstring rawValue;
    bool stateKnown{ false };
    bool queued{ false };
    bool pendingChange{ false };
    bool hasBackup{ false };
    std::wstring displayValue;
};

struct DashboardMetrics {
    int totalCount{ 0 };
    int totalSecCount{ 0 };
    int totalPerfCount{ 0 };
    int appliedCount{ 0 };
    int appliedSecCount{ 0 };
    int appliedPerfCount{ 0 };
    int customCount{ 0 };
    int rebootQueuedCount{ 0 };
    int backupCount{ 0 };
    int securityScore{ 0 };
    int queuedSecGain{ 0 };
    int optPct{ 0 };
    int queuedOptGain{ 0 };
};

enum class PresetKind {
    Security = 0,
    Performance = 1,
    Privacy = 2
};

// Интерфейсы движка
class IRegistryBackend {
public:
    virtual ~IRegistryBackend() = default;
    virtual RegistryReadStatus ReadDword(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t& outValue) const = 0;
    virtual RegistryReadStatus ReadString(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::wstring& outValue) const = 0;
    virtual bool WriteDword(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t value) = 0;
    virtual bool WriteString(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& value) = 0;
    virtual bool DeleteValue(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName) = 0;
};

class ISystemDiagnostics {
public:
    virtual ~ISystemDiagnostics() = default;
    virtual bool IsElevated() const = 0;
    virtual WindowsSecurityStatus QueryWindowsSecurityStatus() const = 0;
    virtual bool SaveRegeditLastKey(const std::wstring& fullRegistryPath) = 0;
};

class ICatalogRepository {
public:
    virtual ~ICatalogRepository() = default;
    virtual const std::vector<KeyCategory>& Categories() const = 0;
    virtual const KeyItem* FindById(const std::wstring& id) const = 0;
    virtual size_t TotalCount() const = 0;
    virtual size_t SecurityCount() const = 0;
    virtual size_t PerformanceCount() const = 0;
};

class IRegistryInspector {
public:
    virtual ~IRegistryInspector() = default;
    virtual KeyState InspectRule(const RegRule& rule, std::wstring& outDisplayValue) const = 0;
    virtual KeyState InspectKey(const KeyItem& key, std::wstring& outCurrentSummary) const = 0;
    virtual const wchar_t* StateToText(KeyState state) const = 0;
    virtual bool ReadRuleRawValue(const RegRule& rule, std::wstring& outValue) const = 0;
    virtual bool AreRuleValuesEqual(const RegRule& rule, const std::wstring& a, const std::wstring& b) const = 0;
    virtual bool BuildRuleValueList(const RegRule& rule, const std::wstring& currentValue, std::vector<RegChoice>& outList, bool& outIsToggle) const = 0;
    virtual bool IsAllowedRuleValue(const RegRule& rule, const std::wstring& value) const = 0;
    virtual int CalculateSecurityScore(const std::vector<KeyCategory>& categories) const = 0;
    virtual std::wstring GenerateRegCodePreview(const KeyItem& key, const std::wstring* overrideValue = nullptr) const = 0;
};

class ISafetyPolicy {
public:
    virtual ~ISafetyPolicy() = default;
    virtual bool IsSafeRegistryPath(const std::wstring& keyPath) const = 0;
    virtual bool ValidateOverrideValue(const RegRule& rule, const std::wstring& value) const = 0;
};

class IJournalRepository {
public:
    virtual ~IJournalRepository() = default;
    virtual const std::wstring& DataDir() const = 0;
    virtual std::wstring DataFilePath(const wchar_t* fileName) const = 0;
    virtual void AppendLog(const std::wstring& operation, const std::wstring& keyId, const std::wstring& keyPath, const std::wstring& valueName, const std::wstring& oldValue, const std::wstring& newValue, bool success) = 0;
    virtual std::vector<JournalRecord> LoadRecords() const = 0;
    virtual void ClearLogs() = 0;
    virtual bool SaveBackupBeforeWrite(const std::wstring& keyId, const RegRule& rule) = 0;
    virtual int GetBackupCount() const = 0;
    virtual std::set<std::wstring> GetBackedUpKeyIds() const = 0;
    virtual bool RestoreBackupEntryByPath(const std::wstring& hive, const std::wstring& keyPath, const std::wstring& valueName) = 0;
    virtual bool RollbackSingleKey(const std::wstring& keyId) = 0;
    virtual int RollbackAllKeys() = 0;
    virtual bool ExportRollbackRegFile(const std::wstring& filePath, int* outCount = nullptr) const = 0;
};

}
