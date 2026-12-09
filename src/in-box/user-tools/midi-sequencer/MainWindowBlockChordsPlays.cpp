// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Block chords' Plays card (comp 12): the rhythm as one strip, the step, and the hits as a lane,
// the same lane the Strum's pattern uses, in its hits mode (MainWindowStrokeLane.cpp). With A
// pattern the lane is the pattern and can be clicked, painted and typed; with any other rhythm it
// shows the hits that rhythm plays, and only the loudness handles and the Sounds row change. With
// no chord where the clip plays, a rhythm shows why nothing sounds instead of an empty lane. Under
// it, how long each hit sounds, Hold until the next chord, and New chords.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "DialogParts.h"

#include "MainWindowStrumParts.h"
#include "SequenceBlockChords.h"
#include "StringResources.h"
#include "StrumLane.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr std::array<wchar_t const*, 5> RhythmKeys{
            L"BlockRhythmChordChange", L"BlockRhythmBeat", L"BlockRhythmBar", L"BlockRhythmStep", L"BlockRhythmPattern" };

        // What "Each hit sounds" is a percent of, in RhythmKeys' order.
        constexpr std::array<wchar_t const*, 5> SoundsOfKeys{
            L"BlockSoundsOfChord", L"BlockSoundsOfBeat", L"BlockSoundsOfBar", L"BlockSoundsOfStep", L"BlockSoundsOfStep" };

        // The same, for when there's no lane, so no Sounds row to drag in.
        constexpr std::array<wchar_t const*, 5> PlainSoundsOfKeys{
            L"BlockSoundsOfChordPlain", L"BlockSoundsOfBeatPlain", L"BlockSoundsOfBarPlain", L"BlockSoundsAfterText", L"BlockSoundsAfterText" };

        // As tall as the lane (MainWindowStrokeLane.cpp), so the card keeps its size.
        constexpr double EmptyLaneHeight = 214.0;

        int64_t ClipStart(_In_ ::midisequencer::Sequence const& sequence, _In_ std::wstring const& clipId)
        {
            int64_t start{ 0 };

            ::midisequencer::ForEachTrack(sequence, [&](::midisequencer::Track const& track, size_t)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId)
                    {
                        start = placement.Tick;
                        return false;
                    }
                }

                return true;
            });

            return start;
        }
    }

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeBlockPlaysCard(seq::Clip const& clip, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const& generator = *clip.Generator;
        auto const weak = WeakEditor();
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const rhythm = std::min<size_t>(static_cast<size_t>(generator.BlockHits), RhythmKeys.size() - 1);
        auto const patterned = generator.BlockHits == seq::BlockRhythm::Pattern;
        auto const asText = patterned && m_blockPanel.PatternAsText;
        auto const stepTicks = std::max<int64_t>(1, generator.StepTicks);

        // With no chord where the clip plays, nothing sounds: a rhythm's hits are a message
        // instead of an empty lane, and a pattern says it won't sound yet.
        auto const hasChords = ChordsToPlay(clip);
        auto const showsLane = !asText && (patterned || hasChords);

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the title row: the rhythm and the step

        controls::Grid top{};
        top.ColumnSpacing(8);
        AddColumns(top, { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), Star(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto() });

        auto const place = [&top](xaml::FrameworkElement const& element, int32_t column)
        {
            element.VerticalAlignment(xaml::VerticalAlignment::Center);
            controls::Grid::SetColumn(element, column);
            top.Children().Append(element);
        };

        auto heading = Heading(res::GetString(L"BlockChordsRhythm"), label);
        heading.Margin(xaml::Thickness{ 0, 0, 4, 0 });
        place(heading, 0);

        std::vector<winrt::hstring> rhythms{};

        for (auto const key : RhythmKeys)
        {
            rhythms.push_back(res::GetString(key));
        }

        auto strip = MakeSegmented(res::GetString(L"BlockChordsRhythm"), rhythms, rhythm, L"block:rhythm", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.BlockHits = static_cast<seq::BlockRhythm>(chosen); });
        });
        controls::ToolTipService::SetToolTip(strip, winrt::box_value(res::GetString(std::wstring{ RhythmKeys[rhythm] } + L"Help")));
        App().AttachControllerMenu(strip, seq::GeneratorControlBlockRhythm);
        place(strip, 1);

        auto stepLabel = Text(res::GetString(L"StrumEachStep"), secondary, 11);
        stepLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        place(stepLabel, 3);

        controls::ComboBox step{};
        step.Style(LookUpStyle(ResourceRoot(), L"SmallComboStyle"));
        step.Width(96);
        automation::AutomationProperties::SetName(step, res::GetString(L"StrumEachStep"));
        automation::AutomationProperties::SetHelpText(step, res::GetString(L"BlockChordsStepHelp"));
        controls::ToolTipService::SetToolTip(step, winrt::box_value(res::GetString(L"BlockChordsStepHelp")));
        int32_t stepIndex{ -1 };

        for (size_t i = 0; i < std::size(seq::PatternStepSizes); ++i)
        {
            midiapp::AppendChoice(step.Items(), res::GetString(L"PatternStepSize" + std::to_wstring(seq::PatternStepSizes[i])));

            if (seq::PatternStepSizes[i] == generator.StepTicks)
            {
                stepIndex = static_cast<int32_t>(i);
            }
        }

        // 96 cut off 1/16 triplet; wide enough for the longest choice instead.
        dialogparts::FitComboToChoices(step, 96.0);
        step.SelectedIndex(stepIndex);
        step.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();

            if (index >= 0 && static_cast<size_t>(index) < std::size(seq::PatternStepSizes))
            {
                auto const ticks = seq::PatternStepSizes[static_cast<size_t>(index)];
                edit([ticks](seq::GeneratorSettings& edited) { edited.StepTicks = ticks; });
            }
        });
        place(step, 4);

        content.Children().Append(top);

        // ---- the hits: the pattern, or what the rhythm plays

        auto const start = ClipStart(App().m_doc, clip.Id);
        auto const meter = seq::MeterAtTick(App().m_doc.Meter, start);
        auto unitSteps = 1.0;

        switch (generator.BlockHits)
        {
        case seq::BlockRhythm::ChordChange:
            unitSteps = 0.0;
            break;

        case seq::BlockRhythm::Beat:
            unitSteps = static_cast<double>(seq::TicksPerBeat(meter)) / static_cast<double>(stepTicks);
            break;

        case seq::BlockRhythm::Bar:
            unitSteps = static_cast<double>(seq::TicksPerBar(meter)) / static_cast<double>(stepTicks);
            break;

        default:
            break;
        }

        std::wstring hits{};

        if (patterned)
        {
            hits = seq::CleanBlockPattern(generator.BlockPattern);
        }
        else
        {
            std::vector<int64_t> starts{};

            for (auto const& note : BlockPassNotes(clip, false))
            {
                starts.push_back(note.Tick);
            }

            auto const steps = static_cast<size_t>(std::clamp<int64_t>((std::max<int64_t>(1, clip.Length) + stepTicks - 1) / stepTicks, 1, static_cast<int64_t>(seq::MaximumBlockPattern)));
            hits = seq::HitsFromStarts(starts, stepTicks, steps);
        }

        if (hits.empty())
        {
            hits = L"X";
        }

        if (patterned && !hasChords)
        {
            auto quiet = Text(res::GetString(L"GeneratorLaneNoChords"), secondary, 11);
            quiet.TextWrapping(xaml::TextWrapping::Wrap);
            content.Children().Append(quiet);
        }

        if (asText)
        {
            controls::TextBox box{};
            automation::AutomationProperties::SetName(box, res::GetString(L"BlockChordsPattern"));
            automation::AutomationProperties::SetHelpText(box, res::GetString(L"BlockChordsPatternHelp"));
            box.Text(winrt::hstring{ generator.BlockPattern });
            box.MaxLength(static_cast<int32_t>(seq::MaximumBlockPattern));
            box.FontFamily(media::FontFamily{ L"Cascadia Mono,Consolas" });
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            auto const commitText = [edit](controls::TextBox const& sender)
            {
                auto const text = seq::CleanBlockPattern(std::wstring_view{ sender.Text() });

                if (!text.empty())
                {
                    edit([text](seq::GeneratorSettings& edited) { edited.BlockPattern = text; });
                }
            };

            box.LostFocus([commitText](foundation::IInspectable const& sender, auto&&)
            {
                commitText(sender.as<controls::TextBox>());
            });

            box.KeyDown([commitText](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
            {
                if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                {
                    commitText(sender.as<controls::TextBox>());
                    args.Handled(true);
                }
            });

            content.Children().Append(box);
            content.Children().Append(Text(res::GetString(L"BlockChordsPatternHelp"), secondary, 11));
        }
        else if (!showsLane)
        {
            auto message = Text(res::GetString(L"BlockChordsPreviewEmpty"), secondary, 12);
            message.TextWrapping(xaml::TextWrapping::Wrap);
            message.VerticalAlignment(xaml::VerticalAlignment::Center);

            controls::Border empty{};
            empty.Background(App().BrushFor(App().m_palette.RollBackground));
            empty.CornerRadius(xaml::CornerRadius{ 6, 6, 6, 6 });
            empty.Padding(xaml::Thickness{ 12, 8, 12, 8 });
            empty.MinHeight(EmptyLaneHeight);
            empty.Child(message);
            content.Children().Append(empty);
        }
        else
        {
            StrokeLaneSpec spec{};
            spec.Hits = true;
            spec.Pattern = hits;
            spec.StepTicks = stepTicks;
            spec.High = generator.VelocityHigh;
            spec.Low = generator.VelocityLow;
            spec.Ring = generator.BlockHold;
            spec.NoteLength = generator.NoteLength;
            spec.UnitSteps = unitSteps;
            spec.Editable = patterned;
            spec.Panel = &ClipEditorController::m_blockPanel;
            spec.FocusKey = L"block:lane";
            spec.CommitPattern = [edit](std::wstring const& changed) { edit([changed](seq::GeneratorSettings& edited) { edited.BlockPattern = seq::CleanBlockPattern(changed); }); };
            spec.CommitLevel = [edit](bool loud, uint16_t velocity) { edit([loud, velocity](seq::GeneratorSettings& edited) { (loud ? edited.VelocityHigh : edited.VelocityLow) = velocity; }); };
            spec.CommitLength = [edit](uint16_t length) { edit([length](seq::GeneratorSettings& edited) { edited.NoteLength = length; }); };
            content.Children().Append(MakeStrokeLane(spec));
        }

        // ---- the Paint chips, and Edit as text

        controls::Grid paintRow{};
        paintRow.ColumnSpacing(8);
        AddColumns(paintRow, { Star(), xaml::GridLengthHelper::Auto() });

        if (showsLane)
        {
            paintRow.Children().Append(MakeLanePaint(true, &ClipEditorController::m_blockPanel, patterned));
        }

        primitives::ToggleButton textToggle{};
        textToggle.Style(LookUpStyle(ResourceRoot(), L"SmallToggleStyle"));
        textToggle.Content(winrt::box_value(res::GetString(L"StrumEditAsText")));
        textToggle.IsChecked(asText);
        textToggle.IsEnabled(patterned);
        textToggle.VerticalAlignment(xaml::VerticalAlignment::Top);
        automation::AutomationProperties::SetName(textToggle, res::GetString(L"StrumEditAsText"));
        RefocusIfAsked(textToggle, L"block:astext");
        textToggle.Click([weak](auto&&, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_blockPanel.PatternAsText = !s->m_blockPanel.PatternAsText;
                s->AskToRefocus(L"block:astext");
                s->QueueGeneratorPanelUpdate();
            }
        });
        controls::Grid::SetColumn(textToggle, 1);
        paintRow.Children().Append(textToggle);
        content.Children().Append(paintRow);

        // ---- how long, held, and new chords between hits

        auto form = MakeForm(150);

        auto lengthRow = Row(10);

        controls::NumberBox length{};
        length.Style(LookUpStyle(ResourceRoot(), L"SmallNumberBoxStyle"));
        length.Minimum(1);
        length.Maximum(1600);
        length.SmallChange(5);
        length.LargeChange(25);
        length.Value(generator.NoteLength);
        length.Width(76);
        length.IsEnabled(!generator.BlockHold);
        automation::AutomationProperties::SetName(length, res::GetString(L"BlockEachHitSoundsName"));
        automation::AutomationProperties::SetHelpText(length, res::GetString(L"BlockChordsLengthHelp"));
        controls::ToolTipService::SetToolTip(length, winrt::box_value(res::GetString(L"BlockChordsLengthHelp")));
        length.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
        {
            auto const value = args.NewValue();

            if (std::isfinite(value) && value != args.OldValue())
            {
                edit([value](seq::GeneratorSettings& edited) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
            }
        });
        lengthRow.Children().Append(length);
        lengthRow.Children().Append(Text(res::GetString(showsLane ? SoundsOfKeys[rhythm] : asText ? L"BlockSoundsAfterText" : PlainSoundsOfKeys[rhythm]), secondary, 11));
        AddFormRow(form, res::GetString(L"BlockEachHitSounds"), label, lengthRow);

        controls::ToggleSwitch hold{};
        hold.IsOn(generator.BlockHold);
        hold.OnContent(winrt::box_value(winrt::hstring{}));
        hold.OffContent(winrt::box_value(winrt::hstring{}));
        hold.MinWidth(0);
        automation::AutomationProperties::SetName(hold, res::GetString(L"BlockChordsHold"));
        automation::AutomationProperties::SetHelpText(hold, res::GetString(L"BlockChordsHoldHelp"));
        controls::ToolTipService::SetToolTip(hold, winrt::box_value(res::GetString(L"BlockChordsHoldHelp")));
        RefocusIfAsked(hold, L"block:hold");
        hold.Toggled([weak, edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const toggle = sender.as<controls::ToggleSwitch>();
            auto const on = toggle.IsOn();

            if (auto s = weak.get(); s && toggle.FocusState() == xaml::FocusState::Keyboard)
            {
                s->AskToRefocus(L"block:hold");
            }

            edit([on](seq::GeneratorSettings& edited) { edited.BlockHold = on; });
        });
        AddFormRow(form, res::GetString(L"BlockChordsHold"), label, hold);

        controls::ToggleSwitch newChords{};
        newChords.IsOn(generator.BlockOnChange);
        newChords.OnContent(winrt::box_value(res::GetString(L"BlockChordsNewChordsText")));
        newChords.OffContent(winrt::box_value(res::GetString(L"BlockChordsNewChordsText")));
        newChords.MinWidth(0);
        newChords.IsEnabled(generator.BlockHits != seq::BlockRhythm::ChordChange);
        automation::AutomationProperties::SetName(newChords, res::GetString(L"BlockChordsNewChords"));
        automation::AutomationProperties::SetHelpText(newChords, res::GetString(L"BlockChordsOnChangeHelp"));
        controls::ToolTipService::SetToolTip(newChords, winrt::box_value(res::GetString(L"BlockChordsOnChangeHelp")));
        RefocusIfAsked(newChords, L"block:newchords");
        newChords.Toggled([weak, edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const toggle = sender.as<controls::ToggleSwitch>();
            auto const on = toggle.IsOn();

            if (auto s = weak.get(); s && toggle.FocusState() == xaml::FocusState::Keyboard)
            {
                s->AskToRefocus(L"block:newchords");
            }

            edit([on](seq::GeneratorSettings& edited) { edited.BlockOnChange = on; });
        });
        AddFormRow(form, res::GetString(L"BlockChordsNewChords"), label, newChords);

        content.Children().Append(form);

        if (showsLane)
        {
            content.Children().Append(Text(res::GetString(L"BlockLaneReadOnlyNote"), secondary, 11));
        }

        return MakeGeneratorCard(winrt::hstring{}, content);
    }
}
