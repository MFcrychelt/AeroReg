#pragma once

#include <string>
#include <vector>
#include "engine_types.h"

namespace aeroreg {

class ReportExporter {
public:
    virtual ~ReportExporter() = default;

    bool ExportToFile(const std::wstring& filePath, bool atomic = false) const;

    virtual const wchar_t* FormatName() const = 0;
    virtual std::wstring BuildContent() const = 0;

protected:
    // По умолчанию UTF-8; RegFileExporter переопределяет на UTF-16LE с BOM
    virtual bool WriteEncoded(const std::wstring& filePath, const std::wstring& content) const;
};

struct RegExportEntry {
    std::wstring hive;
    std::wstring keyPath;
    std::wstring valueName;
    RegValueType valueType{ RegValueType::Dword };
    bool removeValue{ false };
    bool commentOnly{ false };
    std::wstring value;
    std::wstring comment;
};

class RegFileExporter : public ReportExporter {
public:
    explicit RegFileExporter(std::wstring headerComment = L"");

    void AddEntry(RegExportEntry entry);
    void AddKeyPreview(
        const KeyItem& key,
        const IRegistryInspector& inspector,
        const std::wstring* overrideValue = nullptr
    );
    void AddCurrentSnapshot(
        const std::vector<RegRule>& rules,
        const IRegistryBackend& registry,
        bool removeIfMissing
    );

    bool Empty() const { return entries.empty(); }

    const wchar_t* FormatName() const override { return L"REG"; }
    std::wstring BuildContent() const override;

    static std::wstring EscapeRegString(const std::wstring& raw);

protected:
    bool WriteEncoded(const std::wstring& filePath, const std::wstring& content) const override;

private:
    static std::wstring FormatValueName(const std::wstring& valueName);
    static std::wstring FormatEntryLine(const RegExportEntry& e);

    std::wstring headerComment;
    std::vector<RegExportEntry> entries;
};

class HtmlAuditReportExporter : public ReportExporter {
public:
    HtmlAuditReportExporter(
        const std::vector<KeyCategory>& categories,
        const IRegistryInspector& inspector,
        int securityScore
    );

    const wchar_t* FormatName() const override { return L"HTML"; }
    std::wstring BuildContent() const override;

private:
    const std::vector<KeyCategory>& categories;
    const IRegistryInspector& inspector;
    int securityScore{ 0 };
};

class ProfileFileExporter : public ReportExporter {
public:
    explicit ProfileFileExporter(
        std::vector<ApplySelectionItem> items,
        std::wstring profileName = L"Пользовательский профиль",
        std::wstring author = L"AeroReg"
    );

    const wchar_t* FormatName() const override { return L"PROFILE"; }
    std::wstring BuildContent() const override;

private:
    std::vector<ApplySelectionItem> items;
    std::wstring name;
    std::wstring author;
};

}
