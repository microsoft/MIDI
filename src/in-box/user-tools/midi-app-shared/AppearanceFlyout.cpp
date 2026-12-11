// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppearanceFlyout.h"
#include "MidiAppStrings.h"
#include "../app-components/screen-color/ScreenColorButton.h"
#include "ChoiceList.h"
#include "PopupBackdrop.h"

#include <algorithm>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace wux = ::winrt::Microsoft::UI::Xaml;
namespace wuxc = ::winrt::Microsoft::UI::Xaml::Controls;

namespace midiapp
{
    _Use_decl_annotations_
    wuxc::Button MakeWindowColorEyedropper(std::function<void(uint32_t)> picked)
    {
        return screencolor::MakeButton(resources::GetString(L"AppearanceScreenColor"),
            resources::GetString(L"AppearanceScreenColorHelp"), resources::GetString(L"AppearanceScreenColorFailed"), std::move(picked));
    }

    namespace
    {
        wuxc::ComboBox MakePicker(winrt::hstring const& header, std::vector<winrt::hstring> const& items, int32_t selected)
        {
            wuxc::ComboBox box{};

            box.Header(winrt::box_value(header));
            box.Width(260.0);
            box.HorizontalAlignment(wux::HorizontalAlignment::Left);

            auto source = winrt::single_threaded_vector<winrt::Windows::Foundation::IInspectable>();

            for (auto const& item : items)
            {
                ::midiapp::AppendChoice(source, item);
            }

            box.ItemsSource(source);
            box.SelectedIndex(selected);

            return box;
        }

        winrt::Windows::UI::Color ColorFromArgb(uint32_t argb) noexcept
        {
            winrt::Windows::UI::Color color{};

            color.A = static_cast<uint8_t>((argb >> 24) & 0xFF);
            color.R = static_cast<uint8_t>((argb >> 16) & 0xFF);
            color.G = static_cast<uint8_t>((argb >> 8) & 0xFF);
            color.B = static_cast<uint8_t>(argb & 0xFF);

            return color;
        }

        // the pickers have no alpha channel, so every color saved from one is opaque
        uint32_t ArgbFromColor(_In_ winrt::Windows::UI::Color const& color) noexcept
        {
            return
                (static_cast<uint32_t>(0xFF) << 24) |
                (static_cast<uint32_t>(color.R) << 16) |
                (static_cast<uint32_t>(color.G) << 8) |
                static_cast<uint32_t>(color.B);
        }

        struct ColorSection
        {
            wuxc::CheckBox CheckBox{ nullptr };
            ColorEditor Editor{};
        };

        // The stock template's column of text boxes: Hex, the RGB/HSV choice, then the channel boxes.
        wuxc::Grid FindTextEntryGrid(_In_ wux::DependencyObject const& parent)
        {
            auto const count = wux::Media::VisualTreeHelper::GetChildrenCount(parent);

            for (int32_t i = 0; i < count; i++)
            {
                auto const child = wux::Media::VisualTreeHelper::GetChild(parent, i);

                if (auto const grid = child.try_as<wuxc::Grid>(); grid && grid.Name() == L"TextEntryGrid")
                {
                    return grid;
                }

                if (auto const found = FindTextEntryGrid(child))
                {
                    return found;
                }
            }

            return nullptr;
        }

        // Runs each time the picker loads, because the template, and so the grid, can be new.
        void PlaceEyedropper(_In_ wuxc::Grid const& root, _In_ wuxc::ColorPicker const& picker, _In_ wuxc::Button const& dropper)
        {
            auto entries = FindTextEntryGrid(picker);
            auto const target = entries ? entries : root;
            auto const parent = dropper.Parent().try_as<wuxc::Panel>();

            if (parent == target)
            {
                return;
            }

            if (parent)
            {
                uint32_t index{};
                if (parent.Children().IndexOf(dropper, index)) { parent.Children().RemoveAt(index); }
            }

            if (!entries)
            {
                LOG_HR_MSG(E_NOT_SET, "The color picker's template has no TextEntryGrid, so its eyedropper goes under it");
            }

            wuxc::RowDefinition row{};
            row.Height(wux::GridLengthHelper::Auto());
            target.RowDefinitions().Append(row);
            wuxc::Grid::SetRow(dropper, static_cast<int32_t>(target.RowDefinitions().Size() - 1));
            wuxc::Grid::SetColumnSpan(dropper, (std::max)(1, static_cast<int32_t>(target.ColumnDefinitions().Size())));

            // the same gap the template leaves above each channel box
            dropper.Margin(wux::Thickness{ 0, entries ? 12.0 : 0.0, 0, 0 });
            target.Children().Append(dropper);
        }

