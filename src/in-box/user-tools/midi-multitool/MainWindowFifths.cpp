// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Circle of fifths: the wheel on the left, and on the right what's in the chosen key: its key
// signature, relative key, notes, neighbors on the circle, and chords, which open on the Chords
// and scales page. Its MIDI messages are the key as a MIDI 2.0 Set Key Signature, and its tonic
// chord. The wheel shows keys or chords. Under it, What comes next suggests the chords that
// could follow one you pick (MainWindowFifthsChords.cpp), and across the page Progressions has
// well-known progressions in the key (MainWindowProgressions.cpp). The music for both comes from
// midi-app-shared's ChordSuggest, the same rules the Windows MIDI Sequencer's Chords window uses.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "ChordLook.h"
#include "ChordPictures.h"
#include "ChordWheel.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace theory = ::midiapp;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        winrt::hstring KeyName(_In_ theory::MusicKey const& key)
        {
            auto const minor = theory::TonicChordType(key.Scale) == theory::ChordType::Minor;
            return res::FormatString(minor ? L"FifthsKeyMinor" : L"FifthsKeyMajor", theory::NoteNameInKey(key.Root, &key));
        }

        // the sharps or flats of a key signature, in the order they're written
        std::wstring SignatureNotes(_In_ int32_t accidentals)
        {
            static constexpr std::array<wchar_t const*, 7> Sharps{ L"F", L"C", L"G", L"D", L"A", L"E", L"B" };
            static constexpr std::array<wchar_t const*, 7> Flats{ L"B", L"E", L"A", L"D", L"G", L"C", L"F" };

            std::wstring text{};

            for (int32_t i = 0; i < std::abs(accidentals) && i < 7; ++i)
            {
                text += (text.empty() ? L"" : L" ");
                text += accidentals > 0 ? Sharps[i] : Flats[i];
                text += accidentals > 0 ? L"\u266F" : L"\u266D";
            }

            return text;
        }

        // the key's place on the circle, its neighbors, and its relative
        theory::MusicKey Neighbor(_In_ theory::MusicKey const& key, _In_ int32_t fifths)
        {
            return { static_cast<uint8_t>((key.Root + 12 * 7 + fifths * 7) % 12), key.Scale };
        }

        theory::MusicKey Relative(_In_ theory::MusicKey const& key)
        {
            return key.Scale == theory::ScaleKind::Major
                ? theory::MusicKey{ static_cast<uint8_t>((key.Root + 9) % 12), theory::ScaleKind::NaturalMinor }
                : theory::MusicKey{ static_cast<uint8_t>((key.Root + 3) % 12), theory::ScaleKind::Major };
        }
    }

    void MainWindow::BuildFifthsPage()
    {
        auto const page = res::GetString(L"PageFifths");
        auto const copy = CopyFor(page);
        auto columns = std::make_shared<ui::CardColumns>();

        // ---- where it all plays, over both columns ----
        columns->AddAbove(MakeOutputCard(res::GetString(L"FifthsOutputHelp")));

        // ---- the wheel (left) ----
        {
            auto card = ui::MakeCard(res::GetString(L"FifthsWheelTitle"), L"\uE7F7");

            m_fifthsMode = std::make_shared<ui::Segmented>(
                std::vector<winrt::hstring>{ res::GetString(L"FifthsModeKeys"), res::GetString(L"FifthsModeChords") }, 0, res::GetString(L"FifthsModeName"));
            m_fifthsMode->Changed([weak = get_weak()](int32_t selected)
                {
                    if (auto s = weak.get())
                    {
                        s->ShowFifthsMode(selected == 1 ? theory::ChordWheelMode::Chords : theory::ChordWheelMode::Keys);
                    }
                });
            card.Body.Children().Append(m_fifthsMode->Root());

            m_fifthsWheelHelp = ui::MakeHelp(res::GetString(L"FifthsWheelHelp"));
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_fifthsWheelHelp, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            card.Body.Children().Append(m_fifthsWheelHelp);

            m_fifths = ::midiapp::ChordWheel::Create(res::GetString(L"FifthsWheelName"), FifthsWheelColors(), ::midiapp::ChordWheelMode::Keys);
            m_fifths->KeyChosen = [weak = get_weak()](theory::MusicKey const& key)
                {
                    if (auto s = weak.get())
                    {
                        s->ChooseFifthsKey(key);
                    }
                };

            // Chords mode: pointing plays a chord and says why it fits, and picking it moves What
            // comes next on to it.
            m_fifths->ChordPointed = [weak = get_weak()](std::optional<theory::ChordSymbol> const& pointed)
                {
                    if (auto s = weak.get())
                    {
                        s->SoundChord(pointed, PointHoldMilliseconds);

                        if (s->m_fifthsExplain)
                        {
                            s->m_fifthsExplain.Text(pointed ? s->ExplainFifthsChord(*pointed) : res::GetString(L"FifthsChordsHint"));
                        }
                    }
                };

            m_fifths->ChordPicked = [weak = get_weak()](theory::ChordSymbol const& picked)
                {
                    if (auto s = weak.get())
                    {
                        s->SoundChord(picked, PickHoldMilliseconds);
                        s->PickFifthsChord(picked);
                    }
                };

            // Pressed, it sounds as long as it's held; let go, it rings a moment.
            m_fifths->ChordHeld = [weak = get_weak()](theory::ChordSymbol const& held, bool down)
                {
                    if (auto s = weak.get())
                    {
                        s->SoundChord(held, down ? HeldHoldMilliseconds : PickHoldMilliseconds);
                    }
                };

            card.Body.Children().Append(m_fifths->Root());

            m_fifthsLegend = controls::StackPanel{};
            m_fifthsLegend.Orientation(controls::Orientation::Horizontal);
            m_fifthsLegend.Spacing(14);
            m_fifthsLegend.Visibility(xaml::Visibility::Collapsed);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_fifthsLegend, res::GetString(L"FifthsLegendName"));
            card.Body.Children().Append(m_fifthsLegend);

            m_fifthsExplain = controls::TextBlock{};
            m_fifthsExplain.Text(res::GetString(L"FifthsChordsHint"));
            m_fifthsExplain.FontSize(12);
            m_fifthsExplain.TextWrapping(xaml::TextWrapping::Wrap);
            m_fifthsExplain.MinHeight(34);
            m_fifthsExplain.Foreground(Brush(L"TextFillColorSecondaryBrush"));
            m_fifthsExplain.Visibility(xaml::Visibility::Collapsed);
            card.Body.Children().Append(m_fifthsExplain);

            columns->Add(card, 0);
        }

        // ---- what could come next (left, under the wheel) ----
        columns->Add(BuildNextChordsCard(), 0);

        // ---- what's in the key (right) ----
        {
            auto card = ui::MakeCard(res::GetString(L"FifthsInfoTitle"), L"\uE8FD");

            // the key's name, with its key signature on a staff beside it
            controls::StackPanel heading{};
            heading.Orientation(controls::Orientation::Horizontal);
            heading.Spacing(18);

            m_fifthsName = controls::TextBlock{};
            m_fifthsName.FontSize(28);
            m_fifthsName.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            m_fifthsName.IsTextSelectionEnabled(true);
            m_fifthsName.VerticalAlignment(xaml::VerticalAlignment::Center);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_fifthsName, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            heading.Children().Append(m_fifthsName);

            m_fifthsStaff = controls::Border{};
            m_fifthsStaff.VerticalAlignment(xaml::VerticalAlignment::Center);
            heading.Children().Append(m_fifthsStaff);
            card.Body.Children().Append(heading);

            ui::ResultList rows{};
            m_fifthsSignature = rows.Add(res::GetString(L"FifthsSignatureLabel"), copy);
            m_fifthsRelative = rows.Add(res::GetString(L"FifthsRelativeLabel"), copy);
            m_fifthsNotes = rows.Add(res::GetString(L"FifthsNotesLabel"), copy);
            m_fifthsNeighbors = rows.Add(res::GetString(L"FifthsNeighborsLabel"), copy);
            card.Body.Children().Append(rows.Root());

            card.Body.Children().Append(ui::MakeFieldHeader(res::GetString(L"FifthsChordsLabel")));

            m_fifthsChords = controls::VariableSizedWrapGrid{};
            m_fifthsChords.Orientation(controls::Orientation::Horizontal);
            m_fifthsChords.ItemWidth(84);
            m_fifthsChords.ItemHeight(56);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_fifthsChords, res::GetString(L"FifthsChordsLabel"));
            card.Body.Children().Append(m_fifthsChords);
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"FifthsChordsHelp")));

            auto open = ui::MakeSmallButton(res::GetString(L"FifthsOpenInChords"), L"\uE8A7", false, false);
            open.Click([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->ShowKeyOnChordsPage(s->m_fifthsKey, std::nullopt);
                    }
                });
            card.Body.Children().Append(open);

            m_fifthsMessages = MakeMessagePanel(page, res::GetString(L"FifthsMessagesName"),
                [weak = get_weak()](::midicalc::MessageFormat format)
                {
                    auto s = weak.get();
                    return s ? s->KeyMessages(s->m_fifthsKey, format) : std::vector<::midicalc::MidiMessage>{};
                }, true);
            card.Body.Children().Append(m_fifthsMessages->Root());

            columns->Add(card, 1);
        }

        // ---- well-known progressions in the key (both columns) ----
        columns->Add(BuildProgressionsCard(), 0, true);

        FifthsPage().Children().Append(columns->Root());
        m_columns.push_back(columns);

        // The jobs' colors are darker on a light background, so the wheel and the cards are
        // colored again when the theme changes.
        FifthsPage().ActualThemeChanged([weak = get_weak()](auto&&, auto&&)
            {
                if (auto s = weak.get(); s && s->m_fifths)
                {
                    s->m_fifths->SetColors(s->FifthsWheelColors());
                    s->UpdateFifths();
                }
            });

        m_fifths->Select(m_fifthsKey);
        UpdateFifths();
    }

    _Use_decl_annotations_
    std::vector<::midicalc::MidiMessage> MainWindow::KeyMessages(theory::MusicKey const& key, std::optional<::midicalc::MessageFormat> format)
    {
        auto const& settings = native::AppSettings::Current();
        auto const address = settings.OutputAddress();

        ::midicalc::MidiMessage signature{};
        signature.Label = std::wstring{ res::FormatString(L"MessageLabelKeySignature", std::wstring_view{ KeyName(key) }) };
        auto const words = theory::SetKeySignatureMessage(key, address.Group, address.Channel);
        signature.Words.assign(words.begin(), words.end());

        std::vector<::midicalc::MidiMessage> messages{ signature };

        // then the tonic chord, so Play sounds the key
        auto const chords = theory::ChordsInKey(key, false);

        if (!chords.empty())
        {
            auto const tonic = chords.front();
            auto notes = NoteMessages(theory::ChordNotes(tonic), tonic, format);
            messages.insert(messages.end(), notes.begin(), notes.end());
        }

        return messages;
    }

    void MainWindow::UpdateFifths() noexcept
    {
        try
        {
            if (!m_fifthsName)
            {
                return;
            }

            auto const& key = m_fifthsKey;
            auto const name = KeyName(key);
            auto const accidentals = theory::KeySignatureAccidentals(key).value_or(0);

            m_fifthsName.Text(name);
            m_fifthsStaff.Child(::midiapp::MakeKeySignatureStaff(accidentals, res::FormatString(L"FifthsStaffName", std::wstring_view{ name }), &Brush));
            m_fifthsSignature.Text(accidentals == 0 ? res::GetString(L"FifthsSignatureNone") : winrt::hstring{ SignatureNotes(accidentals) });
            m_fifthsRelative.Text(KeyName(Relative(key)));

            std::wstring notes{};

            for (auto const pitchClass : theory::ScalePitchClasses(key))
            {
                notes += (notes.empty() ? L"" : L" ") + theory::NoteNameInKey(pitchClass, &key);
            }

            m_fifthsNotes.Text(notes);
            m_fifthsNeighbors.Text(res::FormatString(L"FifthsNeighborsValue", std::wstring_view{ KeyName(Neighbor(key, -1)) }, std::wstring_view{ KeyName(Neighbor(key, 1)) }));

            // the chords, each opening on the Chords and scales page, with the mark of its job
            m_fifthsChords.Children().Clear();
            auto const light = LightTheme();

            for (auto const& chord : theory::ChordsInKey(key, false))
            {
                auto const chordName = theory::ChordName(chord, &key);
                auto const numeral = theory::RomanNumeral(chord, key);
                auto const function = theory::FunctionOf(chord, key).Function;

                controls::Button button{};
                button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                button.Margin(xaml::Thickness{ 0, 0, 6, 6 });

                controls::StackPanel words{};
                words.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                controls::TextBlock big{};
                big.Text(chordName);
                big.FontSize(15);
                big.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                big.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                controls::StackPanel small{};
                small.Orientation(controls::Orientation::Horizontal);
                small.Spacing(3);
                small.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                controls::TextBlock shape{};
                shape.Text(ui::FunctionShape(function));
                shape.FontSize(9);
                shape.VerticalAlignment(xaml::VerticalAlignment::Center);
                shape.Foreground(media::SolidColorBrush{ ui::FunctionColor(function, light) });
                small.Children().Append(shape);

                controls::TextBlock numeralText{};
                numeralText.Text(numeral);
                numeralText.FontSize(11);
                numeralText.Foreground(Brush(L"TextFillColorTertiaryBrush"));
                small.Children().Append(numeralText);

                words.Children().Append(big);
                words.Children().Append(small);
                button.Content(words);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(button, res::FormatString(L"KeyChordName", std::wstring_view{ chordName }, std::wstring_view{ numeral }));
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetHelpText(button, res::GetString(theory::ChordFunctionKey(function, native::AppSettings::Current().ChordTheoryTerms())));

                button.Click([weak = get_weak(), chord](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->ShowKeyOnChordsPage(s->m_fifthsKey, chord);
                        }
                    });

                m_fifthsChords.Children().Append(button);
            }

            if (m_fifthsMessages)
            {
                m_fifthsMessages->Show(KeyMessages(key, std::nullopt), res::FormatString(L"FifthsMessagesCopyLabel", std::wstring_view{ name }));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the key.")

        UpdateNextChords();
        UpdateProgressions();
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::FifthsKeyName(theory::MusicKey const& key)
    {
        return KeyName(key);
    }

    _Use_decl_annotations_
    void MainWindow::ChooseFifthsKey(theory::MusicKey const& key) noexcept
    {
        try
        {
            m_fifthsKey = key;
            m_fifthsChord.reset();
            SoundChord(std::nullopt, 0);

            if (m_fifths)
            {
                m_fifths->Select(key);
            }

            UpdateFifths();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to choose the key on the circle of fifths.")
    }

    _Use_decl_annotations_
    void MainWindow::ShowKeyOnChordsPage(theory::MusicKey const& key, std::optional<theory::ChordSymbol> const& chord) noexcept
    {
        try
        {
            if (m_keyRoot && m_keyScale)
            {
                m_keyRoot.SelectedIndex(key.Root % 12);
                m_keyScale.SelectedIndex(static_cast<int32_t>(key.Scale));
            }

            if (chord && m_chordText)
            {
                m_chordText.Text(theory::ChordName(*chord, &key));
            }

            ShowPage(native::MultitoolPage::Chords);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the key on the Chords and scales page.")
    }
}
