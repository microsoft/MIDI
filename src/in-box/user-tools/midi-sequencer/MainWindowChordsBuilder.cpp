// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Chords window's Builder view (chord-editor-proposal.md, section 4): any chord, step by step,
// in four boxes. Which chord on the left (1 Root, 2 Type), and how it sounds and how to play it on
// the right (3 Bass, Notes). Every pick changes the chord at once, so the steps can be done in any
// order.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "MainWindowChordsParts.h"

#include "ChordPictures.h"
#include "Harmony.h"
#include "StringInstruments.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    using namespace chordsparts;

    namespace
    {
        // One octave of keys, as the comp draws it: white keys 41 wide every 42, black keys 26 wide.
        constexpr uint8_t WhiteKeys[]{ 0, 2, 4, 5, 7, 9, 11 };
        constexpr uint8_t BlackKeys[]{ 1, 3, 6, 8, 10 };
        constexpr double BlackKeyLeft[]{ 29, 71, 155, 197, 239 };
        constexpr double OctaveWidth = 294;
        constexpr double OctaveHeight = 70;

        constexpr wchar_t const* FamilyKeys[]{ L"ChordFamilyTriads", L"ChordFamilySixths", L"ChordFamilySevenths", L"ChordFamilyExtended" };
        constexpr wchar_t const* ToneKeys[]{ L"ChordTone2nd", L"ChordTone3rd", L"ChordTone4th", L"ChordTone5th", L"ChordTone6th", L"ChordTone7th",
            L"ChordTone9th", L"ChordTone11th", L"ChordTone13th" };
        constexpr wchar_t const* PictureKeys[]{ L"ChordsPictureKeys", L"ChordsPictureGuitar", L"ChordsPictureUkulele" };

        // A string that isn't played, the way a chord chart marks it.
        constexpr wchar_t MutedString[] = L"\u00D7";

        // The chord with another root: a bass moves with it, so C/E becomes D/F♯.
        seq::ChordEvent WithRoot(seq::ChordEvent chord, uint8_t root)
        {
            if (chord.Bass)
            {
                chord.Bass = static_cast<uint8_t>((*chord.Bass + 12 + root - chord.Root) % 12);
            }

            chord.Root = root;
            return chord;
        }

        // The chord with another type: a bass that isn't one of its notes any more goes.
        seq::ChordEvent WithType(seq::ChordEvent chord, seq::ChordType type)
        {
            chord.Type = type;

            if (chord.Bass)
            {
                auto const notes = seq::ChordPitchClasses(chord);

                if (std::find(notes.begin(), notes.end(), *chord.Bass) == notes.end())
                {
                    chord.Bass.reset();
                }
            }

            return chord;
        }

        seq::ChordEvent WithBass(seq::ChordEvent chord, std::optional<uint8_t> bass)
        {
            chord.Bass = bass && *bass != chord.Root ? bass : std::nullopt;
            return chord;
        }

        void Remember(_In_ ChordsPane& pane, _In_ std::wstring const& id, _In_ controls::Control const& control)
        {
            automation::AutomationProperties::SetAutomationId(control, winrt::hstring{ id });
            pane.Focusable.emplace_back(id, winrt::make_weak(control));
        }

        // Choices side by side, one picked, in a light strip.
        controls::Border Segments(
            _In_ ChordsPane& pane,
            _In_ seq::Palette const& palette,
            _In_ xaml::Style const& style,
            _In_ std::wstring const& id,
            _In_ winrt::hstring const& name,
            _In_ std::vector<winrt::hstring> const& labels,
            _In_ size_t selected,
            _In_ std::vector<std::function<void()>> const& handlers)
        {
            controls::Border strip{};
            strip.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(5));
            strip.Background(media::SolidColorBrush{ seq::WithAlpha(palette.Text, 0.05) });
            strip.Padding(xaml::Thickness{ 2, 2, 2, 2 });
            strip.HorizontalAlignment(xaml::HorizontalAlignment::Right);

            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            row.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(row, name);

            auto const group = winrt::hstring{ std::format(L"{}-{}", id, pane.Generation) };

            for (size_t i = 0; i < labels.size(); ++i)
            {
                controls::RadioButton choice{};
                choice.Style(style);
                choice.GroupName(group);
                choice.Content(winrt::box_value(labels[i]));
                choice.IsChecked(i == selected);
                automation::AutomationProperties::SetName(choice, labels[i]);
                automation::AutomationProperties::SetPositionInSet(choice, static_cast<int32_t>(i) + 1);
                automation::AutomationProperties::SetSizeOfSet(choice, static_cast<int32_t>(labels.size()));
                Remember(pane, std::format(L"{}{}", id, i), choice);

                if (i != selected && i < handlers.size())
                {
                    choice.Checked([handler = handlers[i]](auto&&, auto&&) { handler(); });
                }

                row.Children().Append(choice);
            }

            strip.Child(row);
            return strip;
        }

        // A caption on the left and something on the right, the way each box starts.
        controls::Grid BoxHead(_In_ xaml::UIElement const& caption, _In_ xaml::UIElement const& right)
        {
            controls::Grid head{};
            head.MinHeight(26);
            AddColumn(head, 0);
            AddColumn(head, -1);
            AddColumn(head, 0);
            Place(head, caption, 0, 0);

            if (right)
            {
                Place(head, right, 0, 2);
            }

            return head;
        }

        // A sub-heading inside a box: "In C major", "★ Outside C major".
        controls::StackPanel SubHead(_In_ seq::Palette const& palette, _In_ winrt::hstring const& text, _In_ bool star)
        {
            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(4);
            row.Margin(xaml::Thickness{ 0, 2, 0, 0 });

            if (star)
            {
                controls::TextBlock mark{};
                mark.Text(OutsideStar);
                mark.FontSize(10);
                mark.Foreground(media::SolidColorBrush{ palette.Caution });
                mark.VerticalAlignment(xaml::VerticalAlignment::Center);
                row.Children().Append(mark);
            }

            controls::TextBlock words{};
            words.Text(text);
            words.FontSize(11);
            words.Foreground(media::SolidColorBrush{ palette.Text3 });
            row.Children().Append(words);
            return row;
        }
    }

    xaml::FrameworkElement MainWindow::BuildChordsBuilder()
    {
        auto const pane = m_chords;
        auto const& palette = m_palette;
        auto const target = pane->Target;
        auto const chord = ChordsPaneChord();
        auto const key = ChordsPaneKey();
        auto const keyPointer = key ? &*key : nullptr;

        if (!chord)
        {
            return controls::Grid{};
        }

        auto const smallToggle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallToggleStyle")).as<xaml::Style>();
        auto const segmentStyle = ResourceRoot().Resources().Lookup(winrt::box_value(L"SegmentStyle")).as<xaml::Style>();
        auto const keyName = key ? KeyDisplayName(*key) : winrt::hstring{};
        auto const scale = key ? midiapp::ScalePitchClasses(seq::MusicKeyOf(*key)) : std::vector<uint8_t>{};
        auto const inScale = [&scale](uint8_t pitchClass) { return std::find(scale.begin(), scale.end(), pitchClass) != scale.end(); };
        auto const weak = get_weak();

        // The chord a control would make, for hearing it before it's picked.
        auto const hear = [this](controls::Control const& control, std::function<seq::ChordEvent(seq::ChordEvent const&)> make)
        {
            WireChordHearing(control, [weak = get_weak(), make]() -> std::optional<seq::ChordEvent>
            {
                if (auto const window = weak.get())
                {
                    if (auto const now = window->ChordsPaneChord())
                    {
                        return make(*now);
                    }
                }

                return std::nullopt;
            });
        };

        // Picks are worked out from the chord as it is when they're picked, not when the view was built.
        // Each changes one part of the chord, so Step entry doesn't move on after it.
        auto const pick = [this](std::function<seq::ChordEvent(seq::ChordEvent const&)> make)
        {
            return ChordsHandler([make](MainWindow& window)
            {
                if (auto const now = window.ChordsPaneChord())
                {
                    window.UseChordFromPane(make(*now), false, false);
                }
            });
        };

        controls::Grid build{};
        build.ColumnSpacing(10);
        AddColumn(build, -1);
        AddColumn(build, 262);

        controls::StackPanel left{};
        left.Spacing(10);
        controls::StackPanel right{};
        right.Spacing(10);
        Place(build, left, 0, 0);
        Place(build, right, 0, 1);

        // ---- 1 Root: one octave of keys, with dots on the key's notes ----
        {
            controls::StackPanel box{};
            box.Spacing(8);
            box.Children().Append(BoxHead(StepCaption(palette, 1, res::GetString(L"ChordsRootCaption")), nullptr));

            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(14);

            controls::Canvas octave{};
            octave.Width(OctaveWidth);
            octave.Height(OctaveHeight);
            octave.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            octave.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            automation::AutomationProperties::SetName(octave, res::GetString(L"ChordsRootCaption"));

            auto const makeKey = [&](uint8_t pitchClass, bool black, double left)
            {
                auto const selected = chord->Root == pitchClass;
                auto const noteName = winrt::hstring{ seq::SpellPitchClass(pitchClass, keyPointer) };

                primitives::ToggleButton button{};
                button.Width(black ? 26 : 41);
                button.Height(black ? 42 : OctaveHeight);
                button.MinWidth(0);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 0, 0, 0, 0 });
                button.BorderThickness(xaml::Thickness{ 0, 0, 0, 0 });
                button.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                button.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
                button.CornerRadius(xaml::CornerRadius{ 0, 0, 4, 4 });
                button.IsChecked(selected);
                controls::Canvas::SetLeft(button, left);
                controls::Canvas::SetZIndex(button, black ? 2 : 1);
                automation::AutomationProperties::SetName(button, noteName);

                if (key && inScale(pitchClass))
                {
                    automation::AutomationProperties::SetHelpText(button, res::FormatString(L"ChordsInKeyGroupFormat", keyName));
                }

                controls::Border face{};
                face.CornerRadius(xaml::CornerRadius{ 0, 0, 4, 4 });
                face.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
                face.BorderBrush(media::SolidColorBrush{ palette.KeyEdge });
                face.Background(media::SolidColorBrush{ selected ? palette.Accent : black ? palette.KeyBlack : palette.KeyWhite });

                controls::Grid inside{};

                if (key && inScale(pitchClass))
                {
                    shapes::Ellipse dot{};
                    dot.Width(5);
                    dot.Height(5);
                    dot.Margin(xaml::Thickness{ 0, 5, 0, 0 });
                    dot.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    dot.VerticalAlignment(xaml::VerticalAlignment::Top);
                    dot.Fill(media::SolidColorBrush{ FunctionColor(midiapp::ChordFunction::Tonic, palette.Light) });
                    inside.Children().Append(dot);
                }

                controls::TextBlock label{};
                label.Text(noteName);
                label.FontSize(black ? 9 : 11);
                label.Margin(xaml::Thickness{ 0, 0, 0, black ? 3.0 : 5.0 });
                label.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                label.VerticalAlignment(xaml::VerticalAlignment::Bottom);
                label.Foreground(media::SolidColorBrush{ selected ? ChordsBrush(L"TextOnAccentFillColorPrimaryBrush").as<media::SolidColorBrush>().Color() :
                    black ? seq::FromRgb(0xDDDDDD) : palette.KeyLabel });

                if (selected)
                {
                    label.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
                }

                inside.Children().Append(label);
                face.Child(inside);
                button.Content(face);

                Remember(*pane, std::format(L"ChordsRoot{}", pitchClass), button);
                hear(button, [pitchClass](seq::ChordEvent const& now) { return WithRoot(now, pitchClass); });
                button.Click([pitchClass, selected, handler = pick([pitchClass](seq::ChordEvent const& now) { return WithRoot(now, pitchClass); })](foundation::IInspectable const& sender, auto&&)
                {
                    // A toggle button turns itself off when the picked key is clicked again.
                    sender.as<primitives::ToggleButton>().IsChecked(selected);
                    handler();
                });
                octave.Children().Append(button);
            };

            for (size_t i = 0; i < std::size(WhiteKeys); ++i)
            {
                makeKey(WhiteKeys[i], false, static_cast<double>(i) * 42.0);
            }

            for (size_t i = 0; i < std::size(BlackKeys); ++i)
            {
                makeKey(BlackKeys[i], true, BlackKeyLeft[i]);
            }

            row.Children().Append(octave);

            auto hint = Hint(palette, key ? res::FormatString(L"ChordsRootHintFormat", keyName) : res::GetString(L"ChordsRootHintNoKey"));
            hint.MaxWidth(170);
            hint.VerticalAlignment(xaml::VerticalAlignment::Center);
            row.Children().Append(hint);
            box.Children().Append(row);
            left.Children().Append(Box(palette, box));
        }

        // ---- 2 Type: one family at a time, the key's own types first ----
        {
            auto const families = midiapp::ChordFamilies();
            auto const familyTick = target.Shows == seq::ChordsShows::Chord ? chord->Tick : -2;

            if (pane->FamilyTick != familyTick)
            {
                pane->Family.reset();
                pane->FamilyTick = familyTick;
            }

            auto const family = std::min(pane->Family.value_or(seq::FamilyOfType(chord->Type)), families.size() - 1);

            std::vector<winrt::hstring> labels{};
            std::vector<std::function<void()>> handlers{};

            for (size_t i = 0; i < families.size() && i < std::size(FamilyKeys); ++i)
            {
                labels.push_back(res::GetString(FamilyKeys[i]));
                handlers.push_back(ChordsHandler([i](MainWindow& window)
                {
                    // Looking at another family changes nothing until a type is picked.
                    window.m_chords->Family = i;
                    window.ShowChordsView(ChordsPaneKind::Chords);
                }));
            }

            controls::StackPanel box{};
            box.Spacing(6);
            box.Children().Append(BoxHead(StepCaption(palette, 2, res::GetString(L"ChordsTypeCaption")),
                Segments(*pane, palette, segmentStyle, L"ChordsFamily", res::GetString(L"ChordsFamilyName"), labels, family, handlers)));

            auto const types = seq::TypesForFamily(family, chord->Root, keyPointer);

            auto const chips = [&](std::vector<seq::ChordType> const& list, bool outside)
            {
                controls::Grid grid{};
                grid.ColumnSpacing(4);
                grid.RowSpacing(4);
                grid.TabFocusNavigation(input::KeyboardNavigationMode::Once);
                grid.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
                EvenColumns(grid, 4);

                for (size_t i = 0; i < list.size(); ++i)
                {
                    if (i % 4 == 0)
                    {
                        AddRow(grid, 0);
                    }

                    auto const type = list[i];
                    auto const selected = chord->Type == type;
                    seq::ChordEvent shown{};
                    shown.Root = chord->Root;
                    shown.Type = type;
                    auto const name = winrt::hstring{ seq::ChordName(shown, keyPointer) };

                    primitives::ToggleButton chip{};
                    chip.Style(smallToggle);
                    chip.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                    chip.IsChecked(selected);

                    controls::StackPanel content{};
                    content.Orientation(controls::Orientation::Horizontal);
                    content.Spacing(3);
                    controls::TextBlock word{};
                    word.Text(name);
                    content.Children().Append(word);

                    if (outside)
                    {
                        controls::TextBlock star{};
                        star.Text(OutsideStar);
                        star.FontSize(9);
                        star.VerticalAlignment(xaml::VerticalAlignment::Center);
                        star.Foreground(media::SolidColorBrush{ palette.Caution });
                        content.Children().Append(star);
                        controls::ToolTipService::SetToolTip(chip, winrt::box_value(res::GetString(L"ChordSuggestBorrowedHelp")));
                    }

                    chip.Content(content);
                    automation::AutomationProperties::SetName(chip, outside ? winrt::hstring{ std::wstring{ name } + L", " + std::wstring{ ChordOutsideKeyText() } } : name);
                    Remember(*pane, std::format(L"ChordsType{}", static_cast<int>(type)), chip);
                    hear(chip, [type](seq::ChordEvent const& now) { return WithType(now, type); });
                    chip.Click([selected, handler = pick([type](seq::ChordEvent const& now) { return WithType(now, type); })](foundation::IInspectable const& sender, auto&&)
                    {
                        sender.as<primitives::ToggleButton>().IsChecked(selected);
                        handler();
                    });

                    controls::Grid::SetRow(chip, static_cast<int32_t>(i / 4));
                    controls::Grid::SetColumn(chip, static_cast<int32_t>(i % 4));
                    grid.Children().Append(chip);
                }

                return grid;
            };

            if (key)
            {
                if (!types.InKey.empty())
                {
                    box.Children().Append(SubHead(palette, res::FormatString(L"ChordsInKeyGroupFormat", keyName), false));
                    box.Children().Append(chips(types.InKey, false));
                }

                if (!types.Outside.empty())
                {
                    box.Children().Append(SubHead(palette, res::FormatString(L"ChordsOutsideGroupFormat", keyName), true));
                    box.Children().Append(chips(types.Outside, true));
                }
            }
            else
            {
                box.Children().Append(chips(types.InKey, false));
            }

            left.Children().Append(Box(palette, box));
        }

        // ---- 3 Bass: the root, the chord's own notes, or any other note ----
        {
            controls::StackPanel box{};
            box.Spacing(6);
            box.Children().Append(BoxHead(StepCaption(palette, 3, res::GetString(L"ChordsBassCaption")), nullptr));

            controls::Grid grid{};
            grid.ColumnSpacing(4);
            grid.RowSpacing(4);
            grid.TabFocusNavigation(input::KeyboardNavigationMode::Once);
            grid.XYFocusKeyboardNavigation(input::XYFocusKeyboardNavigationMode::Enabled);
            EvenColumns(grid, 2);

            auto const tones = seq::ChordToneBasses(*chord);
            size_t cell{ 0 };

            auto const place = [&grid, &cell](controls::Control const& control)
            {
                if (cell % 2 == 0)
                {
                    AddRow(grid, 0);
                }

                control.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                controls::Grid::SetRow(control, static_cast<int32_t>(cell / 2));
                controls::Grid::SetColumn(control, static_cast<int32_t>(cell % 2));
                grid.Children().Append(control);
                ++cell;
            };

            auto const bassChip = [&](winrt::hstring const& text, std::optional<uint8_t> bass, std::wstring const& id)
            {
                auto const selected = chord->Bass == (bass && *bass == chord->Root ? std::optional<uint8_t>{} : bass);

                primitives::ToggleButton chip{};
                chip.Style(smallToggle);
                chip.Content(winrt::box_value(text));
                chip.IsChecked(selected);
                automation::AutomationProperties::SetName(chip, text);
                Remember(*pane, id, chip);
                hear(chip, [bass](seq::ChordEvent const& now) { return WithBass(now, bass); });
                chip.Click([selected, handler = pick([bass](seq::ChordEvent const& now) { return WithBass(now, bass); })](foundation::IInspectable const& sender, auto&&)
                {
                    sender.as<primitives::ToggleButton>().IsChecked(selected);
                    handler();
                });
                place(chip);
            };

            bassChip(res::FormatString(L"ChordsBassRootFormat", seq::SpellPitchClass(chord->Root, keyPointer)), std::nullopt, L"ChordsBassRoot");

            for (auto const& tone : tones)
            {
                auto const toneIndex = static_cast<size_t>(tone.Tone);
                auto const toneName = toneIndex < std::size(ToneKeys) ? res::GetString(ToneKeys[toneIndex]) : winrt::hstring{};
                bassChip(res::FormatString(L"ChordsBassToneFormat", toneName, seq::SpellPitchClass(tone.PitchClass, keyPointer)),
                    tone.PitchClass, std::format(L"ChordsBass{}", toneIndex));
            }

            // Any other note, from a menu.
            auto const other = chord->Bass && std::none_of(tones.begin(), tones.end(), [&chord](seq::ToneBass const& tone) { return tone.PitchClass == *chord->Bass; });
            controls::DropDownButton more{};
            more.FontSize(12);
            more.Height(26);
            more.MinHeight(0);
            more.Padding(xaml::Thickness{ 9, 0, 6, 0 });
            more.Content(winrt::box_value(other ? res::FormatString(L"ChordsOtherNoteFormat", seq::SpellPitchClass(*chord->Bass, keyPointer)) : res::GetString(L"ChordsOtherNote")));
            automation::AutomationProperties::SetName(more, res::GetString(L"ChordsOtherNote"));
            Remember(*pane, L"ChordsBassOther", more);

            controls::MenuFlyout notes{};

            for (uint8_t pitchClass = 0; pitchClass < 12; ++pitchClass)
            {
                if (pitchClass == chord->Root)
                {
                    continue;
                }

                controls::RadioMenuFlyoutItem item{};
                item.Text(winrt::hstring{ seq::SpellPitchClass(pitchClass, keyPointer) });
                item.GroupName(winrt::hstring{ std::format(L"chords-bass-{}", pane->Generation) });
                item.IsChecked(chord->Bass == pitchClass);
                item.Click([handler = pick([pitchClass](seq::ChordEvent const& now) { return WithBass(now, pitchClass); })](auto&&, auto&&) { handler(); });
                notes.Items().Append(item);
            }

            more.Flyout(notes);
            place(more);
            box.Children().Append(grid);
            right.Children().Append(Box(palette, box));
        }

        // ---- Notes: the chord on keys, guitar or ukulele, in a frame that's the same for all three ----
        {
            std::vector<winrt::hstring> labels{};
            std::vector<std::function<void()>> handlers{};

            for (size_t i = 0; i < std::size(PictureKeys); ++i)
            {
                labels.push_back(res::GetString(PictureKeys[i]));
                handlers.push_back(ChordsHandler([i](MainWindow& window)
                {
                    window.m_chords->Picture = static_cast<ChordsPicture>(i);
                    seq::AppSettings::Current().WriteNamedValue(ChordsPictureSetting, static_cast<uint32_t>(i));
                    window.ShowChordsView(ChordsPaneKind::Chords);
                }));
            }

            controls::StackPanel box{};
            box.Spacing(6);
            box.Children().Append(BoxHead(Caption(palette, res::GetString(L"ChordsNotesCaption")),
                Segments(*pane, palette, segmentStyle, L"ChordsPicture", res::GetString(L"ChordsPictureName"), labels, static_cast<size_t>(pane->Picture), handlers)));

            controls::Border frame{};
            frame.Height(124);
            frame.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(6));
            frame.Padding(xaml::Thickness{ 6, 6, 6, 6 });
            frame.Background(media::SolidColorBrush{ palette.Light ? seq::Rgba(0, 0, 0, 0.05) : seq::Rgba(0, 0, 0, 0.22) });

            controls::Viewbox fit{};
            fit.Stretch(media::Stretch::Uniform);
            fit.StretchDirection(controls::StretchDirection::Both);
            fit.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            fit.VerticalAlignment(xaml::VerticalAlignment::Center);

            auto const line = Line(palette);
            line.TextTrimming(xaml::TextTrimming::None);
            line.TextWrapping(xaml::TextWrapping::Wrap);
            line.Height(32);

            auto const brush = [weak](wchar_t const* brushKey) -> media::Brush
            {
                auto const window = weak.get();
                return window ? window->ChordsBrush(brushKey) : media::Brush{ nullptr };
            };

            auto const chordName = winrt::hstring{ seq::ChordName(*chord, keyPointer) };
            auto const spell = [keyPointer](uint8_t note) { return seq::SpellPitchClass(static_cast<uint8_t>(note % 12), keyPointer); };
            auto const notes = seq::ChordNotes(*chord);

            if (pane->Picture == ChordsPicture::Keys)
            {
                fit.Child(midiapp::MakeMiniKeyboard(notes, chordName, brush));

                // The bass is the left hand, the rest the right.
                std::wstring leftHand{};
                std::wstring rightHand{};

                for (auto const note : notes)
                {
                    auto& hand = note < 60 ? leftHand : rightHand;
                    hand += (hand.empty() ? L"" : L" ") + spell(note);
                }

                line.Text(leftHand.empty() ? res::FormatString(L"ChordsKeysLineOneHandFormat", rightHand) : res::FormatString(L"ChordsKeysLineFormat", leftHand, rightHand));
            }
            else
            {
                auto const ukulele = pane->Picture == ChordsPicture::Ukulele;
                auto const& tuning = midiapp::TuningInfo(ukulele ? midiapp::StringTuning::Ukulele : midiapp::StringTuning::GuitarStandard);
                auto const pitchClasses = seq::ChordPitchClasses(*chord);

                // The bass lowest when there's a shape for it. A ukulele's high G string often
                // can't, so then any of the chord's notes can be lowest.
                std::vector<midiapp::Voicing> voicings = midiapp::ChordVoicings(tuning, pitchClasses, chord->Bass.value_or(chord->Root), 0, 1);

                for (size_t i = 0; voicings.empty() && ukulele && i < pitchClasses.size(); ++i)
                {
                    voicings = midiapp::ChordVoicings(tuning, pitchClasses, pitchClasses[i], 0, 1);
                }

                if (voicings.empty())
                {
                    fit.Child(Hint(palette, res::GetString(L"ChordsNoShape")));
                    line.Text({});
                }
                else
                {
                    auto const& voicing = voicings.front();
                    fit.Child(midiapp::MakeChordBox(tuning, voicing, chordName, brush));

                    // Low string first, the way players read a shape aloud.
                    std::wstring played{};
                    std::wstring strings{};

                    for (size_t i = tuning.Count; i-- > 0;)
                    {
                        auto const fret = i < voicing.Count ? voicing.Frets[i] : static_cast<int8_t>(-1);
                        auto const note = fret >= 0 ? midiapp::FretNote(tuning, i, fret) : std::nullopt;
                        played += (played.empty() ? L"" : L" ") + (note ? spell(*note) : std::wstring{ MutedString });
                        strings += (strings.empty() ? L"" : L" ") + seq::PlainNoteName(static_cast<uint8_t>(tuning.Notes[i] % 12));
                    }

                    line.Text(ukulele ? res::FormatString(L"ChordsUkuleleLineFormat", strings, played) : res::FormatString(L"ChordsGuitarLineFormat", played));
                }
            }

            frame.Child(fit);
            box.Children().Append(frame);
            box.Children().Append(line);
            right.Children().Append(Box(palette, box));
        }

        return build;
    }
}
