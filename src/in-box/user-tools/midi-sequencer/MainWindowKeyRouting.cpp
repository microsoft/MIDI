// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keys reach the part of the window that has the focus (design section 64). The window's own
// shortcuts, such as Space, Delete and Home, run before the focused part sees a key, so each one
// first asks whether that part takes the key for itself (KeyRouting.h decides). Typing in a box,
// the Strum's lanes, the pattern editor's Delete, the clip editor's Delete, the launcher's Delete,
// and Home, End and the Page keys in a list, a slider or the bar under the timeline all work that
// way. When nothing that wants the key has the focus, the shortcut works as before.

#include "pch.h"
#include "MainWindow.xaml.h"

namespace winrt::midisequencer::implementation
{
    seq::FocusedPart MainWindow::FocusedWindowPart() noexcept
    {
        try
        {
            auto const root = Content() != nullptr ? Content().XamlRoot() : nullptr;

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

            if (m_scrollLauncherCanvas != nullptr && focused == m_scrollLauncherCanvas)
            {
                return seq::FocusedPart::Launcher;
            }

            if (m_scrollLaneCanvas != nullptr && focused == m_scrollLaneCanvas)
            {
                return seq::FocusedPart::Timeline;
            }

            return seq::FocusedPart::Other;
        }
        catch (...)
        {
            return seq::FocusedPart::Other;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::FocusTakesWindowKey(winrt::Windows::System::VirtualKey key, bool control) noexcept
    {
        using winrt::Windows::System::VirtualKey;

        auto windowKey = seq::WindowKey::Other;

        switch (key)
        {
        case VirtualKey::Space: windowKey = seq::WindowKey::Space; break;
        case VirtualKey::Delete: windowKey = seq::WindowKey::Delete; break;
        case VirtualKey::Home: windowKey = seq::WindowKey::Home; break;
        case VirtualKey::End: windowKey = seq::WindowKey::End; break;
        case VirtualKey::PageUp: windowKey = seq::WindowKey::PageUp; break;
        case VirtualKey::PageDown: windowKey = seq::WindowKey::PageDown; break;
        default: break;
        }

        return seq::FocusedPartTakesKey(FocusedWindowPart(), windowKey, control, m_patternStepByKeys && m_pattern.HasSelection());
    }
}
