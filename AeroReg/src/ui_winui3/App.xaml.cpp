#include "pch.h"
#include "App.xaml.h"

#include "../engine/aeroreg_context.h"
#include "../engine/engine_utils.h"
#include "../engine/exceptions.h"

#include <cstdio>

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

namespace winrt::AeroReg::implementation
{
    // Инициализация WinUI 3 приложения и обработка ошибок запуска
    App::App()
    {
        InitializeComponent();
    }

    static std::wstring WriteStartupLog(const std::wstring& text)
    {
        const std::wstring logPath = aeroreg::FileJournalStore::DefaultDataDir() + L"\\AeroReg_startup.log";
        aeroreg::WriteUtf8File(logPath, text, true);
        return logPath;
    }

    void App::OnLaunched(LaunchActivatedEventArgs const&)
    {
        try {
            // Загрузка каталога до создания окна
            [[maybe_unused]] const aeroreg::JsonKeyCatalog catalogPreflight(
                aeroreg::JsonKeyCatalog::DefaultCatalogPath());
            window = winrt::make<MainWindow>();
            window.Activate();
        } catch (const aeroreg::AeroRegException& e) {
            MessageBoxW(nullptr, e.Details().c_str(), e.Title().c_str(), MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
        } catch (const winrt::hresult_error& e) {
            const HRESULT hr = e.code();
            const std::wstring detail = e.message().c_str();

            wchar_t body[1024];
            swprintf_s(body,
                L"AeroReg: ошибка WinRT при запуске интерфейса.\n\n"
                L"HRESULT: 0x%08X\n"
                L"Сообщение: %s\n\n",
                static_cast<unsigned>(hr), detail.c_str());

            const std::wstring logPath = WriteStartupLog(body);
            wchar_t full[1400];
            swprintf_s(full, L"%s\nДиагностика записана в:\n%s", body, logPath.c_str());
            MessageBoxW(nullptr, full, L"AeroReg — диагностика запуска",
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        }
    }
}

static void PrintCliStderr(const std::wstring& text)
{
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    if (err == nullptr || err == INVALID_HANDLE_VALUE) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
        err = GetStdHandle(STD_ERROR_HANDLE);
        if (err == nullptr || err == INVALID_HANDLE_VALUE) return;
    }

    DWORD written = 0;
    const std::wstring line = text + L"\r\n";
    WriteConsoleW(err, line.c_str(), static_cast<DWORD>(line.size()), &written, nullptr);
}

// Консольный режим (CLI: --audit, --apply, --rollback)
static int RunCliMode(int argc, wchar_t* argv[])
try {
    aeroreg::AeroRegContext ctx;

    if (!ctx.Diagnostics().IsElevated()) {
        throw aeroreg::RegistryAccessException(L"Для CLI-режима требуются права администратора.");
    }

    bool preserveCustom = true;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--override-custom") == 0) {
            preserveCustom = false;
        }
    }

    for (int i = 1; i < argc; ++i) {
        const wchar_t* arg = argv[i];

        if (_wcsicmp(arg, L"--audit") == 0) {
            const int score = ctx.Inspector().CalculateSecurityScore(ctx.Catalog().Categories());
            ctx.ExportHtmlAudit(L"audit_report.html", score);
            return 0;
        }

        if (_wcsicmp(arg, L"--apply") == 0 && (i + 1) < argc) {
            int failed = 0;
            std::vector<std::wstring> unknownLines;
            const int applied = ctx.Engine().ExecuteProfileFile(argv[i + 1], preserveCustom, failed, &unknownLines);

            if (!unknownLines.empty()) {
                PrintCliStderr(L"AeroReg: в профиле нераспознанные строки (не применены):");
                for (const std::wstring& u : unknownLines) {
                    PrintCliStderr(L"  " + u);
                }
            }
            if (failed > 0) {
                PrintCliStderr(L"AeroReg: не применено из-за ошибок записи: " + std::to_wstring(failed));
            }
            if (unknownLines.empty() && failed == 0) {
                PrintCliStderr(L"AeroReg: применено параметров: " + std::to_wstring(applied));
            }
            return (!unknownLines.empty() || failed > 0) ? 3 : 0;
        }

        if (_wcsicmp(arg, L"--rollback") == 0 && (i + 1) < argc) {
            const std::wstring target = argv[i + 1];
            if (_wcsicmp(target.c_str(), L"all") == 0) {
                ctx.Journal().RollbackAllKeys();
                return 0;
            }
            return ctx.Journal().RollbackSingleKey(target) ? 0 : 3;
        }
    }

    return 1;
} catch (const aeroreg::RegistryAccessException& e) {
    PrintCliStderr(e.Title() + L": " + e.Details());
    return 2;
} catch (const aeroreg::AeroRegException& e) {
    PrintCliStderr(e.Title() + L": " + e.Details());
    return 3;
} catch (const std::exception& e) {
    PrintCliStderr(L"Ошибка: " + aeroreg::Utf8ToWide(e.what()));
    return 3;
}

// Точка входа приложения (CLI / GUI)
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    if (argv != nullptr && argc > 1) {
        const int cliCode = RunCliMode(argc, argv);
        LocalFree(argv);
        return cliCode;
    }
    if (argv != nullptr) {
        LocalFree(argv);
    }

    winrt::init_apartment(winrt::apartment_type::single_threaded);

    try {
        Application::Start([](auto&&) {
            winrt::make<winrt::AeroReg::implementation::App>();
        });
    } catch (const winrt::hresult_error& e) {
        wchar_t msg[512];
        swprintf_s(msg,
            L"Ошибка WinRT при запуске AeroReg.\n\nHRESULT: 0x%08X\nСообщение: %s",
            static_cast<unsigned>(e.code()), e.message().c_str());
        MessageBoxW(nullptr, msg, L"AeroReg — диагностика запуска",
            MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        return static_cast<int>(e.code());
    } catch (const std::exception& e) {
        const std::wstring w = aeroreg::Utf8ToWide(e.what());
        wchar_t msg[512];
        swprintf_s(msg, L"Ошибка C++ при запуске AeroReg:\n\n%s", w.c_str());
        MessageBoxW(nullptr, msg, L"AeroReg — диагностика запуска",
            MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        return 1;
    } catch (...) {
        MessageBoxW(nullptr, L"Неизвестное исключение при запуске AeroReg.",
            L"AeroReg — диагностика запуска", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        return 1;
    }

    return 0;
}
