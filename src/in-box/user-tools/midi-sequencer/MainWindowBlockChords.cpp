// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Block chords generator's settings where the piano roll goes (Pete, November 27 2026: "a way
// to simply play the chords from the chord track"). Its source and Transpose cards are shared with the
// Strum (MainWindowGeneratorParts.cpp).

#include "pch.h"
#include "MainWindow.xaml.h"

#include "SequenceBlockChords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr float PreviewWidth = 520.0f;
        constexpr float PreviewHeight = 120.0f;
        constexpr float PreviewPad = 8.0f;

        constexpr std::array<wchar_t const*, 10> PlayKeys{
            L"BlockPlayFullChord", L"BlockPlayRoot", L"BlockPlayHighest", L"BlockPlayLowest", L"BlockPlayRandom",
            L"BlockPlayRootAndFifth", L"BlockPlayBass", L"BlockPlayThird", L"BlockPlayWithoutRoot", L"BlockPlayEachInTurn" };

        constexpr std::array<wchar_t const*, 4> VoicingKeys{ L"BlockVoicingAsWritten", L"BlockVoicingClose", L"BlockVoicingOpen", L"BlockVoicingDrop2" };

        constexpr std::array<wchar_t const*, 5> RhythmKeys{
            L"BlockRhythmChordChange", L"BlockRhythmBeat", L"BlockRhythmBar", L"BlockRhythmStep", L"BlockRhythmPattern" };

        controls::TextBlock Text(winrt::hstring const& text, media::Brush const& brush, double size = 12)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(brush);
            return block;
        }

        controls::StackPanel Row(double spacing = 18)
        {
            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(spacing);
            return row;
        }

        controls::NumberBox Number(wchar_t const* headerKey, double minimum, double maximum, double value, double width = 150)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            automation::AutomationProperties::SetName(box, res::GetString(headerKey));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(12);
            box.Value(value);
            box.Width(width);
            midiapp::UseTouchSpinButtons(box);
            return box;
        }

        controls::ComboBox Combo(wchar_t const* headerKey, std::vector<winrt::hstring> const& items, int32_t selected, double width = 240)
        {
            controls::ComboBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            automation::AutomationProperties::SetName(box, res::GetString(headerKey));
            box.Width(width);

            for (auto const& item : items)
            {
                box.Items().Append(winrt::box_value(item));
            }

            box.SelectedIndex(selected);
            return box;
        }

        void Explain(_In_ xaml::UIElement const& element, _In_ wchar_t const* helpKey)
        {
            automation::AutomationProperties::SetHelpText(element, res::GetString(helpKey));
            controls::ToolTipService::SetToolTip(element, winrt::box_value(res::GetString(helpKey)));
        }

        // A row of chips that pick one of some choices. Each chip's help is its key with "Help".
        template <size_t N>
        controls::StackPanel Chips(
            _In_ xaml::Style const& style,
            _In_ std::array<wchar_t const*, N> const& keys,
            _In_ size_t chosen,
            _In_ std::function<void(size_t)> const& pick)
        {
            auto row = Row(6);

            for (size_t i = 0; i < keys.size(); ++i)
            {
                primitives::ToggleButton chip{};
                chip.Style(style);
                chip.Content(winrt::box_value(res::GetString(keys[i])));
                chip.IsChecked(chosen == i);
                automation::AutomationProperties::SetName(chip, res::GetString(keys[i]));
                automation::AutomationProperties::SetPositionInSet(chip, static_cast<int32_t>(i) + 1);
                automation::AutomationProperties::SetSizeOfSet(chip, static_cast<int32_t>(keys.size()));
                Explain(chip, (std::wstring{ keys[i] } + L"Help").c_str());
                chip.Click([pick, i](auto&&, auto&&) { pick(i); });
                row.Children().Append(chip);
            }

            return row;
        }

        // Where the clip first plays on the track, or on any track, for the drawing.
        std::optional<seq::Placement> FirstPlacement(_In_ seq::Sequence const& sequence, _In_ std::wstring const& trackId, _In_ std::wstring const& clipId)
        {
            std::optional<seq::Placement> found{};

            auto const look = [&](seq::Track const& track)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId && (!found.has_value() || placement.Tick < found->Tick))
                    {
                        found = placement;
                    }
                }
            };

            if (auto const track = seq::FindTrack(sequence, trackId); track != nullptr)
            {
                look(*track);
            }

            if (!found.has_value())
            {
                seq::ForEachTrack(sequence, [&](seq::Track const& track, size_t)
                {
                    look(track);
                    return !found.has_value();
                });
            }

            return found;
        }
    }

    // ---------------------------------------------------------------- the generator's settings

    _Use_decl_annotations_
    void MainWindow::AddBlockChordsSettings(
        controls::StackPanel const& body,
        seq::Clip const& clip,
        std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        auto const& generator = *clip.Generator;
        auto const secondary = BrushFor(m_palette.Text3);
        auto const chipStyle = RootGrid().Resources().Lookup(winrt::box_value(L"ChipToggleStyle")).as<xaml::Style>();

        // What it plays on the left, and when on the right.
        controls::StackPanel form{};
        form.Spacing(12);
        form.Width(400);

        controls::StackPanel play{};
        play.Spacing(12);
        play.MaxWidth(560);

        // ---- where the chords come from

        // The card the Arpeggiator and Strum share (comp 11). Keys you hold is dimmed here.
        form.Children().Append(MakeSourceCard(generator, GeneratorSourceText{ L"StrumChordsFrom", L"BlockChordsFromChordsHelp", L"BlockChordsFromChordsNone", L"BlockChordsFromTrackHelp", nullptr }, edit));

        // ---- what to play of each chord

        std::vector<winrt::hstring> playNames{};

        for (auto const key : PlayKeys)
        {
            playNames.push_back(res::GetString(key));
        }

        auto what = Combo(L"BlockChordsPlay", playNames, static_cast<int32_t>(std::min<size_t>(static_cast<size_t>(generator.BlockNotes), PlayKeys.size() - 1)), 280);
        Explain(what, L"BlockChordsPlayHelp");
        what.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();

            if (index >= 0)
            {
                edit([index](seq::GeneratorSettings& edited) { edited.BlockNotes = static_cast<seq::BlockPlay>(index); });
            }
        });
        form.Children().Append(what);
        form.Children().Append(Text(res::GetString(L"BlockChordsPlayHelp"), secondary, 11));

        // ---- how the chord is stacked, and moved

        form.Children().Append(Text(res::GetString(L"BlockChordsVoicing"), secondary));

        auto const voicing = std::min<size_t>(static_cast<size_t>(generator.BlockVoice), VoicingKeys.size() - 1);
        form.Children().Append(Chips(chipStyle, VoicingKeys, voicing, [edit](size_t i)
        {
            edit([i](seq::GeneratorSettings& edited) { edited.BlockVoice = static_cast<seq::BlockVoicing>(i); });
        }));
        form.Children().Append(Text(res::GetString(std::wstring{ VoicingKeys[voicing] } + L"Help"), secondary, 11));

        // ---- when it plays

        play.Children().Append(Text(res::GetString(L"BlockChordsRhythm"), secondary));

        auto const rhythm = generator.BlockHits;
        play.Children().Append(Chips(chipStyle, RhythmKeys, std::min<size_t>(static_cast<size_t>(rhythm), RhythmKeys.size() - 1), [edit](size_t i)
        {
            edit([i](seq::GeneratorSettings& edited) { edited.BlockHits = static_cast<seq::BlockRhythm>(i); });
        }));

        auto const stepped = rhythm == seq::BlockRhythm::Step || rhythm == seq::BlockRhythm::Pattern;
        auto const patterned = rhythm == seq::BlockRhythm::Pattern;
        auto stepRow = Row();

        std::vector<winrt::hstring> stepNames{};
        int32_t stepIndex{ -1 };

        for (size_t i = 0; i < std::size(seq::PatternStepSizes); ++i)
        {
            stepNames.push_back(res::GetString(L"PatternStepSize" + std::to_wstring(seq::PatternStepSizes[i])));

            if (seq::PatternStepSizes[i] == generator.StepTicks)
            {
                stepIndex = static_cast<int32_t>(i);
            }
        }

        auto step = Combo(L"BlockChordsStep", stepNames, stepIndex, 200);
        step.IsEnabled(stepped);
        step.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();

            if (index >= 0 && static_cast<size_t>(index) < std::size(seq::PatternStepSizes))
            {
                auto const ticks = seq::PatternStepSizes[static_cast<size_t>(index)];
                edit([ticks](seq::GeneratorSettings& edited) { edited.StepTicks = ticks; });
            }
        });
        stepRow.Children().Append(step);

        controls::TextBox pattern{};
        pattern.Header(winrt::box_value(res::GetString(L"BlockChordsPattern")));
        automation::AutomationProperties::SetName(pattern, res::GetString(L"BlockChordsPattern"));
        Explain(pattern, L"BlockChordsPatternHelp");
        pattern.Text(winrt::hstring{ generator.BlockPattern });
        pattern.MaxLength(static_cast<int32_t>(seq::MaximumBlockPattern));
        pattern.FontFamily(media::FontFamily{ L"Cascadia Mono,Consolas" });
        pattern.Width(240);
        pattern.IsEnabled(patterned);

        auto const commitPattern = [edit](controls::TextBox const& box)
        {
            auto const text = seq::CleanBlockPattern(std::wstring_view{ box.Text() });

            if (!text.empty())
            {
                edit([text](seq::GeneratorSettings& edited) { edited.BlockPattern = text; });
            }
        };

        pattern.LostFocus([commitPattern](foundation::IInspectable const& sender, auto&&)
        {
            commitPattern(sender.as<controls::TextBox>());
        });

        pattern.KeyDown([commitPattern](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
            {
                commitPattern(sender.as<controls::TextBox>());
                args.Handled(true);
            }
        });

        stepRow.Children().Append(pattern);
        play.Children().Append(stepRow);
        play.Children().Append(Text(res::GetString(L"BlockChordsPatternHelp"), secondary, 11));

        controls::CheckBox onChange{};
        onChange.Content(winrt::box_value(res::GetString(L"BlockChordsOnChange")));
        onChange.IsChecked(generator.BlockOnChange);
        onChange.IsEnabled(rhythm != seq::BlockRhythm::ChordChange);
        Explain(onChange, L"BlockChordsOnChangeHelp");
        onChange.Click([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const checked = sender.as<controls::CheckBox>().IsChecked();
            auto const on = checked != nullptr && checked.Value();
            edit([on](seq::GeneratorSettings& edited) { edited.BlockOnChange = on; });
        });
        play.Children().Append(onChange);

        // ---- how long and how loud

        auto const numberEdit = [&edit](controls::NumberBox const& box, std::function<void(seq::GeneratorSettings&, double)> apply)
        {
            box.ValueChanged([edit, apply](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
            {
                auto const value = args.NewValue();

                if (std::isfinite(value) && value != args.OldValue())
                {
                    edit([apply, value](seq::GeneratorSettings& edited) { apply(edited, value); });
                }
            });
        };

        auto lengthRow = Row();
        auto length = Number(L"GeneratorNoteLength", 1, 1600, generator.NoteLength);
        length.IsEnabled(!generator.BlockHold);
        Explain(length, L"BlockChordsLengthHelp");
        numberEdit(length, [](seq::GeneratorSettings& edited, double value) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
        lengthRow.Children().Append(length);

        controls::ToggleSwitch hold{};
        hold.Header(winrt::box_value(res::GetString(L"BlockChordsHold")));
        hold.IsOn(generator.BlockHold);
        automation::AutomationProperties::SetName(hold, res::GetString(L"BlockChordsHold"));
        Explain(hold, L"BlockChordsHoldHelp");
        hold.Toggled([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const on = sender.as<controls::ToggleSwitch>().IsOn();
            edit([on](seq::GeneratorSettings& edited) { edited.BlockHold = on; });
        });
        lengthRow.Children().Append(hold);
        play.Children().Append(lengthRow);

        auto loudRow = Row();
        auto normal = Number(L"BlockChordsVelocity", 1, 100, std::round(generator.VelocityHigh / 655.35));
        numberEdit(normal, [](seq::GeneratorSettings& edited, double value) { edited.VelocityHigh = static_cast<uint16_t>(std::clamp(std::lround(value * 655.35), 512L, 65535L)); });
        loudRow.Children().Append(normal);

        auto soft = Number(L"BlockChordsSoftVelocity", 1, 100, std::round(generator.VelocityLow / 655.35));
        soft.IsEnabled(patterned);
        numberEdit(soft, [](seq::GeneratorSettings& edited, double value) { edited.VelocityLow = static_cast<uint16_t>(std::clamp(std::lround(value * 655.35), 512L, 65535L)); });
        loudRow.Children().Append(soft);
        play.Children().Append(loudRow);

        // ---- what one pass plays, where the clip first plays

        auto const weak = get_weak();
        auto const clipId = clip.Id;
        auto const emptyText = res::GetString(L"BlockChordsPreviewEmpty");

        auto preview = MakeGeneratorCanvas([weak, clipId, emptyText](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const drawn = s ? seq::FindClip(s->m_doc, clipId) : nullptr;

            if (drawn == nullptr || !seq::IsBlockChords(*drawn) || width <= PreviewPad * 2 || height <= PreviewPad * 2)
            {
                return;
            }

            auto const& colors = s->m_palette;
            ds.FillRoundedRectangle(0, 0, width, height, 6.0f, 6.0f, colors.RollBackground);

            auto const start = FirstPlacement(s->m_doc, s->m_editorTrackId, clipId).value_or(seq::Placement{ clipId, 0, 0 }).Tick;
            auto const length = std::max<int64_t>(1, drawn->Length);
            std::vector<seq::Note> notes{};

            seq::ForEachBlockChordNote(s->m_doc, *drawn, start, start + length, 0, start, start + length, [&notes](seq::Note const& note)
            {
                if (notes.size() < 4096)
                {
                    notes.push_back(note);
                }
            });

            if (notes.empty())
            {
                canvasText::CanvasTextFormat format{};
                format.FontFamily(L"Segoe UI Variable Text");
                format.FontSize(12.0f);
                format.WordWrapping(canvasText::CanvasWordWrapping::Wrap);
                ds.DrawText(emptyText, PreviewPad, PreviewPad, width - PreviewPad * 2, height - PreviewPad * 2, colors.Text3, format);
                return;
            }

            auto low = notes.front().Number;
            auto high = notes.front().Number;

            for (auto const& note : notes)
            {
                low = std::min(low, note.Number);
                high = std::max(high, note.Number);
            }

            auto const rows = static_cast<float>(high - low + 1);
            auto const rowHeight = std::min(10.0f, (height - PreviewPad * 2) / rows);
            auto const top = (height - rowHeight * rows) / 2.0f;
            auto const usable = width - PreviewPad * 2;

            for (auto const& note : notes)
            {
                auto const x = PreviewPad + static_cast<float>(note.Tick - start) / static_cast<float>(length) * usable;
                auto const w = std::max(2.0f, static_cast<float>(note.Length) / static_cast<float>(length) * usable - 1.0f);
                auto const y = top + static_cast<float>(high - note.Number) * rowHeight;
                ds.FillRoundedRectangle(x, y + 0.5f, w, std::max(1.5f, rowHeight - 1.0f), 1.5f, 1.5f, seq::WithAlpha(colors.Accent, 0.5 + 0.5 * note.Velocity / 65535.0));
            }
        });

        preview.Width(PreviewWidth);
        preview.Height(PreviewHeight);
        preview.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        automation::AutomationProperties::SetName(preview, res::GetString(L"BlockChordsPreviewName"));
        Explain(preview, L"BlockChordsPreviewHelp");
        play.Children().Append(Text(res::GetString(L"BlockChordsPreviewName"), secondary));
        play.Children().Append(preview);

        // ---- up or down, after the chord is voiced, on a keyboard (comp 11)
        play.Children().Append(MakeTransposeCard(generator.Transpose, [weak, clipId]()
        {
            auto s = weak.get();
            return s ? s->PlayingChordNotes(clipId) : std::vector<uint8_t>{};
        }, edit));

        controls::StackPanel columns{};
        columns.Orientation(controls::Orientation::Horizontal);
        columns.Spacing(40);
        columns.Children().Append(form);
        columns.Children().Append(play);
        body.Children().Append(columns);
    }
}
