#pragma once

#include "pch.h"
#include <cstdio>
#include <string>

namespace winrt::AeroReg::implementation::ui_helpers
{
    inline constexpr int ToastDismissSeconds = 6;
    inline constexpr size_t MaxNotifications = 100;

    inline winrt::Microsoft::UI::Xaml::Media::SolidColorBrush MakeClear()
    {
        return winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(
            winrt::Windows::UI::ColorHelper::FromArgb(0, 0, 0, 0));
    }

    inline winrt::Windows::UI::Text::FontWeight MakeWeight(uint16_t weight)
    {
        return winrt::Windows::UI::Text::FontWeight{ weight };
    }

    inline const wchar_t* HumanJournalOp(const std::wstring& op)
    {
        if (op == L"APPLY") return L"Применено";
        if (op == L"ROLLBACK") return L"Возвращено";
        if (op == L"BLOCKED") return L"Заблокировано";
        if (op == L"SKIP_CUSTOM") return L"Пропущено";
        if (op == L"PARTIAL_APPLIED") return L"Отменено (сбой записи)";
        return op.c_str();
    }

    inline std::wstring NotificationTimeNow()
    {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t buf[16] = { 0 };
        swprintf_s(buf, L"%02d:%02d", st.wHour, st.wMinute);
        return buf;
    }

    inline const wchar_t* SeverityColorKey(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity severity)
    {
        using winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity;
        switch (severity) {
        case InfoBarSeverity::Success: return L"AeroGreenBrush";
        case InfoBarSeverity::Warning: return L"AeroWarnBrush";
        case InfoBarSeverity::Error: return L"AeroCoralBrush";
        default: return L"AeroAccentBrush";
        }
    }

    inline const wchar_t* SeverityGlyph(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity severity)
    {
        using winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity;
        switch (severity) {
        case InfoBarSeverity::Success: return L"\uE73E";
        case InfoBarSeverity::Warning: return L"\uE7BA";
        case InfoBarSeverity::Error: return L"\uEA39";
        default: return L"\uE946";
        }
    }
}
