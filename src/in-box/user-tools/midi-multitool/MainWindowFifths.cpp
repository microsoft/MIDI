// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Circle of fifths: the wheel on the left, and on the right what's in the chosen key: its key
// signature, relative key, notes, neighbors on the circle, and chords, which open on the Chords
// and scales page. Its MIDI messages are the key as a MIDI 2.0 Set Key Signature, and its tonic
// chord.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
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

        // ---- the wheel (left) ----
        {
            auto card = ui::MakeCard(res::GetString(L"FifthsWheelTitle"), L"\uE7F7");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"FifthsWheelHelp")));

            ::midiapp::ChordWheelColors colors{};
            colors.Brush = &Brush;

            m_fifths = ::midiapp::ChordWheel::Create(res::GetString(L"FifthsWheelName"), colors, ::midiapp::ChordWheelMode::Keys);
            m_fifths->KeyChosen = [weak = get_weak()](theory::MusicKey const& key)
                {
                    if (auto s = weak.get())
                    {
                        s->m_fifthsKey = key;
                        s->UpdateFifths();
                    }
                };

            card.Body.Children().Append(m_fifths->Root());
            columns->Add(card, 0);
        }

        // ---- what's in the key (right) ----
        {
            auto card = ui::MakeCard(res::GetString(L"FifthsInfoTitle"), L"\uE8FD");

            m_fifthsName = controls::TextBlock{};
            m_fifthsName.FontSize(28);
            m_fifthsName.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
            m_fifthsName.IsTextSelectionEnabled(true);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_fifthsName, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            card.Body.Children().Append(m_fifthsName);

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
                });
            card.Body.Children().Append(m_fifthsMessages->Root());

            columns->Add(card, 1);
        }

        FifthsPage().Children().Append(columns->Root());
        m_columns.push_back(columns);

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
            m_fifthsSignature.Text(accidentals == 0 ? res::GetString(L"FifthsSignatureNone") : winrt::hstring{ SignatureNotes(accidentals) });
            m_fifthsRelative.Text(KeyName(Relative(key)));

            std::wstring notes{};

            for (auto const pitchClass : theory::ScalePitchClasses(key))
            {
                notes += (notes.empty() ? L"" : L" ") + theory::NoteNameInKey(pitchClass, &key);
            }

            m_fifthsNotes.Text(notes);
            m_fifthsNeighbors.Text(res::FormatString(L"FifthsNeighborsValue", std::wstring_view{ KeyName(Neighbor(key, -1)) }, std::wstring_view{ KeyName(Neighbor(key, 1)) }));

            // the chords, each opening on the Chords and scales page
            m_fifthsChords.Children().Clear();

            for (auto const& chord : theory::ChordsInKey(key, false))
            {
                auto const chordName = theory::ChordName(chord, &key);
                auto const numeral = theory::RomanNumeral(chord, key);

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

                controls::TextBlock small{};
                small.Text(numeral);
                small.FontSize(11);
                small.Foreground(Brush(L"TextFillColorTertiaryBrush"));
                small.HorizontalAlignment(xaml::HorizontalAlignment::Center);

                words.Children().Append(big);
                words.Children().Append(small);
                button.Content(words);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(button, res::FormatString(L"KeyChordName", std::wstring_view{ chordName }, std::wstring_view{ numeral }));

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
