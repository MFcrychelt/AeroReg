#include "pch.h"
#include "MainWindow.xaml.h"
#include "ui_helpers.h"

#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include "../engine/engine_utils.h"
#include "../engine/exceptions.h"
#include "../engine/exporters.h"

using aeroreg::ApplyPreviewRow;
using aeroreg::ApplyRowState;
using aeroreg::ApplySelectionItem;
using aeroreg::JournalRecord;
using aeroreg::RegChoice;
using aeroreg::RegRule;
using aeroreg::KeyItem;
using aeroreg::KeyState;

using namespace winrt;
using namespace Windows::Foundation;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;
using namespace winrt::AeroReg::implementation::ui_helpers;

namespace winrt::AeroReg::implementation
{
    namespace
    {
        struct ApplyItemSummary {
            bool checked{ false };
            bool blocked{ false };
            std::wstring stateText;
            const wchar_t* colorKey{ L"AeroMutedBrush" };
            std::wstring detail;
        };

        ApplyItemSummary SummarizeApplyItem(
            const std::vector<ApplyPreviewRow>& rows, size_t begin, size_t end)
        {
            ApplyItemSummary s;
            bool blocked = false, change = false, access = false, skip = false, noChange = false;
            for (size_t i = begin; i < end; ++i) {
                switch (rows[i].state) {
                case ApplyRowState::Blocked: blocked = true; break;
                case ApplyRowState::Change: change = true; break;
                case ApplyRowState::AccessError: access = true; break;
                case ApplyRowState::SkipCustom: skip = true; break;
                case ApplyRowState::NoChange: noChange = true; break;
                }
            }

            if (end <= begin) {
                s.stateText = L"нет правил"; s.blocked = true;
            } else if (blocked) {
                s.stateText = L"заблокировано"; s.blocked = true; s.colorKey = L"AeroCoralBrush";
            } else if (change) {
                s.stateText = L"изменится"; s.colorKey = L"AeroAccentBrush";
            } else if (access) {
                s.stateText = L"нет доступа"; s.colorKey = L"AeroWarnBrush";
            } else if (skip) {
                s.stateText = L"ручная настройка"; s.colorKey = L"AeroWarnBrush";
            } else if (noChange) {
                s.stateText = L"уже применено"; s.colorKey = L"AeroGreenBrush";
            } else {
                s.stateText = L"пропуск";
            }
            s.checked = !s.blocked && (change || access);

            size_t worthShowing = 0;
            for (size_t i = begin; i < end; ++i) {
                if (rows[i].state == ApplyRowState::Change || rows[i].state == ApplyRowState::AccessError ||
                    rows[i].state == ApplyRowState::SkipCustom) {
                    ++worthShowing;
                }
            }

            std::wostringstream detail;
            if (worthShowing > 0) {
                size_t shown = 0;
                for (size_t i = begin; i < end && shown < 2; ++i) {
                    if (rows[i].state != ApplyRowState::Change && rows[i].state != ApplyRowState::AccessError &&
                        rows[i].state != ApplyRowState::SkipCustom) continue;
                    detail << (shown ? L"\n" : L"")
                           << L"было " << rows[i].currentValue << L", станет " << rows[i].targetValue;
                    ++shown;
                }
                if (worthShowing > shown) {
                    detail << L"\nи ещё " << (worthShowing - shown);
                }
            }
            s.detail = detail.str();
            return s;
        }

        std::wstring BuildUnrecognizedText(const std::vector<std::wstring>& unrecognizedLines)
        {
            std::wstring text = L"Эти строки применить нельзя, они будут пропущены:";
            for (const std::wstring& u : unrecognizedLines) {
                text += L"\n" + u;
            }
            return text;
        }

    }

    // Инициализация окна, темы и защищённый запуск действий
    MainWindow::MainWindow()
    {
        InitializeComponent();
        Title(L"AeroReg — настройка и защита Windows");

        isAdmin = ctx.Diagnostics().IsElevated();
        ConfigureAppWindow();

        updatingControls = true;
        if (comboFilter()) comboFilter().SelectedIndex(0);
        updatingControls = false;

        ApplyTheme(false);
        RefreshGeneratorPreview();
    }

    void MainWindow::RunGuarded(const std::function<void()>& action)
    {
        try {
            action();
        } catch (const aeroreg::AeroRegException& ex) {
            txtStatusBar().Text(ex.Title() + L".");
            ShowInfoDialog(ex.Title(), ex.Details());
        } catch (const std::exception& ex) {
            const std::wstring msg = aeroreg::Utf8ToWide(ex.what());
            txtStatusBar().Text(L"Ошибка выполнения операции.");
            ShowInfoDialog(L"Непредвиденная ошибка", msg);
        } catch (...) {
            txtStatusBar().Text(L"Неизвестная ошибка.");
            ShowInfoDialog(L"Непредвиденная ошибка", L"Произошёл неизвестный сбой при выполнении операции.");
        }
    }

    HWND MainWindow::GetNativeHwnd()
    {
        HWND hwnd = nullptr;
        if (auto windowNative = this->try_as<::IWindowNative>()) {
            windowNative->get_WindowHandle(&hwnd);
        }
        return hwnd;
    }

    SolidColorBrush MainWindow::ThemeBrush(const wchar_t* resourceKey)
    {
        const wchar_t* themeKey = isLightTheme ? L"Light" : L"Default";
        auto appRes = Application::Current().Resources();
        for (auto const& merged : appRes.MergedDictionaries()) {
            auto themeDicts = merged.ThemeDictionaries();
            if (themeDicts.HasKey(box_value(themeKey))) {
                if (auto dict = themeDicts.Lookup(box_value(themeKey)).try_as<ResourceDictionary>()) {
                    if (dict.HasKey(box_value(resourceKey))) {
                        if (auto brush = dict.Lookup(box_value(resourceKey)).try_as<SolidColorBrush>()) {
                            return brush;
                        }
                    }
                }
            }
        }
        return MakeClear();
    }

    void MainWindow::ConfigureAppWindow()
    {
        wchar_t exePath[MAX_PATH] = { 0 };
        if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
            std::wstring dir(exePath);
            const size_t slash = dir.find_last_of(L"\\/");
            if (slash != std::wstring::npos) dir.resize(slash + 1);

            try { this->AppWindow().SetIcon(dir + L"Assets\\AeroReg.ico"); } catch (...) {}
            if (appIconImage()) {
                Microsoft::UI::Xaml::Media::Imaging::BitmapImage icon;
                icon.UriSource(Uri(dir + L"Assets\\Square44x44Logo.scale-200.png"));
                appIconImage().Source(icon);
            }
        }

