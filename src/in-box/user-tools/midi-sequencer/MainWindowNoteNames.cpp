// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Note names, in the settings flyout (#1352): follow the key, always sharps, or always flats. The
// spelling itself is in NoteSpelling.h, so every note, chord and key name changes together.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "NoteSpelling.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    xaml::UIElement MainWindow::MakeNoteNamesSetting()
    {
        controls::ComboBox names{};
        names.Header(winrt::box_value(res::GetString(L"NoteNamesHeader")));
        names.Width(200.0);
        names.Margin(xaml::Thickness{ 0, 4, 0, 0 });
        names.Items().Append(winrt::box_value(res::GetString(L"NoteNamesFollowKey")));
        names.Items().Append(winrt::box_value(res::GetString(L"NoteNamesSharps")));
        names.Items().Append(winrt::box_value(res::GetString(L"NoteNamesFlats")));
        names.SelectedIndex(static_cast<int32_t>(seq::AppSettings::Current().NoteNames()));
        automation::AutomationProperties::SetName(names, res::GetString(L"NoteNamesHeader"));
        automation::AutomationProperties::SetHelpText(names, res::GetString(L"NoteNamesHelp"));
        controls::ToolTipService::SetToolTip(names, winrt::box_value(res::GetString(L"NoteNamesHelp")));

        names.SelectionChanged([weak = get_weak()](foundation::IInspectable const& sender, auto&&)
        {
            auto strong = weak.get();

            if (!strong)
            {
                return;
            }

            try
            {
                auto const index = sender.as<controls::ComboBox>().SelectedIndex();

                if (index < 0 || seq::NoteSpellingFromNumber(static_cast<uint32_t>(index)) == seq::AppSettings::Current().NoteNames())
                {
                    return;
                }

                seq::AppSettings::Current().NoteNames(seq::NoteSpellingFromNumber(static_cast<uint32_t>(index)));

                // Names are drawn on the timeline, in the editors and in the inspector.
                strong->m_renderer.InvalidateCaches();
                strong->InvalidateArrange();
                strong->RefreshEditor();
                strong->UpdateNoteInspector();
            }
            MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change how notes are named.")
        });

        return names;
    }
}
