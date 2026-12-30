#pragma once

#include <string>
#include "catalog.h"
#include "engine_types.h"
#include "exporters.h"
#include "inspector.h"
#include "journal_db.h"
#include "profile_exec.h"
#include "key_session.h"
#include "win32_adapters.h"

namespace aeroreg {

class AeroRegContext {
public:
    explicit AeroRegContext(
        std::wstring dataDir = FileJournalStore::DefaultDataDir(),
        std::wstring catalogPath = JsonKeyCatalog::DefaultCatalogPath()
    );

    AeroRegContext(const AeroRegContext&) = delete;
    AeroRegContext& operator=(const AeroRegContext&) = delete;

    ISystemDiagnostics& Diagnostics() { return diagnostics; }
    const ISystemDiagnostics& Diagnostics() const { return diagnostics; }
    const ICatalogRepository& Catalog() const { return catalog; }
    const IRegistryInspector& Inspector() const { return inspector; }
    const ISafetyPolicy& SafetyPolicy() const { return safetyPolicy; }
    IJournalRepository& Journal() { return journal; }
    const IJournalRepository& Journal() const { return journal; }
    ProfileEngine& Engine() { return engine; }
    const ProfileEngine& Engine() const { return engine; }
    KeySession& Session() { return session; }
    const KeySession& Session() const { return session; }

    bool ExportHtmlAudit(const std::wstring& filePath, int securityScore) const;

private:
    Win32RegistryBackend registry;
    Win32SystemDiagnostics diagnostics;
    JsonKeyCatalog catalog;
    RegistryInspector inspector;
    DefaultSafetyPolicy safetyPolicy;
    FileJournalStore journal;
    ProfileEngine engine;
    KeySession session;
};

}
