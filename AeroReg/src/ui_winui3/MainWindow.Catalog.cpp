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
    namespace
    {
        bool IsMicrosoftDocsUrl(const std::wstring& url)
        {
            return aeroreg::StartsWithIgnoreCase(url, L"https://learn.microsoft.com/") ||
                aeroreg::StartsWithIgnoreCase(url, L"https://support.microsoft.com/") ||
                aeroreg::StartsWithIgnoreCase(url, L"https://docs.microsoft.com/") ||
                aeroreg::StartsWithIgnoreCase(url, L"https://devblogs.microsoft.com/") ||
                aeroreg::StartsWithIgnoreCase(url, L"https://www.microsoft.com/");
        }
    }

    // Панель категорий и вспомогательная навигация по списку
    void MainWindow::PopulateCategoryList()
    {
        updatingControls = true;
        listCategories().Items().Clear();

        auto addNavRow = [&](const std::wstring& title, const std::wstring& tagId, bool isHeader) {
            std::wstring label = title;
            std::wstring count;
            const auto closeParen = label.rfind(L')');
            if (closeParen != std::wstring::npos && closeParen + 1 == label.size()) {
                const auto openParen = label.rfind(L" (", closeParen);
                if (openParen != std::wstring::npos) {
                    count = label.substr(openParen + 2, closeParen - openParen - 2);
                    label.erase(openParen);
                }
            }

            TextBlock tb;
            tb.Text(label);
            tb.FontSize(isHeader ? 13.5 : 14.5);
            tb.FontWeight(isHeader ? MakeWeight(700) : MakeWeight(500));
            tb.Foreground(isHeader ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroTextBrush"));
            tb.TextWrapping(TextWrapping::Wrap);
            tb.VerticalAlignment(VerticalAlignment::Center);

            TextBlock tbCount;
            tbCount.Text(count.empty() ? L"" : (L"(" + count + L")"));
            tbCount.FontSize(13.0);
            tbCount.FontWeight(MakeWeight(600));
            tbCount.Foreground(isHeader ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroMutedBrush"));
            tbCount.VerticalAlignment(VerticalAlignment::Center);
            tbCount.HorizontalAlignment(HorizontalAlignment::Right);

            Grid content;
            ColumnDefinition nameCol, countCol;
            nameCol.Width(GridLength{ 1.0, GridUnitType::Star });
            countCol.Width(GridLength{ 0.0, GridUnitType::Auto });
            content.ColumnDefinitions().Append(nameCol);
            content.ColumnDefinitions().Append(countCol);
            content.ColumnSpacing(6.0);
            Grid::SetColumn(tb, 0);
            Grid::SetColumn(tbCount, 1);
            content.Children().Append(tb);
            content.Children().Append(tbCount);

            Border row;
            row.Tag(box_value(tagId));
            row.Background(MakeClear());
            row.Padding(isHeader ? Thickness{ 8.0, 10.0, 8.0, 10.0 } : Thickness{ 12.0, 7.0, 10.0, 7.0 });
            row.Child(content);
            listCategories().Items().Append(row);
        };

        addNavRow(L"Все категории (" + std::to_wstring(ctx.Catalog().TotalCount()) + L")", L"ALL", true);
        addNavRow(L"БЕЗОПАСНОСТЬ (" + std::to_wstring(ctx.Catalog().SecurityCount()) + L")", L"BLOCK_SEC", true);
        for (const auto& cat : ctx.Catalog().Categories()) {
            if (cat.isSecurityBlock) addNavRow(cat.name, cat.id, false);
        }

        addNavRow(L"ПРОИЗВОДИТЕЛЬНОСТЬ (" + std::to_wstring(ctx.Catalog().PerformanceCount()) + L")", L"BLOCK_PERF", true);
        for (const auto& cat : ctx.Catalog().Categories()) {
            if (!cat.isSecurityBlock) addNavRow(cat.name, cat.id, false);
        }

        listCategories().SelectedIndex(0);
        updatingControls = false;
    }

    int MainWindow::FirstVisibleRowIndex()
    {
        if (!listKeys()) return -1;
        const int count = static_cast<int>(listKeys().Items().Size());
        for (int i = 0; i < count; ++i) {
            auto container = listKeys().ContainerFromIndex(i).try_as<FrameworkElement>();
            if (!container) continue;
            const Point offset = container.TransformToVisual(listKeys()).TransformPoint(Point{ 0.0, 0.0 });
            if (offset.Y >= 0.0) return i;
        }
        return -1;
    }

    void MainWindow::ScheduleCatalogRefresh()
    {
        auto weakThis = get_weak();
        this->DispatcherQueue().TryEnqueue([weakThis]() {
            if (auto self = weakThis.get()) {
                self->RefreshCatalogList(true);
                self->RefreshGeneratorPreview();
            }
        });
    }

    // Построение элементов строки параметра каталога
    StackPanel MainWindow::BuildRowNameColumn(const aeroreg::CatalogRowSnapshot& row)
    {
        const KeyItem& key = *row.key;
        const RegRule* rule = key.rules.empty() ? nullptr : &key.rules[0];

        StackPanel nameStack;
        nameStack.Spacing(6.0);
        nameStack.VerticalAlignment(VerticalAlignment::Center);
        nameStack.Margin(Thickness{ 0.0, 0.0, 12.0, 0.0 });

        Grid nameRow;
        nameRow.HorizontalAlignment(HorizontalAlignment::Left);
        ColumnDefinition nameCol, markCol;
        nameCol.Width(GridLength{ 1.0, GridUnitType::Star });
        markCol.Width(GridLength{ 0.0, GridUnitType::Auto });
        nameRow.ColumnDefinitions().Append(nameCol);
        nameRow.ColumnDefinitions().Append(markCol);
        nameRow.ColumnSpacing(6.0);

        TextBlock tbName;
        tbName.Text(key.name);
        tbName.FontSize(14.0);
        tbName.FontWeight(MakeWeight(600));
        tbName.Foreground(ThemeBrush(L"AeroTextBrush"));
        tbName.TextWrapping(TextWrapping::Wrap);
        tbName.MaxLines(2);
        tbName.TextTrimming(TextTrimming::CharacterEllipsis);
        Grid::SetColumn(tbName, 0);
        nameRow.Children().Append(tbName);

        if (key.requiresReboot) {
            FontIcon rebootIcon;
            rebootIcon.Glyph(L"\uE72C");
            rebootIcon.FontSize(12.5);
            rebootIcon.Foreground(ThemeBrush(L"AeroWarnBrush"));
            rebootIcon.Opacity(0.85);
            rebootIcon.VerticalAlignment(VerticalAlignment::Center);
            ToolTipService::SetToolTip(rebootIcon, box_value(L"Требуется перезагрузка Windows после применения"));
            Grid::SetColumn(rebootIcon, 1);
            nameRow.Children().Append(rebootIcon);
        }
        nameStack.Children().Append(nameRow);

        if (rule) {
            const std::wstring fullRegPath = rule->valueName.empty()
                ? (rule->hive + L"\\" + rule->keyPath)
                : (rule->hive + L"\\" + rule->keyPath + L"\\" + rule->valueName);

            Grid pathRow;
            pathRow.HorizontalAlignment(HorizontalAlignment::Left);
            ColumnDefinition pTextCol, pCopyCol, pRegCol;
            pTextCol.Width(GridLength{ 1.0, GridUnitType::Star });
            pCopyCol.Width(GridLength{ 0.0, GridUnitType::Auto });
            pRegCol.Width(GridLength{ 0.0, GridUnitType::Auto });
            pathRow.ColumnDefinitions().Append(pTextCol);
            pathRow.ColumnDefinitions().Append(pCopyCol);
            pathRow.ColumnDefinitions().Append(pRegCol);
            pathRow.ColumnSpacing(4.0);

            TextBlock tbRegPath;
            Documents::Run rBase;
            rBase.Text(rule->hive + L"\\" + rule->keyPath);
            rBase.Foreground(ThemeBrush(L"AeroMutedBrush"));
            tbRegPath.Inlines().Append(rBase);
            if (!rule->valueName.empty()) {
                Documents::Run rVal;
                rVal.Text(L"\\" + rule->valueName);
                rVal.FontWeight(MakeWeight(600));
                rVal.Foreground(ThemeBrush(L"AeroAccentBrush"));
                tbRegPath.Inlines().Append(rVal);
            }
            tbRegPath.FontFamily(FontFamily(L"Consolas"));
            tbRegPath.FontSize(11.5);
            tbRegPath.TextWrapping(TextWrapping::Wrap);
            tbRegPath.LineStackingStrategy(LineStackingStrategy::BlockLineHeight);
            tbRegPath.LineHeight(17.0);
            tbRegPath.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbRegPath, 0);
            pathRow.Children().Append(tbRegPath);

            auto weakThis = get_weak();

            Button btnCopyPath;
            btnCopyPath.Background(MakeClear());
            btnCopyPath.BorderThickness(Thickness{ 0.0, 0.0, 0.0, 0.0 });
            btnCopyPath.Padding(Thickness{ 5.0, 2.0, 5.0, 2.0 });
            btnCopyPath.VerticalAlignment(VerticalAlignment::Center);
            FontIcon copyIcon;
            copyIcon.Glyph(L"\uE8C8");
            copyIcon.FontSize(11.5);
            copyIcon.Foreground(ThemeBrush(L"AeroMutedBrush"));
            btnCopyPath.Content(copyIcon);
            ToolTipService::SetToolTip(btnCopyPath, box_value(L"Скопировать путь реестра"));
            btnCopyPath.Click([weakThis, fullRegPath](IInspectable const&, RoutedEventArgs const&) {
                if (auto self = weakThis.get(); self && self->CopyTextToClipboard(fullRegPath)) {
                    self->txtStatusBar().Text(L"Путь скопирован: " + fullRegPath);
                    self->ShowToast(L"Путь скопирован", fullRegPath);
                }
            });
            Grid::SetColumn(btnCopyPath, 1);
            pathRow.Children().Append(btnCopyPath);

            Button btnOpenReg;
            btnOpenReg.Background(MakeClear());
            btnOpenReg.BorderThickness(Thickness{ 0.0, 0.0, 0.0, 0.0 });
            btnOpenReg.Padding(Thickness{ 5.0, 2.0, 5.0, 2.0 });
            btnOpenReg.VerticalAlignment(VerticalAlignment::Center);
            FontIcon regIcon;
            regIcon.Glyph(L"\uE8A7");
            regIcon.FontSize(11.5);
            regIcon.Foreground(ThemeBrush(L"AeroMutedBrush"));
            btnOpenReg.Content(regIcon);
            ToolTipService::SetToolTip(btnOpenReg, box_value(L"Открыть ветку в редакторе реестра (regedit)"));
            const KeyItem* keyPtr = row.key;
            btnOpenReg.Click([weakThis, keyPtr](IInspectable const&, RoutedEventArgs const&) {
                if (auto self = weakThis.get(); self && keyPtr) {
                    self->OpenKeyInRegedit(*keyPtr);
                }
            });
            Grid::SetColumn(btnOpenReg, 2);
            pathRow.Children().Append(btnOpenReg);

            nameStack.Children().Append(pathRow);
        }

        return nameStack;
    }

    StackPanel MainWindow::BuildRowValueEditor(const aeroreg::CatalogRowSnapshot& row)
    {
        const KeyItem& key = *row.key;
        const RegRule* rule = key.rules.empty() ? nullptr : &key.rules[0];
        auto weakThis = get_weak();

        StackPanel valueStack;
        valueStack.Spacing(3.0);
        valueStack.VerticalAlignment(VerticalAlignment::Center);

        if (!rule) {
            TextBlock tbNoRule;
            tbNoRule.Text(L"—");
            tbNoRule.Foreground(ThemeBrush(L"AeroMutedBrush"));
            valueStack.Children().Append(tbNoRule);
            return valueStack;
        }

        std::vector<RegChoice> valueList;
        bool isToggle = false;
        ctx.Inspector().BuildRuleValueList(*rule, row.rawValue, valueList, isToggle);

        if (isToggle) {
            const bool optimal = ctx.Inspector().AreRuleValuesEqual(*rule, row.displayValue, rule->expectedData);

            // Альтернативное значение для положения OFF (у DWORD-тумблера это 0/1)
            std::wstring offValue;
            for (const auto& ch : valueList) {
                if (!ctx.Inspector().AreRuleValuesEqual(*rule, ch.value, rule->expectedData)) {
                    offValue = ch.value;
                    break;
                }
            }

            ToggleSwitch sw;
            sw.OnContent(box_value(L"Оптимально"));
            sw.OffContent(box_value(L"Не оптимально"));
            sw.IsOn(optimal);
            sw.IsEnabled(row.stateKnown);

            if (row.stateKnown && !optimal) {
                auto crit = ThemeBrush(L"AeroCoralBrush");
                sw.Resources().Insert(box_value(L"ToggleSwitchFillOff"), crit);
                sw.Resources().Insert(box_value(L"ToggleSwitchStrokeOff"), crit);
            }

            ToolTipService::SetToolTip(sw, box_value(
                !row.stateKnown
                    ? L"Параметр не удалось прочитать — редактор отключён"
                    : optimal
                        ? L"Сейчас стоит рекомендованное значение: " + rule->expectedData
                        : L"Сейчас стоит неоптимальное значение: " + row.displayValue +
                          L" (рекомендация: " + rule->expectedData + L")."));

            const KeyItem* keyPtr = row.key;
            const bool valueAbsent = (row.rawValue == L"отсутствует");
            sw.Toggled([weakThis, keyPtr, expected = rule->expectedData, offValue = std::move(offValue), valueAbsent](
                IInspectable const& sender, RoutedEventArgs const&) {
                auto self = weakThis.get();
                if (!self || self->updatingControls || !keyPtr) return;
                auto swSelf = sender.try_as<ToggleSwitch>();
                if (!swSelf) return;

                // OFF: вернуть к состоянию системы. Если значения там нет — просто снять очередь,
                // а не записывать 0; если есть — поставить альтернативное (у 0/1 это второе значение).
                if (!swSelf.IsOn() && (offValue.empty() || valueAbsent)) {
                    self->ctx.Session().Unqueue(keyPtr->id);
                } else {
                    self->ctx.Session().QueueValue(*keyPtr, swSelf.IsOn() ? expected : offValue);
                }
                self->ScheduleCatalogRefresh();
            });
            valueStack.Children().Append(sw);
        } else {
            ComboBox combo;
            combo.PlaceholderText(row.stateKnown ? L"Не задано" : L"Нет доступа");
            combo.IsEnabled(row.stateKnown);
            combo.FontSize(13.0);
            combo.MinWidth(230.0);
            combo.MaxWidth(275.0);
            if (row.stateKnown && !ctx.Inspector().AreRuleValuesEqual(*rule, row.displayValue, rule->expectedData)) {
                combo.PlaceholderForeground(ThemeBrush(L"AeroCoralBrush"));
            }

            int selectedIndex = -1;
            for (size_t idx = 0; idx < valueList.size(); ++idx) {
                const auto& ch = valueList[idx];
                std::wstring label = ch.label.empty() ? ch.value : (ch.value + L" - " + ch.label);
                std::wstring tags;
                if (ctx.Inspector().AreRuleValuesEqual(*rule, ch.value, rule->expectedData)) {
                    tags += L"оптимально";
                }
                if (!rule->defaultData.empty() &&
                    ctx.Inspector().AreRuleValuesEqual(*rule, ch.value, rule->defaultData)) {
                    if (!tags.empty()) tags += L", ";
                    tags += L"по умолчанию";
                }
                if (!tags.empty()) label += L" (" + tags + L")";

                ComboBoxItem item;
                item.Content(box_value(label));
                item.Tag(box_value(ch.value));
                combo.Items().Append(item);

                if (selectedIndex < 0 && ctx.Inspector().AreRuleValuesEqual(*rule, ch.value, row.displayValue)) {
                    selectedIndex = static_cast<int>(idx);
                }
            }
            if (selectedIndex >= 0) combo.SelectedIndex(selectedIndex);

            const KeyItem* keyPtr = row.key;
            combo.SelectionChanged([weakThis, keyPtr](IInspectable const&, SelectionChangedEventArgs const& args) {
                auto self = weakThis.get();
                if (!self || self->updatingControls || !keyPtr) return;
                auto added = args.AddedItems();
                if (added.Size() == 0) return;
                auto item = added.GetAt(0).try_as<ComboBoxItem>();
                if (!item || !item.Tag()) return;

                const std::wstring chosen{ winrt::unbox_value<hstring>(item.Tag()).c_str() };
                self->ctx.Session().QueueValue(*keyPtr, chosen);
                self->ScheduleCatalogRefresh();
            });
            valueStack.Children().Append(combo);
        }

        if (row.stateKnown && row.queued) {
            TextBlock tbHint;
            tbHint.Text(L"Сейчас в системе: " + (row.rawValue == L"отсутствует" ? std::wstring(L"не задано") : row.rawValue));
            tbHint.FontSize(12.0);
            tbHint.Foreground(ThemeBrush(L"AeroMutedBrush"));
            tbHint.Margin(Thickness{ 2.0, 2.0, 0.0, 0.0 });
            valueStack.Children().Append(tbHint);
        }

        if (row.queued) {
            TextBlock tbUndo;
            tbUndo.Text(L"Вернуть исходное");
            tbUndo.FontSize(12.5);
            tbUndo.Foreground(ThemeBrush(L"AeroAccentBrush"));
            tbUndo.TextDecorations(winrt::Windows::UI::Text::TextDecorations::Underline);
            tbUndo.Margin(Thickness{ 2.0, 2.0, 0.0, 0.0 });
            ToolTipService::SetToolTip(tbUndo, box_value(L"Убрать это значение из очереди применения."));
            const std::wstring keyId = key.id;
            tbUndo.Tapped([weakThis, keyId](IInspectable const&, Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&) {
                if (auto self = weakThis.get(); self && !self->updatingControls) {
                    self->ctx.Session().Unqueue(keyId);
                    self->ScheduleCatalogRefresh();
                }
            });
            valueStack.Children().Append(tbUndo);
        }

        return valueStack;
    }

    Border MainWindow::BuildRowStatusChip(const aeroreg::CatalogRowSnapshot& row)
    {
        std::wstring label;
        const wchar_t* colorKey = L"AeroMutedBrush";
        bool filled = false;

        if (row.key->rules.empty()) {
            label = L"—";
        } else if (!row.stateKnown) {
            label = L"нет доступа"; colorKey = L"AeroCoralBrush";
        } else if (row.pendingChange) {
            label = L"выбрано"; colorKey = L"AeroAccentBrush"; filled = true;
        } else if (row.state == KeyState::AlreadyApplied) {
            label = L"соответствует"; colorKey = L"AeroGreenBrush";
        } else if (row.state == KeyState::UserCustomized) {
            label = L"изменено вручную"; colorKey = L"AeroWarnBrush";
        } else {
            label = L"отличается"; colorKey = L"AeroMutedBrush";
        }

        auto brush = ThemeBrush(colorKey);
        TextBlock statusText;
        statusText.Text(label);
        statusText.FontSize(13.0);
        statusText.Foreground(filled ? brush : ThemeBrush(L"AeroMutedBrush"));
        statusText.FontWeight(MakeWeight(600));
        statusText.VerticalAlignment(VerticalAlignment::Center);

        Border statusChip;
        statusChip.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
        statusChip.Padding(Thickness{ 12.0, 4.0, 12.0, 4.0 });
        statusChip.Background(ThemeBrush(L"AeroChipBrush"));
        statusChip.HorizontalAlignment(HorizontalAlignment::Left);
        statusChip.VerticalAlignment(VerticalAlignment::Center);
        if (filled) {
            statusChip.BorderBrush(brush);
            statusChip.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
        }
        statusChip.Child(statusText);
        return statusChip;
    }

    Button MainWindow::BuildRowQuickUndoButton(const aeroreg::CatalogRowSnapshot& row)
    {
        Button btn;
        btn.Background(MakeClear());
        btn.BorderThickness(Thickness{ 0.0, 0.0, 0.0, 0.0 });
        btn.Padding(Thickness{ 6.0, 4.0, 6.0, 4.0 });
        btn.HorizontalAlignment(HorizontalAlignment::Right);
        btn.VerticalAlignment(VerticalAlignment::Center);
        btn.IsEnabled(row.hasBackup);
        btn.Opacity(row.hasBackup ? 1.0 : 0.25);

        FontIcon undoIcon;
        undoIcon.Glyph(L"\uE7A7");
        undoIcon.FontSize(13.0);
        undoIcon.Foreground(row.hasBackup ? ThemeBrush(L"AeroCoralBrush") : ThemeBrush(L"AeroMutedBrush"));
        btn.Content(undoIcon);
        ToolTipService::SetToolTip(btn, box_value(
            row.hasBackup
                ? L"Откатить этот параметр к исходному значению из резервной копии"
                : L"Резервной копии нет: параметр ещё не изменялся AeroReg"));

        if (row.hasBackup) {
            auto weakThis = get_weak();
            const std::wstring rowId = row.key->id;
            const std::wstring rowName = row.key->name;
            btn.Click([weakThis, rowId, rowName](IInspectable const&, RoutedEventArgs const&) {
                auto self = weakThis.get();
                if (!self) return;
                const bool ok = self->ctx.Journal().RollbackSingleKey(rowId);
                if (ok) self->ctx.Session().UnmarkApplied(rowId);
                self->RefreshCatalogList(true);
                self->RefreshJournalList();
                self->RefreshGeneratorPreview();
                self->txtStatusBar().Text(ok ? (L"«" + rowName + L"» возвращён к исходному значению.")
                                               : (L"Не удалось откатить «" + rowName + L"»."));
                self->ShowToast(
                    ok ? L"Откат выполнен" : L"Ошибка отката",
                    ok ? (L"«" + rowName + L"» возвращён к исходному значению.")
                       : (L"Не удалось восстановить «" + rowName + L"»."),
                    ok ? InfoBarSeverity::Success : InfoBarSeverity::Error);
            });
        }
        return btn;
    }

    Button MainWindow::BuildRowHelpButton(const aeroreg::CatalogRowSnapshot& row)
    {
        Button btn;
        btn.Background(MakeClear());
        btn.BorderThickness(Thickness{ 0.0, 0.0, 0.0, 0.0 });
        btn.Padding(Thickness{ 6.0, 4.0, 6.0, 4.0 });
        btn.HorizontalAlignment(HorizontalAlignment::Right);
        btn.VerticalAlignment(VerticalAlignment::Center);

        const std::wstring docsUrl = row.key->docsUrl;
        const bool hasDocs = IsMicrosoftDocsUrl(docsUrl);
        btn.IsEnabled(hasDocs);
        btn.Opacity(hasDocs ? 1.0 : 0.25);

        FontIcon helpIcon;
        helpIcon.Glyph(L"\uE897");
        helpIcon.FontSize(13.0);
        helpIcon.Foreground(hasDocs ? ThemeBrush(L"AeroAccentBrush") : ThemeBrush(L"AeroMutedBrush"));
        btn.Content(helpIcon);
        ToolTipService::SetToolTip(btn, box_value(
            hasDocs
                ? L"Открыть документацию Microsoft по этому ключу реестра"
                : L"Ссылка на документацию не задана"));

        if (hasDocs) {
            auto weakThis = get_weak();
            btn.Click([weakThis, docsUrl](IInspectable const&, RoutedEventArgs const&) {
                if (auto self = weakThis.get()) {
                    ShellExecuteW(self->GetNativeHwnd(), L"open", docsUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
            });
        }
        return btn;
    }

    Border MainWindow::BuildCatalogRow(const aeroreg::CatalogRowSnapshot& row)
    {
        Grid rowGrid;
        const double colWidths[] = { 0.0, 290.0, 148.0, 88.0, 34.0, 38.0 };
        for (int c = 0; c < 6; ++c) {
            ColumnDefinition cd;
            cd.Width(colWidths[c] == 0.0
                ? GridLength{ 1.0, GridUnitType::Star }
                : GridLength{ colWidths[c], GridUnitType::Pixel });
            rowGrid.ColumnDefinitions().Append(cd);
        }

        auto nameStack = BuildRowNameColumn(row);
        Grid::SetColumn(nameStack, 0);
        rowGrid.Children().Append(nameStack);

        auto valueStack = BuildRowValueEditor(row);
        Grid::SetColumn(valueStack, 1);
        rowGrid.Children().Append(valueStack);

        auto statusChip = BuildRowStatusChip(row);
        Grid::SetColumn(statusChip, 2);
        rowGrid.Children().Append(statusChip);

        TextBlock tbSev;
        tbSev.Text(row.key->severity == 0 ? L"Низкий" : (row.key->severity == 1 ? L"Средний" : L"Высокий"));
        tbSev.VerticalAlignment(VerticalAlignment::Center);
        tbSev.HorizontalAlignment(HorizontalAlignment::Right);
        tbSev.FontSize(13.0);
        tbSev.Foreground(row.key->severity >= 2 ? ThemeBrush(L"AeroCoralBrush") : ThemeBrush(L"AeroMutedBrush"));
        Grid::SetColumn(tbSev, 3);
        rowGrid.Children().Append(tbSev);

        auto helpBtn = BuildRowHelpButton(row);
        Grid::SetColumn(helpBtn, 4);
        rowGrid.Children().Append(helpBtn);

        auto undoBtn = BuildRowQuickUndoButton(row);
        Grid::SetColumn(undoBtn, 5);
        rowGrid.Children().Append(undoBtn);

        Border rowHost;
        rowHost.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
        rowHost.Padding(Thickness{ 14.0, 11.0, 14.0, 11.0 });
        rowHost.Margin(Thickness{ 4.0, 2.0, 4.0, 2.0 });
        rowHost.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
        rowHost.BorderBrush(MakeClear());
        if (row.pendingChange && row.stateKnown) {
            rowHost.Background(ThemeBrush(L"AeroSurfaceAltBrush"));
            rowHost.BorderBrush(ThemeBrush(L"AeroAccentBrush"));
        }
        rowHost.Child(rowGrid);
        return rowHost;
    }

    // Обновление списка каталога, журнала операций и превью .reg
    void MainWindow::RefreshCatalogList(bool keepScrollPosition)
    {
        if (!listKeys()) return;

        const int scrollAnchor = keepScrollPosition ? FirstVisibleRowIndex() : -1;
        updatingControls = true;
        listKeys().Items().Clear();

        const std::wstring query{ boxSearch().Text().c_str() };
        const int filterIdx = comboFilter().SelectedIndex();
        metrics = ctx.Session().RefreshSnapshot(selectedCategoryId, filterIdx, query, visibleRows);

        for (const auto& row : visibleRows) {
            listKeys().Items().Append(BuildCatalogRow(row));
        }

        if (!visibleRows.empty()) {
            int sel = selectedRowIndex;
            if (sel < 0 || static_cast<size_t>(sel) >= visibleRows.size()) sel = 0;
            listKeys().SelectedIndex(sel);
            selectedRowIndex = sel;
            UpdateInspectorCard(sel);
        } else {
            selectedRowIndex = -1;
            UpdateInspectorCard(-1);
        }

        updatingControls = false;

        if (scrollAnchor >= 0 && static_cast<size_t>(scrollAnchor) < listKeys().Items().Size()) {
            listKeys().ScrollIntoView(
                listKeys().Items().GetAt(static_cast<uint32_t>(scrollAnchor)),
                ScrollIntoViewAlignment::Leading);
        }

        UpdateDashboardCards();

        if (btnApplyMain()) {
            btnApplyMain().Content(box_value(
                L"Применить (" + std::to_wstring(ctx.Session().PendingCount()) + L")"));
        }
        if (miRollbackSel()) {
            miRollbackSel().Text(L"Откатить применённое сейчас (" +
                                   std::to_wstring(ctx.Session().AppliedSessionIds().size()) + L")");
        }
    }

    void MainWindow::RefreshJournalList()
    {
        if (!listJournal()) return;
        listJournal().Items().Clear();

        const std::vector<JournalRecord> records = ctx.Journal().LoadRecords();

        for (int i = static_cast<int>(records.size()) - 1; i >= 0; --i) {
            const auto& rec = records[i];
            const bool ok = (rec.status == L"OK");
            const bool isBackup = (rec.operation == L"REG_BACKUP");

            const KeyItem* tw = ctx.Catalog().FindById(rec.keyId);
            const std::wstring title = isBackup ? L"Резервная копия реестра" : (tw ? tw->name : rec.keyId);

            Grid row;
            ColumnDefinition colName, colStatus;
            colName.Width(GridLength{ 1.0, GridUnitType::Star });
            colStatus.Width(GridLength{ 0.0, GridUnitType::Auto });
            row.ColumnDefinitions().Append(colName);
            row.ColumnDefinitions().Append(colStatus);
            row.ColumnSpacing(12.0);

            TextBlock tbName;
            tbName.Text(title);
            tbName.FontSize(14.0);
            tbName.FontWeight(MakeWeight(600));
            tbName.Foreground(ThemeBrush(L"AeroTextBrush"));
            tbName.TextTrimming(TextTrimming::CharacterEllipsis);
            tbName.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbName, 0);
            row.Children().Append(tbName);

            TextBlock tbStatus;
            tbStatus.Text(ok ? L"готово" : L"ошибка");
            tbStatus.FontSize(13.0);
            tbStatus.FontWeight(MakeWeight(600));
            tbStatus.Foreground(ok ? ThemeBrush(L"AeroGreenBrush") : ThemeBrush(L"AeroCoralBrush"));
            tbStatus.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetColumn(tbStatus, 1);
            row.Children().Append(tbStatus);

            StackPanel content;
            content.Spacing(2.0);
            content.Children().Append(row);

            std::wstring detail = rec.timestamp;
            if (!isBackup) {
                detail += L"    " + std::wstring(HumanJournalOp(rec.operation)) +
                          L". Было: " + (rec.oldValue.empty() ? L"не задано" : rec.oldValue) +
                          L", стало: " + (rec.newValue.empty() ? L"не задано" : rec.newValue);
            }

            TextBlock tbDetail;
            tbDetail.Text(detail);
            tbDetail.FontSize(12.5);
            tbDetail.Foreground(ThemeBrush(L"AeroMutedBrush"));
            tbDetail.TextTrimming(TextTrimming::CharacterEllipsis);
            content.Children().Append(tbDetail);

            Border host;
            host.CornerRadius(CornerRadius{ 6.0, 6.0, 6.0, 6.0 });
            host.Padding(Thickness{ 14.0, 10.0, 14.0, 10.0 });
            host.Margin(Thickness{ 4.0, 2.0, 4.0, 2.0 });
            host.BorderThickness(Thickness{ 1.0, 1.0, 1.0, 1.0 });
            host.BorderBrush(MakeClear());
            host.Child(content);
            listJournal().Items().Append(host);
        }
    }

    void MainWindow::RefreshGeneratorPreview()
    {
        if (boxGeneratorCode()) {
            boxGeneratorCode().Text(ctx.Session().BuildQueuedRegPreview());
        }
    }

}
