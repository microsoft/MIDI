// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Chords window's Map view (chord-editor-proposal.md, section 3): the circle of fifths with the
// key's chords in their jobs' colors, and beside it the chords that could go at the window's place,
// from safe to adventurous: Expected, Colorful, Bold, and Variations of the chord there now. Each
// card says in a few words why it's there, and the line under the wheel says it in a sentence.
// Pointing at a chord plays it, and clicking uses it.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "ChordWordsText.h"
#include "DialogParts.h"
#include "Harmony.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // Beside the wheel: four cards across, each about 96 by 54, as the comp draws them.
        constexpr double MapSideWidth = 402.0;
        constexpr double MapCardHeight = 54.0;
        constexpr double MapCardGap = 6.0;
        constexpr int32_t MapCardsAcross = 4;

        // The wheel's own size before it's scaled to the window. Its names are drawn a little
        // larger than at its full size, so they stay easy to read.
        constexpr double MapWheelSize = 310.0;

        // Reserve the space so changing the explanation doesn't resize the wheel.
        constexpr double MapExplainHeight = 50.0;

        // The ear the comp puts before the line.
        constexpr wchar_t MapEarGlyph[] = L"\uE767";

        // The chord at the window's place with another name. Its place on the row stays.
        seq::ChordEvent WithChord(_In_ seq::ChordEvent now, _In_ midiapp::ChordSymbol const& chord)
        {
            now.Root = chord.Root;
            now.Type = chord.Type;
            now.Bass = chord.Bass;
            return now;
        }

        seq::ChordEvent EventOf(_In_ midiapp::ChordSymbol const& chord)
        {
            return WithChord(seq::ChordEvent{}, chord);
        }

        // One row of cards beside the wheel.
        struct MapLane
        {
            wchar_t const* Id{};
            wchar_t const* NameKey{};
            winrt::hstring Detail{};
            std::vector<midiapp::ChordSuggestion> const* Chords{};
            bool Ranked{ false };
        };
    }

    midiapp::ChordPlace MainWindow::ChordsMapPlace() const
    {
        midiapp::ChordPlace place{};
        place.Sevenths = m_chords && m_chords->UseSevenths;

        if (!m_doc.Harmony)
        {
            return place;
        }

        if (auto const key = ChordsPaneKey())
        {
            place.Key = seq::MusicKeyOf(*key);
        }

        auto const& chords = m_doc.Harmony->Chords;
        auto const target = ChordsPaneTarget();
        auto tick = ChordsPanePlace();

        if (target.Shows == seq::ChordsShows::Chord && target.Index < chords.size())
        {
            auto const index = static_cast<size_t>(target.Index);
            tick = chords[index].Tick;
            place.Current = seq::ChordSymbolOf(chords[index]);

            if (index > 0)
            {
                place.Previous = seq::ChordSymbolOf(chords[index - 1]);
            }

            if (index + 1 < chords.size())
            {
                place.Next = seq::ChordSymbolOf(chords[index + 1]);
            }
        }
        else
        {
            // The row is kept in order, so the chords either side are found by their ticks.
            auto const before = std::lower_bound(chords.begin(), chords.end(), tick,
                [](seq::ChordEvent const& chord, int64_t at) { return chord.Tick < at; });
            auto const after = std::upper_bound(chords.begin(), chords.end(), tick,
                [](int64_t at, seq::ChordEvent const& chord) { return at < chord.Tick; });

            if (before != chords.begin())
            {
                place.Previous = seq::ChordSymbolOf(*std::prev(before));
            }

            if (after != chords.end())
            {
                place.Next = seq::ChordSymbolOf(*after);
            }
        }

        place.PhraseBar = seq::BarPositionAtTick(m_doc.Meter, std::max<int64_t>(0, tick)).Bar - 1;
        return place;
    }

    midiapp::ChordWheelColors MainWindow::ChordsWheelColors()
    {
        auto const& palette = m_palette;

        midiapp::ChordWheelColors colors{};
        colors.Brush = [weak = get_weak()](wchar_t const* brushKey) -> media::Brush
        {
            auto const window = weak.get();
            return window ? window->ChordsBrush(brushKey) : media::Brush{ nullptr };
        };
        colors.Functions = { FunctionColor(midiapp::ChordFunction::Tonic, palette.Light), FunctionColor(midiapp::ChordFunction::Predominant, palette.Light),
            FunctionColor(midiapp::ChordFunction::Dominant, palette.Light) };
        colors.Star = palette.Caution;
        colors.Playing = palette.Play;
        return colors;
    }

    void MainWindow::ShowChordsMapPlaying() noexcept
    {
        try
        {
            auto const pane = m_chords;

            if (!pane || !pane->KeyWheel || pane->KeyWheel->Mode() != midiapp::ChordWheelMode::Chords)
            {
                return;
            }

            std::optional<midiapp::CirclePlace> playing{};

            if (pane->PlayingIndex && m_doc.Harmony && *pane->PlayingIndex < m_doc.Harmony->Chords.size())
            {
                playing = midiapp::PlaceOfChord(seq::ChordSymbolOf(m_doc.Harmony->Chords[*pane->PlayingIndex]));
            }

            pane->KeyWheel->ShowPlaying(playing);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the chord playing on the Chords window's wheel.")
    }

    xaml::FrameworkElement MainWindow::BuildChordsMap()
    {
        auto const pane = m_chords;
        auto const& palette = m_palette;
        auto const key = ChordsPaneKey();

        if (!key || !ChordsPaneChord())
        {
            controls::StackPanel none{};
            none.Children().Append(Hint(palette, res::GetString(L"ChordsMapNoKey")));
            return none;
        }

        auto const place = ChordsMapPlace();
        auto const rows = midiapp::SuggestChords(place);
        auto const theory = seq::AppSettings::Current().ChordTheoryTerms();
        auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
        auto const musicKey = seq::MusicKeyOf(*key);
        auto const keyName = KeyDisplayName(*key);

        // Chords and notes are named the way the rest of the window names them: in the key, and
        // following Note names in Settings.
        midiapp::ChordWording wording{};
        wording.Theory = theory;
        wording.ChordName = [songKey = *key](midiapp::ChordSymbol const& chord) { return seq::ChordName(EventOf(chord), &songKey); };
        wording.NoteName = [songKey = *key](uint8_t pitchClass) { return seq::SpellPitchClass(pitchClass, &songKey); };

        auto const nameOf = [wording](midiapp::ChordSymbol const& chord) { return winrt::hstring{ wording.ChordName(chord) }; };
        auto const numeralOf = [songKey = *key](midiapp::ChordSymbol const& chord) { return winrt::hstring{ seq::RomanNumeral(EventOf(chord), songKey) }; };
        auto const sentenceFunction = [theory](midiapp::ChordRole const& role) { return res::GetString(midiapp::ChordSentenceFunctionKey(role, theory)); };

        auto const inContext = [place, nameOf, wording, theory, sentenceFunction](midiapp::ChordSymbol const& chord, winrt::hstring text)
        {
            if (place.Previous)
            {
                std::vector<std::wstring> notes;
                for (auto const note : midiapp::CommonToneNotes(*place.Previous, chord))
                {
                    notes.push_back(wording.NoteName(note));
                }
                auto const format = notes.empty() ? (theory ? L"ChordsMapNoneFormat" : L"ChordsMapNonePlainFormat") :
                    notes.size() == 1 ? (theory ? L"ChordsMapOneFormat" : L"ChordsMapOnePlainFormat") :
                    (theory ? L"ChordsMapCommonFormat" : L"ChordsMapCommonPlainFormat");
                text = res::FormatString(format, text, nameOf(*place.Previous), dialogparts::JoinNames(notes));
            }
            if (place.Next)
            {
                text = res::FormatString(L"ChordsMapNextFormat", text, nameOf(*place.Next),
                    sentenceFunction(midiapp::FunctionOf(*place.Next, place.Key)));
            }
            return text;
        };

        auto const explainSuggestion = [&](midiapp::ChordSuggestion const& suggestion)
        {
            auto const text = suggestion.Reason == midiapp::SuggestionReason::CommonTones ?
                res::FormatString(L"ChordsMapIdentityFormat", nameOf(suggestion.Chord), numeralOf(suggestion.Chord), sentenceFunction(suggestion.Role)) :
                res::FormatString(L"ChordsMapExplainFormat", nameOf(suggestion.Chord), numeralOf(suggestion.Chord), sentenceFunction(suggestion.Role),
                    midiapp::ChordPhraseText(midiapp::SuggestionSentence(suggestion, place, wording)));
            return inContext(suggestion.Chord, text);
        };

        // What the line says for each chord on the wheel: why a suggestion fits, or whether
        // another chord is in the key. The first row a chord is in says why.
        std::vector<std::pair<midiapp::ChordSymbol, winrt::hstring>> explained{};

        for (auto const* row : { &rows.Expected, &rows.Colorful, &rows.Bold, &rows.Variations })
        {
            for (auto const& suggestion : *row)
            {
                if (std::none_of(explained.begin(), explained.end(), [&suggestion](auto const& known) { return known.first == suggestion.Chord; }))
                {
                    explained.emplace_back(suggestion.Chord, explainSuggestion(suggestion));
                }
            }
        }

        auto const explainChord = [explained, nameOf, numeralOf, sentenceFunction, musicKey, keyName, theory, inContext](midiapp::ChordSymbol const& chord)
        {
            for (auto const& [known, text] : explained)
            {
                if (known == chord)
                {
                    return text;
                }
            }

            if (midiapp::ChordIsInKey(chord, musicKey))
            {
                return inContext(chord, res::FormatString(theory ? L"ChordsMapInKeyFormat" : L"ChordsMapInKeyFormatPlain",
                    nameOf(chord), numeralOf(chord), sentenceFunction(midiapp::FunctionOf(chord, musicKey)), keyName));
            }

            return inContext(chord, res::FormatString(theory ? L"ChordsMapOutsideKeyFormat" : L"ChordsMapOutsideKeyFormatPlain", nameOf(chord), numeralOf(chord), keyName));
        };

        auto const remember = [&pane](std::wstring const& id, controls::Control const& control)
        {
            automation::AutomationProperties::SetAutomationId(control, winrt::hstring{ id });
            pane->Focusable.emplace_back(id, winrt::make_weak(control));
        };

        // The line under the wheel follows the pointer and the keyboard focus.
        auto const explainOn = [this](controls::Control const& control, winrt::hstring const& text)
        {
            auto const show = ChordsHandler([text](MainWindow& window) { SetText(window.m_chords->MapExplain, text); });
            auto const hide = ChordsHandler([](MainWindow& window) { SetText(window.m_chords->MapExplain, res::GetString(L"ChordsMapHint")); });
            control.PointerEntered([show](auto&&, auto&&) { show(); });
            control.PointerExited([hide](auto&&, auto&&) { hide(); });
            control.GotFocus([show](auto&&, auto&&) { show(); });
            control.LostFocus([hide](auto&&, auto&&) { hide(); });
        };

        controls::StackPanel view{};
        view.Spacing(10);

        controls::Grid row{};
        row.ColumnSpacing(16);
        AddColumn(row, 0);
        AddColumn(row, -1);

        // ---- the wheel ----
        {
            std::vector<midiapp::ChordWheelMark> marks{};

            auto const markAt = [&marks](midiapp::CirclePlace const& at) -> midiapp::ChordWheelMark*
            {
                auto const found = std::find_if(marks.begin(), marks.end(), [&at](midiapp::ChordWheelMark const& mark) { return mark.Place == at; });
                return found != marks.end() ? &*found : nullptr;
            };

            auto const describe = [&](midiapp::ChordSymbol const& chord, midiapp::ChordFunction function, bool outside)
            {
                std::wstring said{ res::FormatString(L"ChordsPadNameFormat", nameOf(chord), numeralOf(chord), ChordFunctionText(function)) };
                return outside ? said + L", " + std::wstring{ ChordOutsideKeyText() } : said;
            };

            // The key's own chords, in their jobs' colors.
            for (auto const& inKey : midiapp::ChordsInKey(musicKey, place.Sevenths))
            {
                auto const at = midiapp::PlaceOfChord(inKey);

                if (markAt(at) == nullptr)
                {
                    auto const function = midiapp::FunctionOf(inKey, musicKey).Function;
                    midiapp::ChordWheelMark mark{};
                    mark.Place = at;
                    mark.Chord = inKey;
                    mark.Function = function;
                    mark.Description = describe(inKey, function, false);
                    marks.push_back(std::move(mark));
                }
            }

            // Numbers on the Expected chords, in order.
            for (size_t i = 0; i < rows.Expected.size(); ++i)
            {
                auto const& suggestion = rows.Expected[i];
                auto const at = midiapp::PlaceOfChord(suggestion.Chord);
                auto mark = markAt(at);

                if (mark != nullptr && mark->Rank > 0)
                {
                    continue;
                }

                if (mark == nullptr)
                {
                    marks.push_back(midiapp::ChordWheelMark{ .Place = at });
                    mark = &marks.back();
                }

                mark->Chord = suggestion.Chord;
                mark->Rank = static_cast<uint8_t>(i + 1);
                mark->Star = suggestion.Borrowed;
                mark->Description = describe(suggestion.Chord, suggestion.Role.Function, suggestion.Borrowed);
            }

            // Stars on the Colorful and Bold chords from outside the key, where nothing else is.
            for (auto const* lane : { &rows.Colorful, &rows.Bold })
            {
                for (auto const& suggestion : *lane)
                {
                    auto const at = midiapp::PlaceOfChord(suggestion.Chord);

                    if (suggestion.Borrowed && markAt(at) == nullptr)
                    {
                        marks.push_back(midiapp::ChordWheelMark{ .Place = at, .Chord = suggestion.Chord, .Star = true,
                            .Description = describe(suggestion.Chord, suggestion.Role.Function, true) });
                    }
                }
            }

            // The chord being edited, by its own name, even when nothing else marks its place.
            std::optional<midiapp::CirclePlace> current{};

            if (place.Current)
            {
                current = midiapp::PlaceOfChord(*place.Current);

                if (markAt(*current) == nullptr)
                {
                    auto const outside = !midiapp::ChordIsInKey(*place.Current, musicKey);
                    marks.push_back(midiapp::ChordWheelMark{ .Place = *current, .Chord = *place.Current, .Star = outside,
                        .Description = describe(*place.Current, midiapp::FunctionOf(*place.Current, musicKey).Function, outside) });
                }
            }

            pane->KeyWheel = midiapp::ChordWheel::Create(res::GetString(L"ChordsMapWheelName"), ChordsWheelColors(), midiapp::ChordWheelMode::Chords, MapWheelSize);
            pane->KeyWheel->ShowChords(musicKey, marks, current, keyName, res::GetString(L"ChordsMapCenterDetail"));

            auto const generation = pane->Generation;

            pane->KeyWheel->ChordPointed = [weak = get_weak(), generation, explainChord](std::optional<midiapp::ChordSymbol> const& pointed)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_chords && window->m_chords->Generation == generation)
                    {
                        auto const now = window->ChordsPaneChord();
                        window->PointAtChord(pointed && now ? std::optional<seq::ChordEvent>{ WithChord(*now, *pointed) } : std::nullopt);
                        SetText(window->m_chords->MapExplain, pointed ? explainChord(*pointed) : res::GetString(L"ChordsMapHint"));
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to point at a chord on the Chords window's wheel.")
            };

            pane->KeyWheel->ChordPicked = [weak = get_weak(), generation](midiapp::ChordSymbol const& picked)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_chords && window->m_chords->Generation == generation)
                    {
                        if (auto const now = window->ChordsPaneChord())
                        {
                            window->UseChordFromPane(WithChord(*now, picked));
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to use the chord picked on the Chords window's wheel.")
            };

            pane->KeyWheel->ChordHeld = [weak = get_weak(), generation](midiapp::ChordSymbol const& held, bool down)
            {
                try
                {
                    auto const window = weak.get();

                    if (window && window->m_chords && window->m_chords->Generation == generation)
                    {
                        auto const now = window->ChordsPaneChord();
                        window->HoldChord(down && now ? std::optional<seq::ChordEvent>{ WithChord(*now, held) } : std::nullopt);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to hold a chord on the Chords window's wheel.")
            };

            if (auto const wheel = pane->KeyWheel->Root().try_as<controls::Control>())
            {
                remember(L"ChordsMapWheel", wheel);
            }

            // The wheel grows with the window (FitChordsWheel), starting at the size it had last.
            auto const wheelSize = pane->WheelRoom > 0 ? pane->WheelRoom : ChordsWheelSmallest;
            controls::Viewbox wheelHost{};
            wheelHost.Stretch(media::Stretch::Uniform);
            wheelHost.Width(wheelSize);
            wheelHost.Height(wheelSize);
            wheelHost.VerticalAlignment(xaml::VerticalAlignment::Top);
            wheelHost.Child(pane->KeyWheel->Root());
            wheelHost.SizeChanged([handler = ChordsHandler([](MainWindow& window) { window.FitChordsWheel(ChordsPaneKind::Chords); })](auto&&, auto&&) { handler(); });
            pane->WheelHost = wheelHost;
            Place(row, wheelHost, 0, 0);
        }

        // ---- what could go here, from safe to adventurous ----
        {
            controls::StackPanel side{};
            side.Width(MapSideWidth);
            side.Spacing(9);
            side.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            side.VerticalAlignment(xaml::VerticalAlignment::Top);

            MapLane const lanes[]{
                { L"Expected", L"ChordsMapExpected",
                    place.Previous ? res::FormatString(L"ChordsMapExpectedAfterFormat", nameOf(*place.Previous)) : res::GetString(L"ChordsMapExpectedStart"),
                    &rows.Expected, true },
                { L"Colorful", L"ChordsMapColorful", res::GetString(L"ChordsMapColorfulDetail"), &rows.Colorful, false },
                { L"Bold", L"ChordsMapBold",
                    place.Next ? res::FormatString(L"ChordsMapBoldIntoFormat", nameOf(*place.Next)) : res::GetString(L"ChordsMapBoldDetail"),
                    &rows.Bold, false },
                { L"Variations", L"ChordsMapVariations", res::GetString(L"ChordsMapVariationsDetail"), &rows.Variations, false },
            };

            for (auto const& lane : lanes)
            {
                auto const& chords = *lane.Chords;

                if (chords.empty())
                {
                    continue;
                }

                auto const laneName = res::GetString(lane.NameKey);

                controls::StackPanel head{};
                head.Orientation(controls::Orientation::Horizontal);
                head.Spacing(6);

                controls::TextBlock name{};
                name.Text(laneName);
                name.FontSize(11);
                name.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                name.Foreground(media::SolidColorBrush{ palette.Text2 });
                head.Children().Append(name);

                controls::TextBlock detail{};
                detail.Text(lane.Detail);
                detail.FontSize(11);
                detail.Foreground(media::SolidColorBrush{ palette.Text3 });
                detail.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                detail.MaxWidth(MapSideWidth - 90);
                head.Children().Append(detail);
                side.Children().Append(head);

                controls::Grid cards{};
                cards.ColumnSpacing(MapCardGap);
                cards.RowSpacing(MapCardGap);
                cards.TabFocusNavigation(input::KeyboardNavigationMode::Once);
                cards.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
                automation::AutomationProperties::SetName(cards, laneName);
                EvenColumns(cards, static_cast<size_t>(MapCardsAcross));

                for (size_t i = 0; i < chords.size(); ++i)
                {
                    auto const& suggestion = chords[i];
                    auto const chordName = nameOf(suggestion.Chord);
                    auto const numeral = numeralOf(suggestion.Chord);
                    auto const function = suggestion.Role.Function;
                    auto const color = FunctionColor(function, palette.Light);
                    auto const words = midiapp::ChordPhraseText(midiapp::SuggestionWords(suggestion, place, wording));
                    auto const isCurrent = place.Current && *place.Current == suggestion.Chord;

                    if (static_cast<int32_t>(i) % MapCardsAcross == 0)
                    {
                        AddRow(cards, MapCardHeight);
                    }

                    // Like the chord pads: the face fills the button, so the button's own
                    // pointer-over look still shows around it.
                    controls::Button card{};
                    card.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                    card.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                    card.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                    card.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
                    card.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                    card.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));

                    controls::Border face{};
                    face.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
                    face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(isCurrent ? 2 : suggestion.Borrowed ? 1 : 0));
                    face.BorderBrush(media::SolidColorBrush{ isCurrent ? palette.Accent : seq::WithAlpha(palette.Caution, 0.6) });
                    face.Background(highContrast ? nullptr : media::SolidColorBrush{ isCurrent ? seq::WithAlpha(palette.Accent, 0.14) : seq::WithAlpha(color, 0.09) });

                    controls::Grid inside{};

                    controls::StackPanel lines{};
                    lines.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    lines.VerticalAlignment(xaml::VerticalAlignment::Center);

                    controls::TextBlock nameText{};
                    nameText.Text(chordName);
                    nameText.FontSize(14);
                    nameText.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                    nameText.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    nameText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    lines.Children().Append(nameText);

                    controls::StackPanel numeralRow{};
                    numeralRow.Orientation(controls::Orientation::Horizontal);
                    numeralRow.Spacing(3);
                    numeralRow.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    controls::TextBlock shape{};
                    shape.Text(FunctionShapes[static_cast<size_t>(function)]);
                    shape.FontSize(9);
                    shape.VerticalAlignment(xaml::VerticalAlignment::Center);
                    shape.Foreground(media::SolidColorBrush{ highContrast ? palette.Text2 : color });
                    numeralRow.Children().Append(shape);
                    controls::TextBlock numeralText{};
                    numeralText.Text(numeral);
                    numeralText.FontSize(10);
                    numeralText.Foreground(media::SolidColorBrush{ palette.Text3 });
                    numeralRow.Children().Append(numeralText);
                    lines.Children().Append(numeralRow);

                    controls::TextBlock wordsText{};
                    wordsText.Text(words);
                    wordsText.FontSize(10);
                    wordsText.Foreground(media::SolidColorBrush{ palette.Text2 });
                    wordsText.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    wordsText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    wordsText.MaxWidth((MapSideWidth - MapCardGap * (MapCardsAcross - 1)) / MapCardsAcross - 6);
                    lines.Children().Append(wordsText);
                    inside.Children().Append(lines);

                    // A number in the corner for the Expected order, and a star for a chord from
                    // outside the key, in the other corner when there's a number too.
                    auto const corner = [&inside](winrt::hstring const& text, double size, winrt::Windows::UI::Color const& brush, bool left)
                    {
                        controls::TextBlock mark{};
                        mark.Text(text);
                        mark.FontSize(size);
                        mark.Foreground(media::SolidColorBrush{ brush });
                        mark.Margin(xaml::Thickness{ left ? 5.0 : 0.0, 2, left ? 0.0 : 5.0, 0 });
                        mark.HorizontalAlignment(left ? xaml::HorizontalAlignment::Left : xaml::HorizontalAlignment::Right);
                        mark.VerticalAlignment(xaml::VerticalAlignment::Top);
                        automation::AutomationProperties::SetAccessibilityView(mark, automation::Peers::AccessibilityView::Raw);
                        inside.Children().Append(mark);
                    };

                    if (lane.Ranked)
                    {
                        corner(winrt::to_hstring(i + 1), 9, palette.Text3, false);
                    }

                    if (suggestion.Borrowed)
                    {
                        corner(OutsideStar, 10, palette.Caution, lane.Ranked);
                    }

                    face.Child(inside);
                    card.Content(face);

                    std::wstring said{ res::FormatString(L"ChordsMapCardNameFormat", chordName, numeral, ChordFunctionText(function), words) };

                    if (suggestion.Borrowed)
                    {
                        said += L", " + std::wstring{ ChordOutsideKeyText() };
                    }

                    auto const sentence = explainSuggestion(suggestion);
                    automation::AutomationProperties::SetName(card, winrt::hstring{ said });
                    automation::AutomationProperties::SetHelpText(card, sentence);
                    automation::AutomationProperties::SetPositionInSet(card, static_cast<int32_t>(i) + 1);
                    automation::AutomationProperties::SetSizeOfSet(card, static_cast<int32_t>(chords.size()));
                    remember(std::format(L"ChordsMap{}{}", lane.Id, i), card);

                    WireChordHearing(card, [weak = get_weak(), chord = suggestion.Chord]() -> std::optional<seq::ChordEvent>
                    {
                        if (auto const window = weak.get())
                        {
                            if (auto const now = window->ChordsPaneChord())
                            {
                                return WithChord(*now, chord);
                            }
                        }

                        return std::nullopt;
                    });

                    card.Click([handler = ChordsHandler([chord = suggestion.Chord](MainWindow& window)
                    {
                        if (auto const now = window.ChordsPaneChord())
                        {
                            window.UseChordFromPane(WithChord(*now, chord));
                        }
                    })](auto&&, auto&&) { handler(); });

                    explainOn(card, sentence);

                    controls::Grid::SetRow(card, static_cast<int32_t>(i) / MapCardsAcross);
                    controls::Grid::SetColumn(card, static_cast<int32_t>(i) % MapCardsAcross);
                    cards.Children().Append(card);
                }

                side.Children().Append(cards);
            }

            pane->WheelSide = side;
            Place(row, side, 0, 1);
        }

        view.Children().Append(row);

        // ---- the line that says why ----
        {
            controls::Grid line{};
            line.Height(MapExplainHeight);
            line.ColumnSpacing(6);
            AddColumn(line, 0);
            AddColumn(line, -1);

            controls::FontIcon ear{};
            ear.Glyph(MapEarGlyph);
            ear.FontSize(12);
            ear.Margin(xaml::Thickness{ 0, 2, 0, 0 });
            ear.VerticalAlignment(xaml::VerticalAlignment::Top);
            ear.Foreground(media::SolidColorBrush{ palette.Accent });
            automation::AutomationProperties::SetAccessibilityView(ear, automation::Peers::AccessibilityView::Raw);
            Place(line, ear, 0, 0);

            pane->MapExplain = controls::TextBlock{};
            pane->MapExplain.Text(res::GetString(L"ChordsMapHint"));
            pane->MapExplain.FontSize(11);
            pane->MapExplain.TextWrapping(xaml::TextWrapping::Wrap);
            pane->MapExplain.MaxLines(3);
            pane->MapExplain.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            pane->MapExplain.Foreground(media::SolidColorBrush{ palette.Text2 });
            Place(line, pane->MapExplain, 0, 1);
            view.Children().Append(line);
        }

        ShowChordsMapPlaying();
        return view;
    }
}