        // BasedOn matters: an explicit presenter style replaces the one the flyout has outright,
        // which loses the rounded corners, border and padding, or the menu backdrop's fill.
        wux::Style CurrentPresenterStyle(_In_ wuxc::Flyout const& flyout)
        {
            if (auto const current = flyout.FlyoutPresenterStyle())
            {
                return current;
            }

            if (auto const found = wux::Application::Current().Resources().TryLookup(winrt::box_value(L"DefaultFlyoutPresenterStyle")))
            {
                return found.as<wux::Style>();
            }

            return nullptr;
        }

        wux::Style PresenterStyle(_In_ wux::Style const& basis, _In_ double maxWidth, _In_ double maxHeight)
        {
            wux::Style presenterStyle{ winrt::Windows::UI::Xaml::Interop::TypeName{
                winrt::hstring{ L"Microsoft.UI.Xaml.Controls.FlyoutPresenter" }, winrt::Windows::UI::Xaml::Interop::TypeKind::Metadata } };

            if (basis != nullptr)
            {
                presenterStyle.BasedOn(basis);
            }

            presenterStyle.Setters().Append(wux::Setter{ wux::FrameworkElement::MaxWidthProperty(), winrt::box_value(maxWidth) });
            presenterStyle.Setters().Append(wux::Setter{
                wuxc::ScrollViewer::HorizontalScrollModeProperty(), winrt::box_value(wuxc::ScrollMode::Auto) });
            presenterStyle.Setters().Append(wux::Setter{
                wuxc::ScrollViewer::HorizontalScrollBarVisibilityProperty(), winrt::box_value(wuxc::ScrollBarVisibility::Auto) });

            if (maxHeight > 0)
            {
                presenterStyle.Setters().Append(wux::Setter{ wux::FrameworkElement::MaxHeightProperty(), winrt::box_value(maxHeight) });
            }

            return presenterStyle;
        }

        // The room a flyout has across: its window's, or for one that's a window of its own, the
        // work area of the screen its window is on, in that screen's own scale.
        double UsableWidth(_In_ wuxc::Flyout const& flyout, _In_ wux::XamlRoot const& root)
        {
            if (flyout.ShouldConstrainToRootBounds())
            {
                return root.Size().Width;
            }

            auto const window = winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId());
            THROW_HR_IF(E_HANDLE, window == nullptr);

            MONITORINFO info{ sizeof(info) };
            THROW_IF_WIN32_BOOL_FALSE(GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info));

            auto const dpi = GetDpiForWindow(window);
            THROW_HR_IF(E_UNEXPECTED, dpi == 0);

