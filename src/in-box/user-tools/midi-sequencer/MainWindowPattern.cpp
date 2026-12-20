// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"
#include "DialogParts.h"

#include "GeneratorListen.h"
#include "SequenceHumanize.h"
#include "SequencePattern.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"
#include "SequencePatternSlide.h"
#include "SequencePatternTiming.h"
#include "SequenceStrum.h"
#include "StringResources.h"
#include "VelocityValues.h"

#include <winrt/Windows.Globalization.NumberFormatting.h>

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // A velocity box shows exactly the decimal places the High-resolution values setting
        // asks for, so the box and the note details read the same.
        winrt::Windows::Globalization::NumberFormatting::DecimalFormatter VelocityFormatter(_In_ int32_t decimals)
        {
            winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter{};
            formatter.IntegerDigits(1);
            formatter.FractionDigits(decimals);
            formatter.IsGrouped(false);
            return formatter;
        }

        // The General MIDI drum map names notes 35 to 81.
        constexpr uint8_t FirstDrumName = 35;
        constexpr uint8_t LastDrumName = 81;

        // The drums a new lane gets, in the order a kit usually grows.
        constexpr std::array<uint8_t, 18> DrumOrder{ 36, 38, 42, 46, 39, 37, 49, 51, 45, 47, 50, 56, 54, 70, 44, 41, 43, 75 };

        // The ratchets offered as buttons. A file can hold 5 or 7 as well.
        constexpr std::array<uint8_t, 6> RatchetChoices{ 1, 2, 3, 4, 6, 8 };

        // Lengths offered for a lane of its own.
        constexpr std::array<uint16_t, 12> LaneLengthChoices{ 3, 4, 5, 6, 7, 8, 9, 12, 16, 24, 32, 64 };

        // About this many bars at most, so Make notes can't fill memory with a pattern that
        // takes thousands of bars to line up.
        constexpr int64_t MakeNotesMaximumBars = 64;

        struct ConditionChoice
        {
            seq::StepCondition Condition{ seq::StepCondition::Always };
            uint8_t Every{ 2 };
            uint8_t Of{ 1 };
            uint8_t FillEvery{ 4 };     // for the text of a Fill choice

            // A note step and an event step keep their condition the same way.
            template <typename Step>
            bool Matches(Step const& step) const noexcept
            {
                return step.Condition == Condition && (Condition != seq::StepCondition::Every || (step.Every == Every && step.Of == Of));
            }
        };

        template <typename Step>
        std::vector<ConditionChoice> ConditionChoices(Step const& step, uint8_t fillEvery)
        {
            std::vector<ConditionChoice> choices{
                { seq::StepCondition::Always, 2, 1 },
                { seq::StepCondition::FirstPass, 2, 1 },
                { seq::StepCondition::NotFirstPass, 2, 1 },
                { seq::StepCondition::Fill, step.Every, step.Of, fillEvery },
                { seq::StepCondition::NotFill, step.Every, step.Of, fillEvery },
            };

            for (uint8_t every = 2; every <= 4; ++every)
            {
                for (uint8_t of = 1; of <= every; ++of)
                {
                    choices.push_back({ seq::StepCondition::Every, every, of });
                }
            }

            // One from a file that isn't in the list is shown as it is.
            if (std::none_of(choices.begin(), choices.end(), [&step](ConditionChoice const& choice) { return choice.Matches(step); }))
            {
                choices.push_back({ step.Condition, step.Every, step.Of });
            }

            return choices;
        }

        std::wstring ConditionText(ConditionChoice const& choice)
        {
            switch (choice.Condition)
            {
            case seq::StepCondition::FirstPass: return std::wstring{ res::GetString(L"ConditionFirstPass") };
            case seq::StepCondition::NotFirstPass: return std::wstring{ res::GetString(L"ConditionNotFirstPass") };
            case seq::StepCondition::Fill: return std::wstring{ res::FormatString(L"ConditionFillFormat", static_cast<uint32_t>(choice.FillEvery)) };
            case seq::StepCondition::NotFill: return std::wstring{ res::FormatString(L"ConditionNotFillFormat", static_cast<uint32_t>(choice.FillEvery)) };
            case seq::StepCondition::Every: return std::wstring{ res::FormatString(L"ConditionEveryFormat", static_cast<uint32_t>(choice.Of), static_cast<uint32_t>(choice.Every)) };
            default: return std::wstring{ res::GetString(L"ConditionAlways") };
            }
        }

        bool SameSteps(std::vector<seq::PatternLane> const& a, std::vector<seq::PatternLane> const& b) noexcept
        {
            if (a.size() != b.size())
            {
                return false;
            }

            for (size_t i = 0; i < a.size(); ++i)
            {
                if (a[i].Id != b[i].Id || a[i].Name != b[i].Name || a[i].Note != b[i].Note || a[i].StepCount != b[i].StepCount ||
                    a[i].Muted != b[i].Muted || a[i].Soloed != b[i].Soloed || !seq::SameLaneTiming(a[i], b[i]) || !(a[i].Steps == b[i].Steps))
                {
                    return false;
                }
            }

            return true;
        }

        bool SamePattern(seq::PatternSettings const& a, seq::PatternSettings const& b) noexcept
        {
            return a.Mode == b.Mode && a.StepCount == b.StepCount && a.StepTicks == b.StepTicks && a.Swing == b.Swing &&
                a.LanesKeepLength == b.LanesKeepLength && a.Channel == b.Channel && a.Humanize == b.Humanize && seq::SamePatternTiming(a, b) && seq::SamePatternDynamics(a, b) &&
                seq::SamePatternSlide(a, b) && seq::SamePatternEvents(a, b) && a.LockRestores == b.LockRestores && SameSteps(a.Lanes, b.Lanes);
        }

        controls::TextBlock SmallText(winrt::hstring const& text, media::Brush const& brush)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(12);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(brush);
            return block;
        }
    }

    bool ClipEditorController::EditorShowsPattern() const noexcept
    {
        if (ClipId().empty())
        {
            return false;
        }

        auto const clip = seq::FindClip(App().m_doc, ClipId());
        return clip != nullptr && clip->Kind == seq::ClipKind::Pattern && clip->Pattern.has_value();
    }

    void ClipEditorController::InitializePatternEditor() noexcept
    {
        try
        {
            m_pattern.SetPalette(&App().m_palette);

            seq::PatternStrings strings{};
            strings.DrumLanes = res::GetString(L"PatternDrumLanes");
            strings.MelodicSteps = res::GetString(L"PatternMelodicSteps");
            strings.AddLane = res::GetString(L"PatternAddLane");
            strings.NoteRow = res::GetString(L"PatternNoteRow");
            strings.NoteRowHint = res::GetString(L"PatternNoteRowHint");
            strings.PlayedRowHint = res::GetString(L"PatternPlayedRowHint");
            strings.AccentRow = res::GetString(L"PatternAccentRow");
            strings.SlideRow = res::GetString(L"PatternSlideRow");
            strings.MuteLetter = res::GetString(L"PatternMuteLetter");
            strings.SoloLetter = res::GetString(L"PatternSoloLetter");
            strings.BadgeFirst = res::GetString(L"PatternBadgeFirst");
            strings.BadgeNotFirst = res::GetString(L"PatternBadgeNotFirst");
            strings.UndoSteps = res::GetString(L"UndoEditSteps");
            strings.UndoVelocity = res::GetString(L"UndoStepVelocity");
            strings.UndoMoveLane = res::GetString(L"UndoMovePatternLane");

            // The editor belongs to this window and only calls these while it draws.
            strings.LaneName = [this](seq::PatternLane const& lane) { return PatternLaneName(lane, seq::PatternMode::Drums); };

            strings.LaneDetail = [](seq::PatternLane const& lane, uint16_t steps)
            {
                return std::wstring{ res::FormatString(L"PatternLaneDetailFormat", seq::NoteLabel(lane.Note), static_cast<uint32_t>(steps)) };
            };

            strings.Playing = [](uint64_t pass, uint64_t step)
            {
                return std::wstring{ res::FormatString(L"PatternPlayingFormat", pass, step) };
            };

            // The push in a lane's header, a nudge as it's dragged, and a lane's own step size.
            SetPatternTimingStrings(strings);

            // Fill badges, the velocity strip and their undo names (MainWindowPatternDynamics.cpp).
            SetPatternDynamicsStrings(strings);

            // The event lanes' add row, names, values and undo names (MainWindowPatternEvents.cpp).
            SetPatternEventStrings(strings);

            m_pattern.SetStrings(std::move(strings));

            // The header's number boxes show their spin pop-up for touch only.
            midiapp::UseTouchSpinButtons(Widgets().PatternStepsBox);
            midiapp::UseTouchSpinButtons(Widgets().PatternSwingBox);

            m_updatingPatternUi = true;

            for (auto const ticks : seq::PatternStepSizes)
            {
                midiapp::AppendChoice(Widgets().PatternStepSizeCombo.Items(), res::GetString(L"PatternStepSize" + std::to_wstring(ticks)));
            }

            dialogparts::FitComboToChoices(Widgets().PatternStepSizeCombo, 96.0);

            m_updatingPatternUi = false;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the pattern editor.")
    }

    _Use_decl_annotations_
    std::wstring ClipEditorController::PatternLaneName(seq::PatternLane const& lane, seq::PatternMode mode) const
    {
        if (!lane.Name.empty())
        {
            return lane.Name;
        }

        if (mode == seq::PatternMode::Drums && lane.Note >= FirstDrumName && lane.Note <= LastDrumName)
        {
            return std::wstring{ res::GetString(L"DrumName" + std::to_wstring(lane.Note)) };
        }

        return seq::NoteLabel(lane.Note);
    }

    void ClipEditorController::UpdatePatternToolbar() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                return;
            }

            UsePatternTool(m_pattern.Tool());

            auto const& pattern = *clip->Pattern;

            m_updatingPatternUi = true;

            Widgets().PatternStepsBox.Value(pattern.StepCount);
            Widgets().PatternSwingBox.Value(pattern.Swing);

            int32_t sizeIndex{ -1 };

            for (size_t i = 0; i < std::size(seq::PatternStepSizes); ++i)
            {
                if (seq::PatternStepSizes[i] == pattern.StepTicks)
                {
                    sizeIndex = static_cast<int32_t>(i);
                }
            }

            Widgets().PatternStepSizeCombo.SelectedIndex(sizeIndex);
            Widgets().PatternKeepLengthToggle.IsChecked(pattern.LanesKeepLength);
            Widgets().PatternKeepLengthToggle.Visibility(pattern.Mode == seq::PatternMode::Melodic ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            Widgets().PatternHearToggle.IsChecked(seq::AppSettings::Current().HearPatternSteps());
            UpdateHumanizeButtons();
            UpdatePatternTimingButton();
            UpdatePatternDynamicsButtons();
            UpdatePatternSlideButton();

            m_updatingPatternUi = false;
        }
        catch (...)
        {
            m_updatingPatternUi = false;
        }
    }

    void ClipEditorController::UpdatePatternFooter() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                m_pattern.SetFooter({}, {}, {});
                return;
            }

            auto const& pattern = *clip->Pattern;

            // Where it plays.
            std::wstring left{};

            if (auto const track = EditorTrack(); track != nullptr)
            {
                // "Plays to" only goes in front of a device. A track without one says so on its own.
                left = track->Destination.Endpoint.IsEmpty() ? App().DescribeDestination(*track) :
                    std::wstring{ res::FormatString(L"PatternPlaysToFormat", App().DescribeDestination(*track)) };

                if (track->Destination.Channel < 0 && !track->Destination.Endpoint.IsEmpty())
                {
                    left += L" \u00B7 " + std::wstring{ res::FormatString(L"ChannelShortFormat", static_cast<int32_t>(pattern.Channel) + 1) };
                }
            }

            // When lanes of different lengths come back together.
            std::wstring middle{};
            std::vector<uint16_t> lengths{};

            for (auto const& lane : pattern.Lanes)
            {
                auto const length = seq::LaneStepCount(pattern, lane);

                if (!lane.Steps.empty() && std::find(lengths.begin(), lengths.end(), length) == lengths.end())
                {
                    lengths.push_back(length);
                }
            }

            if (lengths.size() > 1)
            {
                std::sort(lengths.begin(), lengths.end(), std::greater<>{});

                std::wstring list{};

                for (auto const length : lengths)
                {
                    list += list.empty() ? std::to_wstring(length) : L", " + std::to_wstring(length);
                }

                auto const cycle = seq::PatternCycleSteps(pattern, false, 1000000);
                auto const& meter = App().m_doc.Meter.empty() ? seq::MeterChange{} : App().m_doc.Meter.front();
                auto const bars = static_cast<double>(cycle) * static_cast<double>(pattern.StepTicks) / static_cast<double>(seq::TicksPerBar(meter));

                middle = std::wstring{ res::FormatString(L"PatternLineUpFormat", list, static_cast<uint64_t>(cycle), std::format(L"{:g}", std::round(bars * 10.0) / 10.0)) };
            }

            // The seed matters only when a step has a chance or a condition, on a note or event lane.
            std::wstring right{};

            auto const random = std::any_of(pattern.Lanes.begin(), pattern.Lanes.end(), [](seq::PatternLane const& lane)
            {
                return std::any_of(lane.Steps.begin(), lane.Steps.end(), [](seq::PatternStep const& step)
                {
                    return step.Chance < 100 || step.Condition != seq::StepCondition::Always;
                });
            }) || std::any_of(pattern.EventLanes.begin(), pattern.EventLanes.end(), [](seq::PatternEventLane const& lane)
            {
                return std::any_of(lane.Steps.begin(), lane.Steps.end(), [](seq::PatternEventStep const& step)
                {
                    return step.Chance < 100 || step.Condition != seq::StepCondition::Always;
                });
            });

            if (random)
            {
                right = std::wstring{ res::FormatString(L"PatternSeedFormat", std::format(L"{:04X}", clip->Seed)) };
            }

            m_pattern.SetFooter(std::move(left), std::move(middle), std::move(right));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to describe the pattern.")
    }

    // ---------------------------------------------------------------- the step inspector

    void ClipEditorController::UpdatePatternInspector() noexcept
    {
        try
        {
            m_patternPlayedText = nullptr;
            auto const body = Widgets().NoteInspectorBody;
            body.Children().Clear();

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                return;
            }

            auto const& pattern = *clip->Pattern;
            auto const secondary = App().BrushFor(App().m_palette.Text3);

            // A step of an event lane has its own settings (UpdatePatternEventInspector).
            if (m_pattern.HasEventSelection())
            {
                UpdatePatternEventInspector(pattern);
                return;
            }

            if (!m_pattern.HasSelection())
            {
                Widgets().NoteInspectorTitle.Text(res::GetString(L"PatternNoStep"));
                body.Children().Append(SmallText(res::GetString(L"PatternNoStepHint"), secondary));
                return;
            }

            auto const laneIndex = m_pattern.SelectedLane();
            auto const index = m_pattern.SelectedStep();
            auto const& lane = pattern.Lanes[laneIndex];
            auto const step = seq::FindStep(lane, index);
            auto const melodic = pattern.Mode == seq::PatternMode::Melodic;

            // "Step 7, Closed hi-hat", or the note of a melodic step.
            std::wstring const what = melodic ? (step != nullptr ? seq::NoteLabel(step->Note) : std::wstring{}) : PatternLaneName(lane, pattern.Mode);
            auto const number = static_cast<uint32_t>(index) + 1;
            Widgets().NoteInspectorTitle.Text(what.empty() ? res::FormatString(L"PatternStepOnlyFormat", number) : res::FormatString(L"PatternStepTitleFormat", number, what));

            auto const note = melodic ? m_pattern.NextNote() : lane.Note;

            // An edit rebuilds this panel, so it runs after the control's event rather than inside it.
            auto const later = DeferClipEditorAction();

            // The step this was built for: a box that lets go of its value as another step or clip
            // is picked changes this one, not the one picked.
            auto const stepEdit = [later, clipId = ClipId(), laneIndex, index](std::wstring name, std::function<void(seq::PatternStep&)> change)
            {
                later([name, change, clipId, laneIndex, index](ClipEditorController& window) { window.EditStep(clipId, laneIndex, index, name, change); });
            };

            auto const section = [&body](xaml::UIElement const& element, double top = 10)
            {
                if (auto const framework = element.try_as<xaml::FrameworkElement>())
                {
                    framework.Margin(xaml::Thickness{ 0, top, 0, 0 });
                }

                body.Children().Append(element);
            };

            // On or off.
            controls::ToggleSwitch plays{};
            plays.Header(winrt::box_value(res::GetString(L"PatternStepPlays")));
            plays.IsOn(step != nullptr);
            plays.Toggled([later, laneIndex, index, note](foundation::IInspectable const& sender, auto&&)
            {
                auto const on = sender.as<controls::ToggleSwitch>().IsOn();

                later([laneIndex, index, note, on](ClipEditorController& window)
                {
                    window.EditPattern(std::wstring{ res::GetString(L"UndoEditSteps") }, [=](seq::PatternSettings& edited)
                    {
                        if (laneIndex < edited.Lanes.size())
                        {
                            seq::SetStepOn(edited.Lanes[laneIndex], index, on, note);
                        }
                    });
                });
            });
            section(plays, 0);

            if (step == nullptr)
            {
                return;
            }

            if (melodic && clip->FollowKey)
            {
                m_patternPlayedText = SmallText({}, secondary);
                section(m_patternPlayedText, 2);
                UpdatePatternPlayedText();
            }

            // A number box that changes the selected step when it's committed.
            auto const numberBox = [&](winrt::hstring const& header, double minimum, double maximum, double value, double smallChange, std::function<void(seq::PatternStep&, double)> apply)
            {
                controls::NumberBox box{};
                box.Header(winrt::box_value(header));
                box.Minimum(minimum);
                box.Maximum(maximum);
                box.SmallChange(smallChange);
                box.LargeChange(smallChange * 10);
                box.Value(value);
                midiapp::UseTouchSpinButtons(box);
                box.ValueChanged([stepEdit, header, apply](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    auto const newValue = args.NewValue();

                    if (!std::isfinite(newValue) || newValue == args.OldValue())
                    {
                        return;
                    }

                    stepEdit(std::wstring{ header }, [apply, newValue](seq::PatternStep& edited) { apply(edited, newValue); });
                });

                section(box);
                return box;
            };

            // Velocity, in the unit the High-resolution values setting shows it in. Only what's
            // typed is converted, so a velocity that's only shown keeps its count.
            auto const format = midiapp::valuedisplay::Format();
            auto const unit = seq::VelocityBoxFor(format);
            auto const velocityHeader = format.Scale == midiapp::ValueDisplayScale::Raw ? L"PatternVelocity16"
                : format.Scale == midiapp::ValueDisplayScale::SevenBit ? L"PatternVelocity7" : L"PatternVelocityPercent";
            auto const velocity = numberBox(res::GetString(velocityHeader), unit.Minimum, unit.Maximum,
                seq::ShownVelocity(step->Velocity, format), unit.SmallChange, [format](seq::PatternStep& edited, double value)
                {
                    edited.Velocity = seq::VelocityFromShown(value, format);
                });
            velocity.NumberFormatter(VelocityFormatter(unit.Decimals));

            // Normal, accent or ghost (MainWindowPatternDynamics.cpp).
            AddStepDynamicsSettings(*step, section, stepEdit);

            // Chance.
            numberBox(res::GetString(L"PatternChance"), 0, 100, step->Chance, 5, [](seq::PatternStep& edited, double value)
            {
                edited.Chance = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L));
            });

            if (step->Chance == 100 || step->Chance == 0)
            {
                section(SmallText(res::GetString(step->Chance == 100 ? L"PatternChanceAlways" : L"PatternChanceNever"), secondary), 2);
            }

            // Ratchet: a row of counts, then how the repeats change.
            section(SmallText(res::GetString(L"PatternRatchet"), App().BrushFor(App().m_palette.Text2)));

            controls::StackPanel ratchets{};
            ratchets.Orientation(controls::Orientation::Horizontal);
            ratchets.Spacing(4);

            for (auto const count : RatchetChoices)
            {
                primitives::ToggleButton button{};
                button.Content(winrt::box_value(winrt::hstring{ std::to_wstring(count) }));
                button.IsChecked(step->Ratchet == count);
                button.MinWidth(28);
                button.Padding(xaml::Thickness{ 6, 3, 6, 3 });
                automation::AutomationProperties::SetName(button, res::FormatString(L"PatternRatchetCountFormat", static_cast<uint32_t>(count)));
                button.Click([stepEdit, count](auto&&, auto&&)
                {
                    stepEdit(std::wstring{ res::GetString(L"PatternRatchet") }, [count](seq::PatternStep& edited) { edited.Ratchet = count; });
                });

                ratchets.Children().Append(button);
            }

            section(ratchets, 4);

            controls::ComboBox shape{};
            automation::AutomationProperties::SetName(shape, res::GetString(L"PatternShapeName"));
            shape.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            midiapp::AppendChoice(shape.Items(), res::GetString(L"PatternShapeEven"));
            midiapp::AppendChoice(shape.Items(), res::GetString(L"PatternShapeSofter"));
            midiapp::AppendChoice(shape.Items(), res::GetString(L"PatternShapeLouder"));
            shape.SelectedIndex(static_cast<int32_t>(step->Shape));
            shape.IsEnabled(step->Ratchet > 1);
            shape.SelectionChanged([stepEdit](foundation::IInspectable const& sender, auto&&)
            {
                auto const selected = sender.as<controls::ComboBox>().SelectedIndex();

                if (selected >= 0)
                {
                    stepEdit(std::wstring{ res::GetString(L"PatternShapeName") }, [selected](seq::PatternStep& edited)
                    {
                        edited.Shape = static_cast<seq::RatchetShape>(selected);
                    });
                }
            });
            section(shape, 6);

            // When the repeats play, and a flam or a drag (MainWindowPatternTiming.cpp).
            AddStepTimingSettings(*step, section, stepEdit);

            // When it plays.
            auto const choices = ConditionChoices(*step, pattern.FillEvery);

            controls::ComboBox condition{};
            condition.Header(winrt::box_value(res::GetString(L"PatternCondition")));
            condition.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (size_t i = 0; i < choices.size(); ++i)
            {
                midiapp::AppendChoice(condition.Items(), winrt::hstring{ ConditionText(choices[i]) });

                if (choices[i].Matches(*step))
                {
                    condition.SelectedIndex(static_cast<int32_t>(i));
                }
            }

            condition.SelectionChanged([stepEdit, choices](foundation::IInspectable const& sender, auto&&)
            {
                auto const selected = sender.as<controls::ComboBox>().SelectedIndex();

                if (selected < 0 || static_cast<size_t>(selected) >= choices.size())
                {
                    return;
                }

                auto const choice = choices[static_cast<size_t>(selected)];
                stepEdit(std::wstring{ res::GetString(L"PatternCondition") }, [choice](seq::PatternStep& edited)
                {
                    edited.Condition = choice.Condition;
                    edited.Every = choice.Every;
                    edited.Of = choice.Of;
                });
            });
            section(condition);

            // Nudge and length.
            auto const reach = static_cast<double>(seq::LaneStepTicks(pattern, lane) / 2);

            auto nudge = numberBox(res::GetString(L"PatternNudge"), -reach, reach, step->Nudge, 10, [](seq::PatternStep& edited, double value)
            {
                edited.Nudge = static_cast<int16_t>(std::clamp(std::lround(value), -32768L, 32767L));
            });

            automation::AutomationProperties::SetHelpText(nudge, res::GetString(L"PatternNudgeHelp"));
            controls::ToolTipService::SetToolTip(nudge, winrt::box_value(res::GetString(L"PatternNudgeHelp")));

            numberBox(res::GetString(L"PatternLength"), 1, seq::MaximumStepLength, step->Length, 10, [](seq::PatternStep& edited, double value)
            {
                edited.Length = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, static_cast<long>(seq::MaximumStepLength)));
            });

            // A melodic step's note, accent and slide. The grid has them too, but not for a keyboard.
            if (melodic)
            {
                // The note field every note number uses (comp 11).
                auto const noteHeader = res::GetString(L"PatternNote");

                section(MakeNoteField(NoteFieldSpec{
                    .Label = noteHeader,
                    .Header = true,
                    .Value = step->Note,
                    .Width = 170,
                    .Changed = [stepEdit, noteHeader](uint8_t value)
                    {
                        stepEdit(std::wstring{ noteHeader }, [value](seq::PatternStep& edited) { edited.Note = value; });
                    } }));

                // The accent is in Level, above.
                controls::CheckBox slide{};
                slide.Content(winrt::box_value(res::GetString(L"PatternSlide")));
                slide.IsChecked(step->Slide);
                slide.Click([stepEdit](foundation::IInspectable const& sender, auto&&)
                {
                    auto const on = sender.as<controls::CheckBox>().IsChecked().GetBoolean();
                    stepEdit(std::wstring{ res::GetString(L"UndoEditSteps") }, [on](seq::PatternStep& edited) { edited.Slide = on; });
                });

                section(slide, 10);
            }

            // Controller values for this step only.
            AddStepLockSettings(pattern, *step, section, stepEdit);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the selected step.")
    }

    // The selected step of an event lane: on or off, its value in the target's own units, its chance,
    // when it plays and its nudge. There's no velocity, ratchet or length: it sends once.
    _Use_decl_annotations_
    void ClipEditorController::UpdatePatternEventInspector(seq::PatternSettings const& pattern) noexcept
    {
        try
        {
            auto const body = Widgets().NoteInspectorBody;
            auto const laneIndex = m_pattern.SelectedEventLane();
            auto const index = m_pattern.SelectedEventStep();

            if (laneIndex >= pattern.EventLanes.size())
            {
                return;
            }

            auto const& lane = pattern.EventLanes[laneIndex];
            auto const step = seq::FindEventStep(lane, index);
            auto const secondary = App().BrushFor(App().m_palette.Text3);

            auto const number = static_cast<uint32_t>(index) + 1;
            Widgets().NoteInspectorTitle.Text(res::FormatString(L"PatternStepTitleFormat", number, EventLaneName(lane)));

            // An edit rebuilds this panel, so it runs after the control's event rather than inside it.
            auto const later = DeferClipEditorAction();

            // The step this was built for, found again by its lane's id.
            auto const stepEdit = [later, clipId = ClipId(), laneId = lane.Id, index](std::wstring name, std::function<void(seq::PatternEventStep&)> change)
            {
                later([name, change, clipId, laneId, index](ClipEditorController& window) { window.EditEventStep(clipId, laneId, index, name, change); });
            };

            auto const section = [&body](xaml::UIElement const& element, double top = 10)
            {
                if (auto const framework = element.try_as<xaml::FrameworkElement>())
                {
                    framework.Margin(xaml::Thickness{ 0, top, 0, 0 });
                }

                body.Children().Append(element);
            };

            // On or off.
            controls::ToggleSwitch plays{};
            plays.Header(winrt::box_value(res::GetString(L"PatternStepPlays")));
            plays.IsOn(step != nullptr);
            plays.Toggled([later, laneId = lane.Id, index, target = lane.Target](foundation::IInspectable const& sender, auto&&)
            {
                auto const on = sender.as<controls::ToggleSwitch>().IsOn();

                later([laneId, index, target, on](ClipEditorController& window)
                {
                    window.EditEventLane(laneId, std::wstring{ res::GetString(L"UndoEditEventSteps") }, [=](seq::PatternSettings& edited, size_t at)
                    {
                        seq::SetEventStepOn(edited.EventLanes[at], index, on, seq::DefaultEventValue(target));
                        return true;
                    });
                });
            });
            section(plays, 0);

            if (step == nullptr)
            {
                return;
            }

            // A number box that changes the selected step when it's committed.
            auto const numberBox = [&](winrt::hstring const& header, double minimum, double maximum, double value, double smallChange, std::function<void(seq::PatternEventStep&, double)> apply)
            {
                controls::NumberBox box{};
                box.Header(winrt::box_value(header));
                box.Minimum(minimum);
                box.Maximum(maximum);
                box.SmallChange(smallChange);
                box.LargeChange(smallChange * 10);
                box.Value(value);
                midiapp::UseTouchSpinButtons(box);
                box.ValueChanged([stepEdit, header, apply](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    auto const newValue = args.NewValue();

                    if (!std::isfinite(newValue) || newValue == args.OldValue())
                    {
                        return;
                    }

                    stepEdit(std::wstring{ header }, [apply, newValue](seq::PatternEventStep& edited) { apply(edited, newValue); });
                });

                section(box);
                return box;
            };

            // The value, in percent, plus or minus from the center for pitch bend, or the program
            // counted from 1: the way automation lanes show it.
            auto const target = lane.Target;
            double minimum{};
            double maximum{};

            switch (target)
            {
            case seq::LaneTarget::Program:
                minimum = 1;
                maximum = 128;
                break;

            case seq::LaneTarget::PitchBend:
                minimum = -100;
                maximum = 100;
                break;

            default:
                minimum = 0;
                maximum = 100;
                break;
            }

            auto const units = seq::LaneValueToUnits(target, step->Value);
            auto const header = res::GetString(
                target == seq::LaneTarget::Program ? L"LaneValuePromptProgram" :
                target == seq::LaneTarget::PitchBend ? L"LaneValuePromptBend" : L"LaneValuePromptPercent");

            numberBox(header, minimum, maximum, target == seq::LaneTarget::Program ? std::round(units) : std::round(units * 10.0) / 10.0, 1, [target](seq::PatternEventStep& edited, double typed)
            {
                if (auto const value = seq::UnitsToLaneValue(target, typed); value.has_value())
                {
                    edited.Value = *value;
                }
            });

            // Chance.
            numberBox(res::GetString(L"PatternChance"), 0, 100, step->Chance, 5, [](seq::PatternEventStep& edited, double value)
            {
                edited.Chance = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L));
            });

            if (step->Chance == 100 || step->Chance == 0)
            {
                section(SmallText(res::GetString(step->Chance == 100 ? L"PatternChanceAlways" : L"PatternChanceNever"), secondary), 2);
            }

            // When it plays.
            auto const choices = ConditionChoices(*step, pattern.FillEvery);

            controls::ComboBox condition{};
            condition.Header(winrt::box_value(res::GetString(L"PatternCondition")));
            condition.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (size_t i = 0; i < choices.size(); ++i)
            {
                midiapp::AppendChoice(condition.Items(), winrt::hstring{ ConditionText(choices[i]) });

                if (choices[i].Matches(*step))
                {
                    condition.SelectedIndex(static_cast<int32_t>(i));
                }
            }

            condition.SelectionChanged([stepEdit, choices](foundation::IInspectable const& sender, auto&&)
            {
                auto const selected = sender.as<controls::ComboBox>().SelectedIndex();

                if (selected < 0 || static_cast<size_t>(selected) >= choices.size())
                {
                    return;
                }

                auto const choice = choices[static_cast<size_t>(selected)];
                stepEdit(std::wstring{ res::GetString(L"PatternCondition") }, [choice](seq::PatternEventStep& edited)
                {
                    edited.Condition = choice.Condition;
                    edited.Every = choice.Every;
                    edited.Of = choice.Of;
                });
            });
            section(condition);

            // Nudge, at most half a step either way.
            auto const reach = static_cast<double>(seq::LaneStepTicks(pattern, lane) / 2);

            auto nudge = numberBox(res::GetString(L"PatternNudge"), -reach, reach, step->Nudge, 10, [](seq::PatternEventStep& edited, double value)
            {
                edited.Nudge = static_cast<int16_t>(std::clamp(std::lround(value), -32768L, 32767L));
            });

            automation::AutomationProperties::SetHelpText(nudge, res::GetString(L"PatternNudgeHelp"));
            controls::ToolTipService::SetToolTip(nudge, winrt::box_value(res::GetString(L"PatternNudgeHelp")));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the selected event step.")
    }

    // ---------------------------------------------------------------- edits

    _Use_decl_annotations_
    seq::CommandResult MainWindow::ApplyPatternEdit(std::optional<seq::PatternEdit> edit, std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            auto clipId = m_editorClipId;
            if (context)
            {
                auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                    { .Document = context->Document, .Version = context->DocumentVersion });
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
                if (!context->Editor) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                if (context->Editor->Document != context->Document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }

                clipId = context->Editor->ClipId;
                auto const target = seq::FindClip(m_doc, clipId);
                if (!target || target->Kind != seq::ClipKind::Pattern || !target->Pattern ||
                    (!context->Editor->TrackId.empty() && !seq::FindTrack(m_doc, context->Editor->TrackId)))
                {
                    return seq::CommandStale(seq::StaleReason::ObjectGone);
                }
                if (context->Editor->Placement != seq::NoPlacementId)
                {
                    auto const placed = seq::ResolvePlacement(m_doc, m_document.Id(),
                        { context->Document, context->Editor->Placement }, context->Editor->TrackId);
                    if (!placed.Resolved()) { return seq::CommandStale(placed.Problem); }
                    auto const track = seq::FindTrack(m_doc, placed.Where.TrackId);
                    if (track->Timeline[placed.Where.Index].ClipId != clipId) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                }
            }
            auto const clip = seq::FindClip(m_doc, clipId);

            if (!edit.has_value() || clip == nullptr || !clip->Pattern.has_value())
            {
                if (clipId == m_editorClipId) { InvalidateEditor(); }
                return seq::CommandDone();
            }

            auto after = std::move(edit->After);
            seq::NormalizePattern(after);

            if (SamePattern(*clip->Pattern, after))
            {
                if (clipId == m_editorClipId) { InvalidateEditor(); }
                return seq::CommandDone();
            }

            // An edit that makes two event lanes send the same message from one track, after the
            // track's destination has set the channel, is refused whole. One that was already that
            // way never stops an unrelated edit.
            if (auto const duplicate = seq::FindNewEventCollision(m_doc, clipId, *clip->Pattern, after); duplicate.has_value())
            {
                seq::AutomationLane target{};
                target.Target = duplicate->Target;
                target.Number = duplicate->Number;
                target.Channel = duplicate->Channel;
                auto const label = LaneName(target, seq::FindTrack(m_doc, duplicate->TrackId));

                ShowMessage(duplicate->TrackName.empty()
                    ? res::FormatString(L"PatternEventDuplicateFormat", label, duplicate->Channel + 1)
                    : res::FormatString(L"PatternEventDuplicateOnTrackFormat", label, duplicate->Channel + 1, duplicate->TrackName));
                return seq::CommandFailed(seq::PatternEventDuplicateMessageKey, L"The pattern edit would make two event lanes send the same message.");
            }
            if (m_readOnly)
            {
                ShowMessage(res::GetString(L"ReadOnlyEdit"));
            }

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPatternChange(clipId, *clip->Pattern, std::move(after)));

            auto const name = edit->Name.empty() ? std::wstring{ res::GetString(L"UndoEditSteps") } : edit->Name;
            m_undo.ApplyAndCommit(m_doc, name, std::move(changes));
            if (ShowRefusedEdit())
            {
                return seq::CommandFailed(seq::PlacementIdsFailedMessageKey, L"The pattern edit was refused.");
            }

            DocumentChanged();
            if (clipId == m_editorClipId) { RefreshEditor(); }
            return seq::CommandDone(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the pattern.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Applying the pattern edit threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::EditPattern(std::wstring const& name, std::function<void(seq::PatternSettings&)> const& edit,
        std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto const stale = seq::CheckPreconditions(m_doc, m_document.Id(), m_version,
                    { .Document = context->Document, .Version = context->DocumentVersion });
                if (stale != seq::StaleReason::None) { return seq::CommandStale(stale); }
                if (!context->Editor) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                if (context->Editor->Document != context->Document) { return seq::CommandStale(seq::StaleReason::DocumentChanged); }
            }
            auto const clip = seq::FindClip(m_doc, context ? context->Editor->ClipId : m_editorClipId);

            if (clip == nullptr || clip->Kind != seq::ClipKind::Pattern || !clip->Pattern.has_value())
            {
                return context ? seq::CommandStale(seq::StaleReason::ObjectGone) : seq::CommandDone();
            }

            seq::PatternEdit change{};
            change.Name = name;
            change.After = *clip->Pattern;
            edit(change.After);

            return ApplyPatternEdit(std::move(change), std::move(context));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the pattern.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Preparing the pattern edit threw.");
    }

    _Use_decl_annotations_
    std::vector<seq::PatternEventCollision> MainWindow::TakeNewEventCollisions(bool opened) noexcept
    {
        try
        {
            auto now = seq::FindEventCollisions(m_doc);
            std::vector<seq::PatternEventCollision> fresh{};

            for (auto const& collision : now)
            {
                if (opened || std::find(m_eventCollisions.begin(), m_eventCollisions.end(), collision) == m_eventCollisions.end())
                {
                    fresh.push_back(collision);
                }
            }

            m_eventCollisions = std::move(now);
            return fresh;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check the pattern event lanes for collisions.")
        return {};
    }

    _Use_decl_annotations_
    void MainWindow::ShowEventCollisions(std::vector<seq::PatternEventCollision> const& collisions) noexcept
    {
        try
        {
            if (collisions.empty())
            {
                return;
            }

            auto const describe = [this](seq::PatternEventCollision const& collision)
            {
                seq::AutomationLane target{};
                target.Target = collision.Target;
                target.Number = collision.Number;
                target.Channel = collision.Channel;
                auto const label = LaneName(target, seq::FindTrack(m_doc, collision.TrackId));

                auto const clip = seq::FindClip(m_doc, collision.ClipId);
                std::wstring const clipName = clip != nullptr && !clip->Name.empty() ? clip->Name : std::wstring{ res::GetString(L"PatternEventCollisionUnnamedClip") };

                return collision.TrackName.empty()
                    ? std::wstring{ res::FormatString(collision.WithAutomation ? L"PatternEventCollisionAutomationFormat" : L"PatternEventCollisionFormat", clipName, label, collision.Channel + 1) }
                    : std::wstring{ res::FormatString(collision.WithAutomation ? L"PatternEventCollisionAutomationOnTrackFormat" : L"PatternEventCollisionOnTrackFormat", clipName, collision.TrackName, label, collision.Channel + 1) };
            };

            auto text = describe(collisions.front());

            if (collisions.size() > 1)
            {
                text = std::wstring{ res::FormatString(L"PatternEventCollisionMoreFormat", text, collisions.size() - 1) };
            }

            MIDIAPP_LOG_WARNING(text.c_str());
            ShowMessage(winrt::hstring{ text });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the pattern event lane collisions.")
    }

    _Use_decl_annotations_
    void ClipEditorController::EditSelectedStep(std::wstring const& name, std::function<void(seq::PatternStep&)> const& edit) noexcept
    {
        if (!m_pattern.HasSelection())
        {
            return;
        }

        EditStep(ClipId(), m_pattern.SelectedLane(), m_pattern.SelectedStep(), name, edit);
    }

    _Use_decl_annotations_
    void ClipEditorController::EditStep(std::wstring const& clipId, size_t lane, uint16_t index, std::wstring const& name, std::function<void(seq::PatternStep&)> const& edit) noexcept
    {
        // Only in the clip it was meant for.
        if (ClipId() != clipId)
        {
            return;
        }

        EditPattern(name, [&](seq::PatternSettings& pattern)
        {
            if (lane < pattern.Lanes.size())
            {
                if (auto const step = seq::FindStep(pattern.Lanes[lane], index); step != nullptr)
                {
                    edit(*step);

                    if (pattern.Mode == seq::PatternMode::Melodic)
                    {
                        m_pattern.SetNextNote(step->Note);
                    }
                }
            }
        });
    }

    void ClipEditorController::AddPatternLane() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->Lanes.size() >= seq::MaximumPatternLanes)
            {
                return;
            }

            auto const& lanes = clip->Pattern->Lanes;
            uint8_t note{ 60 };

            // The next drum a kit usually adds, or the note above the highest lane.
            auto const unused = std::find_if(DrumOrder.begin(), DrumOrder.end(), [&lanes](uint8_t candidate)
            {
                return std::none_of(lanes.begin(), lanes.end(), [candidate](seq::PatternLane const& lane) { return lane.Note == candidate; });
            });

            if (unused != DrumOrder.end())
            {
                note = *unused;
            }
            else if (!lanes.empty())
            {
                auto const highest = std::max_element(lanes.begin(), lanes.end(), [](seq::PatternLane const& a, seq::PatternLane const& b) { return a.Note < b.Note; });
                note = static_cast<uint8_t>(std::min(127, highest->Note + 1));
            }

            EditPattern(std::wstring{ res::GetString(L"UndoAddPatternLane") }, [note](seq::PatternSettings& pattern)
            {
                pattern.Lanes.push_back(seq::MakePatternLane(note, pattern.StepCount));
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a lane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ShowPatternLaneMenu(size_t laneIndex, xaml::UIElement const& anchor, foundation::Point point)
    {
        auto const clip = seq::FindClip(App().m_doc, ClipId());

        if (clip == nullptr || !clip->Pattern.has_value() || laneIndex >= clip->Pattern->Lanes.size())
        {
            return;
        }

        auto const& pattern = *clip->Pattern;
        auto const& lane = pattern.Lanes[laneIndex];
        auto const laneId = lane.Id;
        auto const count = pattern.Lanes.size();

        controls::MenuFlyout menu{};
        auto weak = WeakEditor();
        auto const interaction = std::make_shared<seq::ClipEditorInteraction>(App().m_version);
        auto const checkTarget = CheckClipEditorDialog(false, interaction);

        // Lanes are found again by id: the menu can outlive an undo that moves them.
        auto const edit = [weak, laneId, checkTarget, interaction](wchar_t const* undoKey, std::function<void(seq::PatternSettings&, size_t)> change, bool keepOpen = false)
        {
            if (auto strong = weak.get(); strong && checkTarget())
            {
                auto const result = strong->EditPattern(std::wstring{ res::GetString(undoKey) }, [&](seq::PatternSettings& edited)
                {
                    auto const found = std::find_if(edited.Lanes.begin(), edited.Lanes.end(), [&laneId](seq::PatternLane const& candidate) { return candidate.Id == laneId; });

                    if (found != edited.Lanes.end())
                    {
                        change(edited, static_cast<size_t>(std::distance(edited.Lanes.begin(), found)));
                    }
                });
                if (keepOpen) { interaction->AfterEdit(result.IsDone() && !result.StepName.empty(), strong->App().m_version); }
            }
        };

        auto const add = [&menu, &checkTarget](winrt::hstring const& text, wchar_t const* glyph, std::function<void()> action, bool enabled = true)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);
            item.IsEnabled(enabled);

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action, checkTarget](auto&&, auto&&) { if (checkTarget()) { action(); } });
            menu.Items().Append(item);
        };

        auto const currentName = PatternLaneName(lane, pattern.Mode);

        add(res::GetString(L"MenuRenamePatternLane"), L"\uE8AC", [weak, edit, currentName]()
        {
            if (auto strong = weak.get())
            {
                strong->App().ShowTextPrompt(res::GetString(L"PromptPatternLaneName"), winrt::hstring{ currentName }, [edit](std::wstring const& text)
                {
                    edit(L"UndoPatternLane", [text](seq::PatternSettings& edited, size_t index) { edited.Lanes[index].Name = text.substr(0, 200); });
                });
            }
        });

        auto const currentNote = lane.Note;
        auto const drumLane = pattern.Mode == seq::PatternMode::Drums;

        // The note field every note number uses (comp 11), in a flyout where the menu was.
        add(res::GetString(L"MenuPatternLaneNote"), L"\uE8D6", [weak, edit, currentNote, drumLane, currentName, point, checkTarget]()
        {
            if (auto strong = weak.get())
            {
                // Once the menu has closed.
                strong->EditorQueue().TryEnqueue([weak, edit, currentNote, drumLane, currentName, point, checkTarget]()
                {
                    try
                    {
                        auto again = weak.get();

                        if (!again || !checkTarget())
                        {
                            return;
                        }

                        auto const field = again->MakeNoteField(NoteFieldSpec{
                            .Label = res::FormatString(L"PatternLaneNoteTitleFormat", currentName),
                            .Header = true,
                            .Value = currentNote,
                            .Drums = drumLane,
                            .Width = 220,
                            .FocusFirst = true,
                            .Changed = [edit](uint8_t value)
                            {
                                edit(L"UndoPatternLane", [value](seq::PatternSettings& edited, size_t index) { edited.Lanes[index].Note = value; }, true);
                            } });

                        controls::Flyout flyout{};
                        flyout.Content(field);

                        primitives::FlyoutShowOptions options{};
                        options.Position(point);
                        flyout.ShowAt(again->m_editorCanvas, options);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to show the lane's note.")
                });
            }
        });

        // Push or pull, swing and step size for this lane (MainWindowPatternTiming.cpp).
        add(res::GetString(L"MenuPatternLaneTiming"), L"\uE823", [weak, laneIndex, point, checkTarget]()
        {
            if (auto strong = weak.get())
            {
                // Once the menu has closed.
                strong->EditorQueue().TryEnqueue([weak, laneIndex, point, checkTarget]()
                {
                    if (auto again = weak.get(); again && checkTarget())
                    {
                        again->ShowLaneTimingFlyout(laneIndex, point);
                    }
                });
            }
        });

        // Shift, reverse, random fill, clear, copy and paste (MainWindowPatternDynamics.cpp).
        AddLaneEditingItems(menu, laneIndex);

        if (pattern.Mode == seq::PatternMode::Drums)
        {
            // A length of its own. Picking one turns on lanes keeping their own length.
            controls::MenuFlyoutSubItem steps{};
            steps.Text(res::GetString(L"MenuPatternLaneSteps"));

            auto const laneSteps = seq::LaneStepCount(pattern, lane);

            for (auto const length : LaneLengthChoices)
            {
                controls::RadioMenuFlyoutItem item{};
                item.Text(res::FormatString(L"MenuPatternLaneStepsFormat", static_cast<uint32_t>(length)));
                item.GroupName(L"PatternLaneSteps");
                item.IsChecked(laneSteps == length);
                item.Click([edit, length](auto&&, auto&&)
                {
                    edit(L"UndoPatternLane", [length](seq::PatternSettings& edited, size_t index)
                    {
                        edited.Lanes[index].StepCount = length;
                        edited.LanesKeepLength = true;
                    });
                });

                steps.Items().Append(item);
            }

            menu.Items().Append(steps);
            menu.Items().Append(controls::MenuFlyoutSeparator{});

            add(res::GetString(L"MenuMovePatternLaneUp"), L"\uE70E", [edit]()
            {
                edit(L"UndoPatternLane", [](seq::PatternSettings& edited, size_t index) { if (index > 0) { std::swap(edited.Lanes[index], edited.Lanes[index - 1]); } });
            }, laneIndex > 0);

            add(res::GetString(L"MenuMovePatternLaneDown"), L"\uE70D", [edit]()
            {
                edit(L"UndoPatternLane", [](seq::PatternSettings& edited, size_t index) { if (index + 1 < edited.Lanes.size()) { std::swap(edited.Lanes[index], edited.Lanes[index + 1]); } });
            }, laneIndex + 1 < count);

            menu.Items().Append(controls::MenuFlyoutSeparator{});

            add(res::GetString(L"MenuDeletePatternLane"), L"\uE74D", [weak, edit]()
            {
                if (auto strong = weak.get())
                {
                    strong->m_pattern.ClearSelection();
                }

                edit(L"UndoDeletePatternLane", [](seq::PatternSettings& edited, size_t index)
                {
                    edited.Lanes.erase(edited.Lanes.begin() + static_cast<ptrdiff_t>(index));
                });
            }, count > 1);
        }

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    void ClipEditorController::VaryPattern() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr)
            {
                return;
            }

            auto varied = *clip;

            do
            {
                varied.Seed = seq::MakeSeed();
                varied.SeedWords.clear();
            } while (varied.Seed == clip->Seed);

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipSettingsChange(*clip, varied));

            App().m_undo.ApplyAndCommit(App().m_doc, std::wstring{ res::GetString(clip->Generator.has_value() ? L"UndoNewSeed" : L"UndoVary") }, std::move(changes));
            if (App().ShowRefusedEdit())
            {
                return;
            }

            App().DocumentChanged();
            RefreshEditor();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to vary the pattern.")
    }

    void ClipEditorController::MakeNotesFromPattern() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || (!clip->Pattern.has_value() && !clip->Generator.has_value()))
            {
                return;
            }

            // What an arpeggiator or a Strum plays depends on where it plays, so they have their own.
            if (seq::PlaysAlong(*clip))
            {
                MakeNotesFromArpeggiator();
                return;
            }

            auto const trackId = TrackId();
            auto const patternId = clip->Id;
            auto const patternLength = clip->Length;

            // A generator that changes each pass gives its first four passes, like comp 4. One that
            // keeps listening hears its source side by side, as if both started together.
            auto const& meter = App().m_doc.Meter.empty() ? seq::MeterChange{} : App().m_doc.Meter.front();
            auto const ceiling = seq::TicksPerBar(meter) * MakeNotesMaximumBars;
            seq::ListenContext const listen{ &App().m_doc, nullptr };

            // Humanize goes by the tempo and the beats where the clip first plays.
            int64_t firstPlays{ 0 };

            if (auto const track = seq::FindTrack(App().m_doc, trackId); track != nullptr)
            {
                auto const placed = std::find_if(track->Timeline.begin(), track->Timeline.end(), [&patternId](seq::Placement const& p) { return p.ClipId == patternId; });
                firstPlays = placed != track->Timeline.end() ? placed->Tick : 0;
            }

            std::function<int64_t(int64_t)> const songTick = [firstPlays](int64_t tick) { return firstPlays + tick; };
            seq::HumanizeContext const humanize{ &App().m_doc, &songTick, nullptr };
            auto notes = clip->Generator.has_value() ? seq::MakeNotesFromGenerator(*clip, 4, ceiling, &listen, &humanize) : seq::MakeNotesFromPattern(*clip, ceiling, &humanize);
            auto const notesId = notes.Id;

            auto const before = App().TracksBeforeEdit();

            seq::ChangeList changes{};
            changes.push_back(seq::MakeClipPresenceChange(notes, true));
            App().m_doc.Clips.push_back(std::move(notes));

            // This track plays the notes clip wherever it played the pattern. A placement keeps
            // its length, so the timeline doesn't change.
            if (auto track = seq::FindTrack(App().m_doc, trackId); track != nullptr)
            {
                for (auto& placement : track->Timeline)
                {
                    if (placement.ClipId == patternId)
                    {
                        placement.ClipId = notesId;

                        if (placement.Length <= 0)
                        {
                            placement.Length = patternLength;
                        }
                    }
                }

                for (auto& slot : track->Slots)
                {
                    if (slot == patternId)
                    {
                        slot = notesId;
                    }
                }
            }

            changes.push_back(seq::MakeTracksChange(before, App().m_doc.Tracks));

            // The pattern stays while another track uses it. Undo brings it back either way.
            for (auto& unused : seq::RemoveUnusedClips(App().m_doc))
            {
                changes.push_back(seq::MakeClipPresenceChange(std::move(unused), false));
            }

            if (!App().Commit(std::wstring{ res::GetString(L"UndoMakeNotes") }, std::move(changes)))
            {
                return;
            }
            App().OpenClipInEditor(notesId, trackId);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make notes from the pattern.")
    }

    // ---------------------------------------------------------------- pointer and keys

    _Use_decl_annotations_
    void ClipEditorController::OnPatternPressed(input::PointerRoutedEventArgs const& args)
    {
        auto const point = args.GetCurrentPoint(m_editorCanvas);
        auto const position = point.Position();
        auto const right = point.Properties().IsRightButtonPressed();

        m_editorCanvas.Focus(xaml::FocusState::Pointer);

        // After a click, Space plays and stops again (MainWindowKeyRouting.cpp).
        m_patternStepByKeys = false;

        if (App().m_selectedLanePoint != SIZE_MAX || App().m_selectedTempoPoint != SIZE_MAX)
        {
            App().ClearAutomationSelection();
            App().InvalidateArrange();
        }

        auto const hit = m_pattern.HitTest(position);

        switch (hit.Target)
        {
        case seq::PatternTarget::LaneMute:
        case seq::PatternTarget::LaneSolo:
        {
            auto const mute = hit.Target == seq::PatternTarget::LaneMute;
            auto const lane = hit.Lane;

            EditPattern(std::wstring{ res::GetString(L"UndoPatternLane") }, [mute, lane](seq::PatternSettings& pattern)
            {
                if (lane < pattern.Lanes.size())
                {
                    auto& flag = mute ? pattern.Lanes[lane].Muted : pattern.Lanes[lane].Soloed;
                    flag = !flag;
                }
            });

            args.Handled(true);
            return;
        }

        case seq::PatternTarget::LaneName:
            // A right click opens the lane's menu straight away. A click opens it when it's let
            // go, because pressing and dragging moves the lane instead.
            if (right)
            {
                ShowPatternLaneMenu(hit.Lane, m_editorCanvas, position);
                args.Handled(true);
                return;
            }

            break;

        case seq::PatternTarget::AddLane:
            if (!right)
            {
                AddPatternLane();
            }

            args.Handled(true);
            return;

        case seq::PatternTarget::LanePush:
            ShowLaneTimingFlyout(hit.Lane, position);
            args.Handled(true);
            return;

        case seq::PatternTarget::EventLaneMute:
            ToggleEventLaneMute(hit.Lane);
            args.Handled(true);
            return;

        case seq::PatternTarget::EventLaneName:
            // The same as a note lane's name: a right click opens the menu straight away, and a
            // click when it's let go.
            if (right)
            {
                ShowEventLaneMenu(hit.Lane, m_editorCanvas, position);
                args.Handled(true);
                return;
            }

            break;

        case seq::PatternTarget::AddEventLane:
            if (!right)
            {
                AddPatternEventLane();
            }

            args.Handled(true);
            return;

        default:
            break;
        }

        // Ctrl+drag across a step that's on nudges it (MainWindowPatternTiming.cpp).
        if (!right && hit.Target == seq::PatternTarget::Step && BeginPatternNudge(args, position))
        {
            args.Handled(true);
            return;
        }

        // Shift+click a step goes through its levels (MainWindowPatternDynamics.cpp).
        if (!right && hit.Target == seq::PatternTarget::Step && OnPatternLevelClick(hit))
        {
            args.Handled(true);
            return;
        }

        // A step about to go on plays now, so its sound is heard as it's added.
        if (!right && hit.Target == seq::PatternTarget::Step)
        {
            if (auto const clip = seq::FindClip(App().m_doc, ClipId()); clip != nullptr && clip->Pattern.has_value() && hit.Lane < clip->Pattern->Lanes.size())
            {
                auto const& lane = clip->Pattern->Lanes[hit.Lane];

                if (seq::FindStep(lane, hit.Step) == nullptr)
                {
                    HearPatternStep(clip->Pattern->Mode == seq::PatternMode::Melodic ? m_pattern.NextNote() : lane.Note, seq::PatternStep{}.Velocity);
                }
            }
        }

        if (m_pattern.PointerPressed(position, right))
        {
            UpdatePatternInspector();
            InvalidateEditor();

            if (!right)
            {
                m_patternGesture = true;
                m_editorCanvas.CapturePointer(args.Pointer());
            }
        }

        args.Handled(true);
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternMoved(input::PointerRoutedEventArgs const& args)
    {
        if (m_patternGesture && m_pattern.PointerMoved(args.GetCurrentPoint(m_editorCanvas).Position()))
        {
            InvalidateEditor();
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternReleased(input::PointerRoutedEventArgs const& args)
    {
        if (!m_patternGesture)
        {
            return;
        }

        m_patternGesture = false;

        auto const position = args.GetCurrentPoint(m_editorCanvas).Position();
        auto const clickedLane = m_pattern.PressedLaneName();
        auto const clickedEventLane = m_pattern.PressedEventLaneName();
        auto edit = m_pattern.PointerReleased(position);
        m_editorCanvas.ReleasePointerCaptures();

        if (edit.has_value())
        {
            ApplyPatternEdit(std::move(edit));
        }
        else
        {
            UpdatePatternInspector();
            InvalidateEditor();

            if (clickedLane.has_value())
            {
                ShowPatternLaneMenu(*clickedLane, m_editorCanvas, position);
            }
            else if (clickedEventLane.has_value())
            {
                ShowEventLaneMenu(*clickedEventLane, m_editorCanvas, position);
            }
        }
    }

    _Use_decl_annotations_
    bool ClipEditorController::OnPatternKeyDown(winrt::Windows::System::VirtualKey key, bool shift) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            // V, B and E pick Select, Draw and Erase.
            if (OnPatternToolKey(key))
            {
                return true;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                return false;
            }

            auto const melodic = clip->Pattern->Mode == seq::PatternMode::Melodic;
            auto const moved = [this]()
            {
                UpdatePatternInspector();
                InvalidateEditor();
                return true;
            };

            // A step of an event lane has its own keys (MainWindowPatternEvents.cpp).
            if (m_pattern.HasEventSelection())
            {
                return OnPatternEventKey(key, shift);
            }

            auto const arrow = key == VirtualKey::Left || key == VirtualKey::Right || key == VirtualKey::Up || key == VirtualKey::Down;

            // A pattern of event lanes only starts from the first of them.
            if (clip->Pattern->Lanes.empty())
            {
                if (arrow && m_pattern.EnterEventLanes())
                {
                    return moved();
                }

                return false;
            }

            // The first arrow picks a step to start from.
            if (!m_pattern.HasSelection() && arrow)
            {
                m_pattern.Select(0, 0);
                return moved();
            }

            if (!m_pattern.HasSelection())
            {
                return false;
            }

            auto const lane = m_pattern.SelectedLane();
            auto const index = m_pattern.SelectedStep();
            auto const step = seq::FindStep(clip->Pattern->Lanes[lane], index);

            // Levels, velocity, the accent row, shifting a lane, and copy and paste.
            if (OnPatternDynamicsKey(key, shift))
            {
                return moved();
            }

            // Ctrl+Left and Ctrl+Right nudge, and the menu key opens the lane's menu.
            if (OnPatternTimingKey(key, shift))
            {
                return moved();
            }

            switch (key)
            {
            case VirtualKey::Left:
                m_pattern.MoveSelection(-1, 0);
                return moved();

            case VirtualKey::Right:
                m_pattern.MoveSelection(1, 0);
                return moved();

            case VirtualKey::Up:
            case VirtualKey::Down:
            {
                auto const direction = key == VirtualKey::Up ? 1 : -1;

                // A melodic step's note goes up or down: a semitone, or an octave with Shift.
                if (melodic)
                {
                    if (step != nullptr)
                    {
                        auto const amount = direction * (shift ? 12 : 1);
                        auto const heard = static_cast<uint8_t>(std::clamp(static_cast<int32_t>(step->Note) + amount, 0, 127));
                        auto const velocity = step->Accent ? uint16_t{ 0xFFFF } : step->Velocity;

                        EditSelectedStep(std::wstring{ res::GetString(L"UndoEditSteps") }, [amount](seq::PatternStep& edited)
                        {
                            edited.Note = static_cast<uint8_t>(std::clamp(static_cast<int32_t>(edited.Note) + amount, 0, 127));
                        });

                        HearPatternStep(heard, velocity);
                    }

                    return true;
                }

                // Down from the last lane goes on to the event lanes, if the pattern has any.
                if (!m_pattern.MoveSelection(0, -direction) && direction < 0)
                {
                    m_pattern.EnterEventLanes();
                }

                return moved();
            }

            case VirtualKey::PageDown:
                // From a melodic pattern's note, which Down changes, to the event lanes.
                return m_pattern.EnterEventLanes() ? moved() : false;

            case VirtualKey::Space:
            case VirtualKey::Enter:
            {
                auto const note = melodic ? m_pattern.NextNote() : clip->Pattern->Lanes[lane].Note;
                auto const on = step == nullptr;

                EditPattern(std::wstring{ res::GetString(L"UndoEditSteps") }, [lane, index, on, note](seq::PatternSettings& pattern)
                {
                    if (lane < pattern.Lanes.size())
                    {
                        seq::SetStepOn(pattern.Lanes[lane], index, on, note);
                    }
                });

                if (on)
                {
                    HearPatternStep(note, seq::PatternStep{}.Velocity);
                }

                return true;
            }

            case VirtualKey::Delete:
            case VirtualKey::Back:
                if (step != nullptr)
                {
                    EditPattern(std::wstring{ res::GetString(L"UndoEditSteps") }, [lane, index](seq::PatternSettings& pattern)
                    {
                        if (lane < pattern.Lanes.size())
                        {
                            seq::SetStepOn(pattern.Lanes[lane], index, false, 0);
                        }
                    });
                }

                return true;

            case VirtualKey::Escape:
                m_pattern.ClearSelection();
                return moved();

            default:
                return false;
            }
        }
        catch (...)
        {
            return false;
        }
    }

    // ---------------------------------------------------------------- the header

    _Use_decl_annotations_
    void ClipEditorController::OnPatternStepsChanged(controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
    {
        if (m_updatingPatternUi)
        {
            return;
        }

        auto const value = args.NewValue();

        if (!std::isfinite(value))
        {
            UpdatePatternToolbar();
            return;
        }

        auto const count = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, static_cast<long>(seq::MaximumPatternSteps)));
        EditPattern(std::wstring{ res::GetString(L"UndoPatternSettings") }, [count](seq::PatternSettings& pattern) { seq::SetPatternStepCount(pattern, count); });
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternStepSizeChanged(foundation::IInspectable const&, controls::SelectionChangedEventArgs const&)
    {
        if (m_updatingPatternUi)
        {
            return;
        }

        auto const index = Widgets().PatternStepSizeCombo.SelectedIndex();

        if (index < 0 || static_cast<size_t>(index) >= std::size(seq::PatternStepSizes))
        {
            return;
        }

        auto const ticks = seq::PatternStepSizes[static_cast<size_t>(index)];
        EditPattern(std::wstring{ res::GetString(L"UndoPatternSettings") }, [ticks](seq::PatternSettings& pattern) { seq::SetPatternStepTicks(pattern, ticks); });
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternSwingChanged(controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
    {
        if (m_updatingPatternUi)
        {
            return;
        }

        auto const value = args.NewValue();

        if (!std::isfinite(value))
        {
            UpdatePatternToolbar();
            return;
        }

        auto const swing = static_cast<uint8_t>(std::clamp(std::lround(value), static_cast<long>(seq::MinimumSwing), static_cast<long>(seq::MaximumSwing)));
        EditPattern(std::wstring{ res::GetString(L"UndoPatternSettings") }, [swing](seq::PatternSettings& pattern) { pattern.Swing = swing; });
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternKeepLengthClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto const keep = Widgets().PatternKeepLengthToggle.IsChecked().GetBoolean();
        EditPattern(std::wstring{ res::GetString(L"UndoPatternSettings") }, [keep](seq::PatternSettings& pattern) { pattern.LanesKeepLength = keep; });
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternVaryClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        VaryPattern();
    }

    _Use_decl_annotations_
    void ClipEditorController::OnPatternMakeNotesClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        MakeNotesFromPattern();
    }
}
