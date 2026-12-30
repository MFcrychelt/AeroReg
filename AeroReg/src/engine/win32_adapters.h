#pragma once

#include "engine_types.h"

namespace aeroreg {

class Win32RegistryBackend final : public IRegistryBackend {
public:
    RegistryReadStatus ReadDword(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t& outValue) const override;
    RegistryReadStatus ReadString(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::wstring& outValue) const override;
    bool WriteDword(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t value) override;
    bool WriteString(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& value) override;
    bool DeleteValue(const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName) override;
};

class Win32SystemDiagnostics final : public ISystemDiagnostics {
public:
    explicit Win32SystemDiagnostics(IRegistryBackend& registry);

    bool IsElevated() const override;
    WindowsSecurityStatus QueryWindowsSecurityStatus() const override;
    bool SaveRegeditLastKey(const std::wstring& fullRegistryPath) override;

private:
    IRegistryBackend& registry;
};

}
