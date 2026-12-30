#include "win32_adapters.h"
#include "engine_utils.h"

#include <windows.h>
#include <winsvc.h>
#include <netfw.h>
#include <wil/com.h>
#include <wil/registry.h>
#include <wil/resource.h>

namespace aeroreg {

namespace {

HKEY ParseHive(const std::wstring& hive)
{
    if (EqualsIgnoreCase(hive, L"HKLM") || EqualsIgnoreCase(hive, L"HKEY_LOCAL_MACHINE")) return HKEY_LOCAL_MACHINE;
    if (EqualsIgnoreCase(hive, L"HKCU") || EqualsIgnoreCase(hive, L"HKEY_CURRENT_USER")) return HKEY_CURRENT_USER;
    if (EqualsIgnoreCase(hive, L"HKCR") || EqualsIgnoreCase(hive, L"HKEY_CLASSES_ROOT")) return HKEY_CLASSES_ROOT;
    if (EqualsIgnoreCase(hive, L"HKU") || EqualsIgnoreCase(hive, L"HKEY_USERS")) return HKEY_USERS;
    return nullptr;
}

RegistryReadStatus MapHr(HRESULT hr)
{
    if (SUCCEEDED(hr)) return RegistryReadStatus::Found;
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) {
        return RegistryReadStatus::NotFound;
    }
    return RegistryReadStatus::AccessError;
}

enum class ServiceProbe { Missing, Stopped, Running, Unknown };

ServiceProbe ProbeServiceState(const wchar_t* serviceName)
{
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return ServiceProbe::Unknown;

    SC_HANDLE service = OpenServiceW(scm, serviceName, SERVICE_QUERY_STATUS);
    if (!service) {
        const DWORD err = GetLastError();
        CloseServiceHandle(scm);
        return err == ERROR_SERVICE_DOES_NOT_EXIST ? ServiceProbe::Missing : ServiceProbe::Unknown;
    }

    SERVICE_STATUS_PROCESS status{};
    DWORD needed = 0;
    const BOOL ok = QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<LPBYTE>(&status), sizeof(status), &needed);
    CloseServiceHandle(service);
    CloseServiceHandle(scm);

    if (!ok) return ServiceProbe::Unknown;
    return status.dwCurrentState == SERVICE_RUNNING ? ServiceProbe::Running : ServiceProbe::Stopped;
}

bool SystemFileExists(const wchar_t* fileName)
{
    wchar_t dir[MAX_PATH] = {};
    if (GetSystemDirectoryW(dir, MAX_PATH) == 0) return false;
    const std::wstring path = std::wstring(dir) + L"\\" + fileName;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

SecurityComponentState ProbeActiveFirewall()
{
    using enum SecurityComponentState;

    wil::com_ptr<INetFwPolicy2> policy;
    if (FAILED(CoCreateInstance(__uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(policy.put())))) {
        return Unknown;
    }

    long activeProfiles = 0;
    if (FAILED(policy->get_CurrentProfileTypes(&activeProfiles)) || activeProfiles == 0) {
        return Unknown;
    }

    bool anyActive = false;
    bool allEnabled = true;
    const long profiles[] = { NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC };
    for (const long profile : profiles) {
        if ((activeProfiles & profile) == 0) continue;

        VARIANT_BOOL enabled = VARIANT_FALSE;
        if (FAILED(policy->get_FirewallEnabled(static_cast<NET_FW_PROFILE_TYPE2>(profile), &enabled))) {
            return Unknown;
        }
        anyActive = true;
        if (enabled == VARIANT_FALSE) allEnabled = false;
    }

    if (!anyActive) return Unknown;
    return allEnabled ? Enabled : Disabled;
}

}

