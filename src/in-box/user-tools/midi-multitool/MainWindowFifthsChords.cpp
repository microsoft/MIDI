// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Circle of fifths page's chords (chord-editor-proposal.md, section 10): the wheel's Chords
// mode, with the key's chords in the colors of their jobs, and What comes next, the chords that
// usually follow the one picked, from Expected to Colorful, each with a few words on why. Picking
// one moves on to it, so a progression can be explored a chord at a time. Every chord plays on
// Play's output when it's pointed at. The suggestions, their reasons and their words are
// midi-app-shared's ChordSuggest and ChordWords, the same as the Windows MIDI Sequencer's Chords
// window, and Theory terms picks the words a music theory class uses or plain ones.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"
#include "ChordLook.h"
#include "ChordWordsText.h"
#include "StringResources.h"

#include <winrt/Windows.UI.ViewManagement.h>

namespace native = ::midimultitool;
namespace res = ::midimultitool::resources;
namespace ui = ::midimultitool::ui;
namespace theory = ::midiapp;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;
namespace input = ::winrt::Microsoft::UI::Xaml::Input;

namespace winrt::midimultitool::implementation
{
    namespace
    {
        // Four cards across, about as wide as the wheel above them.
        constexpr int32_t NextCardsAcross = 4;
        constexpr double NextCardHeight = 60.0;
        constexpr double NextCardGap = 6.0;

        // The line that says why is two lines tall, so the cards don't move as it changes.
        constexpr double ExplainHeight = 34.0;

        // Used when the theme has no caution color.
        constexpr winrt::Windows::UI::Color FallbackCaution{ 0xFF, 0x9D, 0x5D, 0x00 };

        media::Brush Brush(_In_ wchar_t const* key)
        {
            return ::midiapp::ThemeBrushes::Current().Get(key);
        }

        winrt::Windows::UI::Color ColorOf(_In_ wchar_t const* key, _In_ winrt::Windows::UI::Color fallback)
        {
            if (auto const solid = Brush(key).try_as<media::SolidColorBrush>())
            {
                return solid.Color();
            }

            return fallback;
        }

        // A row of cards under What comes next.
        struct NextLane
        {
            wchar_t const* NameKey{};
            winrt::hstring Detail{};
            std::vector<theory::ChordSuggestion> const* Chords{};
            bool Ranked{ false };
        };

