// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Note names, in the settings flyout (#1352): follow the key, always sharps, always flats, or
// Custom (#1380), where the person picks sharp or flat for each black key. The spelling itself is
// in NoteSpelling.h, so every note, chord and key name changes together.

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
        names.Items().Append(winrt::box_value(res::GetString(L"NoteNamesCustom")));
        names.SelectedIndex(static_cast<int32_t>(seq::AppSettings::Current().NoteNames()));
        automation::AutomationProperties::SetName(names, res::GetString(L"NoteNamesHeader"));
        automation::AutomationProperties::SetHelpText(names, res::GetString(L"NoteNamesHelp"));
        controls::ToolTipService::SetToolTip(names, winrt::box_value(res::GetString(L"NoteNamesHelp")));

        // Custom: sharp or flat for each black key, shown only while Custom is chosen.
        controls::StackPanel custom{};
        custom.Spacing(4);
        custom.Margin(xaml::Thickness{ 0, 4, 0, 0 });
        custom.Visibility(seq::AppSettings::Current().NoteNames() == seq::NoteSpelling::Custom ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        controls::StackPanel keys{};
        keys.Orientation(controls::Orientation::Horizontal);
        keys.Spacing(4);

        std::vector<controls::ComboBox> choices{};
        auto const flats = seq::AppSettings::Current().CustomBlackKeys();

        for (uint8_t pitchClass = 0; pitchClass < 12; ++pitchClass)
        {
            auto const index = seq::BlackKeyIndex(pitchClass);

            if (index < 0)
            {
                continue;
            }

            auto const sharp = seq::SpellPitchClass(pitchClass, nullptr, seq::NoteSpelling::Sharps);
            auto const flat = seq::SpellPitchClass(pitchClass, nullptr, seq::NoteSpelling::Flats);

            controls::ComboBox choice{};
            choice.MinWidth(0);
            choice.Width(72.0);
            choice.Items().Append(winrt::box_value(winrt::hstring{ sharp }));
            choice.Items().Append(winrt::box_value(winrt::hstring{ flat }));
            choice.SelectedIndex(seq::CustomUsesFlat(pitchClass, flats) ? 1 : 0);

            auto const says = res::FormatString(L"NoteNamesCustomKeyFormat", sharp, flat);
            automation::AutomationProperties::SetName(choice, says);
            controls::ToolTipService::SetToolTip(choice, winrt::box_value(says));

            choice.SelectionChanged([weak = get_weak(), bit = static_cast<uint8_t>(1u << index)](foundation::IInspectable const& sender, auto&&)
            {
                auto strong = weak.get();

                if (!strong)
                {
                    return;
                }

                try
                {
                    auto const selected = sender.as<controls::ComboBox>().SelectedIndex();

                    if (selected < 0)
                    {
                        return;
                    }

                    auto const now = seq::AppSettings::Current().CustomBlackKeys();
                    auto const next = static_cast<uint8_t>(selected == 1 ? (now | bit) : (now & ~bit));

                    if (next == now)
                    {
                        return;
                    }

                    seq::AppSettings::Current().CustomBlackKeys(next);
                    strong->RefreshNoteNames();
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change how a black key is named.")
            });

            keys.Children().Append(choice);
            choices.push_back(choice);
        }

        controls::Button common{};
        common.Content(winrt::box_value(res::GetString(L"NoteNamesCommon")));
        automation::AutomationProperties::SetName(common, res::GetString(L"NoteNamesCommon"));
        automation::AutomationProperties::SetHelpText(common, res::GetString(L"NoteNamesCommonHelp"));
        controls::ToolTipService::SetToolTip(common, winrt::box_value(res::GetString(L"NoteNamesCommonHelp")));

        common.Click([weak = get_weak(), choices](auto&&, auto&&)
        {
            auto strong = weak.get();

            if (!strong)
            {
                return;
            }

            try
            {
                if (seq::AppSettings::Current().CustomBlackKeys() == seq::CommonBlackKeys)
                {
                    return;
                }

                // Saved first, so the boxes below see no change and don't save again.
                seq::AppSettings::Current().CustomBlackKeys(seq::CommonBlackKeys);

                for (uint32_t i = 0; i < choices.size() && i < seq::BlackKeyCount; ++i)
                {
                    choices[i].SelectedIndex((seq::CommonBlackKeys & (1u << i)) != 0 ? 1 : 0);
                }

                strong->RefreshNoteNames();
            }
            MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to use the common note names.")
        });

        keys.Children().Append(common);
        custom.Children().Append(keys);

        names.SelectionChanged([weak = get_weak(), custom](foundation::IInspectable const& sender, auto&&)
        {
            auto strong = weak.get();

            if (!strong)
            {
                return;
            }

            try
            {
                auto const index = sender.as<controls::ComboBox>().SelectedIndex();

                if (index < 0)
                {
                    return;
                }

                auto const spelling = seq::NoteSpellingFromNumber(static_cast<uint32_t>(index));
                custom.Visibility(spelling == seq::NoteSpelling::Custom ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                if (spelling == seq::AppSettings::Current().NoteNames())
                {
                    return;
                }

                seq::AppSettings::Current().NoteNames(spelling);
                strong->RefreshNoteNames();
            }
            MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change how notes are named.")
        });

        controls::StackPanel panel{};
        panel.Children().Append(names);
        panel.Children().Append(custom);
        return panel;
    }

    void MainWindow::RefreshNoteNames()
    {
        // Names are drawn on the timeline, in the editors and in the inspector.
        m_renderer.InvalidateCaches();
        InvalidateArrange();
        RefreshEditor();
        UpdateNoteInspector();
    }
}
