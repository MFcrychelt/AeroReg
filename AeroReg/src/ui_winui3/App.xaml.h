#pragma once

#include "App.xaml.g.h"
#include "MainWindow.xaml.h"

namespace winrt::AeroReg::implementation
{
    struct App : AppT<App>
    {
        App();
        void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

    private:
        /* Главное окно приложения (удерживается, чтобы окно не было уничтожено сборщиком мусора) */
        Microsoft::UI::Xaml::Window window{ nullptr };
    };
}