        try {
            const int W = 1600, H = 980;
            auto area = Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
                this->AppWindow().Id(),
                Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
            auto work = area.WorkArea();
            this->AppWindow().Resize({ W, H });
            if (work.Width >= W && work.Height >= H) {
                this->AppWindow().Move({ work.X + (work.Width - W) / 2, work.Y + (work.Height - H) / 2 });
            }
        } catch (...) {
            if (HWND hwnd = GetNativeHwnd()) {
                SetWindowPos(hwnd, nullptr, 0, 0, 1600, 980, SWP_NOMOVE | SWP_NOZORDER);
            }
        }
    }

    void MainWindow::ApplyTheme(bool light)
    {
        isLightTheme = light;
        if (miThemeDark()) miThemeDark().IsChecked(!light);
        if (miThemeLight()) miThemeLight().IsChecked(light);
        if (rootGrid()) rootGrid().RequestedTheme(light ? ElementTheme::Light : ElementTheme::Dark);

        try {
            MicaBackdrop mica;
            mica.Kind(light
                ? winrt::Microsoft::UI::Composition::SystemBackdrops::MicaKind::Base
                : winrt::Microsoft::UI::Composition::SystemBackdrops::MicaKind::BaseAlt);
            this->SystemBackdrop(mica);
            if (rootGrid()) rootGrid().Background(MakeClear());
        } catch (...) {}

        PopulateCategoryList();
        SwitchWorkspaceTab(activeTabIndex);
        UpdatePresetButtons(activePresetIndex);
        RefreshCatalogList(true);
        RefreshJournalList();
        RefreshNotificationList();
    }

    void MainWindow::OnThemeDarkClick(IInspectable const&, RoutedEventArgs const&) { ApplyTheme(false); }
    void MainWindow::OnThemeLightClick(IInspectable const&, RoutedEventArgs const&) { ApplyTheme(true); }

    // Обработчики панели поиска, вкладок, профилей и drag and drop
    void MainWindow::OnSearchTextChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        if (!updatingControls) RefreshCatalogList();
    }

    void MainWindow::OnFilterSelectionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!updatingControls) RefreshCatalogList();
    }

    void MainWindow::OnCategorySelectionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (updatingControls) return;
        if (auto item = listCategories().SelectedItem().try_as<FrameworkElement>(); item && item.Tag()) {
            selectedCategoryId = unbox_value_or<hstring>(item.Tag(), L"ALL").c_str();
            RefreshCatalogList();
        }
    }

    void MainWindow::OnKeySelectionChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!updatingControls) {
            selectedRowIndex = listKeys().SelectedIndex();
            UpdateInspectorCard(selectedRowIndex);
        }
    }

    void MainWindow::OnSearchClearClick(IInspectable const&, RoutedEventArgs const&) { boxSearch().Text(L""); }
    void MainWindow::OnTabCatalogClick(IInspectable const&, RoutedEventArgs const&) { SwitchWorkspaceTab(0); }
    void MainWindow::OnTabJournalClick(IInspectable const&, RoutedEventArgs const&) { SwitchWorkspaceTab(1); }
    void MainWindow::OnTabGeneratorClick(IInspectable const&, RoutedEventArgs const&) { SwitchWorkspaceTab(2); }
    void MainWindow::OnRollbackSplitClick(SplitButton const&, SplitButtonClickEventArgs const&) { RunSessionRollback(); }
    void MainWindow::OnRollbackSessionClick(IInspectable const&, RoutedEventArgs const&) { RunSessionRollback(); }
    void MainWindow::OnExportRollbackReg(IInspectable const&, RoutedEventArgs const&) { ExportRollbackRegInteractive(); }
    void MainWindow::OnWindowDragOver(IInspectable const&, DragEventArgs const& e)
    {
        if (e.DataView().Contains(winrt::Windows::ApplicationModel::DataTransfer::StandardDataFormats::StorageItems())) {
            e.AcceptedOperation(winrt::Windows::ApplicationModel::DataTransfer::DataPackageOperation::Copy);
            e.DragUIOverride().Caption(L"Открыть файл (.pbook / .reg)");
            e.DragUIOverride().IsCaptionVisible(true);
            e.DragUIOverride().IsGlyphVisible(true);
        }
    }

    winrt::fire_and_forget MainWindow::OnWindowDrop(IInspectable const&, DragEventArgs const& e)
    {
        auto strong = get_strong();
        if (!e.DataView().Contains(winrt::Windows::ApplicationModel::DataTransfer::StandardDataFormats::StorageItems())) {
            co_return;
        }
        auto items = co_await e.DataView().GetStorageItemsAsync();
        if (items.Size() == 0) co_return;

        auto file = items.GetAt(0).try_as<winrt::Windows::Storage::StorageFile>();
        if (!file) co_return;

        const std::wstring path{ file.Path().c_str() };
        const std::wstring ext = aeroreg::ToLowerCopy(std::wstring(file.FileType().c_str()));

        strong->RunGuarded([strong, path, ext]() {
            if (ext == L".pbook") {
                strong->LoadProfileFromPath(path);
            } else if (ext == L".reg") {
                strong->AnalyzeExternalRegFromPath(path);
            } else {
                throw aeroreg::ProfileException(
                    L"Неподдерживаемый формат файла (" + ext + L"). Перетащите файл .pbook или .reg.");
            }
        });
    }

    void MainWindow::OnCancelAllSelections(IInspectable const&, RoutedEventArgs const&)
    {
        ctx.Session().ClearQueue();
        UpdatePresetButtons(-1);
        RefreshCatalogList();
        RefreshGeneratorPreview();
        txtStatusBar().Text(L"Выбор сброшен. Система не изменялась.");
    }

    void MainWindow::ApplyPresetInteractive(aeroreg::PresetKind preset, const wchar_t* title, int buttonIndex)
    {
        const int queued = ctx.Session().ApplyPreset(preset);
        RefreshCatalogList();
        RefreshGeneratorPreview();
        UpdatePresetButtons(buttonIndex);
        txtStatusBar().Text(L"Профиль «" + std::wstring(title) + L"»: отмечено " +
                              std::to_wstring(queued) + L" параметров.");
    }

    void MainWindow::OnPresetSecurity(IInspectable const&, RoutedEventArgs const&) { ApplyPresetInteractive(aeroreg::PresetKind::Security, L"Безопасность", 0); }
    void MainWindow::OnPresetPerformance(IInspectable const&, RoutedEventArgs const&) { ApplyPresetInteractive(aeroreg::PresetKind::Performance, L"Производительность", 1); }
    void MainWindow::OnPresetPrivacy(IInspectable const&, RoutedEventArgs const&) { ApplyPresetInteractive(aeroreg::PresetKind::Privacy, L"Приватность", 2); }

    void MainWindow::OnSelectAllVisible(IInspectable const&, RoutedEventArgs const&)
    {
        ctx.Session().SelectAllVisible(visibleRows);
        RefreshCatalogList();
        RefreshGeneratorPreview();
        txtStatusBar().Text(L"Отмечено: " + std::to_wstring(ctx.Session().PendingCount()) + L".");
    }

    void MainWindow::OnDeselectAllVisible(IInspectable const&, RoutedEventArgs const&)
    {
        ctx.Session().DeselectAllVisible(visibleRows);
        if (ctx.Session().PendingCount() == 0) UpdatePresetButtons(-1);
        RefreshCatalogList();
        RefreshGeneratorPreview();
        txtStatusBar().Text(L"Отмечено: " + std::to_wstring(ctx.Session().PendingCount()) + L".");
    }

    // Обновление карточек дашборда и инспектора параметров
    void MainWindow::UpdateDashboardCards()
    {
        if (ringScore()) {
            ringScore().Value(static_cast<double>(metrics.securityScore));
            txtScoreNum().Text(std::to_wstring(metrics.securityScore));

            const wchar_t* level = (metrics.securityScore >= 75) ? L"Хорошо"
                                 : (metrics.securityScore >= 45) ? L"Средняя" : L"Базовая";
            auto scoreBrush = (metrics.securityScore >= 75) ? ThemeBrush(L"AeroGreenBrush")
                            : (metrics.securityScore >= 45) ? ThemeBrush(L"AeroWarnBrush")
                                                              : ThemeBrush(L"AeroCoralBrush");

            ringScore().Foreground(scoreBrush);
            txtScoreLevel().Text(level);
            txtScoreLevel().Foreground(scoreBrush);
            badgeScoreLevel().BorderBrush(scoreBrush);

            txtSecSub().Text(
                L"Настроено: " + std::to_wstring(metrics.appliedSecCount) +
                L" из " + std::to_wstring(metrics.totalSecCount) +
                L", для отката: " + std::to_wstring(metrics.backupCount));

            if (metrics.queuedSecGain > 0) {
                txtScoreGain().Text(L"+" + std::to_wstring(metrics.queuedSecGain));
                badgeScoreGain().Visibility(Visibility::Visible);
                ToolTipService::SetToolTip(badgeScoreGain(),
                    box_value(L"Ожидаемый прирост защищённости после применения очереди"));
            } else {
                badgeScoreGain().Visibility(Visibility::Collapsed);
            }
            ToolTipService::SetToolTip(cardScoreBorder(),
                box_value(L"Индекс защищённости Windows (0–100) и статус встроенных механизмов защиты."));
        }

        if (ringOptScore()) {
            ringOptScore().Value(static_cast<double>(metrics.optPct));
            txtOptScoreNum().Text(std::to_wstring(metrics.optPct) + L"%");

            const wchar_t* optLevel = (metrics.optPct >= 75) ? L"Оптимально"
                                    : (metrics.optPct >= 35) ? L"Частично" : L"Стандарт";
            auto optBrush = (metrics.optPct >= 75) ? ThemeBrush(L"AeroGreenBrush")
                          : (metrics.optPct >= 35) ? ThemeBrush(L"AeroAccentBrush")
                          : ThemeBrush(L"AeroMutedBrush");

            ringOptScore().Foreground(optBrush);
            txtOptLevel().Text(optLevel);
            txtOptLevel().Foreground(optBrush);
            badgeOptLevel().BorderBrush(optBrush);

            txtOptSub().Text(
                std::to_wstring(metrics.appliedPerfCount) + L" из " +
                std::to_wstring(metrics.totalPerfCount) + L" настроено");
            txtQueueSub().Text(
                L"В очереди: " + std::to_wstring(ctx.Session().PendingCount()) +
                L" (перезагрузка: " + std::to_wstring(metrics.rebootQueuedCount) + L")");
            txtQueueSub().Foreground(ctx.Session().PendingCount() == 0
                ? ThemeBrush(L"AeroMutedBrush") : ThemeBrush(L"AeroAccentBrush"));

            if (metrics.queuedOptGain > 0) {
                txtOptGain().Text(L"+" + std::to_wstring(metrics.queuedOptGain) + L"%");
                badgeOptGain().Visibility(Visibility::Visible);
            } else {
                badgeOptGain().Visibility(Visibility::Collapsed);
            }
        }

        UpdateWindowsSecurityIndicators();
    }

    void MainWindow::UpdateWindowsSecurityIndicators()
    {
        if (!dotUac()) return;
        const auto sec = ctx.Diagnostics().QueryWindowsSecurityStatus();

        auto setPill = [this](Shapes::Ellipse const& dot, Border const& pill,
                              aeroreg::SecurityComponentState state, const wchar_t* failKey,
                              const wchar_t* okTip, const wchar_t* failTip, const wchar_t* unknownTip) {
            using enum aeroreg::SecurityComponentState;
            const wchar_t* colorKey = state == Enabled ? L"AeroGreenBrush"
                                    : state == Disabled ? failKey
                                    : L"AeroMutedBrush";
            auto brush = ThemeBrush(colorKey);
            dot.Fill(brush);
            pill.BorderBrush(brush);
            const wchar_t* tip = state == Enabled ? okTip 
                               : state == Disabled ? failTip
                               : unknownTip;
            ToolTipService::SetToolTip(pill, box_value(tip));
        };

        setPill(dotUac(), pillUac(), sec.uac, L"AeroCoralBrush",
                L"UAC: запросы подтверждения включены", L"UAC: запросы отключены",
                L"UAC: состояние неизвестно");
        setPill(dotSmartScreen(), pillSmartScreen(), sec.smartScreen, L"AeroWarnBrush",
                L"SmartScreen: активен", L"SmartScreen: отключён",
                L"SmartScreen: компонент недоступен");
        setPill(dotDefender(), pillDefender(), sec.defender, L"AeroCoralBrush",
                L"Microsoft Defender: защита включена", L"Microsoft Defender: отключён",
                L"Microsoft Defender: компонент недоступен");
        setPill(dotFirewall(), pillFirewall(), sec.firewall, L"AeroCoralBrush",
                L"Брандмауэр Windows: активен", L"Брандмауэр Windows: отключён",
                L"Брандмауэр Windows: компонент недоступен");
    }

    const KeyItem* MainWindow::GetSelectedKey() const
    {
        if (selectedRowIndex < 0 || static_cast<size_t>(selectedRowIndex) >= visibleRows.size()) {
            return nullptr;
        }
        return visibleRows[selectedRowIndex].key;
    }

    void MainWindow::UpdateInspectorCard(int selectedIndex)
    {
        if (!txtInspectTitle()) return;

        if (selectedIndex < 0 || static_cast<size_t>(selectedIndex) >= visibleRows.size()) {
            txtInspectTitle().Text(L"Параметр не выбран");
            txtInspectDesc().Text(L"Выберите строку списка: здесь появятся описание, текущее значение и рекомендация.");
            ToolTipService::SetToolTip(txtInspectDesc(), nullptr);
            txtInspectValues().Text(L"");
            txtInspectValues().Foreground(ThemeBrush(L"AeroMutedBrush"));
            return;
        }

        const auto& row = visibleRows[selectedIndex];
        const KeyItem& key = *row.key;

        txtInspectTitle().Text(key.name);
        txtInspectDesc().Text(key.description);
        ToolTipService::SetToolTip(txtInspectDesc(), box_value(key.description));

        if (!key.rules.empty()) {
            const auto& r = key.rules[0];
            std::wstring curShort = row.summaryValue;
            const size_t eq = curShort.find(L" = ");
            if (eq != std::wstring::npos) curShort = curShort.substr(eq + 3);
            if (curShort.empty()) curShort = L"не задано";

            const std::wstring valuesText = L"Сейчас: " + curShort + L"   →   " +
                (row.queued ? (L"Будет: " + row.displayValue) : (L"Рекомендация: " + r.expectedData));

            if (row.state == KeyState::AccessError) {
                txtInspectValues().Text(L"Значение недоступно: нет прав на чтение параметра");
                txtInspectValues().Foreground(ThemeBrush(L"AeroCoralBrush"));
            } else {
                txtInspectValues().Text(valuesText);
                txtInspectValues().Foreground((row.pendingChange || row.queued)
                    ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroTextBrush"));
            }
        } else {
            txtInspectValues().Text(L"Параметр не меняет реестр");
            txtInspectValues().Foreground(ThemeBrush(L"AeroMutedBrush"));
        }
    }

    void MainWindow::UpdateRebootNotice()
    {
        if (!badgeRebootNeeded()) return;
        const int count = ctx.Session().AppliedRebootCount();
        badgeRebootNeeded().Visibility(count > 0 ? Visibility::Visible : Visibility::Collapsed);
        if (appIconHost()) {
            ToolTipService::SetToolTip(appIconHost(), box_value(
                count > 0
                    ? (L"Требуется перезагрузка Windows: применено параметров с перезагрузкой — " + std::to_wstring(count))
                    : std::wstring(L"AeroReg v1.0")));
        }
    }

    void MainWindow::SwitchWorkspaceTab(int tabIndex)
    {
        activeTabIndex = tabIndex;
        viewCatalogPane().Visibility(tabIndex == 0 ? Visibility::Visible : Visibility::Collapsed);
        viewJournalPane().Visibility(tabIndex == 1 ? Visibility::Visible : Visibility::Collapsed);
        viewGeneratorPane().Visibility(tabIndex == 2 ? Visibility::Visible : Visibility::Collapsed);

        auto styleTab = [this](Button const& btn, bool active) {
            btn.Background(active ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroSurfaceBrush"));
            btn.Foreground(active ? ThemeBrush(L"AeroAccentInkBrush") : ThemeBrush(L"AeroTextBrush"));
            btn.BorderBrush(active ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroBorderBrush"));
            btn.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
        };

        styleTab(btnTabCatalog(), tabIndex == 0);
        styleTab(btnTabJournal(), tabIndex == 1);
        styleTab(btnTabGenerator(), tabIndex == 2);

        if (tabIndex == 1) RefreshJournalList();
        if (tabIndex == 2) RefreshGeneratorPreview();
    }

    void MainWindow::UpdatePresetButtons(int activeIndex)
    {
        activePresetIndex = activeIndex;
        auto styleSeg = [this](Button const& btn, bool selected) {
            if (!btn) return;
            btn.Background(selected ? ThemeBrush(L"AeroAccentBrush") : MakeClear());
            btn.Foreground(selected ? ThemeBrush(L"AeroAccentInkBrush") : ThemeBrush(L"AeroMutedBrush"));
        };
        styleSeg(btnPresetSec(), activeIndex == 0);
        styleSeg(btnPresetPerf(), activeIndex == 1);
        styleSeg(btnPresetPriv(), activeIndex == 2);
    }

    // Применение, откат, работа с .pbook / .reg и HTML-отчётом
    void MainWindow::OpenKeyInRegedit(const KeyItem& key)
    {
        if (key.rules.empty()) return;
        const auto& r = key.rules[0];
        const std::wstring fullPath = aeroreg::ExpandHiveName(r.hive) + L"\\" + r.keyPath;
        ctx.Diagnostics().SaveRegeditLastKey(fullPath);
        ShellExecuteW(GetNativeHwnd(), L"open", L"regedit.exe", nullptr, nullptr, SW_SHOWNORMAL);
    }

    void MainWindow::OnInspectRevertSingle(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            const KeyItem* key = GetSelectedKey();
            if (!key) {
                throw aeroreg::RollbackException(L"Сначала выберите параметр для отката.");
            }
            if (!ctx.Journal().RollbackSingleKey(key->id)) {
                throw aeroreg::RollbackException(
                    L"Для параметра «" + key->name + L"» нет резервной копии или не удалось восстановить ключ.");
            }
            ctx.Session().UnmarkApplied(key->id);
            RefreshCatalogList();
            RefreshJournalList();
            RefreshGeneratorPreview();
            txtStatusBar().Text(L"«" + key->name + L"» возвращён к исходному значению.");
            ShowToast(L"Откат выполнен", L"«" + key->name + L"» возвращён к исходному значению.", InfoBarSeverity::Success);
        });
    }

    void MainWindow::OnOpenSelectedInRegedit(IInspectable const&, RoutedEventArgs const&)
    {
        if (const KeyItem* key = GetSelectedKey()) {
            OpenKeyInRegedit(*key);
        }
    }

    void MainWindow::OnShowRegModal(IInspectable const& sender, RoutedEventArgs const&)
    {
        FrameworkElement anchor = sender.try_as<FrameworkElement>();
        if (!anchor && btnShowRegModal()) anchor = btnShowRegModal();

        const KeyItem* key = GetSelectedKey();
        if (!key) {
            ShowAnchoredErrorPopup(anchor, L"Не выбран ключ реестра",
                L"Выберите параметр в списке, чтобы посмотреть и скопировать его код .reg.");
            return;
        }
        if (key->rules.empty()) {
            ShowAnchoredErrorPopup(anchor, L"Нет ключа реестра",
                L"У выбранного параметра нет ветки реестра.");
            return;
        }

        const std::wstring regCode =
            ctx.Inspector().GenerateRegCodePreview(*key, ctx.Session().PendingOverrideFor(*key));
        auto rootElement = this->Content().try_as<FrameworkElement>();
        if (!rootElement || !rootElement.XamlRoot()) {
            ShowInfoDialog(L"Код .reg — " + key->name, regCode);
            return;
        }

        TextBox codeBox;
        codeBox.Text(regCode);
        codeBox.IsReadOnly(true);
        codeBox.AcceptsReturn(true);
        codeBox.TextWrapping(TextWrapping::Wrap);
        codeBox.FontFamily(FontFamily(L"Consolas"));
        codeBox.FontSize(12.5);
        codeBox.MinWidth(500.0);
        codeBox.MaxHeight(320.0);
        codeBox.Background(ThemeBrush(L"AeroHeaderBrush"));
        codeBox.BorderBrush(ThemeBrush(L"AeroBorderBrush"));
        ScrollViewer::SetVerticalScrollBarVisibility(codeBox, ScrollBarVisibility::Auto);

        ContentDialog dlg;
        dlg.XamlRoot(rootElement.XamlRoot());
        dlg.RequestedTheme(isLightTheme ? ElementTheme::Light : ElementTheme::Dark);
        dlg.Title(box_value(L"Код .reg — " + key->name));
        dlg.Content(codeBox);
        dlg.PrimaryButtonText(L"Скопировать в буфер обмена");
        dlg.CloseButtonText(L"Закрыть");
        dlg.DefaultButton(ContentDialogButton::Primary);

        auto weakThis = get_weak();
        const std::wstring twName = key->name;
        dlg.PrimaryButtonClick([weakThis, regCode, twName](ContentDialog const&, ContentDialogButtonClickEventArgs const&) {
            if (auto self = weakThis.get(); self && self->CopyTextToClipboard(regCode)) {
                self->txtStatusBar().Text(L"Код .reg скопирован в буфер обмена.");
                self->ShowToast(L"Код .reg скопирован", twName, InfoBarSeverity::Success);
            }
        });
        try { dlg.ShowAsync(); } catch (...) {}
    }

    void MainWindow::AnalyzeExternalRegFromPath(const std::wstring& path)
    {
        std::wstring checkContent;
        if (!aeroreg::ReadTextFileAuto(path, checkContent)) {
            throw aeroreg::FileExportException(L"Не удалось открыть .reg-файл для анализа:\n" + path);
        }

        int safeKeys = 0, blockedKeys = 0;
        const std::wstring report = ctx.Engine().AnalyzeExternalRegFile(path, safeKeys, blockedKeys);
        boxGeneratorCode().Text(report);
        SwitchWorkspaceTab(2);
        if (blockedKeys > 0) {
            throw aeroreg::SecurityPolicyException(report);
        }
        ShowInfoDialog(L"Проверка файла .reg", report);
    }

    void MainWindow::OnAnalyzeExternalRegFile(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            const std::wstring path = PromptOpenFile(
                L"Файлы реестра (*.reg)\0*.reg\0Все файлы (*.*)\0*.*\0", L"Выберите файл .reg для проверки");
            if (!path.empty()) AnalyzeExternalRegFromPath(path);
        });
    }

    void MainWindow::OnRunFullAudit(IInspectable const&, RoutedEventArgs const&)
    {
        RefreshCatalogList();
        std::wstringstream msg;
        msg << L"Настроено по рекомендациям: " << metrics.appliedCount << L" из " << metrics.totalCount << L".\n"
            << L"Оценка защищённости: " << metrics.securityScore << L" из 100.\n"
            << L"Изменено вами вручную: " << metrics.customCount << L".";
        ShowInfoDialog(L"Проверка завершена", msg.str());
    }

    void MainWindow::OnApplyCheckedKeys(IInspectable const&, RoutedEventArgs const&)
    {
        if (ctx.Session().PendingCount() == 0) {
            ShowInfoDialog(L"Ничего не выбрано",
                L"Отметьте нужные параметры или включите профиль, затем нажмите «Применить».");
            return;
        }

        ApplyPlan plan;
        plan.isProfile = false;
        plan.items = ctx.Session().BuildQueuedSelection();
        RunApplyConfirmationFlow(std::move(plan));
    }

    // Диалог подтверждения и фоновое применение пакета изменений
    winrt::fire_and_forget MainWindow::RunApplyConfirmationFlow(ApplyPlan plan)
    {
        if (applyInProgress) {
            ShowToast(L"Применение уже выполняется", L"Дождитесь завершения текущей операции.");
            co_return;
        }
        auto strong = get_strong();
        winrt::apartment_context ui{};
        applyInProgress = true;
        if (btnApplyMain()) btnApplyMain().IsEnabled(false);

        struct ApplyGuard {
            winrt::com_ptr<MainWindow> self;
            ~ApplyGuard() {
                if (!self) return;
                self->applyInProgress = false;
                if (auto dq = self->DispatcherQueue()) {
                    auto s = self;
                    dq.TryEnqueue([s]() {
                        if (s->btnApplyMain()) s->btnApplyMain().IsEnabled(true);
                    });
                }
            }
        } guard{ strong };

        try {
            const bool preserve = chkPreserveCustom().IsChecked().GetBoolean();
            std::vector<ApplyPreviewRow> rows;
            ctx.Engine().ComputeApplyPreview(plan.items, preserve, rows);

            auto rootElement = this->Content().try_as<FrameworkElement>();
            if (!rootElement || !rootElement.XamlRoot()) {
                MessageBoxW(GetNativeHwnd(), L"Окно ещё не готово: дифф недоступен.", L"AeroReg", MB_OK | MB_ICONINFORMATION);
                co_return;
            }

            const size_t itemCount = plan.items.size();
            std::vector<std::pair<size_t, size_t>> ranges(itemCount, { 0, 0 });
            std::vector<bool> checked(itemCount, false);
            size_t cursor = 0;
            for (size_t i = 0; i < itemCount; ++i) {
                size_t rules = (plan.items[i].key && cursor < rows.size())
                    ? std::min(plan.items[i].key->rules.size(), rows.size() - cursor) : 0;
                ranges[i] = { cursor, cursor + rules };
                cursor += rules;
            }

            TextBlock countText;
            countText.FontSize(12.5);
            countText.Foreground(ThemeBrush(L"AeroMutedBrush"));

            StackPanel listPanel;
            listPanel.Spacing(6.0);
            // Отступ справа под накладывающийся скроллбар, чтобы он не перекрывал карточки
            listPanel.Margin(Thickness{ 0.0, 0.0, 16.0, 0.0 });

            ContentDialog dlg;
            dlg.XamlRoot(rootElement.XamlRoot());
            dlg.RequestedTheme(isLightTheme ? ElementTheme::Light : ElementTheme::Dark);
            dlg.Title(box_value(plan.isProfile ? L"Применение профиля" : L"Применение настроек"));
            dlg.PrimaryButtonText(L"Применить");
            dlg.CloseButtonText(L"Закрыть");
            dlg.DefaultButton(ContentDialogButton::Primary);

            auto refreshDialog = [&checked, &countText, &dlg, itemCount]() {
                int on = 0;
                for (bool b : checked) if (b) ++on;
                countText.Text(L"К применению: " + std::to_wstring(on) + L" из " + std::to_wstring(itemCount));
                dlg.IsPrimaryButtonEnabled(on > 0);
            };

            for (size_t i = 0; i < itemCount; ++i) {
                const KeyItem* tw = plan.items[i].key;
                const ApplyItemSummary sum = SummarizeApplyItem(rows, ranges[i].first, ranges[i].second);
                checked[i] = sum.checked;

                Grid row;
                ColumnDefinition c0, c1, c2;
                c0.Width(GridLength{ 0.0, GridUnitType::Auto });
                c1.Width(GridLength{ 1.0, GridUnitType::Star });
                c2.Width(GridLength{ 0.0, GridUnitType::Auto });
                row.ColumnDefinitions().Append(c0);
                row.ColumnDefinitions().Append(c1);
                row.ColumnDefinitions().Append(c2);
                row.ColumnSpacing(12.0);

                CheckBox cb;
                const bool isOn = checked[i];
                cb.IsChecked(isOn);
                cb.IsEnabled(!sum.blocked);
                Grid::SetColumn(cb, 0);
                cb.Checked([i, &checked, &refreshDialog](auto const&, auto const&) { checked[i] = true; refreshDialog(); });
                cb.Unchecked([i, &checked, &refreshDialog](auto const&, auto const&) { checked[i] = false; refreshDialog(); });
                row.Children().Append(cb);

                StackPanel info;
                info.Spacing(2.0);
                Grid::SetColumn(info, 1);

                const bool isCustom = plan.items[i].isCustom;
                TextBlock nameText;
                nameText.Text((isCustom ? L"[КАСТОМНЫЙ] " : L"") + (tw ? tw->name : L""));
                nameText.FontSize(13.5);
                nameText.FontWeight(MakeWeight(600));
                nameText.Foreground(ThemeBrush(isCustom ? L"AeroWarnBrush" : L"AeroTextBrush"));
                nameText.TextWrapping(TextWrapping::Wrap);
                info.Children().Append(nameText);

                if (isCustom && tw) {
                    if (!tw->description.empty()) {
                        TextBlock descText;
                        descText.Text(tw->description);
                        descText.FontSize(12.0);
                        descText.Foreground(ThemeBrush(L"AeroTextBrush"));
                        descText.TextWrapping(TextWrapping::Wrap);
                        info.Children().Append(descText);
                    }
                    if (!tw->rules.empty()) {
                        TextBlock pathText;
                        pathText.Text(L"Путь: " + tw->rules[0].hive + L"\\" + tw->rules[0].keyPath + L" : " + tw->rules[0].valueName);
                        pathText.FontFamily(FontFamily(L"Consolas"));
                        pathText.FontSize(11.0);
                        pathText.Foreground(ThemeBrush(L"AeroWarnBrush"));
                        pathText.TextWrapping(TextWrapping::Wrap);
                        info.Children().Append(pathText);
                    }
                }

                if (!sum.detail.empty()) {
                    TextBlock detailText;
                    detailText.Text(sum.detail);
                    detailText.FontFamily(FontFamily(L"Consolas"));
                    detailText.FontSize(11.5);
                    detailText.Foreground(ThemeBrush(L"AeroMutedBrush"));
                    detailText.TextWrapping(TextWrapping::Wrap);
                    info.Children().Append(detailText);
                }
                row.Children().Append(info);

                auto stateBrush = ThemeBrush(sum.colorKey);
                Border chip;
                chip.BorderBrush(stateBrush);
                chip.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
                chip.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
                chip.Padding(Thickness{ 10.0, 3.0, 10.0, 3.0 });
                chip.VerticalAlignment(VerticalAlignment::Center);
                Grid::SetColumn(chip, 2);

                TextBlock chipText;
                chipText.Text(sum.stateText);
                chipText.FontSize(11.5);
                chipText.FontWeight(MakeWeight(600));
                chipText.Foreground(stateBrush);
                chip.Child(chipText);
                row.Children().Append(chip);

                Border item;
                item.Background(ThemeBrush(L"AeroSurfaceBrush"));
                item.BorderBrush(ThemeBrush(isCustom ? L"AeroWarnBrush" : L"AeroBorderBrush"));
                item.BorderThickness(isCustom ? Thickness{ 1.5, 1.5, 1.5, 1.5 } : Thickness{ 1.0, 1.0, 1.0, 1.0 });
                item.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
                item.Padding(Thickness{ 12.0, 8.0, 12.0, 8.0 });
                item.Child(row);
                listPanel.Children().Append(item);
            }

            ScrollViewer scroller;
            scroller.MaxHeight(360.0);
            scroller.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
            scroller.Content(listPanel);

            StackPanel content;
            content.Spacing(8.0);
            content.Width(480.0);

            TextBlock headText;
            headText.FontSize(13.0);
            headText.Foreground(ThemeBrush(L"AeroMutedBrush"));
            headText.TextWrapping(TextWrapping::Wrap);
            headText.Text(L"Отметьте то, что нужно применить. Остальное останется без изменений.");
            content.Children().Append(headText);

            size_t customCount = 0;
            for (const auto& it : plan.items) if (it.isCustom) ++customCount;
            if (customCount > 0) {
                Border customWarn;
                customWarn.Background(ThemeBrush(L"AeroSurfaceBrush"));
                customWarn.BorderBrush(ThemeBrush(L"AeroWarnBrush"));
                customWarn.BorderThickness(Thickness{ 1.5, 1.5, 1.5, 1.5 });
                customWarn.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
                customWarn.Padding(Thickness{ 10.0, 8.0, 10.0, 8.0 });

                std::wstring warnMsg = L"Внимание: обнаружены сторонние (кастомные) параметры (" +
                    std::to_wstring(customCount) + L" шт.)";
                if (!plan.profileAuthor.empty()) warnMsg += L" от автора «" + plan.profileAuthor + L"»";
                warnMsg += L". Они не входят в проверенный каталог AeroReg — проверьте описание и путь реестра перед применением.";

                TextBlock customWarnText;
                customWarnText.Text(warnMsg);
                customWarnText.FontSize(12.0);
                customWarnText.FontWeight(MakeWeight(600));
                customWarnText.Foreground(ThemeBrush(L"AeroWarnBrush"));
                customWarnText.TextWrapping(TextWrapping::Wrap);
                customWarn.Child(customWarnText);
                content.Children().Append(customWarn);
            }

            content.Children().Append(countText);
            content.Children().Append(scroller);

            if (!plan.unrecognizedLines.empty()) {
                Border warn;
                warn.Background(ThemeBrush(L"AeroSurfaceBrush"));
                warn.BorderBrush(ThemeBrush(L"AeroWarnBrush"));
                warn.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
                warn.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
                warn.Padding(Thickness{ 12.0, 8.0, 12.0, 8.0 });
                TextBlock warnText;
                warnText.Text(BuildUnrecognizedText(plan.unrecognizedLines));
                warnText.FontSize(11.5);
                warnText.Foreground(ThemeBrush(L"AeroWarnBrush"));
                warnText.TextWrapping(TextWrapping::Wrap);
                warn.Child(warnText);
                content.Children().Append(warn);
            }

            refreshDialog();
            dlg.Content(content);

            const ContentDialogResult dlgResult = co_await dlg.ShowAsync();
            co_await ui;
            if (dlgResult != ContentDialogResult::Primary) {
                txtStatusBar().Text(L"Применение отменено.");
                co_return;
            }

            std::vector<ApplySelectionItem> chosen;
            std::vector<ApplyPreviewRow> chosenRows;
            for (size_t i = 0; i < itemCount; ++i) {
                if (!checked[i]) continue;
                chosen.push_back(plan.items[i]);
                for (size_t k = ranges[i].first; k < ranges[i].second; ++k) {
                    chosenRows.push_back(rows[k]);
                }
            }
            if (chosen.empty()) {
                txtStatusBar().Text(L"Ничего не отмечено.");
                co_return;
            }

            if (aeroreg::ProfileEngine::PreviewNeedsElevation(chosenRows) && !isAdmin) {
                ShowInfoDialog(L"Нужны права администратора",
                    L"Часть отмеченных параметров изменяет ветку HKLM.\n"
                    L"Перезапустите AeroReg от имени администратора и повторите применение.");
                txtStatusBar().Text(L"Применение отменено — требуются права администратора.");
                co_return;
            }

            txtStatusBar().Text(L"Применение выбранных параметров реестра...");

            // Все пункты в chosen пользователь явно подтвердил в диалоге предпросмотра
            co_await winrt::resume_background();
            const aeroreg::ApplyBatchResult batch = ctx.Engine().ApplyBatch(chosen, false);
            co_await ui;

            for (size_t i = 0; i < chosen.size(); ++i) {
                if (batch.itemOk[i] && chosen[i].key) {
                    ctx.Session().MarkApplied(*chosen[i].key);
                }
            }
            UpdateRebootNotice();
            if (plan.isProfile) ctx.Session().ClearQueue();
            if (ctx.Session().PendingCount() == 0) UpdatePresetButtons(-1);

            RefreshCatalogList();
            RefreshJournalList();
            RefreshGeneratorPreview();

            txtStatusBar().Text(
                L"Применение завершено: " + std::to_wstring(batch.appliedCount) + L" из " +
                std::to_wstring(chosen.size()) + L", ошибок: " + std::to_wstring(batch.failedCount) + L".");

            std::wostringstream rep;
            rep << (plan.isProfile ? L"Профиль выполнен.\n" : L"Применение завершено.\n")
                << L"Применено: " << batch.appliedCount << L" из " << chosen.size() << L"\n"
                << L"Не удалось: " << batch.failedCount;
            if (!plan.unrecognizedLines.empty()) {
                rep << L"\nПропущено строк: " << plan.unrecognizedLines.size();
            }
            rep << L"\n\nВернуть изменения можно кнопкой «Откат».";
            ShowInfoDialog(plan.isProfile ? L"Профиль выполнен" : L"Применение завершено", rep.str());
        } catch (const winrt::hresult_error& e) {
            wchar_t msg[512];
            swprintf_s(msg, L"Ошибка при применении.\nHRESULT: 0x%08lX\n%s",
                       static_cast<unsigned long>(e.code()), e.message().c_str());
            MessageBoxW(GetNativeHwnd(), msg, L"AeroReg — применение", MB_OK | MB_ICONERROR);
        } catch (...) {
            MessageBoxW(GetNativeHwnd(), L"Неизвестная ошибка при применении.", L"AeroReg — применение", MB_OK | MB_ICONERROR);
        }
    }

    void MainWindow::RunSessionRollback()
    {
        RunGuarded([this]() {
            if (ctx.Session().AppliedSessionIds().empty()) {
                throw aeroreg::RollbackException(
                    L"В текущей сессии не было применено ни одного параметра. Для полного отката выберите «Откатить всё».");
            }

            const std::vector<std::wstring> ids(
                ctx.Session().AppliedSessionIds().begin(), ctx.Session().AppliedSessionIds().end());
            int count = 0;
            for (const auto& id : ids) {
                if (ctx.Journal().RollbackSingleKey(id)) {
                    ctx.Session().UnmarkApplied(id);
                    ++count;
                }
            }
            RefreshCatalogList();
            RefreshJournalList();
            RefreshGeneratorPreview();
            if (count == 0) {
                throw aeroreg::RollbackException(L"Не удалось восстановить ни один параметр текущей сессии.");
            }
            ShowInfoDialog(L"Откат выполнен", L"Возвращено параметров: " + std::to_wstring(count) + L".");
        });
    }

    void MainWindow::OnRollbackAllKeys(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            if (ctx.Journal().GetBackupCount() == 0) {
                throw aeroreg::RollbackException(L"База резервных копий пуста — откатывать нечего.");
            }
            const int count = ctx.Journal().RollbackAllKeys();
            ctx.Session().ClearAppliedSession();
            UpdateRebootNotice();
            RefreshCatalogList();
            RefreshJournalList();
            RefreshGeneratorPreview();
            ShowInfoDialog(L"Откат выполнен",
                L"Возвращено параметров: " + std::to_wstring(count) +
                L"\nВаш выбор в списке сохранён — можно применить заново.");
        });
    }

    void MainWindow::OnExportHtmlAudit(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            const std::wstring path = PromptSaveFile(
                L"HTML-отчёт (*.html)\0*.html\0", L"html", L"audit_report.html", L"Сохранить отчёт");
            if (path.empty()) return;

            if (!ctx.ExportHtmlAudit(path, metrics.securityScore)) {
                throw aeroreg::FileExportException(L"Не удалось сохранить HTML-отчёт по пути:\n" + path);
            }
            txtStatusBar().Text(L"Отчёт сохранён: " + path);
            ShowToast(L"Отчёт сохранён", path, InfoBarSeverity::Success);
            ShellExecuteW(GetNativeHwnd(), L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        });
    }

    void MainWindow::OnShowAboutDialog(IInspectable const&, RoutedEventArgs const&)
    {
        const std::wstring aboutText =
            L"Версия: 1.0\n"
            L"Создатель: Мельников Максим Александрович\n\n"
            L"AeroReg — утилита для безопасной диагностики, усиления защищённости "
            L"и оптимизации Windows 10/11 с помощью параметров реестра.\n\n"
            L"Основные функции:\n"
            L"- Каталог из " + std::to_wstring(ctx.Catalog().TotalCount()) + L" параметров (" +
            std::to_wstring(ctx.Catalog().SecurityCount()) + L" безопасности и " +
            std::to_wstring(ctx.Catalog().PerformanceCount()) + L" оптимизации)\n"
            L"- Очередь внесения изменений с предпросмотром различий до записи в реестр\n"
            L"- Точка восстановления Windows и экспорт .reg файла с проверкой его на целостность при откате\n"
            L"- Пошаговый и полный откат, поддержка профилей (.pbook), проверка .reg и HTML-отчёт";

        auto rootElement = this->Content().try_as<FrameworkElement>();
        if (!rootElement || !rootElement.XamlRoot()) {
            MessageBoxW(GetNativeHwnd(), aboutText.c_str(), L"О программе AeroReg", MB_OK | MB_ICONINFORMATION);
            return;
        }

        TextBlock text;
        text.Text(aboutText);
        text.TextWrapping(TextWrapping::Wrap);
        text.IsTextSelectionEnabled(true);
        text.Foreground(ThemeBrush(L"AeroTextBrush"));

        ContentDialog dlg;
        dlg.XamlRoot(rootElement.XamlRoot());
        dlg.RequestedTheme(isLightTheme ? ElementTheme::Light : ElementTheme::Dark);
        dlg.Title(box_value(L"О программе AeroReg"));

        Button close;
        close.Content(box_value(L"Закрыть"));
        close.HorizontalAlignment(HorizontalAlignment::Right);
        close.MinWidth(104.0);
        close.Padding(Thickness{ 14.0, 6.0, 14.0, 6.0 });
        close.Click([dlg](IInspectable const&, RoutedEventArgs const&) mutable { dlg.Hide(); });

        StackPanel content;
        content.Spacing(16.0);
        content.MinWidth(440.0);
        content.Children().Append(text);
        content.Children().Append(close);

        dlg.Content(content);

        try { dlg.ShowAsync(); } catch (...) {}
    }

    void MainWindow::ExportRollbackRegInteractive()
    {
        RunGuarded([this]() {
            const int backupCount = ctx.Journal().GetBackupCount();
            if (backupCount <= 0 && ctx.Session().PendingCount() == 0) {
                throw aeroreg::RollbackException(
                    L"Нет затронутых веток реестра. Примените изменения или выберите параметры в очередь.");
            }

            const std::wstring path = PromptSaveFile(
                L"Файл отката реестра (*.reg)\0*.reg\0", L"reg", L"aeroreg_rollback.reg",
                L"Экспорт затронутых веток реестра для отката");
            if (path.empty()) return;

            if (backupCount > 0) {
                int exported = 0;
                if (!ctx.Journal().ExportRollbackRegFile(path, &exported)) {
                    throw aeroreg::FileExportException(L"Не удалось записать файл отката:\n" + path);
                }
                txtStatusBar().Text(L"Файл отката экспортирован (" + std::to_wstring(exported) + L"): " + path);
                ShowToast(L"Файл отката сохранён",
                          L"Экспортировано параметров: " + std::to_wstring(exported), InfoBarSeverity::Success);
            } else {
                size_t ruleCount = 0;
                if (!ctx.Session().ExportQueuedRollbackReg(path, ruleCount)) {
                    throw aeroreg::FileExportException(L"Не удалось записать снимок отката:\n" + path);
                }
                txtStatusBar().Text(L"Снимок отката сохранён: " + path);
                ShowToast(L"Файл отката сохранён",
                          L"Сохранены текущие значения " + std::to_wstring(ruleCount) + L" параметров.", InfoBarSeverity::Success);
            }
        });
    }

    void MainWindow::OnSaveProfileFile(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            const auto selection = ctx.Session().BuildQueuedSelection();
            if (selection.empty()) {
                throw aeroreg::ProfileException(L"Очередь пуста — выберите хотя бы один параметр перед сохранением профиля.");
            }
            const std::wstring path = PromptSaveFile(
                L"Профиль AeroReg (*.pbook)\0*.pbook\0", L"pbook", L"custom_profile.pbook", L"Сохранить профиль");
            if (path.empty()) return;

            if (!ctx.Engine().SaveProfileFile(path, selection)) {
                throw aeroreg::FileExportException(L"Не удалось сохранить файл профиля:\n" + path);
            }
            txtStatusBar().Text(L"Профиль сохранён: " + path);
            ShowToast(L"Профиль сохранён", path, InfoBarSeverity::Success);
        });
    }

    void MainWindow::LoadProfileFromPath(const std::wstring& path)
    {
        aeroreg::ParsedProfile pb;
        if (!ctx.Engine().ParseProfileFile(path, pb)) {
            throw aeroreg::ProfileException(L"Не удалось прочитать файл профиля (ожидается JSON-файл .pbook):\n" + path);
        }
        if (pb.items.empty()) {
            throw aeroreg::ProfileException(L"Профиль не содержит параметров для применения.");
        }

        ApplyPlan plan;
        plan.isProfile = true;
        plan.profileName = std::move(pb.name);
        plan.profileAuthor = std::move(pb.author);
        plan.customKeys = std::move(pb.customKeys);
        plan.items = std::move(pb.items);
        plan.unrecognizedLines = std::move(pb.unrecognizedLines);
        RunApplyConfirmationFlow(std::move(plan));
    }

    void MainWindow::OnLoadProfileFile(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            const std::wstring path = PromptOpenFile(
                L"Профиль AeroReg (*.pbook;*.json)\0*.pbook;*.json\0", L"Открыть профиль");
            if (!path.empty()) LoadProfileFromPath(path);
        });
    }

    void MainWindow::OnClearJournalHistory(IInspectable const&, RoutedEventArgs const&)
    {
        ctx.Journal().ClearLogs();
        RefreshJournalList();
        txtStatusBar().Text(L"Журнал очищен.");
    }

    void MainWindow::OnCopyRegToClipboard(IInspectable const&, RoutedEventArgs const&)
    {
        RefreshGeneratorPreview();
        const std::wstring text{ boxGeneratorCode().Text().c_str() };
        if (CopyTextToClipboard(text)) {
            txtStatusBar().Text(L"Файл .reg скопирован в буфер обмена.");
        }
    }

    void MainWindow::OnSaveRegToFile(IInspectable const&, RoutedEventArgs const&)
    {
        RunGuarded([this]() {
            RefreshGeneratorPreview();
            const std::wstring path = PromptSaveFile(
                L"Файлы реестра (*.reg)\0*.reg\0", L"reg", L"aeroreg_export.reg", L"Сохранить .reg файл");
            if (path.empty()) return;

            const std::wstring wtext{ boxGeneratorCode().Text().c_str() };
            if (!aeroreg::WriteUtf16LeFile(path, wtext)) {
                throw aeroreg::FileExportException(L"Не удалось сохранить .reg-файл:\n" + path);
            }
            txtStatusBar().Text(L"Файл .reg сохранён: " + path);
        });
    }

    // Буфер обмена и файловые диалоги Windows
    bool MainWindow::CopyTextToClipboard(const std::wstring& text)
    {
        if (!OpenClipboard(GetNativeHwnd())) return false;
        EmptyClipboard();
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* dst = GlobalLock(hMem)) {
                memcpy(dst, text.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
        }
        CloseClipboard();
        return true;
    }

    std::wstring MainWindow::PromptOpenFile(const wchar_t* filter, const wchar_t* title)
    {
        wchar_t fileBuf[MAX_PATH] = { 0 };
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = GetNativeHwnd();
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = title;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        return GetOpenFileNameW(&ofn) ? std::wstring(fileBuf) : std::wstring();
    }

    std::wstring MainWindow::PromptSaveFile(const wchar_t* filter, const wchar_t* defExt, const wchar_t* defName, const wchar_t* title)
    {
        wchar_t fileBuf[MAX_PATH] = { 0 };
        if (defName) wcscpy_s(fileBuf, defName);
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = GetNativeHwnd();
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = fileBuf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = defExt;
        ofn.lpstrTitle = title;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        return GetSaveFileNameW(&ofn) ? std::wstring(fileBuf) : std::wstring();
    }

}