        controls::TextBlock SmallText(_In_ winrt::hstring const& text, _In_ double size, _In_ wchar_t const* brushKey)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.Foreground(Brush(brushKey));
            return block;
        }
    }

    bool MainWindow::LightTheme() noexcept
    {
        try
        {
            return RootGrid().ActualTheme() == xaml::ElementTheme::Light;
        }
        CATCH_LOG()

        return false;
    }

    theory::ChordWheelColors MainWindow::FifthsWheelColors()
    {
        auto const light = LightTheme();

        theory::ChordWheelColors colors{};
        colors.Brush = &Brush;
        colors.Functions = { ui::FunctionColor(theory::ChordFunction::Tonic, light), ui::FunctionColor(theory::ChordFunction::Predominant, light),
            ui::FunctionColor(theory::ChordFunction::Dominant, light) };
        colors.Star = ColorOf(L"SystemFillColorCautionBrush", FallbackCaution);
        colors.Playing = ColorOf(L"AccentFillColorDefaultBrush", FallbackCaution);
        return colors;
    }

    theory::ChordWording MainWindow::FifthsWording() const
    {
        theory::ChordWording wording{};
        wording.Theory = native::AppSettings::Current().ChordTheoryTerms();
        wording.ChordName = [key = m_fifthsKey](theory::ChordSymbol const& chord) { return theory::ChordName(chord, &key); };
        wording.NoteName = [key = m_fifthsKey](uint8_t pitchClass) { return theory::NoteNameInKey(pitchClass, &key); };
        return wording;
    }

    _Use_decl_annotations_
    winrt::hstring MainWindow::ExplainFifthsChord(theory::ChordSymbol const& chord) const
    {
        auto const key = m_fifthsKey;
        auto const wording = FifthsWording();

        theory::ChordPlace place{};
        place.Key = key;
        place.Previous = m_fifthsChord;
        auto const rows = theory::SuggestChords(place);

        winrt::hstring const name{ theory::ChordName(chord, &key) };
        winrt::hstring const numeral{ theory::RomanNumeral(chord, key) };

        // A suggestion says why it fits; the first row it's in says it.
        for (auto const* row : { &rows.Expected, &rows.Colorful })
        {
            for (auto const& suggestion : *row)
            {
                if (suggestion.Chord == chord)
                {
                    return res::FormatString(L"FifthsExplainFormat", name, numeral,
                        res::GetString(theory::ChordSentenceFunctionKey(suggestion.Role, wording.Theory)),
                        theory::ChordPhraseText(theory::SuggestionSentence(suggestion, place, wording)));
                }
            }
        }

        auto const keyName = FifthsKeyName(key);

        if (theory::ChordIsInKey(chord, key))
        {
            return res::FormatString(wording.Theory ? L"FifthsInKeyFormat" : L"FifthsInKeyFormatPlain", name, numeral,
                res::GetString(theory::ChordSentenceFunctionKey(theory::FunctionOf(chord, key), wording.Theory)), keyName);
        }

        return res::FormatString(wording.Theory ? L"FifthsOutsideKeyFormat" : L"FifthsOutsideKeyFormatPlain", name, numeral, keyName);
    }

    ui::Card MainWindow::BuildNextChordsCard()
    {
        auto card = ui::MakeCard(res::GetString(L"NextChordsTitle"), L"\uE72A");
        card.Body.Children().Append(ui::MakeHelp(res::GetString(L"NextChordsHelp")));

        // The chord they follow, Start over, and Theory terms.
        controls::Grid top{};
        top.ColumnSpacing(12);
        {
            controls::ColumnDefinition words{};
            words.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
            controls::ColumnDefinition button{};
            button.Width(xaml::GridLengthHelper::Auto());
            controls::ColumnDefinition toggle{};
            toggle.Width(xaml::GridLengthHelper::Auto());
            top.ColumnDefinitions().Append(words);
            top.ColumnDefinitions().Append(button);
            top.ColumnDefinitions().Append(toggle);
        }

        m_nextAfter = controls::TextBlock{};
        m_nextAfter.FontSize(18);
        m_nextAfter.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        m_nextAfter.VerticalAlignment(xaml::VerticalAlignment::Center);
        m_nextAfter.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        automation::AutomationProperties::SetLiveSetting(m_nextAfter, automation::Peers::AutomationLiveSetting::Polite);
        top.Children().Append(m_nextAfter);

        m_nextStartOver = ui::MakeSmallButton(res::GetString(L"NextChordsStartOver"), L"\uE72C", false, true);
        m_nextStartOver.VerticalAlignment(xaml::VerticalAlignment::Center);
        m_nextStartOver.Click([weak = get_weak()](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->SoundChord(std::nullopt, 0);
                    s->PickFifthsChord(std::nullopt);
                }
            });
        controls::Grid::SetColumn(m_nextStartOver, 1);
        top.Children().Append(m_nextStartOver);

        auto const termsName = res::GetString(L"ChordTheoryTermsName");
        auto const termsHelp = res::GetString(L"ChordTheoryTermsHelp");
        m_nextTheoryTerms = controls::ToggleSwitch{};
        m_nextTheoryTerms.MinWidth(0);
        m_nextTheoryTerms.OnContent(winrt::box_value(termsName));
        m_nextTheoryTerms.OffContent(winrt::box_value(termsName));
        m_nextTheoryTerms.IsOn(native::AppSettings::Current().ChordTheoryTerms());
        m_nextTheoryTerms.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetName(m_nextTheoryTerms, termsName);
        automation::AutomationProperties::SetHelpText(m_nextTheoryTerms, termsHelp);
        controls::ToolTipService::SetToolTip(m_nextTheoryTerms, winrt::box_value(termsHelp));
        m_nextTheoryTerms.Toggled([weak = get_weak()](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    auto const on = s->m_nextTheoryTerms.IsOn();
                    auto& settings = native::AppSettings::Current();

                    if (settings.ChordTheoryTerms() != on)
                    {
                        settings.ChordTheoryTerms(on);
                        s->TheoryTermsChanged();
                    }
                }
            });
        controls::Grid::SetColumn(m_nextTheoryTerms, 2);
        top.Children().Append(m_nextTheoryTerms);
        card.Body.Children().Append(top);

        m_nextLanes = controls::StackPanel{};
        m_nextLanes.Spacing(8);
        card.Body.Children().Append(m_nextLanes);

        m_nextExplain = controls::TextBlock{};
        m_nextExplain.Text(res::GetString(L"FifthsChordsHint"));
        m_nextExplain.FontSize(12);
        m_nextExplain.TextWrapping(xaml::TextWrapping::Wrap);
        m_nextExplain.MaxLines(2);
        m_nextExplain.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        m_nextExplain.MinHeight(ExplainHeight);
        m_nextExplain.Foreground(Brush(L"TextFillColorSecondaryBrush"));
        card.Body.Children().Append(m_nextExplain);

        return card;
    }

    _Use_decl_annotations_
    void MainWindow::ShowFifthsMode(theory::ChordWheelMode mode) noexcept
    {
        try
        {
            if (!m_fifths)
            {
                return;
            }

            SoundChord(std::nullopt, 0);

            auto const chords = mode == theory::ChordWheelMode::Chords;
            m_fifths->SetMode(mode);
            m_fifthsWheelHelp.Text(res::GetString(chords ? L"FifthsWheelChordsHelp" : L"FifthsWheelHelp"));
            m_fifthsLegend.Visibility(chords ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_fifthsExplain.Visibility(chords ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            m_fifthsExplain.Text(res::GetString(L"FifthsChordsHint"));

            if (chords)
            {
                UpdateNextChords();
            }
            else
            {
                m_fifths->Select(m_fifthsKey);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change what the circle of fifths shows.")
    }

    _Use_decl_annotations_
    void MainWindow::PickFifthsChord(std::optional<theory::ChordSymbol> const& chord) noexcept
    {
        try
        {
            m_fifthsChord = chord;

            // A card picked is one of the cards this builds again, so they're built on a later
            // turn, not inside the card's own event.
            if (!m_dispatcherQueue || !m_dispatcherQueue.TryEnqueue([weak = get_weak()]()
                {
                    if (auto s = weak.get())
                    {
                        s->UpdateNextChords();
                    }
                }))
            {
                UpdateNextChords();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pick the chord on the circle of fifths.")
    }

    void MainWindow::TheoryTermsChanged() noexcept
    {
        UpdateFifths();
    }

    void MainWindow::UpdateNextChords() noexcept
    {
        try
        {
            if (!m_nextLanes)
            {
                return;
            }

            auto const key = m_fifthsKey;
            auto const wording = FifthsWording();
            auto const light = LightTheme();
            auto const highContrast = winrt::Windows::UI::ViewManagement::AccessibilitySettings{}.HighContrast();
            auto const keyName = FifthsKeyName(key);
            auto const caution = ColorOf(L"SystemFillColorCautionBrush", FallbackCaution);

            theory::ChordPlace place{};
            place.Key = key;
            place.Previous = m_fifthsChord;
            auto const rows = theory::SuggestChords(place);

            auto const nameOf = [&key](theory::ChordSymbol const& chord) { return winrt::hstring{ theory::ChordName(chord, &key) }; };
            auto const numeralOf = [&key](theory::ChordSymbol const& chord) { return winrt::hstring{ theory::RomanNumeral(chord, key) }; };
            auto const functionWord = [theoryTerms = wording.Theory](theory::ChordFunction function) { return res::GetString(theory::ChordFunctionKey(function, theoryTerms)); };
            auto const outsideWord = res::GetString(wording.Theory ? L"ChordsOutsideKey" : L"ChordsOutsideKeyPlain");
            auto const hint = res::GetString(L"FifthsChordsHint");

            // ---- the chord they follow ----
            m_nextAfter.Text(m_fifthsChord
                ? res::FormatString(L"NextChordsAfterFormat", nameOf(*m_fifthsChord), numeralOf(*m_fifthsChord))
                : res::FormatString(L"NextChordsStartFormat", keyName));
            m_nextStartOver.IsEnabled(m_fifthsChord.has_value());

            if (m_nextTheoryTerms.IsOn() != wording.Theory)
            {
                m_nextTheoryTerms.IsOn(wording.Theory);
            }

            // ---- Expected and Colorful ----
            m_nextLanes.Children().Clear();
            m_nextExplain.Text(hint);
            controls::Control firstCard{ nullptr };

            NextLane const lanes[]{
                { L"NextChordsExpected",
                    m_fifthsChord ? res::FormatString(L"NextChordsExpectedAfterFormat", nameOf(*m_fifthsChord)) : res::GetString(L"NextChordsExpectedStart"),
                    &rows.Expected, true },
                { L"NextChordsColorful", res::GetString(L"NextChordsColorfulDetail"), &rows.Colorful, false },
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
                auto name = SmallText(laneName, 12, L"TextFillColorSecondaryBrush");
                name.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                head.Children().Append(name);
                auto detail = SmallText(lane.Detail, 12, L"TextFillColorTertiaryBrush");
                detail.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                head.Children().Append(detail);
                m_nextLanes.Children().Append(head);

                controls::Grid cards{};
                cards.ColumnSpacing(NextCardGap);
                cards.RowSpacing(NextCardGap);
                cards.TabFocusNavigation(input::KeyboardNavigationMode::Once);
                cards.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
                automation::AutomationProperties::SetName(cards, laneName);

                for (int32_t column = 0; column < NextCardsAcross; ++column)
                {
                    controls::ColumnDefinition definition{};
                    definition.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                    cards.ColumnDefinitions().Append(definition);
                }

                for (size_t row = 0; row * NextCardsAcross < chords.size(); ++row)
                {
                    controls::RowDefinition definition{};
                    definition.Height(xaml::GridLengthHelper::FromPixels(NextCardHeight));
                    cards.RowDefinitions().Append(definition);
                }

                for (size_t i = 0; i < chords.size(); ++i)
                {
                    auto const& suggestion = chords[i];
                    auto const chordName = nameOf(suggestion.Chord);
                    auto const numeral = numeralOf(suggestion.Chord);
                    auto const function = suggestion.Role.Function;
                    auto const color = ui::FunctionColor(function, light);
                    auto const words = theory::ChordPhraseText(theory::SuggestionWords(suggestion, place, wording));
                    auto const sentence = res::FormatString(L"FifthsExplainFormat", chordName, numeral,
                        res::GetString(theory::ChordSentenceFunctionKey(suggestion.Role, wording.Theory)),
                        theory::ChordPhraseText(theory::SuggestionSentence(suggestion, place, wording)));

                    // The face fills the button, so the button's own pointer-over look still
                    // shows around it.
                    controls::Button card{};
                    card.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                    card.VerticalAlignment(xaml::VerticalAlignment::Stretch);
                    card.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                    card.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
                    card.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                    card.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));

                    controls::Border face{};
                    face.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
                    face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(suggestion.Borrowed ? 1 : 0));
                    face.BorderBrush(media::SolidColorBrush{ ui::WithAlpha(caution, 0.6) });

                    if (!highContrast)
                    {
                        face.Background(media::SolidColorBrush{ ui::WithAlpha(color, 0.09) });
                    }

                    controls::Grid inside{};

                    controls::StackPanel lines{};
                    lines.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    lines.VerticalAlignment(xaml::VerticalAlignment::Center);

                    controls::TextBlock nameText{};
                    nameText.Text(chordName);
                    nameText.FontSize(15);
                    nameText.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
                    nameText.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    nameText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    lines.Children().Append(nameText);

                    controls::StackPanel numeralRow{};
                    numeralRow.Orientation(controls::Orientation::Horizontal);
                    numeralRow.Spacing(3);
                    numeralRow.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    controls::TextBlock shape{};
                    shape.Text(ui::FunctionShape(function));
                    shape.FontSize(9);
                    shape.VerticalAlignment(xaml::VerticalAlignment::Center);
                    if (highContrast)
                    {
                        shape.Foreground(Brush(L"TextFillColorSecondaryBrush"));
                    }
                    else
                    {
                        shape.Foreground(media::SolidColorBrush{ color });
                    }
                    numeralRow.Children().Append(shape);
                    numeralRow.Children().Append(SmallText(numeral, 11, L"TextFillColorTertiaryBrush"));
                    lines.Children().Append(numeralRow);

                    auto wordsText = SmallText(words, 11, L"TextFillColorSecondaryBrush");
                    wordsText.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    wordsText.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
                    lines.Children().Append(wordsText);
                    inside.Children().Append(lines);

                    // A number for the Expected order, and a star for a chord from outside the
                    // key, in the other corner when there's a number too.
                    auto const corner = [&inside](winrt::hstring const& text, double size, media::Brush const& brush, bool left)
                        {
                            controls::TextBlock mark{};
                            mark.Text(text);
                            mark.FontSize(size);
                            mark.Foreground(brush);
                            mark.Margin(xaml::Thickness{ left ? 5.0 : 0.0, 2, left ? 0.0 : 5.0, 0 });
                            mark.HorizontalAlignment(left ? xaml::HorizontalAlignment::Left : xaml::HorizontalAlignment::Right);
                            mark.VerticalAlignment(xaml::VerticalAlignment::Top);
                            automation::AutomationProperties::SetAccessibilityView(mark, automation::Peers::AccessibilityView::Raw);
                            inside.Children().Append(mark);
                        };

                    if (lane.Ranked)
                    {
                        corner(winrt::to_hstring(i + 1), 10, Brush(L"TextFillColorTertiaryBrush"), false);
                    }

                    if (suggestion.Borrowed)
                    {
                        corner(theory::ChordOutsideStar, 11, media::SolidColorBrush{ caution }, lane.Ranked);
                    }

                    face.Child(inside);
                    card.Content(face);

                    std::wstring said{ res::FormatString(L"NextChordsCardNameFormat", chordName, numeral, functionWord(function), words) };

                    if (suggestion.Borrowed)
                    {
                        said += L", " + std::wstring{ outsideWord };
                    }

                    automation::AutomationProperties::SetName(card, winrt::hstring{ said });
                    automation::AutomationProperties::SetHelpText(card, sentence);
                    automation::AutomationProperties::SetPositionInSet(card, static_cast<int32_t>(i) + 1);
                    automation::AutomationProperties::SetSizeOfSet(card, static_cast<int32_t>(chords.size()));

                    // Pointing plays it and says why it fits. So does moving to it with the keyboard.
                    auto const chord = suggestion.Chord;

                    card.PointerEntered([weak = get_weak(), chord, sentence](auto&&, auto&&)
                        {
                            if (auto s = weak.get())
                            {
                                s->SoundChord(chord, PointHoldMilliseconds);
                                s->m_nextExplain.Text(sentence);
                            }
                        });

                    card.PointerExited([weak = get_weak(), hint](auto&&, auto&&)
                        {
                            if (auto s = weak.get())
                            {
                                s->SoundChord(std::nullopt, 0);
                                s->m_nextExplain.Text(hint);
                            }
                        });

                    card.GotFocus([weak = get_weak(), chord, sentence](foundation::IInspectable const& sender, auto&&)
                        {
                            if (auto s = weak.get())
                            {
                                s->m_nextExplain.Text(sentence);

                                if (auto const control = sender.try_as<controls::Control>(); control && control.FocusState() == xaml::FocusState::Keyboard)
                                {
                                    s->SoundChord(chord, PickHoldMilliseconds);
                                }
                            }
                        });

                    card.LostFocus([weak = get_weak(), hint](auto&&, auto&&)
                        {
                            if (auto s = weak.get())
                            {
                                s->m_nextExplain.Text(hint);
                            }
                        });

                    // Picking it moves on to it. From the keyboard, the focus goes to the first of
                    // the new cards, since these are about to go.
                    card.Click([weak = get_weak(), chord](foundation::IInspectable const& sender, auto&&)
                        {
                            if (auto s = weak.get())
                            {
                                auto const control = sender.try_as<controls::Control>();
                                s->m_nextFocusFirst = control && control.FocusState() == xaml::FocusState::Keyboard;
                                s->SoundChord(chord, PickHoldMilliseconds);
                                s->PickFifthsChord(chord);
                            }
                        });

                    controls::Grid::SetRow(card, static_cast<int32_t>(i) / NextCardsAcross);
                    controls::Grid::SetColumn(card, static_cast<int32_t>(i) % NextCardsAcross);
                    cards.Children().Append(card);

                    if (!firstCard)
                    {
                        firstCard = card;
                    }
                }

                m_nextLanes.Children().Append(cards);
            }

            if (m_nextFocusFirst && firstCard)
            {
                m_nextFocusFirst = false;
                firstCard.Loaded([weak = winrt::make_weak(firstCard)](auto&&, auto&&)
                    {
                        if (auto const control = weak.get())
                        {
                            control.Focus(xaml::FocusState::Programmatic);
                        }
                    });
            }

            // ---- the legend under the wheel: each job's shape and color, and the star ----
            if (m_fifthsLegend)
            {
                m_fifthsLegend.Children().Clear();

                auto const legendItem = [this](wchar_t const* mark, media::Brush const& brush, winrt::hstring const& word)
                    {
                        controls::StackPanel item{};
                        item.Orientation(controls::Orientation::Horizontal);
                        item.Spacing(4);

                        controls::TextBlock markText{};
                        markText.Text(mark);
                        markText.FontSize(11);
                        markText.Foreground(brush);
                        markText.VerticalAlignment(xaml::VerticalAlignment::Center);
                        automation::AutomationProperties::SetAccessibilityView(markText, automation::Peers::AccessibilityView::Raw);
                        item.Children().Append(markText);
                        item.Children().Append(SmallText(word, 12, L"TextFillColorSecondaryBrush"));
                        m_fifthsLegend.Children().Append(item);
                    };

                for (auto const function : { theory::ChordFunction::Tonic, theory::ChordFunction::Predominant, theory::ChordFunction::Dominant })
                {
                    legendItem(ui::FunctionShape(function), media::SolidColorBrush{ ui::FunctionColor(function, light) }, functionWord(function));
                }

                legendItem(theory::ChordOutsideStar, media::SolidColorBrush{ caution }, outsideWord);
            }

            // ---- the wheel, in Chords mode ----
            if (m_fifths && m_fifths->Mode() == theory::ChordWheelMode::Chords)
            {
                std::vector<theory::ChordWheelMark> marks{};

                auto const markAt = [&marks](theory::CirclePlace const& at) -> theory::ChordWheelMark*
                    {
                        auto const found = std::find_if(marks.begin(), marks.end(), [&at](theory::ChordWheelMark const& mark) { return mark.Place == at; });
                        return found != marks.end() ? &*found : nullptr;
                    };

                auto const describe = [&](theory::ChordSymbol const& chord, theory::ChordFunction function, bool outside)
                    {
                        std::wstring said{ res::FormatString(L"FifthsChordDescription", nameOf(chord), numeralOf(chord), functionWord(function)) };
                        return outside ? said + L", " + std::wstring{ outsideWord } : said;
                    };

                // The key's own chords, in their jobs' colors.
                for (auto const& inKey : theory::ChordsInKey(key, false))
                {
                    auto const at = theory::PlaceOfChord(inKey);

                    if (markAt(at) == nullptr)
                    {
                        auto const function = theory::FunctionOf(inKey, key).Function;
                        theory::ChordWheelMark mark{};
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
                    auto const at = theory::PlaceOfChord(suggestion.Chord);
                    auto mark = markAt(at);

                    if (mark != nullptr && mark->Rank > 0)
                    {
                        continue;
                    }

                    if (mark == nullptr)
                    {
                        marks.push_back(theory::ChordWheelMark{ .Place = at });
                        mark = &marks.back();
                    }

                    mark->Chord = suggestion.Chord;
                    mark->Rank = static_cast<uint8_t>(i + 1);
                    mark->Star = suggestion.Borrowed;
                    mark->Description = describe(suggestion.Chord, suggestion.Role.Function, suggestion.Borrowed);
                }

                // Stars on the Colorful chords from outside the key, where nothing else is.
                for (auto const& suggestion : rows.Colorful)
                {
                    auto const at = theory::PlaceOfChord(suggestion.Chord);

                    if (suggestion.Borrowed && markAt(at) == nullptr)
                    {
                        marks.push_back(theory::ChordWheelMark{ .Place = at, .Chord = suggestion.Chord, .Star = true,
                            .Description = describe(suggestion.Chord, suggestion.Role.Function, true) });
                    }
                }

                // The chord picked, by its own name, even when nothing else marks its place.
                std::optional<theory::CirclePlace> current{};

                if (m_fifthsChord)
                {
                    current = theory::PlaceOfChord(*m_fifthsChord);

                    if (markAt(*current) == nullptr)
                    {
                        auto const outside = !theory::ChordIsInKey(*m_fifthsChord, key);
                        marks.push_back(theory::ChordWheelMark{ .Place = *current, .Chord = *m_fifthsChord, .Star = outside,
                            .Description = describe(*m_fifthsChord, theory::FunctionOf(*m_fifthsChord, key).Function, outside) });
                    }
                }

                m_fifths->ShowChords(key, marks, current, keyName, res::GetString(L"FifthsWheelCenterDetail"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show what comes next.")
    }

    _Use_decl_annotations_
    void MainWindow::SoundChord(std::optional<theory::ChordSymbol> const& chord, uint32_t holdMilliseconds) noexcept
    {
        try
        {
            auto const& settings = native::AppSettings::Current();
            auto const& endpoint = settings.OutputEndpointId();

            // MIDI 1.0 bytes go out as the MIDI 1.0 UMP that carries them, as Play sends them.
            auto const format = settings.MessageFormat() == ::midicalc::MessageFormat::Midi2
                ? ::midicalc::MessageFormat::Midi2
                : ::midicalc::MessageFormat::Midi1Ump;
            auto const address = settings.OutputAddress();

            // A chord pointed at ends whatever Play is playing.
            if (chord)
            {
                StopPlayback();
            }

            std::vector<uint8_t> wanted{};

            if (chord && !endpoint.empty())
            {
                for (auto const note : theory::ChordNotes(*chord))
                {
                    if (std::find(wanted.begin(), wanted.end(), note) == wanted.end())
                    {
                        wanted.push_back(note);
                    }
                }
            }

            // Everything sounding stops where it's sounding when the output has changed since.
            auto const moved = !m_chordSounding.empty() && m_chordSoundingEndpoint != endpoint;
            std::vector<uint32_t> offs{};
            std::vector<uint32_t> ons{};

            for (auto const note : m_chordSounding)
            {
                if (moved || std::find(wanted.begin(), wanted.end(), note) == wanted.end())
                {
                    auto const off = ::midicalc::NoteOffMessage(format, address, note, {});
                    offs.insert(offs.end(), off.Words.begin(), off.Words.end());
                }
            }

            for (auto const note : wanted)
            {
                if (moved || std::find(m_chordSounding.begin(), m_chordSounding.end(), note) == m_chordSounding.end())
                {
                    auto const on = ::midicalc::NoteOnMessage(format, address, note, settings.Velocity(), std::nullopt, {});
                    ons.insert(ons.end(), on.Words.begin(), on.Words.end());
                }
            }

            auto const start = NextSoundStart();

            if (!offs.empty())
            {
                SendChordSoundAsync(moved ? m_chordSoundingEndpoint : endpoint, std::move(offs), start);
            }

            if (!ons.empty())
            {
                SendChordSoundAsync(endpoint, std::move(ons), start);
            }

            m_chordSounding = std::move(wanted);
            m_chordSoundingEndpoint = endpoint;

            if (!m_chordSoundTimer && m_dispatcherQueue)
            {
                m_chordSoundTimer = m_dispatcherQueue.CreateTimer();
                m_chordSoundTimer.IsRepeating(false);
                m_chordSoundTimer.Tick([weak = get_weak()](auto&&, auto&&)
                    {
                        if (auto s = weak.get())
                        {
                            s->SoundChord(std::nullopt, 0);
                        }
                    });
            }

            if (m_chordSoundTimer)
            {
                m_chordSoundTimer.Stop();

                if (!m_chordSounding.empty())
                {
                    m_chordSoundTimer.Interval(std::chrono::milliseconds{ holdMilliseconds });
                    m_chordSoundTimer.Start();
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the chord.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::SendChordSoundAsync(std::wstring endpointId, std::vector<uint32_t> words, uint64_t start)
    {
        auto lifetime = get_strong();

        try
        {
            if (endpointId.empty() || !m_output)
            {
                co_return;
            }

            std::vector<std::pair<uint32_t, std::vector<uint32_t>>> schedule{};
            schedule.emplace_back(0u, std::move(words));

            auto const problem = co_await m_output->SendScheduleAsync(std::move(endpointId), std::move(schedule), start);

            if (!problem.empty())
            {
                ShowStatus(res::GetString(std::wstring{ problem }));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play the chord.")
    }
}
