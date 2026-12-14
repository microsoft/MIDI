// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keys reach the part of the window that has the focus (design section 64). The window's own
// shortcuts, such as Space, Delete and Home, run before the focused part sees a key, so each one
// first asks whether that part takes the key for itself (FocusRouting.h decides). Typing in a box,
// the Strum's lanes, the pattern editor's Delete, the clip editor's Delete, the launcher's Delete,
// and Home, End and the Page keys in a list, a slider or the bar under the timeline all work that
// way. When nothing that wants the key has the focus, the shortcut works as before.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "DockManager.h"

namespace winrt::midisequencer::implementation
{
    seq::CommandContext MainWindow::ReadApplicationCommandContext()
    {
        if (m_dockManager && m_dockManager->KeyWindow() != docking::NoWindow)
        {
            auto const root = ShellWindowRoot(m_dockManager->KeyWindow());
            THROW_HR_IF(RO_E_CLOSED, !root);
            return ReadApplicationCommandContext(root);
        }
        return ReadApplicationCommandContext(Content() != nullptr ? Content().XamlRoot() : nullptr);
    }

    _Use_decl_annotations_
    xaml::XamlRoot MainWindow::ShellWindowRoot(docking::WindowId id) const
    {
        auto const found = m_shellHostWindows.find(id);
        auto const window = found != m_shellHostWindows.end() ? found->second.get() : nullptr;
        auto const content = window ? window.Content() : nullptr;
        return content ? content.XamlRoot() : nullptr;
    }

    _Use_decl_annotations_
    std::shared_ptr<ClipEditorController> MainWindow::FocusedClipEditor(xaml::XamlRoot const& root) const
    {
        auto const focused = root ? input::FocusManager::GetFocusedElement(root) : nullptr;
        for (auto current = focused.try_as<xaml::DependencyObject>(); current;
            current = media::VisualTreeHelper::GetParent(current))
        {
            for (auto const& pane : m_editorPanes)
            {
                if (!pane->m_retired && pane->Root() == current && m_clipEditors.FindTarget(pane->m_target))
                {
                    return pane;
                }
            }
        }
        return {};
    }

    _Use_decl_annotations_
    seq::CommandContext MainWindow::ReadApplicationCommandContext(xaml::XamlRoot const& root)
    {
        if (!m_closing)
        {
            if (auto const pane = FocusedClipEditor(root)) { return pane->CaptureContext(); }
        }
        auto context = CaptureApplicationCommandContext();
        if (!m_closing)
        {
            context.ShellTarget = m_shellCommandTargets.Capture(root);
        }
        context.Focus = FocusedWindowPart(root);
        if (context.Focus == seq::FocusedPart::Text && m_nativeTextCommands)
        {
            context.NativeTextTarget = m_nativeTextCommands->Capture(root);
        }

        if (!ShellPanesReady() && m_stageShown && root == RootGrid().XamlRoot())
        {
            context.FocusedPane = L"pane.stage";
            context.Editor.reset();
            return context;
        }

        auto const focused = root != nullptr ? input::FocusManager::GetFocusedElement(root) : nullptr;
        for (auto current = focused.try_as<xaml::DependencyObject>(); current != nullptr;
            current = media::VisualTreeHelper::GetParent(current))
        {
            if (m_stage && current == m_stage)
            {
                context.FocusedPane = L"pane.stage";
                context.Editor.reset();
                return context;
            }
            if (current == TransportBar())
            {
                context.FocusedPane = L"bar.toolbar";
                break;
            }
            if (current == m_shellEventListRoot.get())
            {
                context.FocusedPane = L"pane.eventList";
                break;
            }
            if (current == MixerPanel())
            {
                context.FocusedPane = L"pane.mixer";
                break;
            }
            if (current == EditorPanel() && context.Editor)
            {
                context.FocusedPane = L"pane.clipEditor:" + context.Editor->ClipId;
                return context;
            }
            if (current == ArrangeGrid())
            {
                context.FocusedPane = L"pane.arrangement";
                break;
            }
        }
        context.Editor.reset();
        return context;
    }

