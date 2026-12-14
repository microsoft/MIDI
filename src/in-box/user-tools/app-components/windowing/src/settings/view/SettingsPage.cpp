// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// One settings tab's page: the tab's path with its name in bold, and Reset tab, then a row for each
// setting. A row is the label (150 epx), the control (up to 290 epx, left-aligned), then Changed in
// words in an outlined pill and the button that resets it (both only when the setting isn't at its
// default), with the description under the control; a bar beside the label marks a changed setting
// too, so color isn't the only sign. Narrow pages (a tab docked in a side column) put the label
// above the control. Every change runs the app's set (or reset) command, so it's live and one undo
// step. Sliders are heard while they move and make one step when they're let go, or half a second
// after the last arrow key.

#include "pch.h"
#include "SettingsView.h"
#include "SettingsParts.h"
#include "SettingsViewText.h"
#include "../../../../screen-color/ScreenColorButton.h"

#include <format>

using commandkit::Value;
using settingskit::ui::parts::Clear;
using settingskit::ui::parts::Place;
using settingskit::ui::parts::ThemeBrush;

namespace settingskit::ui
{
    namespace
    {
        constexpr double LabelWidth = 150;
        constexpr double ControlMaxWidth = 290;
        constexpr double DescriptionMaxWidth = 460;
        constexpr double NarrowWidth = 420;
        constexpr std::chrono::milliseconds PreviewDelay{ 500 };

        // An entry in one of a page's lists: a setting's choices, its sizes, or the fonts. An
        // object rather than a boxed string. WinUI finds an item by comparing values, and two
        // boxed strings with the same text are equal, so a list couldn't tell apart two entries
        // that read the same, and a screen reader walking it could go round it forever. Objects
        // compare by identity, and each keeps the value it stands for, so a list is read and set
        // by value, never by its text or by where an entry is in it.
        //
        // With no item template, WinUI gets an item's text from ICustomPropertyProvider to draw it,
        // to jump to it when someone types, and to name it for a screen reader. The entry has no
        // XAML metadata of its own, so its type is Object, named the way WinUI names that type.
        struct ListEntry : winrt::implements<ListEntry, xaml::Data::ICustomPropertyProvider>
        {
            explicit ListEntry(_In_ Choice const& source) : choice(source), label(source.label)
            {
            }

            Choice const choice;
            winrt::hstring const label;

            xaml::Data::ICustomProperty GetCustomProperty(_In_ winrt::hstring const&) const noexcept
            {
                return nullptr;
            }

            xaml::Data::ICustomProperty GetIndexedProperty(_In_ winrt::hstring const&, _In_ winrt::Windows::UI::Xaml::Interop::TypeName const&) const noexcept
            {
                return nullptr;
            }

            winrt::hstring GetStringRepresentation() const
            {
                return label;
            }

            winrt::Windows::UI::Xaml::Interop::TypeName Type() const
            {
                return { L"Object", winrt::Windows::UI::Xaml::Interop::TypeKind::Primitive };
            }
        };

        using ListEntries = std::vector<winrt::com_ptr<ListEntry>>;

        // Fills a list with an entry for each choice, in order.
        std::shared_ptr<ListEntries const> Fill(_In_ controls::ComboBox const& combo, _In_ std::vector<Choice> const& choices)
        {
            auto entries = std::make_shared<ListEntries>();
            entries->reserve(choices.size());

            for (auto const& choice : choices)
            {
                auto entry = winrt::make_self<ListEntry>(choice);
                combo.Items().Append(entry.as<foundation::IInspectable>());
                entries->push_back(std::move(entry));
            }

            return entries;
        }

        // The choice behind the entry picked in a list, found by the entry itself; null when
        // nothing is picked.
        _Ret_maybenull_ Choice const* Picked(_In_ controls::ComboBox const& combo, _In_ ListEntries const& entries)
        {
            auto picked = combo.SelectedItem();

            if (picked)
            {
                for (auto const& entry : entries)
                {
                    if (entry.as<foundation::IInspectable>() == picked)
                    {
                        return &entry->choice;
                    }
                }
            }

            return nullptr;
        }

        // Picks the entry at the place FindChoice or FindFont gave, or nothing for NoChoice.
        void Pick(_In_ controls::ComboBox const& combo, _In_ ListEntries const& entries, _In_ size_t at)
        {
            if (at < entries.size())
            {
                combo.SelectedItem(entries[at].as<foundation::IInspectable>());
            }
            else
            {
                combo.SelectedIndex(-1);
            }
        }
    }

    _Use_decl_annotations_
    SettingsPage::SettingsPage(SettingsWindow& window, settingskit::Tab const& tab) : m_window(window), m_tab(tab)
    {
    }

    Catalog const& SettingsPage::GetCatalog() const noexcept
    {
        return *m_window.Host().catalog;
    }

