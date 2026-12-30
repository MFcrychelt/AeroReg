#pragma once

#include <stdexcept>
#include <string>
#include "engine_utils.h"

namespace aeroreg {

// Базовое исключение приложения
class AeroRegException : public std::runtime_error {
public:
    AeroRegException(std::wstring title, std::wstring details)
        : std::runtime_error(WideToUtf8(title + L": " + details))
        , title(std::move(title))
        , details(std::move(details))
    {
    }

    const std::wstring& Title() const noexcept { return title; }
    const std::wstring& Details() const noexcept { return details; }

private:
    std::wstring title;
    std::wstring details;
};

// Спец. исключения
class CatalogLoadException final : public AeroRegException {
public:
    explicit CatalogLoadException(const std::wstring& details)
        : AeroRegException(L"Ошибка загрузки каталога", details) {}
};

class RegistryAccessException final : public AeroRegException {
public:
    explicit RegistryAccessException(const std::wstring& details)
        : AeroRegException(L"Ошибка доступа к реестру", details) {}
};

class SecurityPolicyException final : public AeroRegException {
public:
    explicit SecurityPolicyException(const std::wstring& details)
        : AeroRegException(L"Блокировка политикой безопасности", details) {}
};

class ProfileException final : public AeroRegException {
public:
    explicit ProfileException(const std::wstring& details)
        : AeroRegException(L"Ошибка профиля", details) {}
};

class FileExportException final : public AeroRegException {
public:
    explicit FileExportException(const std::wstring& details)
        : AeroRegException(L"Ошибка работы с файлом", details) {}
};

class RollbackException final : public AeroRegException {
public:
    explicit RollbackException(const std::wstring& details)
        : AeroRegException(L"Ошибка отката изменений", details) {}
};

}