// Работа с системным реестром Windows через Win32 API и WIL
RegistryReadStatus Win32RegistryBackend::ReadDword(
    const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t& outValue) const
{
    HKEY root = ParseHive(hive);
    if (!root) return RegistryReadStatus::AccessError;

    wil::unique_hkey key;
    const HRESULT openHr = wil::reg::open_unique_key_nothrow(root, subKey.c_str(), key, wil::reg::key_access::read);
    if (FAILED(openHr)) return MapHr(openHr);

    DWORD val = 0;
    const HRESULT hr = wil::reg::get_value_dword_nothrow(key.get(), valueName.c_str(), &val);
    if (SUCCEEDED(hr)) outValue = static_cast<std::uint32_t>(val);
    return MapHr(hr);
}

RegistryReadStatus Win32RegistryBackend::ReadString(
    const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::wstring& outValue) const
{
    HKEY root = ParseHive(hive);
    if (!root) return RegistryReadStatus::AccessError;

    wil::unique_hkey key;
    const HRESULT openHr = wil::reg::open_unique_key_nothrow(root, subKey.c_str(), key, wil::reg::key_access::read);
    if (FAILED(openHr)) return MapHr(openHr);

  
    // Чтение REG_SZ через RegGetValueW

    DWORD bytes = 0;
    HRESULT hr = HRESULT_FROM_WIN32(
        RegGetValueW(key.get(), nullptr, valueName.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &bytes));
    if (FAILED(hr)) return MapHr(hr);

    std::wstring buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    hr = HRESULT_FROM_WIN32(
        RegGetValueW(key.get(), nullptr, valueName.c_str(), RRF_RT_REG_SZ, nullptr, buffer.data(), &bytes));
    if (SUCCEEDED(hr)) outValue.assign(buffer.c_str());
    return MapHr(hr);
}

bool Win32RegistryBackend::WriteDword(
    const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, std::uint32_t value)
{
    HKEY root = ParseHive(hive);
    if (!root) return false;

    wil::unique_hkey key;
    if (FAILED(wil::reg::create_unique_key_nothrow(root, subKey.c_str(), key, wil::reg::key_access::readwrite))) {
        return false;
    }
    return SUCCEEDED(wil::reg::set_value_dword_nothrow(key.get(), valueName.c_str(), static_cast<DWORD>(value)));
}

bool Win32RegistryBackend::WriteString(
    const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& value)
{
    HKEY root = ParseHive(hive);
    if (!root) return false;

    wil::unique_hkey key;
    if (FAILED(wil::reg::create_unique_key_nothrow(root, subKey.c_str(), key, wil::reg::key_access::readwrite))) {
        return false;
    }
    return SUCCEEDED(wil::reg::set_value_string_nothrow(key.get(), valueName.c_str(), value.c_str()));
}

bool Win32RegistryBackend::DeleteValue(
    const std::wstring& hive, const std::wstring& subKey, const std::wstring& valueName)
{
    HKEY root = ParseHive(hive);
    if (!root) return false;

    wil::unique_hkey key;
    const HRESULT openHr = wil::reg::open_unique_key_nothrow(root, subKey.c_str(), key, wil::reg::key_access::readwrite);
    if (openHr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || openHr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)) return true;
    if (FAILED(openHr)) return false;

    const LSTATUS st = RegDeleteValueW(key.get(), valueName.c_str());
    return (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
}

// Системная диагностика (права администратора и защиты Windows)
Win32SystemDiagnostics::Win32SystemDiagnostics(IRegistryBackend& registry)
    : registry(registry)
{
}

bool Win32SystemDiagnostics::IsElevated() const
{
    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    wil::unique_sid adminGroup;
    if (!AllocateAndInitializeSid(&ntAuth, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, adminGroup.put())) {
        return false;
    }
    BOOL isMember = FALSE;
    return CheckTokenMembership(nullptr, adminGroup.get(), &isMember) && (isMember == TRUE);
}

