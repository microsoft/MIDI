// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Guitar and strings: name a chord from the fretboard, the shapes for a chord, guitar tab as
// notes and MIDI, and where a capo and the frets put you. Guitar, bass, ukulele, mandolin,
// banjo, violin, viola and cello, in the tunings midi-app-shared StringInstruments knows.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "CalcPitch.h"
#include "CalcText.h"
#include "ChordPictures.h"
#include "FretboardView.h"
#include "StringResources.h"

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace text = ::midimultitool::text;
namespace theory = ::midiapp;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // how far apart Play puts the columns of tab, and how long each sounds
        constexpr uint32_t TabStepMilliseconds = 400;
        constexpr uint32_t TabNoteMilliseconds = 360;

        constexpr size_t MaximumShapes = 8;

        theory::StringTuningInfo const& CurrentTuning()
        {
            return theory::TuningInfo(static_cast<theory::StringTuning>(native::AppSettings::Current().StringTuning()));
        }

        // the first few names that fit the notes: "C", "Am7/C"
        std::wstring ChordNames(_In_ std::vector<uint8_t> const& notes)
        {
            std::wstring names{};
            size_t count{ 0 };

            for (auto const& chord : theory::NameChords(notes))
            {
                if (count++ == 3)
                {
                    break;
                }

                names += (names.empty() ? L"" : L", ") + theory::ChordName(chord, nullptr);
            }

            return names;
        }
    }

    void MainWindow::BuildStringsPage()
    {
        auto const page = res::GetString(L"PageStrings");
        auto const copy = CopyFor(page);
        auto columns = std::make_shared<ui::CardColumns>();
        auto const& settings = native::AppSettings::Current();

        // ---- the fretboard (full width) ----
        {
            auto card = ui::MakeCard(res::GetString(L"StringsBoardTitle"), L"\uE8D6");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"StringsBoardHelp")));

            std::vector<winrt::hstring> tunings{};

            for (auto const& tuning : theory::StringTunings())
            {
                tunings.push_back(res::GetString(tuning.NameKey));
            }

            m_stringTuning = ui::MakeComboBox(res::GetString(L"StringsTuningLabel"), tunings, settings.StringTuning(), 260);
            m_stringCapo = ui::MakeNumberBox(res::GetString(L"StringsCapoLabel"), settings.Capo(), 0, 12, 90);
            m_stringCapo.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);

            auto clear = ui::MakeSmallButton(res::GetString(L"NameChordClear"), L"\uE894", false, true);
            clear.VerticalAlignment(xaml::VerticalAlignment::Bottom);
            clear.Click([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->m_fretboard->Clear();
                        s->UpdateFretboard();
                    }
                });

            card.Body.Children().Append(ui::MakeFieldRow({ m_stringTuning, m_stringCapo, clear }));

            m_fretboard = std::make_shared<ui::FretboardView>(res::GetString(L"StringsBoardName"),
                [weak = get_weak()]()
                {
                    if (auto s = weak.get())
                    {
                        s->UpdateFretboard();
                    }
                });
            card.Body.Children().Append(m_fretboard->Root());

            ui::ResultList results{};
            m_fretboardNames = results.Add(res::GetString(L"StringsNamesLabel"), copy);
            m_fretboardNotes = results.Add(res::GetString(L"StringsNotesLabel"), copy);
            m_fretboardShape = results.Add(res::GetString(L"StringsShapeLabel"), copy, true);
            card.Body.Children().Append(results.Root());

            m_fretboardTab = controls::TextBlock{};
            m_fretboardTab.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
            m_fretboardTab.FontSize(13);
            m_fretboardTab.IsTextSelectionEnabled(true);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_fretboardTab, res::GetString(L"StringsTabName"));
            card.Body.Children().Append(m_fretboardTab);

            m_fretboardMessages = MakeMessagePanel(page, res::GetString(L"StringsBoardMessagesName"),
                [weak = get_weak()](::midicalc::MessageFormat format)
                {
                    auto s = weak.get();

                    if (!s)
                    {
                        return std::vector<::midicalc::MidiMessage>{};
                    }

                    auto const notes = theory::VoicingNotes(CurrentTuning(), s->m_fretboard->Current(), native::AppSettings::Current().Capo());
                    auto const names = theory::NameChords(notes);
                    return s->NoteMessages(notes, names.empty() ? std::nullopt : std::optional<theory::ChordSymbol>{ names.front() }, format);
                });
            card.Body.Children().Append(m_fretboardMessages->Root());

            auto changed = [weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->StringsTuningChanged();
                    }
                };
            m_stringTuning.SelectionChanged(changed);
            m_stringCapo.ValueChanged(changed);

            columns->Add(card, 0, true);
        }

        // ---- chord shapes (left) ----
        {
            auto card = ui::MakeCard(res::GetString(L"StringsShapesTitle"), L"\uE80A");
            m_shapeChord = ui::MakeTextBox(res::GetString(L"ChordLabel"), L"G", 180);
            card.Body.Children().Append(m_shapeChord);

            m_shapeList = controls::VariableSizedWrapGrid{};
            m_shapeList.Orientation(controls::Orientation::Horizontal);
            m_shapeList.ItemWidth(132);
            m_shapeList.ItemHeight(168);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_shapeList, res::GetString(L"StringsShapesTitle"));
            card.Body.Children().Append(m_shapeList);

            m_shapeProblem = ui::MakeHelp(L"");
            card.Body.Children().Append(m_shapeProblem);
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"StringsShapesHelp")));

            m_shapeChord.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get()) s->UpdateShapes(); });
            columns->Add(card, 0);
        }

        // ---- tab to notes (right) ----
        {
            auto card = ui::MakeCard(res::GetString(L"StringsTabTitle"), L"\uE8A5");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"StringsTabHelp")));

            m_tabInput = controls::TextBox{};
            m_tabInput.Header(ui::MakeFieldHeader(res::GetString(L"StringsTabInputLabel")));
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_tabInput, res::GetString(L"StringsTabInputLabel"));
            m_tabInput.AcceptsReturn(true);
            m_tabInput.IsSpellCheckEnabled(false);
            m_tabInput.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
            m_tabInput.FontSize(13);
            m_tabInput.Height(170);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(m_tabInput, res::GetString(L"StringsTabInputLabel"));
            card.Body.Children().Append(m_tabInput);

            m_tabResult = controls::TextBlock{};
            m_tabResult.TextWrapping(xaml::TextWrapping::Wrap);
            m_tabResult.IsTextSelectionEnabled(true);
            m_tabResult.FontSize(13);
            winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(m_tabResult, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
            card.Body.Children().Append(m_tabResult);

            m_tabMessages = MakeMessagePanel(page, res::GetString(L"StringsTabMessagesName"),
                [weak = get_weak()](::midicalc::MessageFormat format)
                {
                    auto s = weak.get();
                    return s ? s->TabMessages(format) : std::vector<::midicalc::MidiMessage>{};
                });
            card.Body.Children().Append(m_tabMessages->Root());

            m_tabInput.TextChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get()) s->UpdateTab(); });
            columns->Add(card, 1);
        }

        // ---- capo and fret positions (right) ----
        {
            auto card = ui::MakeCard(res::GetString(L"StringsCapoTitle"), L"\uE7C1");
            card.Body.Children().Append(ui::MakeHelp(res::GetString(L"StringsCapoHelp")));

            std::vector<winrt::hstring> roots{};

            for (uint8_t pitchClass = 0; pitchClass < 12; ++pitchClass)
            {
                roots.push_back(winrt::hstring{ theory::NoteNameInKey(pitchClass, nullptr) });
            }

            m_capoShapes = ui::MakeComboBox(res::GetString(L"StringsCapoShapesLabel"), roots, 7, 90);
            m_capoResult = controls::TextBlock{};
            m_capoResult.IsTextSelectionEnabled(true);
            card.Body.Children().Append(ui::MakeFieldRow({ m_capoShapes, ui::MakeInlineText(m_capoResult, false) }));

            m_scaleLength = ui::MakeNumberBox(res::GetString(L"StringsScaleLabel"), settings.ScaleLength(), 100, 2000, 140);
            card.Body.Children().Append(m_scaleLength);

            ui::ResultList frets{};

            for (size_t i = 0; i < m_fretDistances.size(); ++i)
            {
                m_fretDistances[i] = frets.Add(res::FormatString(L"StringsFretLabel", static_cast<int32_t>(i + 1)), copy);
            }

            card.Body.Children().Append(frets.Root());

            m_capoShapes.SelectionChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get()) s->UpdateCapo(); });
            m_scaleLength.ValueChanged([weak = get_weak()](auto&&, auto&&) { if (auto s = weak.get()) s->UpdateCapo(); });
            columns->Add(card, 1);
        }

        StringsPage().Children().Append(columns->Root());
        m_columns.push_back(columns);

        // an example to start from: a riff over a C chord
        m_tabInput.Text(L"e|-----0-----0---|\r\nB|---1---1-----1-|\r\nG|-0-------0-----|\r\nD|---------------|\r\nA|-3-------3-----|\r\nE|---------------|");

        StringsTuningChanged();
    }

    void MainWindow::StringsTuningChanged() noexcept
    {
        try
        {
            auto& settings = native::AppSettings::Current();

            if (m_stringTuning.SelectedIndex() >= 0)
            {
                settings.StringTuning(m_stringTuning.SelectedIndex());
            }

            if (!std::isnan(m_stringCapo.Value()))
            {
                settings.Capo(static_cast<int32_t>(std::lround(m_stringCapo.Value())));
            }

            m_fretboard->SetTuning(CurrentTuning(), settings.Capo(), settings.MiddleCOctave());

            // the chord chart draws its shapes for the same instrument
            UpdateChordChart();

            // the first shape of the chord in Chord shapes, so the neck isn't empty
            UpdateShapes();
            UpdateFretboard();
            UpdateTab();
            UpdateCapo();
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to change the instrument.")
    }

    void MainWindow::UpdateFretboard() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();
            auto const& tuning = CurrentTuning();
            auto const voicing = m_fretboard->Current();
            auto const notes = theory::VoicingNotes(tuning, voicing, settings.Capo());

            std::wstring names{ ChordNames(notes) };
            std::wstring noteList{};

            for (auto const note : notes)
            {
                noteList += (noteList.empty() ? L"" : L" ") + ::midicalc::NoteName(note, settings.MiddleCOctave(), false);
            }

            m_fretboardNames.Text(names.empty() ? res::GetString(notes.size() < 2 ? L"NameChordPickNotes" : L"NameChordNone") : winrt::hstring{ names });
            m_fretboardNotes.Text(noteList.empty() ? winrt::hstring{ L"\u2014" } : winrt::hstring{ noteList });
            m_fretboardShape.Text(notes.empty() ? winrt::hstring{ L"\u2014" } : winrt::hstring{ ui::ShapeText(voicing) });
            m_fretboardTab.Text(notes.empty() ? winrt::hstring{} : winrt::hstring{ theory::VoicingTab(tuning, voicing) });

            if (m_fretboardMessages)
            {
                auto const named = theory::NameChords(notes);
                m_fretboardMessages->Show(NoteMessages(notes, named.empty() ? std::nullopt : std::optional<theory::ChordSymbol>{ named.front() }),
                    res::GetString(L"NotesMessagesCopyLabel"));
            }
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to name the notes on the fretboard.")
    }

    void MainWindow::UpdateShapes() noexcept
    {
        try
        {
            m_shapeList.Children().Clear();

            auto const parsed = theory::ParseChordName(m_shapeChord.Text());

            if (!parsed || parsed->NoChord)
            {
                m_shapeProblem.Text(m_shapeChord.Text().empty() ? winrt::hstring{} : res::FormatString(L"ChordNotUnderstood", std::wstring_view{ m_shapeChord.Text() }));
                m_shapeProblem.Foreground(::midiapp::ThemeBrushes::Current().Get(L"SystemFillColorCriticalBrush"));
                return;
            }

            auto const& settings = native::AppSettings::Current();
            auto const& tuning = CurrentTuning();
            auto const chord = parsed->Chord;
            auto const pitchClasses = theory::ChordPitchClasses(chord);
            auto const shapes = theory::ChordVoicings(tuning, pitchClasses, chord.Bass.value_or(chord.Root), settings.Capo(), MaximumShapes);
            auto const name = theory::ChordName(chord, nullptr);

            m_shapeProblem.Text(shapes.empty() ? res::FormatString(L"StringsNoShapes", name) : winrt::hstring{});
            m_shapeProblem.Foreground(::midiapp::ThemeBrushes::Current().Get(L"TextFillColorSecondaryBrush"));

            for (auto const& shape : shapes)
            {
                auto const text = ui::ShapeText(shape);
                auto const label = res::FormatString(L"StringsShapeName", name, text);

                controls::Button button{};
                button.Padding(xaml::Thickness{ 6 });
                button.Margin(xaml::Thickness{ 0, 0, 8, 8 });
                button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                button.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(button, label);
                controls::ToolTipService::SetToolTip(button, winrt::box_value(winrt::hstring{ theory::VoicingTab(tuning, shape) }));

                controls::StackPanel content{};
                content.Spacing(4);
                content.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                content.Children().Append(ui::MakeChordBox(tuning, shape, label));

                controls::TextBlock caption{};
                caption.Text(text);
                caption.FontSize(12);
                caption.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                caption.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
                content.Children().Append(caption);
                button.Content(content);

                // a shape goes onto the fretboard above
                button.Click([weak = get_weak(), shape](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->m_fretboard->Show(shape);
                            s->UpdateFretboard();
                        }
                    });

                m_shapeList.Children().Append(button);
            }

            if (!shapes.empty() && m_fretboard && theory::VoicingNotes(tuning, m_fretboard->Current(), settings.Capo()).empty())
            {
                m_fretboard->Show(shapes.front());
            }
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to find the chord's shapes.")
    }

    std::vector<::midicalc::MidiMessage> MainWindow::TabMessages(std::optional<::midicalc::MessageFormat> formatOverride)
    {
        auto const& settings = native::AppSettings::Current();
        auto const format = formatOverride.value_or(settings.MessageFormat());
        auto const address = settings.OutputAddress();
        auto const parsed = theory::ParseTab(m_tabInput.Text(), CurrentTuning(), settings.Capo());

        std::vector<::midicalc::MidiMessage> messages{};

        for (size_t column = 0; column < parsed.Columns.size(); ++column)
        {
            auto const at = static_cast<uint32_t>(column) * TabStepMilliseconds;

            for (auto const note : parsed.Columns[column])
            {
                auto on = ::midicalc::NoteOnMessage(format, address, note, settings.Velocity(), std::nullopt,
                    std::wstring{ res::FormatString(L"StringsTabNoteOn", static_cast<int32_t>(column + 1), ::midicalc::NoteName(note, settings.MiddleCOctave(), false), note) });
                on.AtMilliseconds = at;
                messages.push_back(std::move(on));
            }

            for (auto const note : parsed.Columns[column])
            {
                auto off = ::midicalc::NoteOffMessage(format, address, note,
                    std::wstring{ res::FormatString(L"StringsTabNoteOff", static_cast<int32_t>(column + 1), ::midicalc::NoteName(note, settings.MiddleCOctave(), false), note) });
                off.AtMilliseconds = at + TabNoteMilliseconds;
                messages.push_back(std::move(off));
            }
        }

        return messages;
    }

    void MainWindow::UpdateTab() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();
            auto const& tuning = CurrentTuning();
            auto const parsed = theory::ParseTab(m_tabInput.Text(), tuning, settings.Capo());

            if (!parsed.Succeeded())
            {
                m_tabResult.Text(parsed.WrongStringCount == std::numeric_limits<size_t>::max()
                    ? res::GetString(L"StringsTabNone")
                    : res::FormatString(L"StringsTabWrongCount", parsed.WrongStringCount, static_cast<int32_t>(tuning.Count)));
                m_tabMessages->Show({}, {});
                return;
            }

            std::wstring lines{};

            for (size_t column = 0; column < parsed.Columns.size(); ++column)
            {
                std::wstring notes{};

                for (auto const note : parsed.Columns[column])
                {
                    notes += (notes.empty() ? L"" : L" ") + ::midicalc::NoteName(note, settings.MiddleCOctave(), false);
                }

                auto const names = parsed.Columns[column].size() >= 2 ? ChordNames(parsed.Columns[column]) : std::wstring{};
                lines += std::wstring{ names.empty()
                    ? res::FormatString(L"StringsTabColumn", static_cast<int32_t>(column + 1), notes)
                    : res::FormatString(L"StringsTabColumnChord", static_cast<int32_t>(column + 1), notes, names) } + L"\n";
            }

            m_tabResult.Text(lines);
            m_tabMessages->Show(TabMessages(std::nullopt), res::GetString(L"StringsTabCopyLabel"));
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to read the tab.")
    }

    void MainWindow::UpdateCapo() noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();

            if (!std::isnan(m_scaleLength.Value()))
            {
                native::AppSettings::Current().ScaleLength(m_scaleLength.Value());
            }

            auto const shapes = static_cast<uint8_t>((std::max)(m_capoShapes.SelectedIndex(), 0));
            auto const sounds = static_cast<uint8_t>((shapes + settings.Capo()) % 12);
            m_capoResult.Text(res::FormatString(L"StringsCapoResult", settings.Capo(), theory::NoteNameInKey(sounds, nullptr)));

            auto const length = settings.ScaleLength();

            for (size_t i = 0; i < m_fretDistances.size(); ++i)
            {
                auto const fret = static_cast<int32_t>(i + 1);
                auto const fromNut = theory::FretDistance(length, fret);
                auto const fromLast = fromNut - theory::FretDistance(length, fret - 1);
                m_fretDistances[i].Text(res::FormatString(L"StringsFretValue", text::Number(fromNut, 1), text::Number(fromNut / 25.4, 2), text::Number(fromLast, 1)));
            }
        }
        MIDI_MULTITOOL_CATCH_AND_LOG(L"Unable to place the capo and frets.")
    }
}