            return (info.rcWork.right - info.rcWork.left) * static_cast<double>(USER_DEFAULT_SCREEN_DPI) / dpi;
        }

        // Each time it opens, the presenter may be as wide as the room it has, less a small gap at
        // each side. Anything wider scrolls, in the presenter's own scroll viewer, rather than being
        // cut off or running off the window or screen.
        void FitToRoom(_In_ wuxc::Flyout const& flyout, _In_ wux::FrameworkElement const& anchor, _In_ double maxHeight)
        {
            // until it first opens, and if the room can't be found, the width the Appearance flyout always had
            constexpr double fallbackWidth{ 680.0 };
            constexpr double edgeGap{ 8.0 };

            flyout.FlyoutPresenterStyle(PresenterStyle(CurrentPresenterStyle(flyout), fallbackWidth, maxHeight));

            // Captured at the first opening, so styles given after this call, such as the menu
            // backdrop's, are kept, and each opening adds one style to it rather than a chain.
            auto const basis = std::make_shared<wux::Style>(nullptr);
            auto const weakAnchor = anchor ? winrt::make_weak(anchor) : winrt::weak_ref<wux::FrameworkElement>{};
            auto const placeAnchor = anchor != nullptr;

            flyout.Opening([basis, weakAnchor, placeAnchor, maxHeight](
                winrt::Windows::Foundation::IInspectable const& sender, winrt::Windows::Foundation::IInspectable const&)
            {
                try
                {
                    auto const opening = sender.as<wuxc::Flyout>();

                    if (*basis == nullptr)
                    {
                        *basis = CurrentPresenterStyle(opening);
                    }

                    auto const target = opening.Target();
                    auto const root = target ? target.XamlRoot() : nullptr;
                    THROW_HR_IF(E_NOT_VALID_STATE, root == nullptr);

                    auto const minimum = winrt::unbox_value_or<double>(
                        wux::Application::Current().Resources().TryLookup(winrt::box_value(L"FlyoutThemeMinWidth")), 96.0);
                    auto const width = (std::max)(minimum, UsableWidth(opening, root) - 2 * edgeGap);

                    opening.FlyoutPresenterStyle(PresenterStyle(*basis, width, maxHeight));

                    if (placeAnchor)
                    {
                        if (auto const anchorNow = weakAnchor.get())
                        {
                            OpenTowardWindowMiddle(opening, anchorNow);
                        }
                    }
                }
                CATCH_LOG();
            });
        }

        ColorSection MakeColorSection(
            _In_ winrt::hstring const& checkBoxLabel,
            _In_ winrt::hstring const& pickerName,
            _In_ bool useCustomColor,
            _In_ uint32_t colorArgb)
        {
            ColorSection section{ wuxc::CheckBox{}, MakeColorEditor(colorArgb, pickerName) };

            section.CheckBox.Content(winrt::box_value(checkBoxLabel));
            section.CheckBox.IsChecked(useCustomColor);
            section.Editor.Picker.IsEnabled(useCustomColor);

            return section;
        }

        // One page per color, the window's first, with a row of tabs that shows one at a time.
        wux::UIElement MakeColorTabs(
            _In_ AppearanceColorTabs const& colorTabs,
            _In_ ColorSection const& windowColor)
        {
            wuxc::SelectorBar tabs{};
            wux::Automation::AutomationProperties::SetName(tabs, colorTabs.TabsName);

            wuxc::Grid pageHost{};
            std::vector<wux::UIElement> pages{};

            auto const addPage = [&tabs, &pageHost, &pages](winrt::hstring const& label, ColorSection const& section)
                {
                    wuxc::SelectorBarItem tab{};
                    tab.Text(label);
                    wux::Automation::AutomationProperties::SetName(tab, label);
                    tabs.Items().Append(tab);

                    wuxc::StackPanel page{};
                    page.Spacing(16.0);
                    page.Children().Append(section.CheckBox);
                    page.Children().Append(section.Editor.Root);
                    page.Visibility(pages.empty() ? wux::Visibility::Visible : wux::Visibility::Collapsed);

                    pageHost.Children().Append(page);
                    pages.push_back(page);
                };

            addPage(colorTabs.WindowTabLabel, windowColor);

            for (auto const& choice : colorTabs.Colors)
            {
                auto const section = MakeColorSection(
                    choice.CustomColorCheckBox, choice.ColorPickerName, choice.UseCustomColor, choice.ColorArgb);

                // each control reports both values, so each has to see what the other last set
                auto const state = std::make_shared<AppearanceColorChoice>(choice);

                auto const onCustomColorChanged = [state, picker = section.Editor.Picker](
                    winrt::Windows::Foundation::IInspectable const& sender, wux::RoutedEventArgs const&)
                    {
                        auto const checked = sender.as<wuxc::CheckBox>().IsChecked();

                        state->UseCustomColor = checked != nullptr && checked.Value();
                        picker.IsEnabled(state->UseCustomColor);

                        if (state->Changed)
                        {
                            state->Changed(state->UseCustomColor, state->ColorArgb);
                        }
                    };

                section.CheckBox.Checked(onCustomColorChanged);
                section.CheckBox.Unchecked(onCustomColorChanged);

                section.Editor.Picker.ColorChanged([state](auto&&, wuxc::ColorChangedEventArgs const& args)
                    {
                        state->ColorArgb = ArgbFromColor(args.NewColor());

                        if (state->Changed)
                        {
                            state->Changed(state->UseCustomColor, state->ColorArgb);
                        }
                    });

                addPage(choice.TabLabel, section);
            }

            tabs.SelectedItem(tabs.Items().GetAt(0));

            tabs.SelectionChanged([pages](wuxc::SelectorBar const& sender, wuxc::SelectorBarSelectionChangedEventArgs const&)
                {
                    auto const selectedTab = sender.SelectedItem();
                    uint32_t selected{ 0 };

                    if (selectedTab == nullptr || !sender.Items().IndexOf(selectedTab, selected))
                    {
                        return;
                    }

                    for (size_t i = 0; i < pages.size(); i++)
                    {
                        pages[i].Visibility(i == selected ? wux::Visibility::Visible : wux::Visibility::Collapsed);
                    }
                });

            wuxc::StackPanel host{};
            host.Spacing(8.0);
            host.Children().Append(tabs);
            host.Children().Append(pageHost);

            return host;
        }
    }

    _Use_decl_annotations_
    ColorEditor MakeColorEditor(uint32_t colorArgb, winrt::hstring const& accessibleName, std::function<void(uint32_t)> picked)
    {
        wuxc::Grid root{};
        wuxc::ColorPicker picker{};

        picker.IsAlphaEnabled(false);
        picker.IsColorSliderVisible(true);
        picker.IsColorChannelTextInputVisible(true);
        picker.IsHexInputVisible(true);
        picker.ColorSpectrumShape(wuxc::ColorSpectrumShape::Box);
        picker.Orientation(wuxc::Orientation::Horizontal);
        picker.HorizontalAlignment(wux::HorizontalAlignment::Left);
        picker.Color(ColorFromArgb(0xFF000000u | colorArgb));
        wux::Automation::AutomationProperties::SetName(picker, accessibleName);

        // the stock Horizontal visual state pins the picker to a 312px minimum, ~56px more
        // than it draws, and the value comes from generic.xaml via StaticResource so it
        // cannot be overridden; take the reserved space back here. The eyedropper's row in the
        // text column ends above that space.
        picker.Margin(wux::Thickness{ 0, 0, 0, -56 });

        if (!picked)
        {
            picked = [weak = winrt::make_weak(picker)](uint32_t argb)
            {
                if (auto target = weak.get(); target && target.IsLoaded() && target.IsEnabled()) { target.Color(ColorFromArgb(argb)); }
            };
        }

        auto const dropper = MakeWindowColorEyedropper(std::move(picked));
        dropper.IsEnabled(picker.IsEnabled());

        wuxc::RowDefinition pickerRow{};
        pickerRow.Height(wux::GridLengthHelper::Auto());
        root.RowDefinitions().Append(pickerRow);
        root.HorizontalAlignment(wux::HorizontalAlignment::Left);
        root.Children().Append(picker);

        auto const weakRoot = winrt::make_weak(root);
        auto const weakPicker = winrt::make_weak(picker);
        auto const weakDropper = winrt::make_weak(dropper);

        auto const place = [weakRoot, weakPicker, weakDropper]() noexcept
        {
            try
            {
                auto const target = weakPicker.get();
                auto const host = weakRoot.get();
                auto const button = weakDropper.get();

                if (target && host && button && target.IsLoaded())
                {
                    PlaceEyedropper(host, target, button);
                }
            }
            CATCH_LOG();
        };

        // Keep the button alive before the first load and between template replacements. Its
        // handlers refer back to the picker weakly, so this doesn't keep the editor alive.
        picker.Loaded([weakRoot, dropper](auto const& sender, auto&&) noexcept
        {
            try
            {
                if (auto const host = weakRoot.get())
                {
                    PlaceEyedropper(host, sender.template as<wuxc::ColorPicker>(), dropper);
                }
            }
            CATCH_LOG();
        });

        // A picker that's given a new template while it's loaded drops the old text column, and the
        // eyedropper with it. Put it back once the new template is in.
        dropper.Unloaded([place, weakPicker](auto&&, auto&&) noexcept
        {
            try
            {
                if (auto const target = weakPicker.get(); target && target.IsLoaded())
                {
                    auto const queued = target.DispatcherQueue().TryEnqueue(
                        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [place] { place(); });
                    LOG_HR_IF_MSG(E_ABORT, !queued, "Unable to restore the color eyedropper after its template changed");
                }
            }
            CATCH_LOG();
        });

        picker.IsEnabledChanged([weakDropper](auto const& sender, auto&&) noexcept
        {
            try
            {
                if (auto const button = weakDropper.get())
                {
                    button.IsEnabled(sender.template as<wuxc::Control>().IsEnabled());
                }
            }
            CATCH_LOG();
        });

        return ColorEditor{ root, picker, dropper };
    }

    _Use_decl_annotations_
    void FitColorEditor(wuxc::Flyout const& flyout, wux::FrameworkElement const& anchor) noexcept
    {
        try
        {
            if (flyout != nullptr)
            {
                FitToRoom(flyout, anchor, 0);
            }
        }
        CATCH_LOG();
    }

    _Use_decl_annotations_
    void ShowAppearanceFlyout(
        wux::FrameworkElement const& anchor,
        MidiAppSettings& settings,
        AppearanceStrings const& strings,
        std::function<void()> const& onChanged,
        wux::UIElement const& extraContent,
        wux::UIElement const& topContent,
        AppearanceColorTabs const& colorTabs) noexcept
    {
        try
        {
            if (anchor == nullptr)
            {
                return;
            }

            auto* const settingsPtr = &settings;

            wuxc::StackPanel panel{};
            panel.Spacing(16.0);
            panel.Width(560.0);
            panel.Margin(wux::Thickness{ 4, 0, 16, 0 });

            wuxc::TextBlock title{};
            title.Text(strings.Title);
            title.Style(wux::Application::Current().Resources()
                .Lookup(winrt::box_value(L"SubtitleTextBlockStyle")).as<wux::Style>());
            panel.Children().Append(title);

            if (topContent != nullptr)
            {
                panel.Children().Append(topContent);
            }

            auto themeBox = MakePicker(strings.ThemeLabel,
                { strings.ThemeSystem, strings.ThemeLight, strings.ThemeDark },
                static_cast<int32_t>(settings.Theme()));

            auto backdropBox = MakePicker(strings.BackdropLabel,
                { strings.BackdropSolid, strings.BackdropMica, strings.BackdropAcrylic },
                static_cast<int32_t>(settings.Backdrop()));

            auto windowColor = MakeColorSection(
                strings.CustomColorCheckBox,
                strings.ColorPickerName,
                settings.UseCustomBackgroundColor(),
                settings.BackgroundColorArgb());

            auto const customColor = windowColor.CheckBox;
            auto const picker = windowColor.Editor.Picker;

            themeBox.SelectionChanged([settingsPtr, onChanged](auto const& sender, auto&&)
                {
                    auto const index = sender.template as<wuxc::ComboBox>().SelectedIndex();

                    if (index >= 0)
                    {
                        settingsPtr->Theme(static_cast<AppTheme>(index));
                        onChanged();
                    }
                });

            backdropBox.SelectionChanged([settingsPtr, onChanged](auto const& sender, auto&&)
                {
                    auto const index = sender.template as<wuxc::ComboBox>().SelectedIndex();

                    if (index >= 0)
                    {
                        settingsPtr->Backdrop(static_cast<WindowBackdrop>(index));
                        onChanged();
                    }
                });

            auto const onCustomColorChanged = [settingsPtr, picker, onChanged](auto const& sender, auto&&)
                {
                    auto const checked = sender.template as<wuxc::CheckBox>().IsChecked();
                    auto const isOn = checked != nullptr && checked.Value();

                    settingsPtr->UseCustomBackgroundColor(isOn);
                    picker.IsEnabled(isOn);
                    onChanged();
                };

            customColor.Checked(onCustomColorChanged);
            customColor.Unchecked(onCustomColorChanged);

            picker.ColorChanged([settingsPtr, onChanged](auto&&, wuxc::ColorChangedEventArgs const& args)
                {
                    settingsPtr->BackgroundColorArgb(ArgbFromColor(args.NewColor()));
                    onChanged();
                });

            panel.Children().Append(themeBox);
            panel.Children().Append(backdropBox);

            if (colorTabs.Colors.empty())
            {
                panel.Children().Append(customColor);
                panel.Children().Append(windowColor.Editor.Root);
            }
            else
            {
                panel.Children().Append(MakeColorTabs(colorTabs, windowColor));
            }

            // safe to follow the picker: its negative bottom margin only gives back space the
            // picker measures but never draws in
            if (extraContent != nullptr)
            {
                panel.Children().Append(extraContent);
            }

            wuxc::ScrollViewer scroller{};
            scroller.HorizontalScrollMode(wuxc::ScrollMode::Auto);
            scroller.HorizontalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            scroller.VerticalScrollBarVisibility(wuxc::ScrollBarVisibility::Auto);
            scroller.MaxHeight(640.0);
            scroller.Content(panel);

            wuxc::Flyout flyout{};
            flyout.Content(scroller);
            flyout.Placement(wuxc::Primitives::FlyoutPlacementMode::TopEdgeAlignedLeft);

            // As wide as the window or screen allows, so a narrow window scrolls it rather than cutting it off.
            FitToRoom(flyout, nullptr, 760.0);

            // In a tool whose pop-ups take the menus' backdrop, this one does too. That makes it a
            // window of its own, which isn't kept inside the tool's window, so it opens toward the
            // middle of the window rather than off its edge.
            if (MenuBackdropsInUse())
            {
                UseMenuBackdrop(flyout);
                OpenTowardWindowMiddle(flyout, anchor);
            }

            flyout.ShowAt(anchor);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }
}
