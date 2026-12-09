// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    bool MainWindow::RunWindowShortcut(winrt::Windows::System::VirtualKey key, bool control)
    {
        using winrt::Windows::System::VirtualKey;

        if (control && key == static_cast<VirtualKey>(VK_OEM_COMMA))
        {
            InvokeApplicationCommand(L"settings.open", commandkit::Source::Key);
            return true;
        }

        switch (key)
        {
        case VirtualKey::F7:
        case VirtualKey::F8:
            StepSetlist(key == VirtualKey::F8);
            break;

        case VirtualKey::F11:
            ShowStageView(!m_stageShown);
            break;

        case VirtualKey::Space:
            InvokeApplicationCommand(L"transport.playStop", commandkit::Source::Key);
            break;

        case VirtualKey::NumberPad0:
            InvokeApplicationCommand(L"transport.stop", commandkit::Source::Key);
            break;

        case VirtualKey::F1:
            InvokeApplicationCommand(L"app.onlineHelp", commandkit::Source::Key);
            break;

        case VirtualKey::A:
            InvokeApplicationCommand(L"edit.selectAll", commandkit::Source::Key);
            break;

        case VirtualKey::Z:
            InvokeApplicationCommand(L"edit.undo", commandkit::Source::Key);
            break;

        case VirtualKey::Y:
            InvokeApplicationCommand(L"edit.redo", commandkit::Source::Key);
            break;

        case VirtualKey::C:
        case VirtualKey::X:
        case VirtualKey::V:
            return OnClipboardKey(key);

        case VirtualKey::Delete:
            if (m_selectedLanePoint != SIZE_MAX || m_selectedTempoPoint != SIZE_MAX)
            {
                DeleteSelectedAutomationPoint();
            }
            else if (m_selectedChord != SIZE_MAX || m_selectedKey != SIZE_MAX)
            {
                DeleteSelectedHarmony();
            }
            else if (m_selectedMeter != SIZE_MAX)
            {
                DeleteSelectedMeter();
            }
            else if (!m_roll.Selection().empty() && !m_editorClipId.empty())
            {
                ApplyRollEdit(m_roll.DeleteSelection());
            }
            else
            {
                DeleteSelectedPlacement();
            }
            break;

        case VirtualKey::D:
            if (control)
            {
                DuplicateSelectedPlacement();
            }
            break;

        case VirtualKey::Home:
            SetPosition(0);
            break;

        case VirtualKey::End:
            GoToSongEnd();
            break;

        case VirtualKey::Subtract:
        case VirtualKey::Add:
            StepBar(key == VirtualKey::Add);
            break;

        case VirtualKey::Divide:
            LoopToggle().IsChecked(!LoopToggle().IsChecked().GetBoolean());
            ApplyEngineSettings();
            InvalidateArrange();
            break;

        case VirtualKey::Multiply:
            InvokeApplicationCommand(L"record.record", commandkit::Source::Key);
            break;

        case VirtualKey::T:
            if (control)
            {
                AddTrack(false);
            }
            else
            {
                TapTempoNow();
            }
            break;

        case VirtualKey::G:
            ShowPositionEntry();
            break;

        default:
            return false;
        }

        return true;
    }
}
