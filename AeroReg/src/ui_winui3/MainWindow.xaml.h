#pragma once

#include "pch.h"
#include "MainWindow.g.h"

#include "../engine/aeroreg_context.h"

namespace winrt::AeroReg::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        using IInspectable = winrt::Windows::Foundation::IInspectable;
        using RoutedEventArgs = winrt::Microsoft::UI::Xaml::RoutedEventArgs;
        using SelectionChangedEventArgs = winrt::Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs;
        using TextChangedEventArgs = winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs;
        using SplitButton = winrt::Microsoft::UI::Xaml::Controls::SplitButton;
        using SplitButtonClickEventArgs = winrt::Microsoft::UI::Xaml::Controls::SplitButtonClickEventArgs;

        MainWindow();

        // Обработчики событий интерфейса
        void OnSearchTextChanged(IInspectable const& sender, TextChangedEventArgs const& e);
        void OnFilterSelectionChanged(IInspectable const& sender, SelectionChangedEventArgs const& e);
        void OnCategorySelectionChanged(IInspectable const& sender, SelectionChangedEventArgs const& e);
        void OnKeySelectionChanged(IInspectable const& sender, SelectionChangedEventArgs const& e);
        void OnSearchClearClick(IInspectable const& sender, RoutedEventArgs const& e);
        void OnTabCatalogClick(IInspectable const& sender, RoutedEventArgs const& e);
        void OnTabJournalClick(IInspectable const& sender, RoutedEventArgs const& e);
        void OnTabGeneratorClick(IInspectable const& sender, RoutedEventArgs const& e);

        void OnCancelAllSelections(IInspectable const& sender, RoutedEventArgs const& e);
        void OnPresetSecurity(IInspectable const& sender, RoutedEventArgs const& e);
        void OnPresetPerformance(IInspectable const& sender, RoutedEventArgs const& e);
        void OnPresetPrivacy(IInspectable const& sender, RoutedEventArgs const& e);
        void OnSelectAllVisible(IInspectable const& sender, RoutedEventArgs const& e);
        void OnDeselectAllVisible(IInspectable const& sender, RoutedEventArgs const& e);

        void OnInspectRevertSingle(IInspectable const& sender, RoutedEventArgs const& e);
        void OnOpenSelectedInRegedit(IInspectable const& sender, RoutedEventArgs const& e);
        void OnShowRegModal(IInspectable const& sender, RoutedEventArgs const& e);
        void OnAnalyzeExternalRegFile(IInspectable const& sender, RoutedEventArgs const& e);

        void OnRunFullAudit(IInspectable const& sender, RoutedEventArgs const& e);
        void OnApplyCheckedKeys(IInspectable const& sender, RoutedEventArgs const& e);
        void OnRollbackSplitClick(SplitButton const& sender, SplitButtonClickEventArgs const& e);
        void OnRollbackSessionClick(IInspectable const& sender, RoutedEventArgs const& e);
        void OnRollbackAllKeys(IInspectable const& sender, RoutedEventArgs const& e);
        void OnExportHtmlAudit(IInspectable const& sender, RoutedEventArgs const& e);
        void OnSaveProfileFile(IInspectable const& sender, RoutedEventArgs const& e);
        void OnLoadProfileFile(IInspectable const& sender, RoutedEventArgs const& e);
        void OnClearJournalHistory(IInspectable const& sender, RoutedEventArgs const& e);
        void OnCopyRegToClipboard(IInspectable const& sender, RoutedEventArgs const& e);
        void OnSaveRegToFile(IInspectable const& sender, RoutedEventArgs const& e);
        void OnShowAboutDialog(IInspectable const& sender, RoutedEventArgs const& e);
        void OnExportRollbackReg(IInspectable const& sender, RoutedEventArgs const& e);
        void OnThemeDarkClick(IInspectable const& sender, RoutedEventArgs const& e);
        void OnThemeLightClick(IInspectable const& sender, RoutedEventArgs const& e);

        // Центр уведомлений и Drag & Drop
        void OnToggleNotificationCenter(IInspectable const& sender, RoutedEventArgs const& e);
        void OnClearNotifications(IInspectable const& sender, RoutedEventArgs const& e);
        void OnDismissNotificationCenter(IInspectable const& sender,
                                         Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const& e);
        void OnWindowDragOver(IInspectable const& sender, Microsoft::UI::Xaml::DragEventArgs const& e);
        winrt::fire_and_forget OnWindowDrop(IInspectable const& sender, Microsoft::UI::Xaml::DragEventArgs const& e);

    private:
        struct NotificationEntry {
            size_t id{ 0 };
            std::wstring title;
            std::wstring message;
            Microsoft::UI::Xaml::Controls::InfoBarSeverity severity{
                Microsoft::UI::Xaml::Controls::InfoBarSeverity::Informational };
            std::wstring time;
            std::wstring actionText;
            std::function<void()> action;
        };

        struct ApplyPlan {
            bool isProfile{ false };
            std::wstring profileName;
            std::wstring profileAuthor;
            std::deque<aeroreg::KeyItem> customKeys;
            std::vector<aeroreg::ApplySelectionItem> items;
            std::vector<std::wstring> unrecognizedLines;
        };

        // Настройка окна и темы
        HWND GetNativeHwnd();
        void ConfigureAppWindow();
        void ApplyTheme(bool light);
        Microsoft::UI::Xaml::Media::SolidColorBrush ThemeBrush(const wchar_t* resourceKey);

        // Построение списков каталога, журнала и дашборда
        void PopulateCategoryList();
        void RefreshCatalogList(bool keepScrollPosition = false);
        Microsoft::UI::Xaml::Controls::Border BuildCatalogRow(const aeroreg::CatalogRowSnapshot& row);
        Microsoft::UI::Xaml::Controls::StackPanel BuildRowNameColumn(const aeroreg::CatalogRowSnapshot& row);
        Microsoft::UI::Xaml::Controls::StackPanel BuildRowValueEditor(const aeroreg::CatalogRowSnapshot& row);
        Microsoft::UI::Xaml::Controls::Border BuildRowStatusChip(const aeroreg::CatalogRowSnapshot& row);
        Microsoft::UI::Xaml::Controls::Button BuildRowQuickUndoButton(const aeroreg::CatalogRowSnapshot& row);
        Microsoft::UI::Xaml::Controls::Button BuildRowHelpButton(const aeroreg::CatalogRowSnapshot& row);
        void ScheduleCatalogRefresh();
        int FirstVisibleRowIndex();

        void RefreshJournalList();
        void RefreshGeneratorPreview();
        void UpdateDashboardCards();
        void UpdateWindowsSecurityIndicators();
        void UpdateInspectorCard(int selectedIndex);
        void UpdateRebootNotice();
        const aeroreg::KeyItem* GetSelectedKey() const;

        // Применение, откат и работа с файлами
        void ApplyPresetInteractive(aeroreg::PresetKind preset, const wchar_t* title, int buttonIndex);
        void OpenKeyInRegedit(const aeroreg::KeyItem& key);
        void ExportRollbackRegInteractive();
        void RunSessionRollback();
        void SwitchWorkspaceTab(int tabIndex);
        void UpdatePresetButtons(int activeIndex);
        void LoadProfileFromPath(const std::wstring& path);
        void AnalyzeExternalRegFromPath(const std::wstring& path);
        winrt::fire_and_forget RunApplyConfirmationFlow(ApplyPlan plan);

        // Диалоги, уведомления и вспомогательные методы
        void RunGuarded(const std::function<void()>& action);
        void ShowInfoDialog(const std::wstring& title, const std::wstring& contentText);
        void ShowToast(const std::wstring& title, const std::wstring& message,
                       Microsoft::UI::Xaml::Controls::InfoBarSeverity severity =
                       Microsoft::UI::Xaml::Controls::InfoBarSeverity::Informational,
                       const std::wstring& actionText = L"",
                       std::function<void()> action = nullptr);
        void ShowAnchoredErrorPopup(Microsoft::UI::Xaml::FrameworkElement const& anchor,
                                    const std::wstring& title, const std::wstring& message);
        bool CopyTextToClipboard(const std::wstring& text);
        void PushNotification(NotificationEntry entry);
        void RemoveNotification(size_t id);
        void RefreshNotificationList();
        void RefreshNotificationBadge();
        void SetNotificationCenterOpen(bool open);
        void CloseToastBanners();
        void PruneToastTimers();
        std::wstring PromptOpenFile(const wchar_t* filter, const wchar_t* title);
        std::wstring PromptSaveFile(const wchar_t* filter, const wchar_t* defExt, const wchar_t* defName, const wchar_t* title);

        // Зависимости движка и состояние окна
        aeroreg::AeroRegContext ctx;

        std::wstring selectedCategoryId{ L"ALL" };
        std::vector<aeroreg::CatalogRowSnapshot> visibleRows;
        aeroreg::DashboardMetrics metrics{};
        int selectedRowIndex{ -1 };
        bool updatingControls{ false };
        bool applyInProgress{ false };
        bool isAdmin{ false };
        bool isLightTheme{ false };
        int activeTabIndex{ 0 };
        int activePresetIndex{ -1 };
        Microsoft::UI::Xaml::Controls::Flyout errorFlyout{ nullptr };

        std::deque<NotificationEntry> notifications;
        std::vector<Microsoft::UI::Dispatching::DispatcherQueueTimer> toastTimers;
        size_t nextNotificationId{ 0 };
        bool notificationsOpen{ false };
    };
}

namespace winrt::AeroReg::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