    Store& SettingsPage::GetStore() const noexcept
    {
        return *m_window.Host().store;
    }

    _Use_decl_annotations_
    controls::TextBlock SettingsPage::Text(std::wstring const& value, StylePart part) const
    {
        controls::TextBlock block;
        block.Style(m_window.StyleFor(part));
        block.Text(value);
        return block;
    }

    xaml::UIElement SettingsPage::MakeRoot()
    {
        if (!m_customAsked)
        {
            m_customAsked = true;

            if (!m_tab.custom.empty() && m_window.Host().makeCustomTab)
            {
                m_custom = m_window.Host().makeCustomTab(*this);
            }
        }

        m_rows.clear();
        m_resetTab = nullptr;
        m_body = controls::StackPanel();
        m_body.Spacing(0);
        m_body.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 16));
        Build();

        controls::ScrollViewer scroll;
        parts::SetAutomationId(scroll, parts::AutomationId(L"SettingsTabPane", { m_tab.id }));
        scroll.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
        scroll.HorizontalScrollMode(controls::ScrollMode::Disabled);
        scroll.Content(m_body);
        automation::AutomationProperties::SetName(scroll, text::Format(L"PageName", { GetCatalog().PathOf(m_tab) }));

        // A narrow group (a tab docked in a side column): labels go above their controls.
        scroll.SizeChanged([this](auto&&, xaml::SizeChangedEventArgs const& args) { ApplyNarrow(args.NewSize().Width < NarrowWidth); });

        if (!m_previewTimer)
        {
            m_previewTimer = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
            m_previewTimer.Interval(PreviewDelay);
            m_previewTimer.IsRepeating(false);
            std::weak_ptr<SettingsPage> weak = weak_from_this();
            m_previewTimer.Tick([weak](auto&&, auto&&)
                {
                    if (auto self = weak.lock(); self && !self->m_dragging)
                    {
                        self->CommitPreview();
                    }
                });
        }

        return scroll;
    }

    void SettingsPage::Rebuild()
    {
        if (!m_body)
        {
            return;
        }

        m_body.Children().Clear();
        m_rows.clear();
        m_resetTab = nullptr;
        Build();
    }

    void SettingsPage::Build()
    {
        auto& catalog = GetCatalog();

        // "Editing > Grid" with the tab's name in bold, then Reset tab.
        controls::Grid header;
        header.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::ColumnDefinition buttonColumn;
        buttonColumn.Width(xaml::GridLengthHelper::Auto());
        header.ColumnDefinitions().Append(buttonColumn);
        header.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 10));

        auto crumb = Text(L"", StylePart::Text);
        crumb.Foreground(ThemeBrush(L"TextFillColorSecondaryBrush"));
        auto path = catalog.PathOf(m_tab);
        auto cut = path.rfind(L" > ");
        documents::Run before;
        before.Text(cut == std::wstring::npos ? L"" : path.substr(0, cut + 3));
        documents::Run name;
        name.Text(cut == std::wstring::npos ? path : path.substr(cut + 3));
        name.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        name.Foreground(ThemeBrush(L"TextFillColorPrimaryBrush"));
        crumb.Inlines().Append(before);
        crumb.Inlines().Append(name);
        automation::AutomationProperties::SetHeadingLevel(crumb, peers::AutomationHeadingLevel::Level2);
        header.Children().Append(crumb);

        if (!m_custom || m_custom->ShowsResetTab())
        {
            auto resetTab = text::Get(L"ResetTab");
            m_resetTab = controls::Button();
            parts::SetAutomationId(m_resetTab, parts::CommandAutomationId(m_window.Host().resetCommand, m_window.PaneFor(m_tab.id)));
            m_resetTab.Padding(xaml::ThicknessHelper::FromLengths(10, 2, 10, 3));
            m_resetTab.MinHeight(0);
            controls::StackPanel content;
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);
            content.Children().Append(parts::Icon(parts::glyph::Reset, 11));
            content.Children().Append(Text(resetTab, StylePart::Text));
            m_resetTab.Content(content);
            automation::AutomationProperties::SetName(m_resetTab, resetTab);
            m_resetTab.Click([this](auto&&, auto&&)
                {
                    auto const& host = m_window.Host();
                    m_window.Run(host.resetCommand, { { host.tabParameter, Value(m_tab.id) } }, commandkit::Source::Button);
                });
            controls::ToolTipService::SetToolTip(m_resetTab, winrt::box_value(text::Get(L"ResetTabTip")));
            controls::Grid::SetColumn(m_resetTab, 1);
            header.Children().Append(m_resetTab);
        }

        m_body.Children().Append(header);

        if (m_custom)
        {
            m_custom->Build();
        }
        else
        {
            bool hasSettings = !catalog.SettingsOf(m_tab.id).empty();

            if (!m_tab.note.empty())
            {
                controls::Border card;
                card.Style(m_window.StyleFor(StylePart::Card));
                card.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));
                auto note = Text(hasSettings ? m_tab.note : text::Format(L"NotBuiltYet", { m_tab.note }), StylePart::Text);
                note.TextWrapping(xaml::TextWrapping::Wrap);
                note.TextTrimming(xaml::TextTrimming::None);
                card.Child(note);
                m_body.Children().Append(card);
            }

            std::wstring group;

            for (auto setting : catalog.SettingsOf(m_tab.id))
            {
                if (setting->group != group)
                {
                    group = setting->group;

                    if (!group.empty())
                    {
                        auto heading = Text(group, StylePart::Heading);
                        heading.Margin(xaml::ThicknessHelper::FromLengths(0, 14, 0, 4));
                        automation::AutomationProperties::SetHeadingLevel(heading, peers::AutomationHeadingLevel::Level3);
                        m_body.Children().Append(heading);
                    }
                }

                m_rows.push_back(MakeRow(*setting, false));
                m_body.Children().Append(m_rows.back().element);
            }
        }

        for (auto& row : m_rows)
        {
            RefreshRow(row);
        }

        RefreshResetTab();
    }

    _Use_decl_annotations_
    SettingsPage::Row& SettingsPage::AddRow(Setting const& setting, bool compact)
    {
        m_rows.push_back(MakeRow(setting, compact));
        return m_rows.back();
    }

    _Use_decl_annotations_
    void SettingsPage::RemoveRows(std::function<bool(Row const&)> const& match)
    {
        std::erase_if(m_rows, match);
    }

    _Use_decl_annotations_
    SettingsPage::Row SettingsPage::MakeRow(Setting const& setting, bool compact)
    {
        Row row;
        row.setting = &setting;
        row.control = MakeControl(row);

        // The editor runs the host's set command for this setting in this tab's pane.
        auto const& resetCommand = m_window.Host().resetCommand;
        auto pane = m_window.PaneFor(m_tab.id);

        if (row.focusTarget)
        {
            parts::SetAutomationId(row.focusTarget, parts::CommandAutomationId(m_window.Host().setCommand, pane, { setting.id }));
        }

        if (compact)
        {
            row.element = row.control;
            return row;
        }

        controls::Grid grid;
        grid.ColumnSpacing(14);
        grid.RowSpacing(4);
        controls::ColumnDefinition label;
        label.Width(xaml::GridLengthHelper::FromPixels(LabelWidth));
        grid.ColumnDefinitions().Append(label);
        controls::ColumnDefinition control;
        control.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
        control.MaxWidth(ControlMaxWidth);
        grid.ColumnDefinitions().Append(control);
        controls::ColumnDefinition extra;
        extra.Width(xaml::GridLengthHelper::Auto());
        grid.ColumnDefinitions().Append(extra);

        for (int i = 0; i < 4; i++)
        {
            controls::RowDefinition r;
            r.Height(xaml::GridLengthHelper::Auto());
            grid.RowDefinitions().Append(r);
        }

        auto labelText = Text(setting.label, StylePart::Text);
        labelText.TextWrapping(xaml::TextWrapping::Wrap);
        labelText.TextTrimming(xaml::TextTrimming::None);
        row.label = labelText;
        grid.Children().Append(labelText);

        row.control.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        row.control.VerticalAlignment(xaml::VerticalAlignment::Center);
        grid.Children().Append(row.control);

        // Not used yet, Changed, and the reset button, after the control.
        controls::StackPanel extras;
        extras.Orientation(controls::Orientation::Horizontal);
        extras.Spacing(6);
        extras.VerticalAlignment(xaml::VerticalAlignment::Center);

        if (setting.placeholder)
        {
            auto tag = Text(text::Get(L"NotUsedYet"), StylePart::Subtle);
            tag.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
            extras.Children().Append(tag);
        }

        row.changedPill = parts::Pill(text::Get(L"Changed"));
        parts::SetAutomationId(row.changedPill, parts::AutomationId(L"SettingsChangedPill", { setting.id }));
        extras.Children().Append(row.changedPill);

        std::wstring id = setting.id;
        auto window = &m_window;
        row.reset = parts::IconButton(parts::glyph::Reset, text::Format(L"ResetSetting", { setting.label }), m_window.StyleFor(StylePart::BarButton), [window, id]
            {
                auto const& host = window->Host();
                window->Run(host.resetCommand, { { host.pathParameter, Value(id) } }, commandkit::Source::Button);
            });
        parts::SetAutomationId(row.reset, parts::CommandAutomationId(resetCommand, pane, { setting.id }));
        row.reset.MinWidth(24);
        row.reset.MinHeight(24);
        row.reset.Padding(xaml::ThicknessHelper::FromUniformLength(4));
        extras.Children().Append(row.reset);
        row.extra = extras;
        grid.Children().Append(extras);

        auto description = Text(setting.description, StylePart::Subtle);
        description.TextWrapping(xaml::TextWrapping::Wrap);
        description.TextTrimming(xaml::TextTrimming::None);
        description.MaxWidth(DescriptionMaxWidth);
        description.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        row.description = description;
        grid.Children().Append(description);

        row.error = Text(L"", StylePart::Subtle);
        parts::SetAutomationId(row.error, parts::AutomationId(L"SettingsRowError", { setting.id }));
        row.error.Foreground(ThemeBrush(L"SystemFillColorCriticalBrush"));
        row.error.TextWrapping(xaml::TextWrapping::Wrap);
        row.error.Visibility(xaml::Visibility::Collapsed);
        automation::AutomationProperties::SetLiveSetting(row.error, peers::AutomationLiveSetting::Assertive);
        grid.Children().Append(row.error);

        // Right-click: Reset to default, Copy setting path.
        controls::MenuFlyout menu;
        controls::MenuFlyoutItem resetItem;
        parts::SetAutomationId(resetItem, parts::CommandAutomationId(resetCommand, pane, { setting.id, L"menu" }));
        resetItem.Text(text::Get(L"ResetToDefault"));
        resetItem.Click([window, id](auto&&, auto&&)
            {
                auto const& host = window->Host();
                window->Run(host.resetCommand, { { host.pathParameter, Value(id) } }, commandkit::Source::Menu);
            });
        menu.Items().Append(resetItem);
        controls::MenuFlyoutItem copy;
        parts::SetAutomationId(copy, parts::AutomationId(L"SettingsCopyPathItem", { setting.id }));
        copy.Text(text::Get(L"CopySettingPath"));
        copy.Click([id](auto&&, auto&&)
            {
                winrt::Windows::ApplicationModel::DataTransfer::DataPackage data;
                data.SetText(id);
                winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(data);
            });
        menu.Items().Append(copy);
        grid.ContextFlyout(menu);
        row.layout = grid;

        // The changed bar sits in the row's left padding, beside the label line.
        controls::Grid holder;
        holder.Children().Append(grid);
        row.changedBar = controls::Border();
        row.changedBar.Width(3);
        row.changedBar.Height(22);
        row.changedBar.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(1.5));
        row.changedBar.Background(ThemeBrush(L"AccentFillColorDefaultBrush"));
        row.changedBar.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        row.changedBar.VerticalAlignment(xaml::VerticalAlignment::Top);
        row.changedBar.Margin(xaml::ThicknessHelper::FromLengths(-10, 2, 0, 0));
        holder.Children().Append(row.changedBar);

        controls::Border wrapper;
        wrapper.Padding(xaml::ThicknessHelper::FromLengths(12, 7, 10, 8));
        wrapper.BorderThickness(xaml::ThicknessHelper::FromUniformLength(2));
        wrapper.BorderBrush(Clear());
        wrapper.Background(Clear());
        wrapper.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
        wrapper.Child(holder);
        row.element = wrapper;
        ApplyNarrow(row);
        return row;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement SettingsPage::MakeControl(Row& row)
    {
        auto const& setting = *row.setting;
        auto& store = GetStore();
        std::wstring id = setting.id;
        std::weak_ptr<SettingsPage> weak = weak_from_this();
        auto self = this;

        if (parts::UsesSlider(setting))
        {
            // Numbers in a short range, and choices shown as stops: a slider with its ends labeled
            // under it and the value beside it.
            bool choice = setting.kind == Kind::Choice;
            double low = choice ? 0 : setting.min;
            double high = choice ? static_cast<double>(setting.choices.size() - 1) : setting.max;
            auto valueAt = [&setting, choice](double at) -> Value
            {
                return choice ? setting.choices[static_cast<size_t>(std::clamp<double>(std::round(at), 0, static_cast<double>(setting.choices.size() - 1)))].value
                              : Value(static_cast<int64_t>(std::llround(at)));
            };

            controls::Grid panel;
            panel.ColumnSpacing(10);
            panel.ColumnDefinitions().Append(controls::ColumnDefinition());
            controls::ColumnDefinition valueColumn;
            valueColumn.Width(xaml::GridLengthHelper::FromPixels(70));
            panel.ColumnDefinitions().Append(valueColumn);
            controls::RowDefinition top;
            top.Height(xaml::GridLengthHelper::Auto());
            panel.RowDefinitions().Append(top);
            controls::RowDefinition ends;
            ends.Height(xaml::GridLengthHelper::Auto());
            panel.RowDefinitions().Append(ends);

            controls::Slider slider;
            slider.Minimum(low);
            slider.Maximum(high);
            slider.StepFrequency(choice ? 1 : setting.step);
            slider.TickFrequency(choice ? 1 : std::max(setting.step, (high - low) / 8));
            slider.TickPlacement(primitives::TickPlacement::Outside);
            slider.IsThumbToolTipEnabled(!choice);
            slider.MinHeight(0);
            panel.Children().Append(slider);

            auto value = Text(L"", StylePart::Text);
            controls::Grid::SetColumn(value, 1);
            panel.Children().Append(value);

            controls::Grid endLabels;
            endLabels.ColumnDefinitions().Append(controls::ColumnDefinition());
            endLabels.ColumnDefinitions().Append(controls::ColumnDefinition());
            auto lowText = Text(Describe(setting, valueAt(low)), StylePart::Subtle);
            lowText.FontSize(11);
            auto highText = Text(Describe(setting, valueAt(high)), StylePart::Subtle);
            highText.FontSize(11);
            highText.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            controls::Grid::SetColumn(highText, 1);
            endLabels.Children().Append(lowText);
            endLabels.Children().Append(highText);
            endLabels.Margin(xaml::ThicknessHelper::FromLengths(0, -6, 0, 0));
            endLabels.IsHitTestVisible(false);
            controls::Grid::SetRow(endLabels, 1);
            panel.Children().Append(endLabels);

            slider.AddHandler(xaml::UIElement::PointerPressedEvent(), winrt::box_value(input::PointerEventHandler([weak](auto&&, auto&&)
                {
                    if (auto page = weak.lock())
                    {
                        page->m_dragging = true;
                    }
                })), true);
            slider.PointerCaptureLost([weak](auto&&, auto&&)
                {
                    if (auto page = weak.lock())
                    {
                        page->m_dragging = false;
                        page->CommitPreview();
                    }
                });
            slider.ValueChanged([self, &setting, value, valueAt](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
                {
                    auto now = valueAt(args.NewValue());
                    value.Text(Describe(setting, now));

                    if (self->m_updating)
                    {
                        return;
                    }

                    if (self->m_previewing != setting.id)
                    {
                        self->CommitPreview();
                        self->BeginPreview(setting);
                    }

                    self->Preview(setting, now);

                    if (!self->m_dragging)
                    {
                        self->m_previewTimer.Stop();
                        self->m_previewTimer.Start();
                    }
                });
            row.refresh = [&store, &setting, slider, value, choice]
            {
                auto now = store.Get(setting.id);
                double at = now.AsNumber();

                if (choice)
                {
                    if (auto found = FindChoice(setting.choices, now); found != NoChoice)
                    {
                        at = static_cast<double>(found);
                    }
                }

                slider.Value(at);
                value.Text(Describe(setting, now));
            };
            row.focusTarget = slider;
            automation::AutomationProperties::SetName(slider, setting.label);
            return panel;
        }

        switch (setting.kind)
        {
        case Kind::Switch:
        {
            controls::ToggleSwitch toggle;
            toggle.OnContent(winrt::box_value(text::Get(L"On")));
            toggle.OffContent(winrt::box_value(text::Get(L"Off")));
            toggle.MinWidth(0);
            toggle.Toggled([self, &setting, toggle](auto&&, auto&&)
                {
                    if (!self->m_updating)
                    {
                        self->Set(setting, Value(toggle.IsOn()));
                    }
                });
            row.refresh = [&store, id, toggle] { toggle.IsOn(store.Get(id).AsBool()); };
            row.focusTarget = toggle;
            return toggle;
        }

        case Kind::Choice:
        {
            controls::ComboBox combo;
            combo.MinWidth(0);
            auto entries = Fill(combo, setting.choices);

            combo.SelectionChanged([self, &setting, combo, entries](auto&&, auto&&)
                {
                    auto picked = Picked(combo, *entries);

                    if (!self->m_updating && picked)
                    {
                        self->Set(setting, picked->value);
                    }
                });
            row.refresh = [&store, &setting, combo, entries]
            {
                Pick(combo, *entries, FindChoice(setting.choices, store.Get(setting.id)));
            };
            row.focusTarget = combo;
            return combo;
        }

        case Kind::Number:
        {
            if (!setting.zeroLabel.empty())
            {
                // Sizes: the zero label, then the usual sizes in range. A plain list, not one you
                // type in: an editable list draws a text box with other padding, so it changed size
                // when clicked.
                controls::ComboBox combo;
                combo.MinWidth(0);
                std::vector<Choice> sizes{ { Value(int64_t{ 0 }), setting.zeroLabel } };

                for (int size : { 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 24, 28, 32, 40, 48 })
                {
                    if (size >= setting.min && size <= setting.max)
                    {
                        auto number = std::to_wstring(size);
                        sizes.push_back({ Value(int64_t{ size }), setting.unit.empty() ? number : text::Format(L"NumberWithUnit", { number, setting.unit }) });
                    }
                }

                auto entries = Fill(combo, sizes);

                combo.SelectionChanged([self, &setting, combo, entries](auto&&, auto&&)
                    {
                        auto picked = Picked(combo, *entries);

                        if (!self->m_updating && picked)
                        {
                            self->Set(setting, picked->value);
                        }
                    });
                row.refresh = [&store, &setting, combo, entries, sizes = std::move(sizes)]
                {
                    Pick(combo, *entries, FindChoice(sizes, store.Get(setting.id)));
                };
                row.focusTarget = combo;
                automation::AutomationProperties::SetName(combo, setting.label);
                return combo;
            }

            // Wide ranges: a number box.
            controls::NumberBox box;
            box.Minimum(setting.min);
            box.Maximum(setting.max);
            box.SmallChange(setting.step);
            box.LargeChange(setting.step * 10);
            box.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);
            box.ValidationMode(controls::NumberBoxValidationMode::InvalidInputOverwritten);
            box.MinWidth(0);

            if (auto const& configure = m_window.Host().configureNumberBox)
            {
                configure(box);
            }

            box.ValueChanged([self, &setting](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    if (!self->m_updating && !std::isnan(args.NewValue()))
                    {
                        self->Set(setting, Value(args.NewValue()));
                    }
                });
            row.refresh = [&store, &setting, box] { box.Value(store.Get(setting.id).AsNumber()); };
            row.focusTarget = box;
            automation::AutomationProperties::SetName(box, setting.label);
            return box;
        }

        case Kind::Font:
        {
            // Default, then every installed family. A plain list, for the same reason as sizes.
            controls::ComboBox combo;
            combo.MinWidth(0);
            std::vector<Choice> fonts{ { Value(std::wstring{}), text::Get(L"DefaultFont") } };

            for (auto const& family : InstalledFonts())
            {
                fonts.push_back({ Value(family), family });
            }

            auto entries = Fill(combo, fonts);

            combo.SelectionChanged([self, &setting, combo, entries](auto&&, auto&&)
                {
                    auto picked = Picked(combo, *entries);

                    if (!self->m_updating && picked)
                    {
                        self->Set(setting, picked->value);
                    }
                });
            row.refresh = [&store, id, combo, entries]
            {
                // Entry 0 is Default; a family that isn't installed shows as Default too.
                auto found = FindFont(InstalledFonts(), store.Get(id).AsText());
                Pick(combo, *entries, found == NoChoice ? 0 : found + 1);
            };
            row.focusTarget = combo;
            automation::AutomationProperties::SetName(combo, setting.label);
            return combo;
        }
        default:
        {
            // Text, colors, files, and folders: applied on Enter or leaving the box; Esc puts it back.
            controls::Grid panel;
            panel.ColumnSpacing(6);
            panel.ColumnDefinitions().Append(controls::ColumnDefinition());
            controls::ColumnDefinition more;
            more.Width(xaml::GridLengthHelper::Auto());
            panel.ColumnDefinitions().Append(more);

            controls::TextBox box;
            box.MinWidth(0);

            if (setting.kind == Kind::Color)
            {
                box.PlaceholderText(setting.defaultValue.AsText().empty() ? text::Get(L"ThemeColor") : std::wstring(L"#AARRGGBB"));
            }
            else if (setting.kind == Kind::Folder)
            {
                box.PlaceholderText(text::Get(L"DefaultFolder"));
            }
            else if (setting.kind == Kind::File)
            {
                box.PlaceholderText(text::Get(L"NoFile"));
            }
            else
            {
                box.PlaceholderText(L"");
            }

            automation::AutomationProperties::SetName(box, setting.label);
            panel.Children().Append(box);

            auto commit = [self, &setting, box, &store]
            {
                std::wstring entered(box.Text());

                if (!(Value(entered) == store.Get(setting.id)))
                {
                    self->Set(setting, Value(entered));
                }
            };
            box.KeyDown([commit, box, &store, &setting](auto&&, input::KeyRoutedEventArgs const& args)
                {
                    if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                    {
                        commit();
                        args.Handled(true);
                    }
                    else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
                    {
                        box.Text(store.Get(setting.id).AsText());
                        args.Handled(true);
                    }
                });
            box.LostFocus([commit](auto&&, auto&&) { commit(); });

            controls::Border swatch{ nullptr };

            if (setting.kind == Kind::File || setting.kind == Kind::Folder)
            {
                bool folder = setting.kind == Kind::Folder;
                controls::Button browse;
                parts::SetAutomationId(browse, parts::CommandAutomationId(m_window.Host().setCommand, m_window.PaneFor(m_tab.id), { setting.id, L"browse" }));
                browse.Content(winrt::box_value(text::Get(L"Browse")));
                browse.Padding(xaml::ThicknessHelper::FromLengths(10, 2, 10, 3));
                browse.MinHeight(0);
                browse.Click([self, &setting, folder](auto&&, auto&&)
                    {
                        // Owned by the window the button is in (the Settings window), so that window stays in front.
                        HWND owner = GetForegroundWindow();
                        DWORD process = 0;
                        GetWindowThreadProcessId(owner, &process);

                        if (process != GetCurrentProcessId())
                        {
                            owner = self->m_window.Host().dock->MainHwnd();
                        }

                        auto picked = parts::Browse(owner, folder);

                        if (!picked.empty())
                        {
                            self->Set(setting, Value(picked));
                        }
                    });
                controls::Grid::SetColumn(browse, 1);
                panel.Children().Append(browse);
            }
            else if (setting.kind == Kind::Color)
            {
                swatch = controls::Border();
                swatch.Width(24);
                swatch.Height(24);
                swatch.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(4));
                swatch.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                swatch.BorderBrush(ThemeBrush(L"ControlStrokeColorDefaultBrush"));
                controls::Grid::SetColumn(swatch, 1);
                panel.Children().Append(swatch);
                controls::ColumnDefinition pickColumn;
                pickColumn.Width(xaml::GridLengthHelper::Auto());
                panel.ColumnDefinitions().Append(pickColumn);
                auto pick = screencolor::MakeButton(winrt::hstring{ text::Get(L"AppearanceScreenColor") },
                    winrt::hstring{ text::Get(L"AppearanceScreenColorHelp") }, winrt::hstring{ text::Get(L"AppearanceScreenColorFailed") },
                    [weak, id](uint32_t argb)
                    {
                        if (auto page = weak.lock())
                        {
                            if (auto target = page->GetCatalog().Find(id)) { page->Set(*target, Value(std::format(L"#{:08X}", argb))); }
                        }
                    });
                parts::SetAutomationId(pick, parts::CommandAutomationId(m_window.Host().setCommand, m_window.PaneFor(m_tab.id), { setting.id, L"pick" }));
                controls::Grid::SetColumn(pick, 2);
                panel.Children().Append(pick);
            }

            row.refresh = [&store, &setting, box, swatch]
            {
                auto now = store.Get(setting.id).AsText();

                if (std::wstring(box.Text()) != now)
                {
                    box.Text(now);
                }

                if (swatch)
                {
                    auto hex = now.size() == 9 && now[0] == L'#' ? now.substr(1) : std::wstring{};
                    auto argb = hex.empty() ? 0u : static_cast<uint32_t>(std::wcstoul(hex.c_str(), nullptr, 16));
                    swatch.Background(hex.empty() ? media::Brush(nullptr) : media::Brush(media::SolidColorBrush(winrt::Windows::UI::Color{
                        static_cast<uint8_t>(argb >> 24), static_cast<uint8_t>(argb >> 16), static_cast<uint8_t>(argb >> 8), static_cast<uint8_t>(argb) })));
                }
            };
            row.focusTarget = box;
            return panel;
        }
        }
    }

    _Use_decl_annotations_
    void SettingsPage::Set(Setting const& setting, Value value)
    {
        if (m_previewing != setting.id)
        {
            CommitPreview();
        }

        // Started here, not through the host's run, so a refused value shows under its control.
        auto const& host = m_window.Host();
        commandkit::RunOptions options;
        options.source = commandkit::Source::Mouse;
        options.args = { { host.pathParameter, Value(setting.id) }, { host.valueParameter, std::move(value) } };
        auto run = host.commands->Start(host.setCommand, std::move(options));
        bool failed = run && run->State() == commandkit::RunState::Failed;
        std::wstring id = setting.id;

        for (auto& row : m_rows)
        {
            if (row.setting->id == id && row.error)
            {
                row.error.Text(failed ? run->Message() : L"");
                row.error.Visibility(failed ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            }
        }

        // A refused value: the control goes back to what the setting is, after this event.
        if (failed)
        {
            std::weak_ptr<SettingsPage> weak = weak_from_this();
            m_window.Later([weak, id]
                {
                    if (auto page = weak.lock())
                    {
                        page->SettingChanged(id);
                    }
                });
        }
    }

    _Use_decl_annotations_
    void SettingsPage::BeginPreview(Setting const& setting)
    {
        m_previewing = setting.id;
        m_previewFrom = GetStore().Get(setting.id);
    }

    _Use_decl_annotations_
    void SettingsPage::Preview(Setting const& setting, Value const& value)
    {
        std::wstring why;
        auto coerced = Coerce(setting, value, why);

        if (!coerced.IsNothing())
        {
            GetStore().Set(setting.id, coerced);
        }
    }

    void SettingsPage::CommitPreview()
    {
        if (m_previewing.empty())
        {
            return;
        }

        m_previewTimer.Stop();
        auto id = m_previewing;
        auto from = m_previewFrom;
        m_previewing.clear();

        auto& store = GetStore();
        auto setting = GetCatalog().Find(id);
        auto finalValue = store.Get(id);

        if (!setting || finalValue == from)
        {
            return;
        }

        // Back to where it started without a step, then the one step from there to here.
        m_updating = true;
        store.Set(id, from);
        m_updating = false;
        Set(*setting, finalValue);
    }

    _Use_decl_annotations_
    void SettingsPage::SettingChanged(std::wstring const& id)
    {
        if (m_custom)
        {
            m_custom->SettingChanged(id);
        }

        for (auto& row : m_rows)
        {
            if (row.setting->id == id && id != m_previewing)
            {
                RefreshRow(row);
            }
        }

        RefreshResetTab();
    }

    _Use_decl_annotations_
    void SettingsPage::RefreshRow(Row& row)
    {
        auto& store = GetStore();
        auto const& setting = *row.setting;
        bool changed = !store.IsDefault(setting.id);

        m_updating = true;

        if (row.refresh)
        {
            row.refresh();
        }

        m_updating = false;

        auto now = Describe(setting, store.Get(setting.id));
        auto defaultText = Describe(setting, setting.defaultValue);
        auto visible = [](bool on) { return on ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };

        if (row.changedBar)
        {
            row.changedBar.Visibility(visible(changed));
            row.changedPill.Visibility(visible(changed));
            row.reset.Visibility(visible(changed));
            controls::ToolTipService::SetToolTip(row.reset, winrt::box_value(text::Format(L"ResetTo", { defaultText })));
        }

        if (row.focusTarget)
        {
            automation::AutomationProperties::SetName(row.focusTarget, changed ? text::Format(L"RowNameChanged", { setting.label, now, defaultText }) : text::Format(L"RowName", { setting.label, now }));
            automation::AutomationProperties::SetHelpText(row.focusTarget, setting.description);
        }
    }

    void SettingsPage::RefreshResetTab()
    {
        if (!m_resetTab)
        {
            return;
        }

        auto& store = GetStore();
        bool any = false;

        for (auto setting : GetCatalog().SettingsOf(m_tab.id))
        {
            any |= !store.IsDefault(setting->id);
        }

        m_resetTab.IsEnabled(any);
    }

    _Use_decl_annotations_
    void SettingsPage::Highlight(std::wstring const& setting)
    {
        if (m_custom)
        {
            m_custom->Highlight(setting);
        }

        for (auto& row : m_rows)
        {
            if (row.setting->id != setting)
            {
                continue;
            }

            auto wrapper = row.element.try_as<controls::Border>();

            if (wrapper)
            {
                wrapper.Background(parts::AccentSoft());
                wrapper.BorderBrush(media::SolidColorBrush(parts::Accent()));
            }

            row.element.StartBringIntoView();

            if (row.focusTarget)
            {
                row.focusTarget.Focus(xaml::FocusState::Keyboard);

                // The mark stays until focus leaves the setting.
                auto token = std::make_shared<winrt::event_token>();
                auto target = row.focusTarget;
                *token = target.LostFocus([wrapper, target, token](auto&&, auto&&)
                    {
                        // LostFocus bubbles from the control's own parts (an editable ComboBox moves
                        // focus to its text box at once): only clear when focus is really outside.
                        if (auto root = target.XamlRoot())
                        {
                            auto focused = input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>();

                            for (auto node = focused; node; node = media::VisualTreeHelper::GetParent(node))
                            {
                                if (node == target)
                                {
                                    return;
                                }
                            }
                        }

                        if (wrapper)
                        {
                            wrapper.Background(Clear());
                            wrapper.BorderBrush(Clear());
                        }

                        target.LostFocus(*token);
                    });
            }

            return;
        }
    }

    _Use_decl_annotations_
    void SettingsPage::ApplyNarrow(bool narrow)
    {
        if (narrow == m_narrow)
        {
            return;
        }

        m_narrow = narrow;

        for (auto& row : m_rows)
        {
            ApplyNarrow(row);
        }
    }

    _Use_decl_annotations_
    void SettingsPage::ApplyNarrow(Row& row)
    {
        if (!row.layout)
        {
            return;
        }

        if (m_narrow)
        {
            // The label on its own line, then the control with its extras, then the description.
            Place(row.label, 0, 0, 3);
            Place(row.control, 1, 0, 2);
            Place(row.extra, 1, 2);
            Place(row.description, 2, 0, 3);
            Place(row.error, 3, 0, 3);
            row.layout.ColumnDefinitions().GetAt(0).Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
        }
        else
        {
            Place(row.label, 0, 0);
            Place(row.control, 0, 1);
            Place(row.extra, 0, 2);
            Place(row.description, 1, 1, 2);
            Place(row.error, 2, 1, 2);
            row.layout.ColumnDefinitions().GetAt(0).Width(xaml::GridLengthHelper::FromPixels(LabelWidth));
        }
    }
}
