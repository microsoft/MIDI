// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The pattern editor's tools (Pete, December 2 2026: "It's impossible to click on a step to edit
// its properties without the step being deleted. Let's instead use the same toolbar pattern as
// with the piano roll editor"). Select, Draw and Erase in the header, joined in one group like
// the piano roll's: Select picks a step for the inspector, Draw turns steps on, Erase turns them
// off. Draw is on to start with. V, B and E pick them from the keyboard.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void ClipEditorController::UsePatternTool(seq::PatternTool tool) noexcept
    {
        try
        {
            m_pattern.SetTool(tool);

            // One of the group is always on, so a click on the one that's on leaves it on.
            Widgets().PatternSelectToggle.IsChecked(tool == seq::PatternTool::Select);
            Widgets().PatternDrawToggle.IsChecked(tool == seq::PatternTool::Draw);
            Widgets().PatternEraseToggle.IsChecked(tool == seq::PatternTool::Erase);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the pattern editor's tool.")
    }

    _Use_decl_annotations_
    bool ClipEditorController::OnPatternToolKey(winrt::Windows::System::VirtualKey key) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            auto const down = [](VirtualKey modifier)
            {
                auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(modifier);
                return (state & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            };

            if (down(VirtualKey::Control) || down(VirtualKey::Menu))
            {
                return false;
            }

            switch (key)
            {
            case VirtualKey::V:
                UsePatternTool(seq::PatternTool::Select);
                return true;

            case VirtualKey::B:
                UsePatternTool(seq::PatternTool::Draw);
                return true;

            case VirtualKey::E:
                UsePatternTool(m_pattern.Tool() == seq::PatternTool::Erase ? seq::PatternTool::Draw : seq::PatternTool::Erase);
                return true;

            default:
                return false;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternSelectClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UsePatternTool(seq::PatternTool::Select);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternDrawClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UsePatternTool(seq::PatternTool::Draw);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternEraseClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        UsePatternTool(seq::PatternTool::Erase);
    }
}
