// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The keyboard: the manager's commands (registered in the app's command registry), the pane
// menu, moving a pane with the keyboard, and the Ctrl+Tab switcher. Every one of them says
// what it's doing to screen readers.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockTrace.h"
#include "DockControls.h"
#include "DockState.h"
#include "GuideOverlay.h"
#include "HostWindow.h"
#include "AppearanceKeys.h"

#include "CommandRegistry.h"
#include "Shortcuts.h"

using winrt::Windows::System::VirtualKey;

namespace docking::ui
{
    namespace
    {
        bool KeyIsDown(_In_ int vk)
        {
            return (GetKeyState(vk) & 0x8000) != 0;
        }

        std::wstring Capitalized(_In_ std::wstring text)
        {
            if (!text.empty())
            {
                text[0] = static_cast<wchar_t>(towupper(text[0]));
            }

            return text;
        }

        std::wstring MonitorLabel(_In_opt_ HWND hwnd)
        {
            if (!hwnd)
            {
                return {};
            }

            auto monitors = EnumerateMonitors();
            RECT r{};
            GetWindowRect(hwnd, &r);
            int index = MonitorFor(Rect{ r.left, r.top, r.right - r.left, r.bottom - r.top }, monitors);
            return index >= 0 ? text::Format(L"MonitorNumber", { std::to_wstring(index + 1) }) : L"";
        }

        std::wstring WithPinned(_In_ std::wstring const& name, _In_ bool pinned)
        {
            return pinned ? text::Format(L"SpokenPinned", { name }) : name;
        }
    }

    _Use_decl_annotations_
    bool DockManager::OnPreviewKey(WindowId window, VirtualKey key, bool down)
    {
        auto vk = static_cast<uint16_t>(key);
        bool shift = KeyIsDown(VK_SHIFT);
        auto modifiers = static_cast<uint8_t>((KeyIsDown(VK_CONTROL) ? commandkit::Ctrl : 0) | (KeyIsDown(VK_MENU) ? commandkit::Alt : 0) |
            (shift ? commandkit::Shift : 0) | ((KeyIsDown(VK_LWIN) || KeyIsDown(VK_RWIN)) ? commandkit::Win : 0));
        ShortcutKeyEvent event{ window, vk, modifiers, down };

        if (m_shortcutRouting.ReleaseToControl(event))
        {
            return false;
        }

        if (m_switcher)
        {
            if (!down)
            {
                if (key == VirtualKey::Control)
                {
                    FinishSwitcher(true);
                    return true;
                }

                return false;
            }

            auto& s = *m_switcher;
            auto selectable = [&](int i) { return i >= 0 && i < static_cast<int>(s.items.size()) && !s.items[static_cast<size_t>(i)].heading; };
            auto step = [&](int from, int delta)
            {
                int n = static_cast<int>(s.items.size());

                for (int k = 1; k <= n; k++)
                {
                    int i = ((from + delta * k) % n + n) % n;

                    if (selectable(i))
                    {
                        return i;
                    }
                }

                return from;
            };

            switch (key)
            {
            case VirtualKey::Tab:
                s.index = step(s.index, shift ? -1 : 1);
                break;
            case VirtualKey::Down:
                s.index = step(s.index, 1);
                break;
            case VirtualKey::Up:
                s.index = step(s.index, -1);
                break;
            case VirtualKey::Left:
            case VirtualKey::Right:
            {
                int column = s.items[static_cast<size_t>(s.index)].column == 0 ? 1 : 0;

                for (size_t i = 0; i < s.items.size(); i++)
                {
                    if (s.items[i].column == column && !s.items[i].heading)
                    {
                        s.index = static_cast<int>(i);
                        break;
                    }
                }

                break;
            }
            case VirtualKey::Enter:
                FinishSwitcher(true);
                return true;
            case VirtualKey::Escape:
                FinishSwitcher(false);
                return true;
            default:
                return !commandkit::IsModifierKey(vk);
            }

            UpdateSwitcher();
            return true;
        }

        if (m_keyMove)
        {
            if (!down)
            {
                return !commandkit::IsModifierKey(vk);
            }

            auto& k = *m_keyMove;

            switch (key)
            {
            case VirtualKey::Tab:
            {
                size_t n = k.targets.size();
                k.index = shift ? (k.index + n - 1) % n : (k.index + 1) % n;
                k.side = k.targets[k.index].group == NoNode ? Side::Bottom : k.side;
                break;
            }
            case VirtualKey::Left:
                k.side = Side::Left;
                break;
            case VirtualKey::Right:
                k.side = Side::Right;
                break;
            case VirtualKey::Up:
                k.side = Side::Top;
                break;
            case VirtualKey::Down:
                k.side = Side::Bottom;
                break;
            case VirtualKey::Space:
                if (k.targets[k.index].group != NoNode)
                {
                    k.side = Side::Center;
                }

                break;
            case VirtualKey::Enter:
                FinishKeyboardMove(true);
                return true;
            case VirtualKey::Escape:
                FinishKeyboardMove(false);
                return true;
            default:
                return !commandkit::IsModifierKey(vk);
            }

            UpdateKeyboardMove();
            return true;
        }

        // A torn-off window following the pointer: Esc puts it back on the next drag tick.
        if (down && key == VirtualKey::Escape && m_drag && m_drag->polled)
        {
            m_drag->escapePressed = true;
            return true;
        }

        // Esc slides a slid-out pane away, and focus goes back where it was. Who else gets Esc, and
        // in what order (a filled window comes after everything else): WhoGetsEscape.
        if (down && key == VirtualKey::Escape && WhoGetsEscape(EscapeStateFor(window)) == EscapeOwner::SlideOut)
        {
            HideSlideOut(true);
            return true;
        }

        if (m_options.routeShortcut)
        {
            if (key == VirtualKey::Escape)
            {
                event.escapeOwner = WhoGetsEscape(EscapeStateFor(window));
            }

            auto route = ShortcutRoute::FocusedControl;
            Guarded(L"application shortcut routing", [&] { auto calling = CallingApp(); route = m_shortcutRouting.Route(event, m_options.routeShortcut); });
            if (route != ShortcutRoute::Registry)
            {
                return route == ShortcutRoute::Handled;
            }
        }

        if (!down || !m_options.commands || commandkit::IsModifierKey(vk))
        {
            return false;
        }

        commandkit::KeyChord chord;
        chord.key = vk;
        chord.modifiers = modifiers;

        std::vector<std::wstring> scopes;

        if (!m_focusedPane.empty())
        {
            scopes.push_back(L"pane:" + m_focusedPane);
        }

        if (auto w = m_layout.Window(window); w && !FilledPane(*w).empty())
        {
            scopes.push_back(FillScope);
        }

        // A command that handles another key nests; the outer window comes back when it returns.
        WindowId const outerKeyWindow = m_keyWindow;
        m_keyWindow = window;
        auto restoreKeyWindow = wil::scope_exit([this, outerKeyWindow] { m_keyWindow = outerKeyWindow; });
        auto calling = CallingApp();
        auto result = m_options.commands->HandleKey(chord, scopes);
        restoreKeyWindow.reset();
        bool handled = result != commandkit::KeyResult::NotHandled;

        if (handled && (chord.modifiers & commandkit::Alt))
        {
            m_swallowSysChar = true;
        }

        return handled;
    }

