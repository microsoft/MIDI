// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The parts every generator panel shares (comp 11; Pete, December 1 2026: "The "Chords from"
// section should be presented the same way on the same part of the generator screen"): cards,
// the four areas a panel is laid out in, the source card the Arpeggiator, Strum and Block chords
// share, and Transpose on a keyboard. The note field is in MainWindowNoteField.cpp.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "GeneratorParts.h"
#include "Harmony.h"
#include "NoteFieldText.h"
#include "SequenceBlockChords.h"
#include "SequenceStrum.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Comp 11, part C: the left column, the rhythm, and where the right column wraps.
        constexpr double SourceColumnWidth = 340.0;
        constexpr double RhythmColumnWidth = 820.0;

        // The right column's cards (the order, the transpose keyboard and its buttons) need about
        // this much. With less, the column goes under the rhythm instead of being cut off, which
        // happens on a 1920 pixel wide window at 125% scaling (Pete's screen test, December 2).
        constexpr double MinimumRightColumnWidth = 400.0;
        constexpr double WrapBelowWidth = 40.0 + SourceColumnWidth + RhythmColumnWidth + 2 * 20.0 + MinimumRightColumnWidth;

        // The Transpose keyboard, C0 to C7, with room above for the bracket.
        constexpr uint8_t TransposeFirstKey = 24;
        constexpr uint8_t TransposeLastKey = 108;
        constexpr float BracketRoom = 8.0f;
        constexpr double TransposeKeyboardHeight = 52.0;

        constexpr size_t ChordChips = 5;

        constexpr std::array<::midisequencer::ArpeggiatorSource, 3> SourceOrder{
            ::midisequencer::ArpeggiatorSource::Chords, ::midisequencer::ArpeggiatorSource::Track, ::midisequencer::ArpeggiatorSource::Held };
        constexpr std::array<wchar_t const*, 3> SourceKeys{ L"SourceChordsRow", L"SourceAnotherTrack", L"SourceKeysYouHold" };

        controls::TextBlock Text(_In_ winrt::hstring const& text, _In_ media::Brush const& brush, _In_ double size)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.Foreground(brush);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.VerticalAlignment(xaml::VerticalAlignment::Center);
            return block;
        }

        void AddColumns(_In_ controls::Grid const& grid, _In_ std::initializer_list<xaml::GridLength> widths)
        {
            for (auto const width : widths)
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                grid.ColumnDefinitions().Append(column);
            }
        }

        // A label and its control, one row of a small form.
        void AddFormRow(_In_ controls::Grid const& form, _In_ winrt::hstring const& label, _In_ media::Brush const& brush, _In_ xaml::FrameworkElement const& control)
        {
            auto const row = static_cast<int32_t>(form.RowDefinitions().Size());

            controls::RowDefinition definition{};
            definition.Height(xaml::GridLengthHelper::Auto());
            form.RowDefinitions().Append(definition);

            auto text = Text(label, brush, 12);
            controls::Grid::SetRow(text, row);
            form.Children().Append(text);

            controls::Grid::SetRow(control, row);
            controls::Grid::SetColumn(control, 1);
            form.Children().Append(control);
        }

        std::optional<::midisequencer::Placement> FirstPlacement(_In_ ::midisequencer::Sequence const& sequence, _In_ std::wstring const& trackId, _In_ std::wstring const& clipId)
        {
            std::optional<::midisequencer::Placement> found{};

            auto const look = [&](::midisequencer::Track const& track)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId && (!found.has_value() || placement.Tick < found->Tick))
                    {
                        found = placement;
                    }
                }
            };

            if (auto const track = ::midisequencer::FindTrack(sequence, trackId); track != nullptr)
            {
                look(*track);
            }

            if (!found.has_value())
            {
                ::midisequencer::ForEachTrack(sequence, [&](::midisequencer::Track const& track, size_t)
                {
                    look(track);
                    return !found.has_value();
                });
            }

            return found;
        }

        // "+12 semitones, 1 octave up".
        std::wstring TransposeText(_In_ int32_t semitones)
        {
            if (semitones == 0)
            {
                return std::wstring{ res::GetString(L"TransposeNone") };
            }

            auto const size = std::abs(semitones);
            auto const signedText = std::wstring{ semitones > 0 ? L"+" : L"\u2212" } + std::to_wstring(size);
            auto const steps = std::wstring{ res::FormatString(size == 1 ? L"TransposeSemitoneFormat" : L"TransposeSemitonesFormat", signedText) };

            if (size % 12 != 0)
            {
                return steps;
            }

            auto const octaves = size / 12;
            auto const up = semitones > 0;
            auto const part = octaves == 1
                ? std::wstring{ res::GetString(up ? L"TransposeOctaveUp" : L"TransposeOctaveDown") }
                : std::wstring{ res::FormatString(up ? L"TransposeOctavesUpFormat" : L"TransposeOctavesDownFormat", octaves) };

            return std::wstring{ res::FormatString(L"TransposeJoinFormat", steps, part) };
        }

        struct TransposeDrag
        {
            bool Active{ false };
            int32_t From{ 0 };
            int32_t Start{ 0 };
            int32_t Now{ 0 };
        };
    }

    // ---------------------------------------------------------------- cards and areas

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeGeneratorCard(winrt::hstring const& title, xaml::UIElement const& content, winrt::hstring const& when)
    {
        controls::StackPanel inside{};
        inside.Spacing(10);

        if (!title.empty() || !when.empty())
        {
            controls::Grid top{};
            AddColumns(top, { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto() });

            auto heading = Text(title, App().BrushFor(App().m_palette.Text2), 12);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level3);
            top.Children().Append(heading);

            if (!when.empty())
            {
                auto whenText = Text(when, App().BrushFor(App().m_palette.Text3), 11);
                whenText.TextWrapping(xaml::TextWrapping::NoWrap);
                controls::Grid::SetColumn(whenText, 1);
                top.Children().Append(whenText);
            }

            inside.Children().Append(top);
        }

        inside.Children().Append(content);

        controls::Border card{};
        card.Background(App().ThemeBrush(L"SeqCardBrush"));
        card.BorderBrush(App().ThemeBrush(L"SeqCardStrokeBrush"));
        card.BorderThickness(xaml::Thickness{ 1 });
        card.CornerRadius(xaml::CornerRadius{ 8, 8, 8, 8 });
        card.Padding(xaml::Thickness{ 14, 12, 14, 12 });
        card.Child(inside);
        return card;
    }

    _Use_decl_annotations_
    controls::Grid ClipEditorController::MakeGeneratorAreas(GeneratorAreas const& areas)
    {
        controls::Grid layout{};
        layout.ColumnSpacing(20);
        layout.RowSpacing(14);
        AddColumns(layout, {
            xaml::GridLength{ SourceColumnWidth, xaml::GridUnitType::Pixel },
            xaml::GridLength{ RhythmColumnWidth, xaml::GridUnitType::Pixel },
            xaml::GridLength{ 1, xaml::GridUnitType::Star } });

        for (int32_t i = 0; i < 2; ++i)
        {
            controls::RowDefinition row{};
            row.Height(xaml::GridLengthHelper::Auto());
            layout.RowDefinitions().Append(row);
        }

        auto const column = [](std::initializer_list<xaml::FrameworkElement> parts)
        {
            controls::StackPanel stack{};
            stack.Spacing(14);
            stack.VerticalAlignment(xaml::VerticalAlignment::Top);

            for (auto const& part : parts)
            {
                if (part != nullptr)
                {
                    part.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                    stack.Children().Append(part);
                }
            }

            return stack;
        };

        auto const left = column({ areas.Source, areas.WhatItPlays });
        controls::Grid::SetRowSpan(left, 2);
        layout.Children().Append(left);

        auto const middle = column({ areas.Rhythm });
        controls::Grid::SetColumn(middle, 1);
        layout.Children().Append(middle);

        auto const right = column({ areas.HowItPlays, areas.Output });
        controls::Grid::SetColumn(right, 2);
        layout.Children().Append(right);

        // When the right column would be too narrow, it goes under the rhythm, as the panels already do.
        auto const own = m_fitGenerator;

        m_fitGenerator = [weak = WeakEditor(), own, grid = winrt::make_weak(layout), side = winrt::make_weak(right)]()
        {
            auto s = weak.get();
            auto const found = grid.get();
            auto const moved = side.get();

            if (!s || found == nullptr || moved == nullptr)
            {
                return;
            }

            auto const width = s->Widgets().GeneratorPanel.ActualWidth();
            auto const narrow = width > 0 && width < WrapBelowWidth;

            controls::Grid::SetRow(moved, narrow ? 1 : 0);
            controls::Grid::SetColumn(moved, narrow ? 1 : 2);
            found.ColumnDefinitions().GetAt(1).Width(narrow ? xaml::GridLength{ 1, xaml::GridUnitType::Star } : xaml::GridLength{ RhythmColumnWidth, xaml::GridUnitType::Pixel });
            found.ColumnDefinitions().GetAt(2).Width(narrow ? xaml::GridLength{ 0, xaml::GridUnitType::Pixel } : xaml::GridLength{ 1, xaml::GridUnitType::Star });

            if (own)
            {
                own();
            }
        };

        m_fitGenerator();
        return layout;
    }

    // ---------------------------------------------------------------- Chords from

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeSourceCard(seq::GeneratorSettings const& generator, GeneratorSourceText const& text, GeneratorEdit const& edit)
    {
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const source = generator.ArpSource;
        auto const style = ResourceRoot().Resources().Lookup(winrt::box_value(L"SourceTileStyle")).as<xaml::Style>();
        auto const title = res::GetString(text.Title);

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the three tiles, a radio group: Tab reaches the chosen one, the arrows move

        controls::Grid tiles{};
        tiles.ColumnSpacing(6);
        tiles.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        AddColumns(tiles, { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLength{ 1, xaml::GridUnitType::Star } });

        auto const buttons = std::make_shared<std::array<winrt::weak_ref<controls::RadioButton>, 3>>();
        std::array<bool, 3> offered{};

        for (size_t i = 0; i < SourceOrder.size(); ++i)
        {
            offered[i] = seq::GeneratorOffersSource(generator.Type, SourceOrder[i]);
        }

        // Tracks it can follow: any track that isn't a folder, other than its own.
        std::vector<std::wstring> trackIds{};
        std::vector<winrt::hstring> trackNames{};
        int32_t followed{ -1 };

        seq::ForEachTrack(App().m_doc, [&](seq::Track const& candidate, size_t)
        {
            if (!candidate.IsFolder && candidate.Id != TrackId())
            {
                if (candidate.Id == generator.ArpTrackId)
                {
                    followed = static_cast<int32_t>(trackIds.size());
                }

                trackIds.push_back(candidate.Id);
                trackNames.emplace_back(candidate.Name);
            }

            return true;
        });

        auto const firstTrack = trackIds.empty() ? std::wstring{} : trackIds.front();

        for (size_t i = 0; i < SourceOrder.size(); ++i)
        {
            auto const name = res::GetString(SourceKeys[i]);

            controls::RadioButton tile{};
            tile.Style(style);
            tile.GroupName(L"GeneratorSourceTiles");
            tile.Content(winrt::box_value(name));
            tile.IsChecked(source == SourceOrder[i]);
            tile.IsEnabled(offered[i]);
            automation::AutomationProperties::SetName(tile, name);
            automation::AutomationProperties::SetHelpText(tile, offered[i] ? title : res::GetString(L"SourceNotOffered"));
            automation::AutomationProperties::SetPositionInSet(tile, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(tile, static_cast<int32_t>(SourceOrder.size()));
            (*buttons)[i] = winrt::make_weak(tile);

            auto const chosen = SourceOrder[i];

            tile.Checked([edit, chosen, source, firstTrack](auto&&, auto&&)
            {
                if (chosen == source)
                {
                    return;
                }

                edit([chosen, firstTrack](seq::GeneratorSettings& edited)
                {
                    edited.ArpSource = chosen;

                    // Following another track starts with the first one when none was chosen.
                    if (chosen == seq::ArpeggiatorSource::Track && edited.ArpTrackId.empty())
                    {
                        edited.ArpTrackId = firstTrack;
                    }
                });
            });

            // The arrows pick the next tile that can be chosen, as in a radio group.
            tile.KeyDown([weak = WeakEditor(), buttons, offered, i](auto&&, input::KeyRoutedEventArgs const& args)
            {
                using winrt::Windows::System::VirtualKey;

                int32_t by{ 0 };

                switch (args.Key())
                {
                case VirtualKey::Left:
                case VirtualKey::Up:
                    by = -1;
                    break;

                case VirtualKey::Right:
                case VirtualKey::Down:
                    by = 1;
                    break;

                default:
                    return;
                }

                args.Handled(true);

                for (auto next = static_cast<int32_t>(i) + by; next >= 0 && next < static_cast<int32_t>(offered.size()); next += by)
                {
                    if (!offered[static_cast<size_t>(next)])
                    {
                        continue;
                    }

                    if (auto const target = (*buttons)[static_cast<size_t>(next)].get())
                    {
                        if (auto s = weak.get())
                        {
                            s->AskToRefocus(L"source:" + std::to_wstring(next));
                        }

                        target.Focus(xaml::FocusState::Keyboard);
                        target.IsChecked(true);
                    }

                    return;
                }
            });

            RefocusIfAsked(tile, L"source:" + std::to_wstring(i));

            // A disabled tile shows no tooltip of its own, so the space it sits in has it.
            controls::Border holder{};
            holder.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
            holder.Child(tile);

            if (!offered[i])
            {
                controls::ToolTipService::SetToolTip(holder, winrt::box_value(res::GetString(L"SourceNotOffered")));
            }

            controls::Grid::SetColumn(holder, static_cast<int32_t>(i));
            tiles.Children().Append(holder);
        }

        content.Children().Append(tiles);

        // ---- what the chosen one needs

        auto const hasChords = App().m_doc.Harmony.has_value() && !App().m_doc.Harmony->Chords.empty();

        switch (source)
        {
        case seq::ArpeggiatorSource::Track:
        {
            controls::Grid form{};
            form.ColumnSpacing(12);
            form.RowSpacing(8);
            AddColumns(form, { xaml::GridLength{ 64, xaml::GridUnitType::Pixel }, xaml::GridLength{ 1, xaml::GridUnitType::Star } });

            controls::ComboBox follow{};
            follow.Style(ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallComboStyle")).as<xaml::Style>());
            follow.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            automation::AutomationProperties::SetName(follow, res::GetString(L"ArpTrackName"));

            for (auto const& name : trackNames)
            {
                midiapp::AppendChoice(follow.Items(), name);
            }

            follow.SelectedIndex(followed);
            follow.IsEnabled(!trackIds.empty());

            if (trackIds.empty())
            {
                follow.PlaceholderText(res::GetString(L"SourceNoTracks"));
            }

            follow.SelectionChanged([edit, trackIds](foundation::IInspectable const& sender, auto&&)
            {
                auto const index = sender.as<controls::ComboBox>().SelectedIndex();

                if (index >= 0 && static_cast<size_t>(index) < trackIds.size())
                {
                    auto const id = trackIds[static_cast<size_t>(index)];
                    edit([id](seq::GeneratorSettings& edited) { edited.ArpTrackId = id; });
                }
            });

            AddFormRow(form, res::GetString(L"SourceTrack"), label, follow);
            content.Children().Append(form);

            if (text.TrackHelp != nullptr)
            {
                content.Children().Append(Text(res::GetString(text.TrackHelp), secondary, 11));
            }

            break;
        }

        case seq::ArpeggiatorSource::Held:
        {
            controls::Grid form{};
            form.ColumnSpacing(12);
            form.RowSpacing(8);
            AddColumns(form, { xaml::GridLength{ 64, xaml::GridUnitType::Pixel }, xaml::GridLength{ 1, xaml::GridUnitType::Star } });

            auto const track = EditorTrack();
            auto const from = track != nullptr && !track->Source.Endpoint.IsEmpty() ? winrt::hstring{ App().DescribeSource(*track) } : res::GetString(L"ArpNoSource");
            AddFormRow(form, res::GetString(L"SourceFrom"), label, Text(from, App().BrushFor(App().m_palette.Text), 12));

            // The switch's own content sits in an auto-width column, so text there never wraps and
            // a narrow card cut it off. The description goes beside the switch in a column that
            // wraps instead, and tapping it still turns the switch on or off.
            controls::ToggleSwitch latch{};
            latch.IsOn(generator.ArpLatch);
            latch.OnContent(winrt::box_value(winrt::hstring{}));
            latch.OffContent(winrt::box_value(winrt::hstring{}));
            latch.MinWidth(0);
            latch.VerticalAlignment(xaml::VerticalAlignment::Center);
            automation::AutomationProperties::SetName(latch, res::GetString(L"ArpLatch"));
            automation::AutomationProperties::SetHelpText(latch, res::GetString(L"SourceLatchHelp"));
            latch.Toggled([edit](foundation::IInspectable const& sender, auto&&)
            {
                auto const on = sender.as<controls::ToggleSwitch>().IsOn();
                edit([on](seq::GeneratorSettings& edited) { edited.ArpLatch = on; });
            });

            auto const latchText = Text(res::GetString(L"SourceLatchHelp"), App().BrushFor(App().m_palette.Text), 12);
            latchText.Tapped([weakLatch = winrt::make_weak(latch)](auto&&, auto&&)
            {
                if (auto const target = weakLatch.get(); target && target.IsEnabled()) { target.IsOn(!target.IsOn()); }
            });

            controls::Grid latchRow{};
            latchRow.ColumnSpacing(4);
            AddColumns(latchRow, { xaml::GridLength{ 1, xaml::GridUnitType::Auto }, xaml::GridLength{ 1, xaml::GridUnitType::Star } });
            controls::Grid::SetColumn(latchText, 1);
            latchRow.Children().Append(latch);
            latchRow.Children().Append(latchText);

            AddFormRow(form, res::GetString(L"ArpLatch"), label, latchRow);
            content.Children().Append(form);

            if (text.HeldHelp != nullptr)
            {
                content.Children().Append(Text(res::GetString(text.HeldHelp), secondary, 11));
            }

            break;
        }

        default:
        {
            // The next chords on the row, from where the clip first plays.
            if (hasChords)
            {
                auto const clip = seq::FindClip(App().m_doc, ClipId());
                auto const placement = FirstPlacement(App().m_doc, TrackId(), ClipId());
                auto const from = placement.has_value() ? placement->Tick : 0;
                auto const length = placement.has_value() && placement->Length > 0 ? placement->Length : clip != nullptr ? clip->Length : 0;
                auto const to = length > 0 ? from + length : std::numeric_limits<int64_t>::max();
                auto const ahead = seq::ChordsBetween(&*App().m_doc.Harmony, from, to, ChordChips);

                winrt::midisequencer::WrapPanel chips{};
                std::wstring spoken{};

                for (auto const& chord : ahead.Shown)
                {
                    auto const name = seq::ChordName(chord, seq::KeyAt(*App().m_doc.Harmony, chord.Tick));
                    spoken += (spoken.empty() ? L"" : L", ") + name;

                    controls::Border chip{};
                    chip.CornerRadius(xaml::CornerRadius{ 11, 11, 11, 11 });
                    chip.BorderThickness(xaml::Thickness{ 1 });
                    chip.BorderBrush(App().ThemeBrush(L"SeqStrokeStrongBrush"));
                    chip.Background(App().ThemeBrush(L"SeqChipBrush"));
                    chip.Padding(xaml::Thickness{ 9, 2, 9, 3 });
                    chip.Margin(xaml::Thickness{ 0, 0, 6, 4 });
                    chip.MinWidth(26);
                    auto chipText = Text(winrt::hstring{ name }, label, 11);
                    chipText.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                    chip.Child(chipText);
                    chips.Children().Append(chip);
                }

                if (ahead.More > 0)
                {
                    auto const more = res::FormatString(L"SourceMoreFormat", ahead.More);
                    auto moreText = Text(more, secondary, 11);
                    moreText.Margin(xaml::Thickness{ 2, 3, 0, 4 });
                    chips.Children().Append(moreText);
                    spoken += L", " + std::wstring{ more };
                }

                if (!ahead.Shown.empty())
                {
                    automation::AutomationProperties::SetName(chips, winrt::hstring{ spoken });
                    content.Children().Append(chips);
                }
            }

            auto const help = hasChords ? text.ChordsHelp : text.ChordsNone;

            if (help != nullptr)
            {
                content.Children().Append(Text(res::GetString(help), secondary, 11));
            }

            break;
        }
        }

        return MakeGeneratorCard(title, content);
    }

    // ---------------------------------------------------------------- Transpose

    _Use_decl_annotations_
    std::vector<uint8_t> ClipEditorController::PlayingChordNotes(std::wstring const& clipId) const
    {
        auto const clip = seq::FindClip(App().m_doc, clipId);

        if (clip == nullptr || !clip->Generator.has_value())
        {
            return {};
        }

        auto const start = FirstPlacement(App().m_doc, TrackId(), clipId).value_or(seq::Placement{ clipId, 0, 0 }).Tick;
        auto const length = std::max<int64_t>(1, clip->Length);
        std::vector<seq::Note> notes{};

        auto const add = [&notes](seq::Note const& note)
        {
            if (notes.size() < 4096)
            {
                notes.push_back(note);
            }
        };

        if (seq::IsStrum(*clip))
        {
            seq::ForEachStrumNote(App().m_doc, *clip, start, start + length, 0, start, start + length, add);
        }
        else if (seq::IsBlockChords(*clip))
        {
            seq::ForEachBlockChordNote(App().m_doc, *clip, start, start + length, 0, start, start + length, add);
        }

        auto const playing = App().m_engine != nullptr && App().m_engine->IsPlaying() && m_editorPlayhead >= 0 && ClipId() == clipId;
        return seq::ChordNotesFrom(notes, start + (playing ? m_editorPlayhead : 0), seq::TicksPerQuarterNote / 2);
    }

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeTransposeCard(int8_t transpose, std::function<std::vector<uint8_t>()> const& playing, GeneratorEdit const& edit, std::optional<bool> octaveBounce)
    {
        auto const weak = WeakEditor();
        auto const drag = std::make_shared<TransposeDrag>();
        drag->Start = transpose;
        drag->Now = transpose;

        controls::StackPanel content{};
        content.Spacing(8);

        // ---- the title, what it does now, and the buttons

        controls::Grid top{};
        top.ColumnSpacing(8);
        AddColumns(top, { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto() });

        auto heading = Text(res::GetString(L"TransposeTitle"), App().BrushFor(App().m_palette.Text2), 12);
        heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        automation::AutomationProperties::SetHeadingLevel(heading, automation::Peers::AutomationHeadingLevel::Level3);

        auto value = Text(winrt::hstring{ TransposeText(transpose) }, App().BrushFor(App().m_palette.Text3), 12);
        value.TextWrapping(xaml::TextWrapping::NoWrap);
        automation::AutomationProperties::SetLiveSetting(value, automation::Peers::AutomationLiveSetting::Polite);

        controls::StackPanel says{};
        says.Orientation(controls::Orientation::Horizontal);
        says.Spacing(10);
        says.VerticalAlignment(xaml::VerticalAlignment::Center);
        says.Children().Append(heading);
        says.Children().Append(value);
        top.Children().Append(says);

        controls::StackPanel moves{};
        moves.Orientation(controls::Orientation::Horizontal);
        moves.Spacing(6);

        auto const smallButton = ResourceRoot().Resources().Lookup(winrt::box_value(L"SmallButtonStyle")).as<xaml::Style>();

        auto const addMove = [&](wchar_t const* textKey, wchar_t const* nameKey, int32_t by)
        {
            controls::Button button{};
            button.Style(smallButton);
            button.Content(winrt::box_value(res::GetString(textKey)));
            button.MinWidth(by == 1 || by == -1 ? 30 : 0);
            automation::AutomationProperties::SetName(button, res::GetString(nameKey));
            automation::AutomationProperties::SetHelpText(button, res::GetString(L"GeneratorTransposeHelp"));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(nameKey)));
            button.IsEnabled(by < 0 ? transpose + by >= seq::MinimumTranspose : transpose + by <= seq::MaximumTranspose);

            auto const key = L"transpose:" + std::to_wstring(by);
            RefocusIfAsked(button, key);

            button.Click([weak, edit, by, key](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->AskToRefocus(key);
                }

                edit([by](seq::GeneratorSettings& edited) { edited.Transpose = seq::ClampTranspose(edited.Transpose + by); });
            });

            moves.Children().Append(button);
        };

        addMove(L"GeneratorOctaveDown", L"GeneratorOctaveDown", -12);
        addMove(L"TransposeLowerText", L"TransposeLower", -1);
        addMove(L"TransposeHigherText", L"TransposeHigher", 1);
        addMove(L"GeneratorOctaveUp", L"GeneratorOctaveUp", 12);

        controls::Grid::SetColumn(moves, 1);
        top.Children().Append(moves);
        content.Children().Append(top);

        // ---- the keyboard, with what it plays lit

        auto const lit = [playing, drag, transpose]()
        {
            std::vector<int32_t> notes{};

            if (!playing)
            {
                return notes;
            }

            auto const shift = drag->Active ? drag->Now - transpose : 0;

            for (auto const note : playing())
            {
                auto const moved = static_cast<int32_t>(note) + shift;

                if (moved >= 0 && moved <= 127)
                {
                    notes.push_back(moved);
                }
            }

            return notes;
        };

        auto keyboard = MakeGeneratorCanvas([weak, lit](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();

            if (!s || width <= 0 || height <= BracketRoom)
            {
                return;
            }

            auto const notes = lit();

            // The bracket over the lit keys.
            if (!notes.empty())
            {
                auto const [low, high] = std::minmax_element(notes.begin(), notes.end());

                if (*low >= TransposeFirstKey && *high <= TransposeLastKey)
                {
                    auto const left = seq::PianoKeyBox(TransposeFirstKey, TransposeLastKey, width, height - BracketRoom, static_cast<uint8_t>(*low));
                    auto const right = seq::PianoKeyBox(TransposeFirstKey, TransposeLastKey, width, height - BracketRoom, static_cast<uint8_t>(*high));
                    auto const x0 = left.X;
                    auto const x1 = right.X + right.Width;
                    ds.DrawLine(x0, 2.0f, x1, 2.0f, s->App().m_palette.Accent, 1.5f);
                    ds.DrawLine(x0, 2.0f, x0, BracketRoom - 1.0f, s->App().m_palette.Accent, 1.5f);
                    ds.DrawLine(x1, 2.0f, x1, BracketRoom - 1.0f, s->App().m_palette.Accent, 1.5f);
                }
            }

            ds.Transform(winrt::Windows::Foundation::Numerics::make_float3x2_translation(0.0f, BracketRoom));
            DrawPianoKeys(ds, s->App().m_palette, TransposeFirstKey, TransposeLastKey, width, height - BracketRoom,
                [&notes](int32_t note) { return std::find(notes.begin(), notes.end(), note) != notes.end(); }, -1);
            ds.Transform(winrt::Windows::Foundation::Numerics::float3x2::identity());
        });

        keyboard.Height(TransposeKeyboardHeight);
        keyboard.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(keyboard, res::GetString(L"TransposeKeyboardName"));
        automation::AutomationProperties::SetHelpText(keyboard, res::GetString(L"TransposeKeyboardHelp"));

        auto const keyAt = [](canvasXaml::CanvasControl const& canvas, input::PointerRoutedEventArgs const& args)
        {
            auto const at = args.GetCurrentPoint(canvas).Position();
            auto const height = static_cast<float>(canvas.ActualHeight()) - BracketRoom;
            return seq::PianoKeyAt(TransposeFirstKey, TransposeLastKey, static_cast<float>(canvas.ActualWidth()), height,
                std::clamp(at.X, 0.0f, static_cast<float>(canvas.ActualWidth())), std::clamp(at.Y - BracketRoom, 0.0f, height));
        };

        // Dragging the lit keys moves them by semitones, and the edit is made once, at the end.
        keyboard.PointerPressed([drag, lit, keyAt, transpose](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const key = keyAt(canvas, args);
                auto const notes = lit();

                if (key < 0 || notes.empty())
                {
                    return;
                }

                auto const [low, high] = std::minmax_element(notes.begin(), notes.end());

                if (key < *low - 1 || key > *high + 1)
                {
                    return;
                }

                drag->Active = true;
                drag->From = key;
                drag->Start = transpose;
                drag->Now = transpose;
                canvas.CapturePointer(args.Pointer());
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start moving the transpose.")
        });

        keyboard.PointerMoved([drag, playing, keyAt, transpose, value = winrt::make_weak(value)](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                if (!drag->Active)
                {
                    return;
                }

                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const key = keyAt(canvas, args);

                if (key < 0)
                {
                    return;
                }

                // Kept to the generator's range, and so no lit key goes off the keyboard's ends.
                auto now = static_cast<int32_t>(seq::ClampTranspose(drag->Start + key - drag->From));

                if (playing)
                {
                    auto const notes = playing();

                    if (!notes.empty())
                    {
                        auto const [low, high] = std::minmax_element(notes.begin(), notes.end());
                        now = std::clamp(now, transpose - static_cast<int32_t>(*low), transpose + 127 - static_cast<int32_t>(*high));
                    }
                }

                if (now != drag->Now)
                {
                    drag->Now = now;
                    canvas.Invalidate();

                    if (auto const text = value.get())
                    {
                        text.Text(winrt::hstring{ TransposeText(now) });
                    }
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to move the transpose.")
        });

        auto const letGo = [drag, edit](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
        {
            try
            {
                if (!drag->Active)
                {
                    return;
                }

                // Cleared first: letting go of the capture comes straight back here.
                drag->Active = false;
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                canvas.ReleasePointerCaptures();
                canvas.Invalidate();

                if (drag->Now != drag->Start)
                {
                    auto const semitones = seq::ClampTranspose(drag->Now);
                    edit([semitones](seq::GeneratorSettings& edited) { edited.Transpose = semitones; });
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish moving the transpose.")
        };

        keyboard.PointerReleased(letGo);
        keyboard.PointerCaptureLost(letGo);
        AttachEditorStatusHints(keyboard, [lit](seq::status::Context const& context)
        {
            auto const canvas = context.Element.as<canvasXaml::CanvasControl>();
            auto const height = static_cast<float>(canvas.ActualHeight()) - BracketRoom;
            auto const key = seq::PianoKeyAt(TransposeFirstKey, TransposeLastKey, static_cast<float>(canvas.ActualWidth()), height,
                std::clamp(context.Position.X, 0.0f, static_cast<float>(canvas.ActualWidth())), std::clamp(context.Position.Y - BracketRoom, 0.0f, height));
            auto const notes = lit();
            if (key < 0 || notes.empty()) { return seq::status::Hints{}; }
            auto const [low, high] = std::minmax_element(notes.begin(), notes.end());
            return key < *low - 1 || key > *high + 1 ? seq::status::Hints{} :
                seq::status::Hints{ seq::status::Gesture(L"ActionHintDrag", L"ActionHintTranspose") };
        });
        content.Children().Append(keyboard);

        auto const hasNotes = playing && !playing().empty();
        content.Children().Append(Text(res::GetString(hasNotes ? L"TransposeKeyboardHelp" : L"TransposeNothingLit"), App().BrushFor(App().m_palette.Text3), 11));

        // Every other hit an octave up: the bouncing bass of 8-bit game music.
        if (octaveBounce.has_value())
        {
            controls::CheckBox bounce{};
            bounce.Content(winrt::box_value(res::GetString(L"GeneratorOctaveBounce")));
            bounce.IsChecked(*octaveBounce);
            automation::AutomationProperties::SetHelpText(bounce, res::GetString(L"GeneratorOctaveBounceHelp"));
            controls::ToolTipService::SetToolTip(bounce, winrt::box_value(res::GetString(L"GeneratorOctaveBounceHelp")));
            RefocusIfAsked(bounce, L"transpose:bounce");

            bounce.Click([weak, edit](foundation::IInspectable const& sender, auto&&)
            {
                auto const checked = sender.as<controls::CheckBox>().IsChecked();
                auto const on = checked != nullptr && checked.Value();

                if (auto s = weak.get())
                {
                    s->AskToRefocus(L"transpose:bounce");
                }

                edit([on](seq::GeneratorSettings& edited) { edited.OctaveBounce = on; });
            });

            content.Children().Append(bounce);
        }

        return MakeGeneratorCard(winrt::hstring{}, content);
    }
}