    _Use_decl_annotations_
    bool MainWindow::IsShellCommandTargetCurrent(seq::CommandContext const& context, xaml::XamlRoot const& root) const noexcept
    {
        try
        {
            return !m_closing && root != nullptr && m_shellCommandTargets.Resolve(context.ShellTarget) == root;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    seq::FocusedPart MainWindow::FocusedWindowPart() noexcept
    {
        try
        {
            return FocusedWindowPart(Content() != nullptr ? Content().XamlRoot() : nullptr);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::FocusedPart::Other;
        }
    }

    _Use_decl_annotations_
    seq::FocusedPart MainWindow::FocusedWindowPart(xaml::XamlRoot const& root) noexcept
    {
        try
        {
            if (root == nullptr)
            {
                return seq::FocusedPart::Other;
            }

            auto const focused = input::FocusManager::GetFocusedElement(root);

            if (focused == nullptr)
            {
                return seq::FocusedPart::Other;
            }

            if (focused.try_as<controls::TextBox>() != nullptr ||
                focused.try_as<controls::RichEditBox>() != nullptr ||
                focused.try_as<controls::PasswordBox>() != nullptr ||
                focused.try_as<controls::NumberBox>() != nullptr ||
                focused.try_as<controls::ComboBox>() != nullptr)
            {
                return seq::FocusedPart::Text;
            }

            // A drawing that takes letters, arrows and Page keys of its own, such as the Strum's
            // lane of strokes (MainWindowStrumParts.h, TakeOwnKeys).
            if (auto const element = focused.try_as<xaml::FrameworkElement>();
                element != nullptr && winrt::unbox_value_or<winrt::hstring>(element.Tag(), L"") == L"TakesOwnKeys")
            {
                return seq::FocusedPart::OwnKeys;
            }

            // A scene pad in the stage view (MainWindowStage.cpp): Space launches it. A performance
            // effect button (MainWindowEffects.cpp) holds its effect while Space is down. A track's
            // M or S (MainWindowMuteGroups.cpp) leaves Space to play and stop; Enter clicks or holds it.
            if (auto const element = focused.try_as<xaml::FrameworkElement>(); element != nullptr)
            {
                auto const tag = winrt::unbox_value_or<winrt::hstring>(element.Tag(), L"");

                if (tag == L"StagePad" || tag == L"EffectButton")
                {
                    return seq::FocusedPart::StagePad;
                }

                if (tag == L"MomentaryFlag")
                {
                    return seq::FocusedPart::TrackFlag;
                }
            }

            if (auto const host = m_timelineBar.Host(); host != nullptr && focused == host)
            {
                return seq::FocusedPart::PageKeys;
            }

            if (focused.try_as<controls::ListViewBase>() != nullptr ||
                focused.try_as<controls::ListViewItem>() != nullptr ||
                focused.try_as<controls::ScrollViewer>() != nullptr ||
                focused.try_as<controls::Slider>() != nullptr)
            {
                return seq::FocusedPart::PageKeys;
            }

            if (m_editorCanvas != nullptr && focused == m_editorCanvas)
            {
                return EditorShowsPattern() ? seq::FocusedPart::PatternEditor : seq::FocusedPart::ClipEditor;
            }

            for (auto const& pane : m_editorPanes)
            {
                if (!pane->m_retired && pane->m_editorCanvas && focused == pane->m_editorCanvas &&
                    m_clipEditors.FindTarget(pane->m_target))
                {
                    // Do not call Focus(): its non-canvas path calls this function.
                    return pane->EditorShowsPattern() ? seq::FocusedPart::PatternEditor : seq::FocusedPart::ClipEditor;
                }
            }

            if (m_scrollLauncherCanvas != nullptr && focused == m_scrollLauncherCanvas)
            {
                return seq::FocusedPart::Launcher;
            }

            if ((m_scrollLaneCanvas != nullptr && focused == m_scrollLaneCanvas) ||
                (m_pinnedLaneCanvas != nullptr && focused == m_pinnedLaneCanvas))
            {
                return seq::FocusedPart::Timeline;
            }

            return seq::FocusedPart::Other;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return seq::FocusedPart::Other;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::FocusTakesWindowKey(winrt::Windows::System::VirtualKey key, bool control) noexcept
    {
        try
        {
            auto const context = ReadApplicationCommandContext();
            seq::FocusState focus{
                context.FocusedPane == L"pane.stage" ? seq::FocusArea::StagePane : seq::FocusArea::Main,
                context.Focus,
                m_patternStepByKeys && m_pattern.HasAnySelection() };
            return !seq::WindowHandlesKey(seq::RouteKey(focus, { static_cast<uint32_t>(key), control }));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the focused part's keyboard handling.")
        return true;
    }
}
