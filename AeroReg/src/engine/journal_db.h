#pragma once

#include <set>
#include <string>
#include <vector>
#include "engine_types.h"

namespace aeroreg {

class FileJournalStore final : public IJournalRepository {
public:
    explicit FileJournalStore(IRegistryBackend& registry, std::wstring dataDir = DefaultDataDir());

    static std::wstring DefaultDataDir();

    const std::wstring& DataDir() const override { return dataDir; }
    std::wstring DataFilePath(const wchar_t* fileName) const override;

    void AppendLog(
        const std::wstring& operation, const std::wstring& keyId,
        const std::wstring& keyPath, const std::wstring& valueName,
        const std::wstring& oldValue, const std::wstring& newValue,
        bool success
    ) override;
    std::vector<JournalRecord> LoadRecords() const override;
    void ClearLogs() override;

    bool SaveBackupBeforeWrite(const std::wstring& keyId, const RegRule& rule) override;
    int GetBackupCount() const override { return static_cast<int>(backups.size()); }
    std::set<std::wstring> GetBackedUpKeyIds() const override;

    bool RestoreBackupEntryByPath(const std::wstring& hive, const std::wstring& keyPath, const std::wstring& valueName) override;
    bool RollbackSingleKey(const std::wstring& keyId) override;
    int RollbackAllKeys() override;
    bool ExportRollbackRegFile(const std::wstring& filePath, int* outCount = nullptr) const override;

private:
    void LoadBackups();
    bool SaveBackups() const;
    bool RestoreSingleEntry(const BackupEntry& entry);

    IRegistryBackend& registry;
    std::wstring dataDir;
    std::vector<BackupEntry> backups;
};

}
