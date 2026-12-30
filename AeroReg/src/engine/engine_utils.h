#pragma once

#include <cstdint>
#include <string>

namespace aeroreg {

std::string WideToUtf8(const std::wstring& wstr);
std::wstring Utf8ToWide(const std::string& str);
std::wstring ToLowerCopy(std::wstring text);
bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b);
bool StartsWithIgnoreCase(const std::wstring& text, const std::wstring& prefix);
bool ParseDwordValue(const std::wstring& text, std::uint32_t& outValue);
std::wstring ExpandHiveName(const std::wstring& shortHive);

bool ReadTextFileAuto(const std::wstring& filePath, std::wstring& outText);
bool WriteUtf8File(const std::wstring& filePath, const std::wstring& text, bool withBom = false);
bool WriteUtf16LeFile(const std::wstring& filePath, const std::wstring& text);
bool ReplaceFileAtomically(const std::wstring& tmpPath, const std::wstring& finalPath);

std::wstring FormatCurrentTimestamp();
std::wstring ResolveAppAssetPath(const wchar_t* relativePath);

}