WindowsSecurityStatus Win32SystemDiagnostics::QueryWindowsSecurityStatus() const
{
    using enum SecurityComponentState;

    WindowsSecurityStatus st;
    std::uint32_t value = 0;

    // UAC активен, только если включён LUA и администратор получает запрос подтверждения
    if (registry.ReadDword(L"HKLM", L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"EnableLUA", value) != RegistryReadStatus::Found) {
        st.uac = Unknown;
    } else {
        const bool lua = (value != 0);
        bool prompts = true;
        if (registry.ReadDword(L"HKLM", L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System", L"ConsentPromptBehaviorAdmin", value) == RegistryReadStatus::Found) {
            prompts = (value != 0);
        }
        st.uac = (lua && prompts) ? Enabled : Disabled;
    }

    // SmartScreen: проверка наличия компонента, затем политики и пользовательской настройки
    if (!SystemFileExists(L"smartscreen.exe")) {
        st.smartScreen = Unknown;
    } else {
        bool configured = false;
        bool enabled = true;
        bool accessError = false;

        if (const auto status = registry.ReadDword(L"HKLM", L"SOFTWARE\\Policies\\Microsoft\\Windows\\System", L"EnableSmartScreen", value);
            status == RegistryReadStatus::Found) {
            configured = true;
            enabled = (value != 0);
        } else if (status == RegistryReadStatus::AccessError) {
            accessError = true;
        }

        if (!configured && !accessError) {
            std::wstring text;
            if (const auto status = registry.ReadString(L"HKCU", L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer", L"SmartScreenEnabled", text);
                status == RegistryReadStatus::Found) {
                configured = true;
                enabled = !EqualsIgnoreCase(text, L"Off");
            } else if (status == RegistryReadStatus::AccessError) {
                accessError = true;
            }
        }

        if (!configured && !accessError) {
            std::wstring text;
            if (const auto status = registry.ReadString(L"HKLM", L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer", L"SmartScreenEnabled", text);
                status == RegistryReadStatus::Found) {
                configured = true;
                enabled = !EqualsIgnoreCase(text, L"Off");
            } else if (status == RegistryReadStatus::AccessError) {
                accessError = true;
            }
        }

        st.smartScreen = accessError ? Unknown
                       : configured ? (enabled ? Enabled : Disabled)
                                     : Enabled; // компонент есть, настройка не задана — действует значение по умолчанию
    }

    // Defender: отсутствие службы означает, что компонент вырезан или недоступен
    switch (ProbeServiceState(L"WinDefend")) {
    case ServiceProbe::Missing:
    case ServiceProbe::Unknown:
        st.defender = Unknown;
        break;
    case ServiceProbe::Stopped:
        st.defender = Disabled;
        break;
    case ServiceProbe::Running: {
        bool disabled = false;
        if (registry.ReadDword(L"HKLM", L"SOFTWARE\\Policies\\Microsoft\\Windows Defender", L"DisableAntiSpyware", value) == RegistryReadStatus::Found && value != 0) {
            disabled = true;
        }
        if (registry.ReadDword(L"HKLM", L"SOFTWARE\\Policies\\Microsoft\\Windows Defender\\Real-Time Protection", L"DisableRealtimeMonitoring", value) == RegistryReadStatus::Found && value != 0) {
            disabled = true;
        }
        if (registry.ReadDword(L"HKLM", L"SOFTWARE\\Microsoft\\Windows Defender\\Real-Time Protection", L"DisableRealtimeMonitoring", value) == RegistryReadStatus::Found && value != 0) {
            disabled = true;
        }
        st.defender = disabled ? Disabled : Enabled;
        break;
    }
    }

    // Брандмауэр: служба и профили Domain/Standard/Public
    switch (ProbeServiceState(L"MpsSvc")) {
    case ServiceProbe::Missing:
    case ServiceProbe::Unknown:
        st.firewall = Unknown;
        break;
    case ServiceProbe::Stopped:
        st.firewall = Disabled;
        break;
    case ServiceProbe::Running:
        st.firewall = ProbeActiveFirewall();
        break;
    }

    return st;
}

bool Win32SystemDiagnostics::SaveRegeditLastKey(const std::wstring& fullRegistryPath)
{
    return registry.WriteString(L"HKCU", L"Software\\Microsoft\\Windows\\CurrentVersion\\Applets\\Regedit", L"LastKey", fullRegistryPath);
}

}
