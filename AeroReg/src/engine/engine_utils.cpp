#include "engine_utils.h"

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace aeroreg {

// Преобразование строк и сравнение
std::string WideToUtf8(const std::wstring& wstr)
{
    if (wstr.empty()) return {};
#ifdef _WIN32
    const int n = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string res(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), res.data(), n, nullptr, nullptr);
    return res;
#else
    return std::string(wstr.begin(), wstr.end());
#endif
}

std::wstring Utf8ToWide(const std::string& str)
{
    if (str.empty()) return {};
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring res(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), res.data(), n);
    return res;
#else
    return std::wstring(str.begin(), str.end());
#endif
}

std::wstring ToLowerCopy(std::wstring text)
{
    std::ranges::transform(text, text.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return text;
}

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b)
{
    return std::ranges::equal(a, b, [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}

bool StartsWithIgnoreCase(const std::wstring& text, const std::wstring& prefix)
{
    return text.size() >= prefix.size() &&
        std::equal(prefix.begin(), prefix.end(), text.begin(),
                   [](wchar_t x, wchar_t y) { return std::towlower(x) == std::towlower(y); });
}

bool ParseDwordValue(const std::wstring& text, std::uint32_t& outValue)
{
    try {
        size_t pos = 0;
        const unsigned long long val = std::stoull(text, &pos, 0);
        while (pos < text.size() && (text[pos] == L' ' || text[pos] == L'\t')) ++pos;
        if (pos != text.size() || text.find(L'-') != std::wstring::npos) return false;
        if (val > (std::numeric_limits<std::uint32_t>::max)()) return false;
        outValue = static_cast<std::uint32_t>(val);
        return true;
    } catch (...) {
        return false;
    }
}

std::wstring ExpandHiveName(const std::wstring& shortHive)
{
    if (EqualsIgnoreCase(shortHive, L"HKCU") || EqualsIgnoreCase(shortHive, L"HKEY_CURRENT_USER")) return L"HKEY_CURRENT_USER";
    if (EqualsIgnoreCase(shortHive, L"HKCR") || EqualsIgnoreCase(shortHive, L"HKEY_CLASSES_ROOT")) return L"HKEY_CLASSES_ROOT";
    if (EqualsIgnoreCase(shortHive, L"HKU") || EqualsIgnoreCase(shortHive, L"HKEY_USERS")) return L"HKEY_USERS";
    return L"HKEY_LOCAL_MACHINE";
}

// Чтение и запись текстовых файлов (UTF-8/UTF-16LE)
bool ReadTextFileAuto(const std::wstring& filePath, std::wstring& outText)
{
    outText.clear();
    std::ifstream file(std::filesystem::path(filePath), std::ios::binary);
    if (!file.is_open()) return false;

    std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        // UTF-16LE с BOM (стандарт экспорта в regedit)
if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF && static_cast<unsigned char>(bytes[1]) == 0xFE) {
        const size_t n = (bytes.size() - 2) / 2;
        outText.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const auto lo = static_cast<unsigned char>(bytes[2 + i * 2]);
            const auto hi = static_cast<unsigned char>(bytes[2 + i * 2 + 1]);
            outText.push_back(static_cast<wchar_t>(lo | (hi << 8)));
        }
        return true;
    }

    const size_t offset = (bytes.size() >= 3 &&
        static_cast<unsigned char>(bytes[0]) == 0xEF &&
        static_cast<unsigned char>(bytes[1]) == 0xBB &&
        static_cast<unsigned char>(bytes[2]) == 0xBF) ? 3 : 0;
    outText = Utf8ToWide(bytes.substr(offset));
    return true;
}

bool WriteUtf8File(const std::wstring& filePath, const std::wstring& text, bool withBom)
{
    std::ofstream out(std::filesystem::path(filePath), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    if (withBom) out.write("\xEF\xBB\xBF", 3);
    const std::string utf8 = WideToUtf8(text);
    out.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
    return out.good();
}

bool WriteUtf16LeFile(const std::wstring& filePath, const std::wstring& text)
{
    std::ofstream out(std::filesystem::path(filePath), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write("\xFF\xFE", 2);
    for (wchar_t ch : text) {
        const auto u = static_cast<std::uint16_t>(ch);
        const char le[2] = { static_cast<char>(u & 0xFFu), static_cast<char>(u >> 8) };
        out.write(le, 2);
    }
    return out.good();
}

bool ReplaceFileAtomically(const std::wstring& tmpPath, const std::wstring& finalPath)
{
    std::error_code ec;
    std::filesystem::rename(std::filesystem::path(tmpPath), std::filesystem::path(finalPath), ec);
    if (!ec) return true;
#ifdef _WIN32
    if (MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
#endif
    std::filesystem::remove(std::filesystem::path(tmpPath), ec);
    return false;
}

// Время и поиск файлов ресурсов
std::wstring FormatCurrentTimestamp()
{
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tmNow{};
#ifdef _WIN32
    localtime_s(&tmNow, &now);
#else
    localtime_r(&now, &tmNow);
#endif
    wchar_t buf[32] = { 0 };
    std::wcsftime(buf, 32, L"%Y-%m-%d %H:%M:%S", &tmNow);
    return buf;
}

std::wstring ResolveAppAssetPath(const wchar_t* relativePath)
{
    const std::filesystem::path rel(relativePath ? relativePath : L"");
#ifdef _WIN32
    wchar_t exeBuf[MAX_PATH] = { 0 };
    if (GetModuleFileNameW(nullptr, exeBuf, MAX_PATH) > 0) {
        const auto candidate = std::filesystem::path(exeBuf).parent_path() / rel;
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) return candidate.wstring();
    }
#endif
    return rel.wstring();
}

}