    // -------------------------------------------------------------------- pane menu

    _Use_decl_annotations_
    void DockManager::ShowPaneMenu(PaneId const& pane, bool wholeGroup, xaml::UIElement const& clicked, std::optional<foundation::Point> const& at)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return;
        }

        auto host = Host(place->window);

        if (!host)
        {
            return;
        }

        NodeId group = place->group;
        WindowId window = place->window;
        bool collapsed = place->collapsed;
        GroupView* view = host->groups.contains(group) ? host->groups[group].get() : nullptr;
        DockTab* edgeTab = nullptr;

        for (auto const& [edge, strip] : host->edgeStrips)
        {
            for (auto const& tab : strip->tabs)
            {
                if (tab->pane == pane)
                {
                    edgeTab = tab.get();
                }
            }
        }

        if (!view && !edgeTab)
        {
            return;
        }

        auto node = m_layout.FindNode(group);
        controls::MenuFlyout menu;

        // Every item is for this opening of the pane: nothing once it's retired, or closed and
        // opened again, while the menu is open.
        auto opening = OpeningOf(pane);

        auto item = [&](std::wstring text, wchar_t const* glyph, std::function<void()> run, std::wstring keys = {})
        {
            controls::MenuFlyoutItem i;
            i.Text(text);

            if (glyph)
            {
                i.Icon(MakeIcon(glyph, 14));
            }

            if (!keys.empty())
            {
                i.KeyboardAcceleratorTextOverride(keys);
            }

            i.Click([run, opening](auto&&, auto&&)
                {
                    if (opening.Unchanged())
                    {
                        run();
                    }
                });
            return i;
        };

        auto canDock = [&](NodeId target, Side side)
        {
            Layout copy = m_layout;
            return wholeGroup ? copy.DockGroup(group, target, side) : copy.Dock(pane, target, side);
        };

        auto canEdge = [&](WindowId target, Side side)
        {
            Layout copy = m_layout;
            return wholeGroup ? copy.DockGroupToEdge(group, target, side) : copy.DockToEdge(pane, target, side);
        };

        std::wstring what = wholeGroup ? GroupName(group) : PaneTitle(pane);

        // Menu choices run the same commands keys and scripts do, so each is one line in the
        // history (with the Menu source) and a macro can repeat it.
        std::wstring paneArg = PaneArg(pane);
        auto floatIt = [this, pane, group, wholeGroup, paneArg]
        {
            RunCommand(wholeGroup ? L"window.floatGroup" : L"window.float", { { L"Pane", paneArg } }, [=, this] { wholeGroup ? FloatGroup(group) : FloatPane(pane); });
        };
        menu.Items().Append(item(wholeGroup ? text::Get(L"MenuFloatGroup") : text::Get(L"MenuFloat"), L"\uE8A7", floatIt));

        controls::MenuFlyoutSubItem dock;
        dock.Text(text::Get(L"MenuDock"));
        dock.Icon(MakeIcon(L"\uE90C", 14));
        Side sides[] = { Side::Center, Side::Left, Side::Right, Side::Top, Side::Bottom };
        std::wstring const sideNames[] = { text::Get(L"MenuDockAsATab"), text::Get(L"MenuDockLeft"), text::Get(L"MenuDockRight"), text::Get(L"MenuDockAbove"), text::Get(L"MenuDockBelow") };

        for (auto const& w : m_layout.Windows())
        {
            // A window one pane fills takes nothing until its other panes are back.
            if (!w->filled.empty())
            {
                continue;
            }

            controls::MenuFlyoutSubItem windowItem;
            windowItem.Text(w->isMain ? text::Get(L"MainWindowName") : WindowName(w->id));

            for (auto g : m_layout.Groups(w->id))
            {
                controls::MenuFlyoutSubItem groupItem;
                groupItem.Text(GroupName(g->id));
                NodeId target = g->id;

                for (size_t i = 0; i < 5; i++)
                {
                    if (canDock(target, sides[i]))
                    {
                        Side side = sides[i];
                        std::wstring targetArg = g->ActivePane() ? PaneArg(*g->ActivePane()) : std::wstring{};
                        std::wstring sideArg = side == Side::Center ? L"Tab" : side == Side::Left ? L"Left" : side == Side::Right ? L"Right" : side == Side::Top ? L"Above" : L"Below";
                        groupItem.Items().Append(item(sideNames[i], nullptr, [this, pane, group, wholeGroup, target, side, paneArg, targetArg, sideArg]
                            {
                                RunCommand(wholeGroup ? L"window.dockGroup" : L"window.dock", { { L"Pane", paneArg }, { L"Target", targetArg }, { L"Side", sideArg } },
                                    [=, this] { wholeGroup ? DockGroup(group, target, side) : DockPane(pane, target, side); });
                            }));
                    }
                }

                if (groupItem.Items().Size() > 0)
                {
                    windowItem.Items().Append(groupItem);
                }
            }

            controls::MenuFlyoutSubItem edgeItem;
            edgeItem.Text(text::Get(L"MenuWindowEdge"));
            Side edges[] = { Side::Left, Side::Right, Side::Top, Side::Bottom };
            wchar_t const* edgeNames[] = { L"Left", L"Right", L"Top", L"Bottom" };
            WindowId targetWindow = w->id;

            for (size_t i = 0; i < 4; i++)
            {
                if (canEdge(targetWindow, edges[i]))
                {
                    Side side = edges[i];
                    std::wstring windowArg = WindowArg(targetWindow);
                    std::wstring edgeArg = edgeNames[i];
                    edgeItem.Items().Append(item(EdgeText(side), nullptr, [this, pane, group, wholeGroup, targetWindow, side, paneArg, windowArg, edgeArg]
                        {
                            RunCommand(wholeGroup ? L"window.dockGroupToEdge" : L"window.dockToEdge", { { L"Pane", paneArg }, { L"Window", windowArg }, { L"Edge", edgeArg } },
                                [=, this] { wholeGroup ? DockGroupToEdge(group, targetWindow, side) : DockPaneToEdge(pane, targetWindow, side); });
                        }));
                }
            }

            if (edgeItem.Items().Size() > 0)
            {
                windowItem.Items().Append(edgeItem);
            }

            if (windowItem.Items().Size() > 0)
            {
                dock.Items().Append(windowItem);
            }
        }

        dock.Items().Append(controls::MenuFlyoutSeparator());
        dock.Items().Append(item(text::Get(L"MenuNewWindow"), L"\uE737", floatIt));
        menu.Items().Append(dock);

        if (!collapsed)
        {
            menu.Items().Append(item(text::Get(L"MenuMoveWithKeyboard"), L"\uE765", [this, pane, wholeGroup] { StartKeyboardMove(pane, wholeGroup); }));
        }

        // Collapse the whole group to an edge of its window (or, collapsed, to another edge).
        {
            auto current = m_layout.Collapsed(group);
            auto canCollapse = [&](Side side)
            {
                if (current)
                {
                    return current->edge != side;
                }

                Layout copy = m_layout;
                return copy.Collapse(group, side);
            };

            controls::MenuFlyoutSubItem collapse;
            collapse.Text(collapsed ? text::Get(L"MenuMoveToEdge") : text::Get(L"MenuCollapseToEdge"));
            collapse.Icon(MakeIcon(L"\uED1A", 14));

            if (!collapsed && canCollapse(Side::Left))
            {
                Side nearest = m_layout.NearestEdge(group);
                collapse.Items().Append(item(text::Format(L"MenuNearestEdge", { EdgeText(nearest) }), nullptr, [this, group, paneArg]
                    {
                        RunCommand(L"window.collapseGroup", { { L"Pane", paneArg }, { L"Edge", L"Nearest" } }, [=, this] { CollapseGroup(group); });
                    }));
            }

            for (Side side : { Side::Left, Side::Right, Side::Top, Side::Bottom })
            {
                if (canCollapse(side))
                {
                    std::wstring edgeArg = EdgeName(side);
                    collapse.Items().Append(item(EdgeText(side), nullptr, [this, group, side, paneArg, edgeArg]
                        {
                            RunCommand(L"window.collapseGroup", { { L"Pane", paneArg }, { L"Edge", edgeArg } }, [=, this] { CollapseGroup(group, side); });
                        }));
                }
            }

            if (collapse.Items().Size() > 0)
            {
                menu.Items().Append(collapse);
            }

            if (collapsed)
            {
                menu.Items().Append(item(text::Get(L"MenuDockBack"), L"\uE718", [this, group, paneArg]
                    {
                        RunCommand(L"window.expandGroup", { { L"Pane", paneArg } }, [=, this] { ExpandGroup(group); });
                    }));
            }
        }

        if (!m_layout.Window(window)->isMain)
        {
            menu.Items().Append(item(text::Get(L"MenuRenameWindow"), L"\uE8AC", [this, window] { AskToRenameWindow(window); }));
        }

        controls::ToggleMenuFlyoutItem lockItem;
        lockItem.Text(text::Get(L"MenuLockDragging"));
        lockItem.IsChecked(m_locked);
        lockItem.Click([this](auto&&, auto&&)
            {
                bool on = !m_locked;
                RunCommand(L"window.lockDragging", { { L"On", on ? L"Yes" : L"No" } }, [=, this] { SetDraggingLocked(on); });
            });
        menu.Items().Append(lockItem);

        controls::ToggleMenuFlyoutItem pin;
        pin.Text(text::Get(L"MenuPinOnTop"));
        pin.IsChecked(m_layout.Window(window)->pinned);
        bool pinned = m_layout.Window(window)->pinned;
        std::wstring windowArgForPin = WindowArg(window);
        pin.Click([this, window, pinned, windowArgForPin](auto&&, auto&&)
            {
                RunCommand(L"window.pin", { { L"Window", windowArgForPin }, { L"On", pinned ? L"No" : L"Yes" } }, [=, this] { TogglePinned(window); });
            });
        menu.Items().Append(pin);

        bool filled = !FilledPane(*m_layout.Window(window)).empty();

        if (!collapsed || filled)
        {
            menu.Items().Append(item(filled ? text::Get(L"MenuRestoreLayout") : text::Get(L"MenuFillWindow"), filled ? L"\uE73F" : L"\uE740", [this, pane, paneArg, filled]
                {
                    RunCommand(L"window.fill", { { L"Pane", paneArg }, { L"On", filled ? L"No" : L"Yes" } }, [=, this] { ToggleFill(pane); });
                }, L"Shift+Alt+Enter"));
        }

        menu.Items().Append(controls::MenuFlyoutSeparator());

        auto spec = Pane(pane);

        if (!wholeGroup && (!spec || spec->canClose))
        {
            menu.Items().Append(item(text::Get(L"MenuClose"), L"\uE8BB", [this, pane, paneArg]
                {
                    RunCommand(L"window.closePane", { { L"Pane", paneArg } }, [=, this] { CloseAfterAsking({ pane }, [=, this] { ClosePane(pane); }); });
                }, L"Ctrl+F4"));
        }

        if (node->panes.size() > 1 && !wholeGroup)
        {
            menu.Items().Append(item(text::Get(L"MenuCloseOtherTabs"), nullptr, [this, pane, others = node->panes] { auto rest = others; std::erase(rest, pane); CloseAfterAsking(rest, [this, pane] { CloseOtherTabs(pane); }); }));
        }

        if (wholeGroup)
        {
            menu.Items().Append(item(text::Get(L"MenuCloseGroup"), L"\uE8BB", [this, group, paneArg]
                {
                    RunCommand(L"window.closeGroup", { { L"Pane", paneArg } }, [=, this] { if (auto n = m_layout.FindNode(group); n && n->isGroup) { CloseAfterAsking(n->panes, [=, this] { CloseGroup(group); }); } });
                }));
            menu.Items().Append(controls::MenuFlyoutSeparator());

            for (auto const& p : node->panes)
            {
                menu.Items().Append(item(text::Format(L"MenuShowPane", { PaneTitle(p) }), nullptr, [this, p] { FocusPane(p); }));
            }
        }

        automation::AutomationProperties::SetName(menu, text::Format(L"MenuFor", { what }));

        // A right-click opens the menu where the pointer is.
        if (clicked && at)
        {
            primitives::FlyoutShowOptions options;
            options.Position(*at);
            menu.ShowAt(clicked, options);
            return;
        }

        xaml::FrameworkElement anchor = !view ? edgeTab->get_strong().as<xaml::FrameworkElement>() :
            wholeGroup ? view->menu.as<xaml::FrameworkElement>() : view->strip->tabs[place->index].as<xaml::FrameworkElement>();

        // While a single-tab group fills its window, its tab row is hidden and its menu button is in
        // the title bar.
        if (filled && node->panes.size() == 1)
        {
            anchor = host->PaneMenuButton();
        }
        else if (view && view->header.Visibility() == xaml::Visibility::Collapsed)
        {
            // A headerless pane: the menu opens at the pane itself.
            anchor = view->root;
        }
        menu.ShowAt(anchor);
    }

    // -------------------------------------------------------------------- keyboard move

    _Use_decl_annotations_
    void DockManager::StartKeyboardMove(PaneId const& pane, bool wholeGroup)
    {
        auto place = m_layout.Find(pane);

        if (!place)
        {
            return;
        }

        FinishKeyboardMove(false);
        auto state = std::make_unique<KeyboardMoveState>();
        state->pane = pane;
        state->group = place->group;
        state->wholeGroup = wholeGroup;
        state->sourceWindow = place->window;

        std::vector<WindowId> order{ place->window };

        for (auto const& w : m_layout.Windows())
        {
            if (w->id != place->window)
            {
                order.push_back(w->id);
            }
        }

        Side all[] = { Side::Bottom, Side::Right, Side::Center, Side::Left, Side::Top };

        for (auto window : order)
        {
            if (!m_layout.Window(window)->filled.empty())
            {
                continue;
            }

            for (auto g : m_layout.Groups(window))
            {
                for (auto side : all)
                {
                    Layout copy = m_layout;

                    if (wholeGroup ? copy.DockGroup(place->group, g->id, side) : copy.Dock(pane, g->id, side))
                    {
                        state->targets.push_back(MoveTarget{ window, g->id });
                        break;
                    }
                }
            }

            for (auto side : { Side::Bottom, Side::Right, Side::Left, Side::Top })
            {
                Layout copy = m_layout;

                if (wholeGroup ? copy.DockGroupToEdge(place->group, window, side) : copy.DockToEdge(pane, window, side))
                {
                    state->targets.push_back(MoveTarget{ window, NoNode });
                    break;
                }
            }
        }

        if (state->targets.empty())
        {
            Announce(text::Format(L"NowhereToMove", { PaneTitle(pane) }));
            return;
        }

        for (size_t i = 0; i < state->targets.size(); i++)
        {
            if (state->targets[i].group != place->group)
            {
                state->index = i;
                break;
            }
        }

        auto host = Host(place->window);
        state->banner = controls::Border();
        state->banner.Style(DockStyle(L"DockPanel"));
        state->banner.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        state->banner.VerticalAlignment(xaml::VerticalAlignment::Top);
        state->banner.Margin(xaml::ThicknessHelper::FromLengths(0, 72, 0, 0));
        state->banner.IsHitTestVisible(false);
        controls::StackPanel row;
        row.Orientation(controls::Orientation::Horizontal);
        row.Spacing(12);
        auto icon = MakeIcon(L"\uE765", 16);
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.Children().Append(icon);
        controls::StackPanel words;
        state->bannerMain = controls::TextBlock();
        state->bannerMain.Style(DockStyle(L"DockTitleText"));
        state->bannerMain.FontSize(winrt::unbox_value_or<double>(FindAppResource(keys::MenuFontSize), 12) + 1);
        controls::TextBlock keys;
        keys.Style(DockStyle(L"DockSubtleText"));
        keys.Text(text::Get(L"KeyboardMoveKeys"));
        words.Children().Append(state->bannerMain);
        words.Children().Append(keys);
        row.Children().Append(words);
        state->banner.Child(row);
        host->Layer().Children().Append(state->banner);

        // Held until FinishKeyboardMove has done the move.
        state->busy = HoldWork();
        m_keyMove = std::move(state);
        UpdateKeyboardMove();
    }

    void DockManager::UpdateKeyboardMove()
    {
        if (!m_keyMove)
        {
            return;
        }

        auto& k = *m_keyMove;
        auto target = k.targets[k.index];
        auto host = Host(target.window);

        if (!host)
        {
            return;
        }

        auto valid = [&](Side side)
        {
            Layout copy = m_layout;

            if (target.group != NoNode)
            {
                return k.wholeGroup ? copy.DockGroup(k.group, target.group, side) : copy.Dock(k.pane, target.group, side);
            }

            return side != Side::Center && (k.wholeGroup ? copy.DockGroupToEdge(k.group, target.window, side) : copy.DockToEdge(k.pane, target.window, side));
        };

        if (!valid(k.side))
        {
            for (auto side : { Side::Bottom, Side::Right, Side::Center, Side::Left, Side::Top })
            {
                if (valid(side))
                {
                    k.side = side;
                    break;
                }
            }
        }

        RECT r{};
        GetWindowRect(host->Hwnd(), &r);
        OverlayScene scene;
        scene.area = Rect{ r.left, r.top, r.right - r.left, r.bottom - r.top };
        scene.scale = host->Scale();
        std::wstring where;

        if (target.group != NoNode && host->groups.contains(target.group))
        {
            Rect g = host->ScreenRect(host->groups[target.group]->root);
            scene.groupGuides = GroupGuides(g, scene.scale);
            scene.diamond = DiamondBounds(g, scene.scale);

            for (auto const& guide : scene.groupGuides)
            {
                if (guide.side == k.side)
                {
                    scene.hot = guide;
                    scene.keyboardFocus = guide;
                }
            }

            scene.preview = PreviewRect(g, k.side, PreviewFraction(GuideKind::Group));
            where = WhereBeside(k.side, GroupName(target.group), WindowName(target.window));
        }
        else
        {
            Rect area = host->ScreenRect(host->DockArea());
            scene.edgeGuides = EdgeGuides(area, scene.scale);

            for (auto const& guide : scene.edgeGuides)
            {
                if (guide.side == k.side)
                {
                    scene.hot = guide;
                    scene.keyboardFocus = guide;
                }
            }

            auto w = m_layout.Window(target.window);
            scene.preview = (w && w->root) ? PreviewRect(area, k.side, PreviewFraction(GuideKind::Edge)) : area;
            where = WhereAlongEdge(k.side, WindowName(target.window));
        }

        bool dark = host->Root().as<xaml::FrameworkElement>().ActualTheme() == xaml::ElementTheme::Dark;
        m_overlay->Show(scene, CurrentGuideColors(dark));
        std::wstring what = k.wholeGroup ? GroupName(k.group) : PaneTitle(k.pane);
        k.bannerMain.Text(text::Format(L"KeyboardMoveBanner", { what, where }));
        Announce(text::Format(L"KeyboardMoveWhere", { Capitalized(where) }));
    }

    _Use_decl_annotations_
    void DockManager::FinishKeyboardMove(bool commit)
    {
        if (!m_keyMove)
        {
            return;
        }

        auto k = std::move(m_keyMove);
        m_overlay->Hide();

        if (auto host = Host(k->sourceWindow))
        {
            uint32_t index = 0;

            if (host->Layer().Children().IndexOf(k->banner, index))
            {
                host->Layer().Children().RemoveAt(index);
            }
        }

        if (!commit)
        {
            Announce(text::Get(L"MoveCanceled"));
            FocusPane(k->pane);
            return;
        }

        auto target = k->targets[k->index];

        // Through the command, so a keyboard move is in the history like a drag.
        std::wstring paneArg = PaneArg(k->pane);
        bool whole = k->wholeGroup;
        NodeId group = k->group;
        PaneId pane = k->pane;
        Side side = k->side;

        if (target.group != NoNode)
        {
            auto node = m_layout.FindNode(target.group);
            std::wstring targetArg = node && node->ActivePane() ? PaneArg(*node->ActivePane()) : std::wstring{};
            std::wstring sideArg = side == Side::Center ? L"Tab" : side == Side::Left ? L"Left" : side == Side::Right ? L"Right" : side == Side::Top ? L"Above" : L"Below";
            NodeId targetGroup = target.group;
            RunCommand(whole ? L"window.dockGroup" : L"window.dock", { { L"Pane", paneArg }, { L"Target", targetArg }, { L"Side", sideArg } },
                [=, this] { whole ? DockGroup(group, targetGroup, side) : DockPane(pane, targetGroup, side); }, true);
        }
        else
        {
            std::wstring edgeArg = side == Side::Left ? L"Left" : side == Side::Right ? L"Right" : side == Side::Top ? L"Top" : L"Bottom";
            WindowId targetWindow = target.window;
            RunCommand(whole ? L"window.dockGroupToEdge" : L"window.dockToEdge", { { L"Pane", paneArg }, { L"Window", WindowArg(targetWindow) }, { L"Edge", edgeArg } },
                [=, this] { whole ? DockGroupToEdge(group, targetWindow, side) : DockPaneToEdge(pane, targetWindow, side); }, true);
        }
    }

    // -------------------------------------------------------------------- switcher

    _Use_decl_annotations_
    void DockManager::ShowSwitcher(bool backwards)
    {
        if (m_switcher)
        {
            OnPreviewKey(m_switcher->window, VirtualKey::Tab, true);
            return;
        }

        WindowId window = FocusedWindow();
        auto host = Host(window);

        if (!host)
        {
            return;
        }

        auto state = std::make_unique<SwitcherState>();
        state->window = window;
        auto& items = state->items;

        items.push_back(SwitcherItem{ 0, true, text::Get(L"SwitcherWindows") });

        for (auto const& w : m_layout.Windows())
        {
            auto h = Host(w->id);
            SwitcherItem item;
            item.column = 0;
            item.window = w->id;
            item.text = WithPinned(w->isMain ? text::Format(L"AppMainWindow", { m_options.appName }) : WindowName(w->id), w->pinned);
            item.detail = h ? MonitorLabel(h->Hwnd()) : L"";
            items.push_back(item);
        }

        if (m_options.outside)
        {
            for (auto const& info : m_options.outside->List())
            {
                if (!info.visible)
                {
                    continue;
                }

                SwitcherItem item;
                item.column = 0;
                item.outside = info.id;
                item.text = WithPinned(info.detail.empty() ? info.name : text::Format(L"NameList", { info.name, info.detail }), info.pinned);
                item.detail = MonitorLabel(info.hwnd);
                items.push_back(item);
            }
        }

        items.push_back(SwitcherItem{ 1, true, text::Get(L"SwitcherPanes") });

        for (auto const& w : m_layout.Windows())
        {
            items.push_back(SwitcherItem{ 1, true, w->isMain ? text::Get(L"MainWindowName") : WindowName(w->id) });

            for (auto const& p : m_layout.Panes(w->id))
            {
                SwitcherItem item;
                item.column = 1;
                item.pane = p;
                item.window = w->id;
                item.text = PaneTitle(p);
                items.push_back(item);
            }
        }

        // Start on the pane used before this one, as Alt+Tab does with apps.
        PaneId start = m_recentPanes.size() > 1 ? m_recentPanes[1] : PaneId{};

        for (size_t i = 0; i < items.size(); i++)
        {
            if (!items[i].heading && items[i].column == 1 && (state->index < 0 || items[i].pane == start))
            {
                state->index = static_cast<int>(i);

                if (items[i].pane == start)
                {
                    break;
                }
            }
        }

        if (backwards)
        {
            for (int i = static_cast<int>(items.size()) - 1; i >= 0; i--)
            {
                if (!items[static_cast<size_t>(i)].heading && items[static_cast<size_t>(i)].column == 1)
                {
                    state->index = i;
                    break;
                }
            }
        }

        state->panel = controls::Border();
        state->panel.Style(DockStyle(L"DockPanel"));

        // Its text is the Menus font (DockSwitcherText); wider with a bigger one, so both columns keep their room.
        double menuSize = winrt::unbox_value_or<double>(FindAppResource(keys::MenuFontSize), 12);
        state->panel.Width(std::clamp(660 * menuSize / 12, 520.0, 1100.0));
        state->panel.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        state->panel.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::StackPanel outer;
        outer.Spacing(10);
        controls::Grid columns;
        columns.ColumnSpacing(18);
        columns.ColumnDefinitions().Append(controls::ColumnDefinition());
        columns.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::StackPanel col[2];

        for (int c = 0; c < 2; c++)
        {
            controls::Grid::SetColumn(col[c], c);
            columns.Children().Append(col[c]);
        }

        for (size_t i = 0; i < items.size(); i++)
        {
            auto& item = items[i];

            if (item.heading)
            {
                controls::TextBlock heading;
                heading.Style(DockStyle(L"DockHeading"));
                heading.Text(item.text);
                col[item.column].Children().Append(heading);
                continue;
            }

            item.border = controls::Border();
            item.border.Style(DockStyle(L"DockSwitcherItem"));

            if (item.column == 1)
            {
                item.border.Margin(xaml::ThicknessHelper::FromLengths(12, 0, 0, 0));
            }

            controls::Grid row;
            controls::ColumnDefinition detailCol;
            detailCol.Width(xaml::GridLengthHelper::Auto());
            row.ColumnDefinitions().Append(controls::ColumnDefinition());
            row.ColumnDefinitions().Append(detailCol);
            item.label = controls::TextBlock();
            item.label.Style(DockStyle(L"DockSwitcherText"));
            item.label.Text(item.text);
            item.label.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            row.Children().Append(item.label);

            if (!item.detail.empty())
            {
                controls::TextBlock detail;
                detail.Style(DockStyle(L"DockSubtleText"));
                detail.Text(item.detail);
                detail.Margin(xaml::ThicknessHelper::FromLengths(12, 0, 0, 0));
                controls::Grid::SetColumn(detail, 1);
                row.Children().Append(detail);
            }

            item.border.Child(row);
            int index = static_cast<int>(i);
            item.border.Tapped([this, index](auto&&, auto&&)
                {
                    if (m_switcher)
                    {
                        m_switcher->index = index;
                        FinishSwitcher(true);
                    }
                });
            col[item.column].Children().Append(item.border);
        }

        outer.Children().Append(columns);
        state->footer = controls::TextBlock();
        state->footer.Style(DockStyle(L"DockSubtleText"));
        outer.Children().Append(state->footer);
        controls::TextBlock hint;
        hint.Style(DockStyle(L"DockSubtleText"));
        hint.Text(text::Get(L"SwitcherHint"));
        outer.Children().Append(hint);
        state->panel.Child(outer);
        automation::AutomationProperties::SetName(state->panel, text::Get(L"SwitcherName"));
        host->Layer().Children().Append(state->panel);

        // Held until FinishSwitcher has focused its choice.
        state->busy = HoldWork();
        m_switcher = std::move(state);
        UpdateSwitcher();
    }

    void DockManager::UpdateSwitcher()
    {
        if (!m_switcher)
        {
            return;
        }

        auto& s = *m_switcher;

        for (size_t i = 0; i < s.items.size(); i++)
        {
            auto& item = s.items[i];

            if (item.heading)
            {
                continue;
            }

            bool selected = static_cast<int>(i) == s.index;
            item.border.Style(DockStyle(selected ? L"DockSwitcherItemSelected" : L"DockSwitcherItem"));
            item.label.Style(DockStyle(selected ? L"DockSwitcherTextSelected" : L"DockSwitcherText"));
        }

        if (s.index >= 0)
        {
            auto const& item = s.items[static_cast<size_t>(s.index)];
            std::wstring where = item.pane.empty() ? item.detail : WindowName(item.window);
            std::wstring text = where.empty() ? item.text : text::Format(L"NameList", { item.text, where });
            s.footer.Text(text);
            Announce(text);
        }
    }

    _Use_decl_annotations_
    void DockManager::FinishSwitcher(bool commit)
    {
        if (!m_switcher)
        {
            return;
        }

        auto s = std::move(m_switcher);

        if (auto host = Host(s->window))
        {
            uint32_t index = 0;

            if (host->Layer().Children().IndexOf(s->panel, index))
            {
                host->Layer().Children().RemoveAt(index);
            }
        }

        if (!commit || s->index < 0)
        {
            return;
        }

        auto const& item = s->items[static_cast<size_t>(s->index)];

        if (!item.pane.empty())
        {
            FocusPane(item.pane);
            return;
        }

        if (!item.outside.empty())
        {
            if (m_options.outside)
            {
                m_options.outside->BringToFront(item.outside);
            }

            return;
        }

        if (auto groups = m_layout.Groups(item.window); !groups.empty())
        {
            FocusPane(*groups.front()->ActivePane());
        }
        else if (auto host = Host(item.window))
        {
            host->Show(true);
        }
    }
}
