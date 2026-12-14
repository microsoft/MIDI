// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Esc puts back the other panes of a window one pane fills, as the Restore layout menu item and
// Shift+Alt+Enter do. Esc has many jobs, so it's a CommandKit shortcut scoped to filled windows
// whose whyNot steps aside (WhoGetsEscape in the model) whenever something else should get Esc.

#include "pch.h"
#include "DockManager.h"
#include "DockText.h"
#include "DockState.h"
#include "HostWindow.h"

#include "CommandRegistry.h"
#include "Shortcuts.h"

namespace docking::ui
{
    namespace
    {
        bool Held(_In_ int vk)
        {
            return (GetKeyState(vk) & 0x8000) != 0;
        }

        // Tooltips are popups too, but they don't take keys.
        bool PopupOpen(_In_ xaml::XamlRoot const& root)
        {
            for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
            {
                if (!popup.Child().try_as<controls::ToolTip>())
                {
                    return true;
                }
            }

            return false;
        }

        bool EditorFocused(_In_ xaml::XamlRoot const& root)
        {
            auto focused = input::FocusManager::GetFocusedElement(root);

            if (!focused)
            {
                return false;
            }

            if (focused.try_as<controls::TextBox>() || focused.try_as<controls::RichEditBox>() || focused.try_as<controls::PasswordBox>())
            {
                return true;
            }

            auto combo = focused.try_as<controls::ComboBox>();
            return combo && (combo.IsEditable() || combo.IsDropDownOpen());
        }

        std::wstring WhyEscapeIsTaken(_In_ EscapeOwner owner)
        {
            switch (owner)
            {
            case EscapeOwner::Switcher:
                return text::Get(L"EscapeSwitcherFirst");
            case EscapeOwner::KeyboardMove:
                return text::Get(L"EscapeKeyboardMoveFirst");
            case EscapeOwner::Drag:
                return text::Get(L"EscapeDragFirst");
            case EscapeOwner::Popup:
                return text::Get(L"EscapePopupFirst");
            case EscapeOwner::SlideOut:
                return text::Get(L"EscapeSlideOutFirst");
            case EscapeOwner::Editor:
                return text::Get(L"EscapeEditorFirst");
            case EscapeOwner::PaneContent:
                return text::Get(L"EscapePaneContentFirst");
            default:
                return text::Get(L"EscapeNoFilledPane");
            }
        }
    }

    _Use_decl_annotations_
    EscapeState DockManager::EscapeStateFor(WindowId window)
    {
        EscapeState state;
        state.switcher = m_switcher != nullptr;
        state.keyboardMove = m_keyMove != nullptr;
        state.dragging = m_drag != nullptr;
        state.slidOut = !m_slidOut.empty();
        state.modifiers = Held(VK_CONTROL) || Held(VK_MENU) || Held(VK_SHIFT) || Held(VK_LWIN) || Held(VK_RWIN);

        auto w = m_layout.Window(window);
        state.windowFilled = w && !FilledPane(*w).empty();

        if (auto host = Host(window); host && host->Root().XamlRoot())
        {
            auto root = host->Root().XamlRoot();
            state.popupOpen = PopupOpen(root);
            state.editorFocused = EditorFocused(root);
        }

        if (auto spec = Pane(m_focusedPane); spec && spec->usesEscape)
        {
            state.paneUsesEscape = CallApp(spec->usesEscape);
        }

        return state;
    }

    void DockManager::RegisterEscapeCommand()
    {
        commandkit::CommandInfo info;
        info.id = L"window.escapeFill";
        info.name = text::Get(L"WindowEscapeFillName");
        info.lineName = L"RestoreLayoutWithEsc";
        info.group = text::Get(L"GroupWindowPanes");
        info.description = text::Get(L"WindowEscapeFillDescription");
        info.scope = FillScope;

        if (auto esc = commandkit::ParseShortcut(L"Esc"))
        {
            info.defaults.push_back(*esc);
        }

        // Canceling a mode is Esc's usual job, and only window.fill, which this runs, goes in the history.
        info.standard = true;
        info.recordable = false;

        commandkit::CommandBody body = [this](commandkit::Context&) -> commandkit::Task
        {
            LeaveFillFromKey();
            co_return {};
        };

        std::function<std::wstring()> whyNot = [this]() -> std::wstring
        {
            // From a key press, everything that uses Esc comes first; run by name, it only needs a filled window.
            WindowId window = m_keyWindow != NoWindow ? m_keyWindow : FocusedWindow();
            auto owner = WhoGetsEscape(EscapeStateFor(window));

            if (m_keyWindow == NoWindow)
            {
                auto w = m_layout.Window(window);
                return w && !FilledPane(*w).empty() ? std::wstring{} : WhyEscapeIsTaken(EscapeOwner::Nobody);
            }

            return owner == EscapeOwner::LeaveFill ? std::wstring{} : WhyEscapeIsTaken(owner);
        };

        // The line name is in English, so scripts read the same in every language. If another
        // command already has it, the id is the line name instead. The registry is the app's, so
        // this counts as a call into the app.
        auto calling = CallingApp();

        if (!m_options.commands->Register(info, body, whyNot) && m_options.commands->Find(info.id) == nullptr)
        {
            info.lineName = info.id;
            m_options.commands->Register(std::move(info), std::move(body), std::move(whyNot));
        }
    }

    void DockManager::LeaveFillFromKey()
    {
        WindowId window = m_keyWindow != NoWindow ? m_keyWindow : FocusedWindow();
        auto w = m_layout.Window(window);

        if (!w || FilledPane(*w).empty())
        {
            return;
        }

        // The same command the menu runs, from the key, so the history has it. Changing the layout
        // inside a key handler can fail silently, so it runs after the event.
        PaneId pane = FilledPane(*w);
        auto leave = [this, pane, opening = OpeningOf(pane)]
        {
            // Not after the manager went, or once the pane was retired, or closed and opened again.
            if (!opening.Unchanged())
            {
                return;
            }

            RunCommand(L"window.fill", { { L"Pane", PaneArg(pane) }, { L"On", L"No" } }, [this, pane] { SetFill(pane, false); }, true);
        };

        if (auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread())
        {
            queue.TryEnqueue(leave);
        }
        else
        {
            leave();
        }
    }
}
