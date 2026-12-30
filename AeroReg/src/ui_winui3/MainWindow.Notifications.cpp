#include "pch.h"
#include "MainWindow.xaml.h"
#include "ui_helpers.h"
#include "../engine/engine_utils.h"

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
    // Информационные диалоги и всплывающие баннеры-тосты
    void MainWindow::ShowInfoDialog(const std::wstring& title, const std::wstring& contentText)
    {
        auto rootElement = this->Content().try_as<FrameworkElement>();
        if (!rootElement || !rootElement.XamlRoot()) {
            MessageBoxW(GetNativeHwnd(), contentText.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
            return;
        }
        ContentDialog dlg;
        dlg.XamlRoot(rootElement.XamlRoot());
        dlg.RequestedTheme(isLightTheme ? ElementTheme::Light : ElementTheme::Dark);
        dlg.Title(box_value(title));
        dlg.Content(box_value(contentText));
        dlg.CloseButtonText(L"Закрыть");
        try { dlg.ShowAsync(); } catch (...) {}
    }

    void MainWindow::ShowToast(const std::wstring& title, const std::wstring& message,
                               InfoBarSeverity severity,
                               const std::wstring& actionText,
                               std::function<void()> action)
    {
        NotificationEntry entry;
        entry.id = ++nextNotificationId;
        entry.title = title;
        entry.message = message;
        entry.severity = severity;
        entry.time = NotificationTimeNow();
        entry.actionText = actionText;
        entry.action = action;
        PushNotification(std::move(entry));

        if (notificationsOpen || !toastHost()) {
            return;
        }

        auto children = toastHost().Children();
        while (children.Size() >= 3) children.RemoveAt(0);

        InfoBar bar;
        bar.Title(title);
        bar.Message(message);
        bar.Severity(severity);
        bar.IsOpen(true);
        bar.IsClosable(true);
        bar.Background(ThemeBrush(L"AeroSurfaceBrush"));
        bar.BorderBrush(ThemeBrush(L"AeroBorderBrush"));
        bar.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
        bar.CornerRadius(CornerRadius{ 8.0, 8.0, 8.0, 8.0 });

        if (action && !actionText.empty()) {
            Button actionButton;
            actionButton.Content(box_value(actionText));
            actionButton.Click([action](IInspectable const&, RoutedEventArgs const&) { action(); });
            bar.ActionButton(actionButton);
        }

        auto weakThis = get_weak();
        bar.Closed([weakThis](InfoBar const& sender, InfoBarClosedEventArgs const&) {
            if (auto self = weakThis.get(); self && self->toastHost()) {
                uint32_t idx = 0;
                if (self->toastHost().Children().IndexOf(sender, idx)) {
                    self->toastHost().Children().RemoveAt(idx);
                }
            }
        });
        children.Append(bar);

        auto timer = this->DispatcherQueue().CreateTimer();
        timer.Interval(std::chrono::seconds(ToastDismissSeconds));
        timer.IsRepeating(false);
        timer.Tick([weakThis, bar](auto const&, auto const&) {
            bar.IsOpen(false);
            if (auto self = weakThis.get()) self->PruneToastTimers();
        });
        toastTimers.push_back(timer);
        timer.Start();
    }

    void MainWindow::PruneToastTimers()
    {
        for (auto it = toastTimers.begin(); it != toastTimers.end();) {
            if (it->IsRunning()) ++it;
            else it = toastTimers.erase(it);
        }
    }

    // История центра уведомлений
    void MainWindow::PushNotification(NotificationEntry entry)
    {
        notifications.push_back(std::move(entry));
        while (notifications.size() > MaxNotifications) {
            notifications.pop_front();
        }

        if (!notificationsOpen) {
            RefreshNotificationBadge();
            return;
        }

        /* Перестроение списка отложено: PushNotification может прийти из клика по карточке. */
        auto weakThis = get_weak();
        this->DispatcherQueue().TryEnqueue([weakThis]() {
            if (auto self = weakThis.get(); self && self->notificationsOpen) {
                self->RefreshNotificationList();
            }
        });
    }

    void MainWindow::RemoveNotification(size_t id)
    {
        for (auto it = notifications.begin(); it != notifications.end(); ++it) {
            if (it->id == id) {
                notifications.erase(it);
                break;
            }
        }

        auto weakThis = get_weak();
        this->DispatcherQueue().TryEnqueue([weakThis]() {
            if (auto self = weakThis.get()) self->RefreshNotificationList();
        });
    }

    void MainWindow::RefreshNotificationBadge()
    {
        const size_t count = notifications.size();
        if (badgeNotifications()) {
            badgeNotifications().Visibility(count > 0 ? Visibility::Visible : Visibility::Collapsed);
        }
        if (txtNotificationsCount()) {
            txtNotificationsCount().Text(std::to_wstring(count));
        }
        if (btnNotifications()) {
            ToolTipService::SetToolTip(btnNotifications(), box_value(
                count > 0
                    ? (L"Центр уведомлений (" + std::to_wstring(count) + L")")
                    : std::wstring(L"Центр уведомлений")));
        }
    }

    void MainWindow::RefreshNotificationList()
    {
        RefreshNotificationBadge();
        if (!notificationList()) return;

        notificationList().Children().Clear();

        const bool empty = notifications.empty();
        if (txtNoNotifications()) {
            txtNoNotifications().Visibility(empty ? Visibility::Visible : Visibility::Collapsed);
        }
        if (empty) return;

        auto weakThis = get_weak();

        for (auto it = notifications.rbegin(); it != notifications.rend(); ++it) {
            const NotificationEntry& n = *it;
            auto accent = ThemeBrush(SeverityColorKey(n.severity));

            Grid head;
            ColumnDefinition cIcon, cTitle, cTime, cClose;
            cIcon.Width(GridLength{ 0.0, GridUnitType::Auto });
            cTitle.Width(GridLength{ 1.0, GridUnitType::Star });
            cTime.Width(GridLength{ 0.0, GridUnitType::Auto });
            cClose.Width(GridLength{ 0.0, GridUnitType::Auto });
            head.ColumnDefinitions().Append(cIcon);
            head.ColumnDefinitions().Append(cTitle);
            head.ColumnDefinitions().Append(cTime);
            head.ColumnDefinitions().Append(cClose);
            head.ColumnSpacing(6.0);

            FontIcon icon;
            icon.Glyph(SeverityGlyph(n.severity));
            icon.FontSize(12.0);
            icon.Foreground(accent);
            icon.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(icon, 0);
            head.Children().Append(icon);

            TextBlock tbTitle;
            tbTitle.Text(n.title);
            tbTitle.FontSize(12.5);
            tbTitle.FontWeight(MakeWeight(600));
            tbTitle.Foreground(ThemeBrush(L"AeroTextBrush"));
            tbTitle.TextTrimming(TextTrimming::CharacterEllipsis);
            tbTitle.MaxLines(1);
            tbTitle.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbTitle, 1);
            head.Children().Append(tbTitle);

            TextBlock tbTime;
            tbTime.Text(n.time);
            tbTime.FontSize(11.0);
            tbTime.Foreground(ThemeBrush(L"AeroMutedBrush"));
            tbTime.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbTime, 2);
            head.Children().Append(tbTime);

            const size_t id = n.id;
            Button btnClose;
            btnClose.Background(MakeClear());
            btnClose.BorderThickness(Thickness{ 0.0, 0.0, 0.0, 0.0 });
            btnClose.Padding(Thickness{ 4.0, 2.0, 4.0, 2.0 });
            btnClose.VerticalAlignment(VerticalAlignment::Center);
            FontIcon closeIcon;
            closeIcon.Glyph(L"\uE711");
            closeIcon.FontSize(10.0);
            closeIcon.Foreground(ThemeBrush(L"AeroMutedBrush"));
            btnClose.Content(closeIcon);
            ToolTipService::SetToolTip(btnClose, box_value(L"Убрать из истории"));
            btnClose.Click([weakThis, id](IInspectable const&, RoutedEventArgs const&) {
                if (auto self = weakThis.get()) self->RemoveNotification(id);
            });
            Grid::SetColumn(btnClose, 3);
            head.Children().Append(btnClose);

            TextBlock tbMessage;
            tbMessage.Text(n.message);
            tbMessage.FontSize(12.0);
            tbMessage.Foreground(ThemeBrush(L"AeroMutedBrush"));
            tbMessage.TextWrapping(TextWrapping::Wrap);
            tbMessage.MaxLines(4);
            tbMessage.TextTrimming(TextTrimming::CharacterEllipsis);

            StackPanel body;
            body.Spacing(3.0);
            body.Children().Append(head);
            body.Children().Append(tbMessage);

            if (n.action && !n.actionText.empty()) {
                HyperlinkButton link;
                link.Content(box_value(n.actionText));
                link.FontSize(12.0);
                link.Padding(Thickness{ 0.0, 0.0, 0.0, 0.0 });
                std::function<void()> act = n.action;
                link.Click([weakThis, act](IInspectable const&, RoutedEventArgs const&) {
                    if (weakThis.get()) act();
                });
                body.Children().Append(link);
            }

            Border card;
            card.Background(ThemeBrush(L"AeroChipBrush"));
            card.BorderBrush(ThemeBrush(L"AeroBorderBrush"));
            card.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
            card.CornerRadius(CornerRadius{ 8.0, 8.0, 8.0, 8.0 });
            card.Padding(Thickness{ 12.0, 9.0, 12.0, 9.0 });
            card.Child(body);
            notificationList().Children().Append(card);
        }
    }

    void MainWindow::SetNotificationCenterOpen(bool open)
    {
        if (notificationsOpen == open) return;
        notificationsOpen = open;

        if (notificationPanel()) {
            notificationPanel().Visibility(open ? Visibility::Visible : Visibility::Collapsed);
        }
        if (notificationsDismiss()) {
            notificationsDismiss().Visibility(open ? Visibility::Visible : Visibility::Collapsed);
        }
        if (btnNotifications()) {
            btnNotifications().Background(open ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroSurfaceBrush"));
            btnNotifications().Foreground(open ? ThemeBrush(L"AeroAccentInkBrush") : ThemeBrush(L"AeroTextBrush"));
        }

        if (open) {
            CloseToastBanners();
            RefreshNotificationList();
        }
    }

    void MainWindow::CloseToastBanners()
    {
        if (!toastHost()) return;
        auto children = toastHost().Children();
        for (uint32_t i = children.Size(); i-- > 0;) {
            if (auto bar = children.GetAt(i).try_as<InfoBar>()) {
                bar.IsOpen(false);
            }
        }
    }

    void MainWindow::OnToggleNotificationCenter(IInspectable const&, RoutedEventArgs const&)
    {
        SetNotificationCenterOpen(!notificationsOpen);
    }

    void MainWindow::OnClearNotifications(IInspectable const&, RoutedEventArgs const&)
    {
        notifications.clear();
        RefreshNotificationList();
    }

    void MainWindow::OnDismissNotificationCenter(
        IInspectable const&, Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&)
    {
        SetNotificationCenterOpen(false);
    }

    // Контекстные подсказки об ошибках
    void MainWindow::ShowAnchoredErrorPopup(FrameworkElement const& anchor, const std::wstring& title, const std::wstring& message)
    {
        if (!anchor) return;
        StackPanel body;
        body.Spacing(6.0);
        body.MaxWidth(320.0);

        StackPanel hdr;
        hdr.Orientation(Orientation::Horizontal);
        hdr.Spacing(6.0);

        FontIcon errIcon;
        errIcon.Glyph(L"\uEA39");
        errIcon.FontSize(14.0);
        errIcon.Foreground(ThemeBrush(L"AeroCoralBrush"));

        TextBlock tbTitle;
        tbTitle.Text(title);
        tbTitle.FontSize(13.0);
        tbTitle.FontWeight(MakeWeight(600));
        tbTitle.Foreground(ThemeBrush(L"AeroCoralBrush"));
        hdr.Children().Append(errIcon);
        hdr.Children().Append(tbTitle);

        TextBlock tbMsg;
        tbMsg.Text(message);
        tbMsg.FontSize(12.5);
        tbMsg.TextWrapping(TextWrapping::Wrap);
        tbMsg.Foreground(ThemeBrush(L"AeroTextBrush"));

        body.Children().Append(hdr);
        body.Children().Append(tbMsg);

        Border panel;
        panel.Background(ThemeBrush(L"AeroSurfaceBrush"));
        panel.BorderBrush(ThemeBrush(L"AeroBorderBrush"));
        panel.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
        panel.CornerRadius(CornerRadius{ 8.0, 8.0, 8.0, 8.0 });
        panel.Padding(Thickness{ 14.0, 12.0, 14.0, 12.0 });
        panel.Child(body);

        Flyout flyout;
        flyout.Content(panel);
        flyout.Placement(Primitives::FlyoutPlacementMode::Top);
        errorFlyout = flyout;
        try { flyout.ShowAt(anchor); } catch (...) { ShowToast(title, message, InfoBarSeverity::Warning); }
    }

}
