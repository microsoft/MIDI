// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include "CommandPaletteView.h"
#include "ShortcutsParts.h"
#include "ShortcutsText.h"

#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>

#include <utility>

namespace commandkit::ui
{
    namespace
    {
        namespace input = ::winrt::Microsoft::UI::Xaml::Input;
        using ::winrt::Windows::System::VirtualKey;

        // How far Page Up and Page Down move through the list.
        constexpr int PageStep = 8;

        struct PaletteState
        {
            CommandPaletteHost host{};
            controls::Flyout flyout{ nullptr };
            controls::TextBox search{ nullptr };
            controls::ListView list{ nullptr };
            controls::TextBlock status{ nullptr };
            std::vector<commandkit::PaletteEntry> entries{};
            std::wstring chosen{};
        };

        void SetStatus(_Inout_ PaletteState& state, _In_ std::wstring const& message)
        {
            state.status.Text(message);
            state.status.Visibility(message.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }

        xaml::UIElement ItemContent(_In_ commandkit::PaletteEntry const& entry)
        {
            controls::Grid grid{};
            controls::ColumnDefinition nameColumn{};
            nameColumn.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            controls::ColumnDefinition keysColumn{};
            keysColumn.Width(xaml::GridLengthHelper::Auto());
            grid.ColumnDefinitions().Append(nameColumn);
            grid.ColumnDefinitions().Append(keysColumn);
            grid.ColumnSpacing(12);

            controls::StackPanel names{};
            names.Children().Append(parts::Text(entry.name));
            if (!entry.group.empty())
            {
                names.Children().Append(parts::Text(entry.group, L"ShortcutsFaintText"));
            }
            grid.Children().Append(names);

            if (!entry.keys.empty())
            {
                auto const keys = parts::Text(entry.keys, L"ShortcutsSubtleText");
                controls::Grid::SetColumn(keys, 1);
                grid.Children().Append(keys);
            }

            // Dimmed, not disabled: it can still be chosen, to find out why it can't run.
            if (!entry.whyNot.empty())
            {
                grid.Opacity(0.55);
            }
            return grid;
        }

        // What a screen reader says for an item: its name, group and keys.
        std::wstring ItemName(_In_ commandkit::PaletteEntry const& entry)
        {
            auto name = entry.name;
            for (auto const& part : { entry.group, entry.keys })
            {
                if (!part.empty())
                {
                    name = text::Format(L"PaletteItemPart", { name, part });
                }
            }
            return name;
        }

        void Fill(_In_ std::shared_ptr<PaletteState> const& state)
        {
            state->entries = state->host.find(std::wstring_view{ state->search.Text() });
            auto items = state->list.Items();
            items.Clear();
            for (auto const& entry : state->entries)
            {
                controls::ListViewItem item{};
                item.Content(ItemContent(entry));
                automation::AutomationProperties::SetName(item, ItemName(entry));
                automation::AutomationProperties::SetHelpText(item, entry.whyNot);
                parts::SetAutomationId(item, parts::AutomationId(L"CommandPaletteItem", { entry.id }));
                items.Append(item);
            }
            if (!state->entries.empty())
            {
                state->list.SelectedIndex(0);
            }
            SetStatus(*state, state->entries.empty() ? text::Get(L"PaletteNothing") : std::wstring{});
        }

        void Move(_Inout_ PaletteState& state, _In_ int by)
        {
            auto const count = static_cast<int>(state.entries.size());
            if (count == 0)
            {
                return;
            }
            auto const next = std::clamp(state.list.SelectedIndex() + by, 0, count - 1);
            state.list.SelectedIndex(next);
            state.list.ScrollIntoView(state.list.Items().GetAt(static_cast<uint32_t>(next)));
        }

        void Choose(_Inout_ PaletteState& state, _In_ int index)
        {
            if (index < 0 || index >= static_cast<int>(state.entries.size()))
            {
                return;
            }
            auto const& entry = state.entries[static_cast<size_t>(index)];
            if (!entry.whyNot.empty())
            {
                SetStatus(state, entry.whyNot);
                parts::Announce(state.status, entry.whyNot);
                return;
            }
            state.chosen = entry.id;
            state.flyout.Hide();
        }

        int IndexOfClicked(_In_ PaletteState const& state, _In_ foundation::IInspectable const& clicked)
        {
            auto const items = state.list.Items();
            uint32_t index{};
            if (items.IndexOf(clicked, index))
            {
                return static_cast<int>(index);
            }

            // A ListViewItem put straight into Items is its own container, and ItemClick reports its
            // Content rather than the item, so this is the match the palette's items get.
            for (uint32_t i = 0; i < items.Size(); ++i)
            {
                if (auto const item = items.GetAt(i).try_as<controls::ListViewItem>(); item && item.Content() == clicked)
                {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

        // The flyout's handlers hold the state, and the state holds the flyout. Letting go of the
        // controls and the app's callbacks here ends that loop.
        void Release(_Inout_ PaletteState& state) noexcept
        {
            state.host.find = nullptr;
            state.host.run = nullptr;
            state.entries.clear();
            state.chosen.clear();
            state.flyout = nullptr;
            state.search = nullptr;
            state.list = nullptr;
            state.status = nullptr;
        }
    }

    _Use_decl_annotations_
    bool ShowCommandPalette(xaml::FrameworkElement const& anchor, CommandPaletteHost host)
    {
        if (!anchor || !host.find || !host.run || !anchor.XamlRoot())
        {
            return false;
        }

        auto const state = std::make_shared<PaletteState>();
        try
        {
            parts::InstallResources();
            state->host = std::move(host);

            controls::TextBox search{};
            search.PlaceholderText(text::Get(L"PalettePlaceholder"));
            automation::AutomationProperties::SetName(search, text::Get(L"PaletteSearchName"));
            parts::SetAutomationId(search, parts::AutomationId(L"CommandPaletteSearch"));

            controls::ListView list{};
            list.SelectionMode(controls::ListViewSelectionMode::Single);
            list.IsItemClickEnabled(true);
            list.MaxHeight(360);
            automation::AutomationProperties::SetName(list, text::Get(L"PaletteListName"));
            parts::SetAutomationId(list, parts::AutomationId(L"CommandPaletteList"));

            controls::TextBlock status{};
            status.TextWrapping(xaml::TextWrapping::Wrap);
            status.Visibility(xaml::Visibility::Collapsed);
            parts::SetAutomationId(status, parts::AutomationId(L"CommandPaletteStatus"));

            controls::StackPanel panel{};
            panel.Width(420);
            panel.Spacing(8);
            panel.Children().Append(search);
            panel.Children().Append(list);
            panel.Children().Append(status);
            automation::AutomationProperties::SetName(panel, text::Get(L"PaletteName"));
            parts::SetAutomationId(panel, parts::AutomationId(L"CommandPalette"));

            controls::Flyout flyout{};
            flyout.Content(panel);

            state->flyout = flyout;
            state->search = search;
            state->list = list;
            state->status = status;

            search.TextChanged([state](auto&&, auto&&)
            {
                try
                {
                    if (state->list) { Fill(state); }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            search.PreviewKeyDown([state](auto&&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    if (!state->list) { return; }
                    switch (args.Key())
                    {
                    case VirtualKey::Down: Move(*state, 1); break;
                    case VirtualKey::Up: Move(*state, -1); break;
                    case VirtualKey::PageDown: Move(*state, PageStep); break;
                    case VirtualKey::PageUp: Move(*state, -PageStep); break;
                    case VirtualKey::Enter: Choose(*state, state->list.SelectedIndex()); break;
                    default: return;
                    }
                    args.Handled(true);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            list.ItemClick([state](auto&&, controls::ItemClickEventArgs const& args)
            {
                try
                {
                    if (state->list) { Choose(*state, IndexOfClicked(*state, args.ClickedItem())); }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            flyout.Opened([state](auto&&, auto&&)
            {
                try
                {
                    if (state->search) { state->search.Focus(xaml::FocusState::Programmatic); }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            flyout.Closed([state](auto&&, auto&&)
            {
                try
                {
                    auto const chosen = std::exchange(state->chosen, std::wstring{});
                    auto const run = std::move(state->host.run);
                    Release(*state);
                    if (!chosen.empty() && run) { run(chosen); }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            Fill(state);

            primitives::FlyoutShowOptions options{};
            options.Placement(primitives::FlyoutPlacementMode::Bottom);
            options.Position(foundation::Point{ static_cast<float>(anchor.ActualWidth() / 2), 40.0f });
            flyout.ShowAt(anchor, options);
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            Release(*state);
            return false;
        }
    }
}
