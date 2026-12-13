// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Timing for drum patterns (design section 39; Pete, November 28 2026: "Some drum sequencers let you
// indicate that a specific step is going to slightly lead or slightly trail the beat."). A Timing
// button in the pattern's header opens which steps swing, a groove, and the flam and drag
// settings. A lane's push or pull, its own swing and its own step size are in a pop-up from the box
// in its header or Lane timing in its menu. A step's flam or drag and its ratchet timing are in the
// step settings. Ctrl+drag across a step, or Ctrl+Left and Ctrl+Right, nudge it.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "SequencePattern.h"
#include "SequencePatternTiming.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Ctrl+Left and Ctrl+Right nudge by this part of a step, or a tick at a time with Shift.
        constexpr int64_t NudgeKeyParts = 24;

        controls::TextBlock Text(winrt::hstring const& text, double size = 12)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.MaxWidth(320);
            return block;
        }

        void Describe(xaml::UIElement const& element, winrt::hstring const& name, winrt::hstring const& help)
        {
            automation::AutomationProperties::SetName(element, name);
            automation::AutomationProperties::SetHelpText(element, help);
            controls::ToolTipService::SetToolTip(element, winrt::box_value(help));
        }

        controls::NumberBox Number(winrt::hstring const& header, wchar_t const* helpKey, double minimum, double maximum, double value)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(header));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(5);
            box.Value(value);
            box.Width(180);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(box);
            Describe(box, header, res::GetString(helpKey));
            return box;
        }

        controls::ComboBox Combo(wchar_t const* headerKey, wchar_t const* helpKey, std::vector<winrt::hstring> const& items, int32_t selected)
        {
            controls::ComboBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.MinWidth(260);

            for (auto const& item : items)
            {
                midiapp::AppendChoice(box.Items(), item);
            }

            box.SelectedIndex(selected);
            Describe(box, res::GetString(headerKey), res::GetString(helpKey));
            return box;
        }

        controls::StackPanel Panel(winrt::hstring const& title, winrt::hstring const& help)
        {
            controls::StackPanel panel{};
            panel.Spacing(10);
            panel.MaxWidth(340);

            auto heading = Text(title, 14);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            panel.Children().Append(heading);
            panel.Children().Append(Text(help));
            return panel;
        }

        // The value a number box let go of, or nothing when it didn't change.
        std::optional<double> Changed(controls::NumberBoxValueChangedEventArgs const& args)
        {
            auto const value = args.NewValue();
            return std::isfinite(value) && value != args.OldValue() ? std::optional<double>{ value } : std::nullopt;
        }

        winrt::hstring StepSizeName(int64_t ticks, wchar_t const* prefix)
        {
            return res::GetString(std::wstring{ prefix } + std::to_wstring(ticks));
        }

        bool KnownStepSize(int64_t ticks) noexcept
        {
            return std::find(std::begin(seq::PatternStepSizes), std::end(seq::PatternStepSizes), ticks) != std::end(seq::PatternStepSizes);
        }

        // A note lane and an event lane keep their timing in the same fields, so one pop-up serves both.
        template <typename Change>
        void WithTimingLane(seq::PatternSettings& pattern, bool events, size_t index, Change const& change)
        {
            if (events)
            {
                if (index < pattern.EventLanes.size())
                {
                    change(pattern.EventLanes[index]);
                }
            }
            else if (index < pattern.Lanes.size())
            {
                change(pattern.Lanes[index]);
            }
        }

        struct LaneTimingView
        {
            std::wstring Id{};
            int16_t Push{ 0 };
            bool PushInTicks{ false };
            uint8_t Swing{ 0 };
            uint8_t SwingShown{ 50 };
            int64_t StepTicks{ 0 };
        };

        template <typename Lane>
        LaneTimingView ViewLaneTiming(seq::PatternSettings const& pattern, Lane const& lane)
        {
            return LaneTimingView{ lane.Id, lane.Push, lane.PushInTicks, lane.Swing, seq::LaneSwing(pattern, lane), lane.StepTicks };
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::SetPatternTimingStrings(seq::PatternStrings& strings)
    {
        strings.UndoNudge = res::GetString(L"UndoNudge");

        strings.LanePush = [](seq::PatternLane const& lane)
        {
            auto const value = static_cast<int32_t>(lane.Push);
            auto const text = value > 0 ? L"+" + std::to_wstring(value) : value < 0 ? L"\u2212" + std::to_wstring(-value) : std::wstring{ L"0" };
            return std::wstring{ res::FormatString(lane.PushInTicks ? L"PatternPushChipTicksFormat" : L"PatternPushChipMsFormat", text) };
        };

        strings.NudgeValue = [](int32_t nudge)
        {
            auto const text = nudge > 0 ? L"+" + std::to_wstring(nudge) : nudge < 0 ? L"\u2212" + std::to_wstring(-nudge) : std::wstring{ L"0" };
            return std::wstring{ res::FormatString(L"PatternNudgeValueFormat", text) };
        };

        // A lane with a step size of its own says so: "C1 (36) · 24 × 1/16T".
        strings.LaneDetail = [this](seq::PatternLane const& lane, uint16_t steps)
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip != nullptr && clip->Pattern.has_value() && seq::LaneHasOwnStepSize(*clip->Pattern, lane))
            {
                auto const ticks = seq::LaneStepTicks(*clip->Pattern, lane);
                auto const size = KnownStepSize(ticks) ? std::wstring{ StepSizeName(ticks, L"PatternStepShort") } : std::to_wstring(ticks);
                return std::wstring{ res::FormatString(L"PatternLaneDetailOwnSizeFormat", seq::NoteLabel(lane.Note), static_cast<uint32_t>(steps), size) };
            }

            return std::wstring{ res::FormatString(L"PatternLaneDetailFormat", seq::NoteLabel(lane.Note), static_cast<uint32_t>(steps)) };
        };
    }

    void ClipEditorController::AddPatternTimingButton() noexcept
    {
        try
        {
            auto const style = ResourceRoot().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();

            controls::FontIcon icon{};
            icon.Glyph(L"\uE823");
            icon.FontSize(12);

            controls::FontIcon chevron{};
            chevron.Glyph(L"\uE70D");
            chevron.FontSize(9);

            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);
            content.Children().Append(icon);
            content.Children().Append(Text(res::GetString(L"PatternTimingTitle")));
            content.Children().Append(chevron);

            controls::Button button{};
            button.Style(style);
            button.Content(content);
            Describe(button, res::GetString(L"PatternTimingTitle"), res::GetString(L"PatternTimingButtonHelp"));

            // Built as it opens, from the pattern open then.
            controls::Flyout flyout{};
            flyout.Placement(controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
            flyout.Opening([weak = WeakEditor()](foundation::IInspectable const& sender, foundation::IInspectable const&)
            {
                try
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    auto const clip = seq::FindClip(strong->App().m_doc, strong->ClipId());

                    if (clip == nullptr || !clip->Pattern.has_value())
                    {
                        return;
                    }

                    auto const& pattern = *clip->Pattern;
                    auto const clipId = clip->Id;

                    // Each change is one undo step, after the control's event, on the pattern it was opened for.
                    auto const edit = strong->DeferredPatternChange(std::wstring{ res::GetString(L"UndoPatternTiming") });

                    auto panel = Panel(res::GetString(L"PatternTimingTitle"), res::GetString(L"PatternTimingHelp"));

                    auto swingEvery = Combo(L"PatternSwingEvery", L"PatternSwingEveryHelp",
                        { res::GetString(L"PatternSwingEverySteps"), res::GetString(L"PatternSwingEveryEighths"), res::GetString(L"PatternSwingEverySixteenths") },
                        static_cast<int32_t>(pattern.SwingEvery));
                    swingEvery.SelectionChanged([edit](foundation::IInspectable const& box, auto&&)
                    {
                        auto const selected = box.as<controls::ComboBox>().SelectedIndex();

                        if (selected >= 0)
                        {
                            edit([selected](seq::PatternSettings& edited) { edited.SwingEvery = static_cast<seq::SwingGrid>(selected); });
                        }
                    });
                    panel.Children().Append(swingEvery);

                    std::vector<winrt::hstring> grooves{};

                    for (int32_t i = 0; i <= static_cast<int32_t>(seq::GrooveKind::FromClip); ++i)
                    {
                        grooves.push_back(res::GetString(L"PatternGroove" + std::to_wstring(i)));
                    }

                    auto groove = Combo(L"PatternGroove", L"PatternGrooveHelp", grooves, static_cast<int32_t>(pattern.Groove));
                    panel.Children().Append(groove);

                    // The clips with notes to take a feel from, with the track each plays on.
                    std::vector<winrt::hstring> names{};
                    std::vector<std::wstring> ids{};
                    int32_t chosen{ -1 };

                    for (auto const& candidate : strong->App().m_doc.Clips)
                    {
                        if (candidate.Id == clipId || candidate.Notes.empty())
                        {
                            continue;
                        }

                        std::wstring const name = candidate.Name.empty() ? std::wstring{ res::GetString(L"UntitledClip") } : candidate.Name;
                        std::wstring trackName{};

                        for (auto const& track : strong->App().m_doc.Tracks)
                        {
                            auto const placed = std::any_of(track.Timeline.begin(), track.Timeline.end(), [&candidate](seq::Placement const& p) { return p.ClipId == candidate.Id; }) ||
                                std::find(track.Slots.begin(), track.Slots.end(), candidate.Id) != track.Slots.end();

                            if (placed && !track.Name.empty())
                            {
                                trackName = track.Name;
                                break;
                            }
                        }

                        if (candidate.Id == pattern.GrooveClipId)
                        {
                            chosen = static_cast<int32_t>(ids.size());
                        }

                        names.push_back(trackName.empty() ? winrt::hstring{ name } : res::FormatString(L"PatternGrooveClipFormat", name, trackName));
                        ids.push_back(candidate.Id);
                    }

                    auto source = Combo(L"PatternGrooveClip", L"PatternGrooveClipHelp", names, chosen);
                    source.IsEnabled(!ids.empty());

                    if (ids.empty())
                    {
                        source.PlaceholderText(res::GetString(L"PatternGrooveNoClips"));
                    }

                    source.Visibility(pattern.Groove == seq::GrooveKind::FromClip ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                    source.SelectionChanged([edit, ids](foundation::IInspectable const& box, auto&&)
                    {
                        auto const selected = box.as<controls::ComboBox>().SelectedIndex();

                        if (selected >= 0 && static_cast<size_t>(selected) < ids.size())
                        {
                            auto const id = ids[static_cast<size_t>(selected)];
                            edit([id](seq::PatternSettings& edited) { edited.GrooveClipId = id; });
                        }
                    });
                    panel.Children().Append(source);

                    groove.SelectionChanged([edit, source](foundation::IInspectable const& box, auto&&)
                    {
                        auto const selected = box.as<controls::ComboBox>().SelectedIndex();

                        if (selected >= 0)
                        {
                            auto const kind = static_cast<seq::GrooveKind>(selected);
                            source.Visibility(kind == seq::GrooveKind::FromClip ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                            edit([kind](seq::PatternSettings& edited) { edited.Groove = kind; });
                        }
                    });

                    auto amount = Number(res::GetString(L"PatternGrooveAmount"), L"PatternGrooveAmountHelp", 0, 100, pattern.GrooveAmount);
                    amount.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        if (auto const value = Changed(args))
                        {
                            auto const percent = static_cast<uint8_t>(std::clamp(std::lround(*value), 0L, 100L));
                            edit([percent](seq::PatternSettings& edited) { edited.GrooveAmount = percent; });
                        }
                    });
                    panel.Children().Append(amount);

                    auto spacing = Number(res::GetString(L"PatternGraceMs"), L"PatternGraceMsHelp", seq::MinimumGraceMs, seq::MaximumGraceMs, pattern.GraceMs);
                    spacing.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        if (auto const value = Changed(args))
                        {
                            auto const ms = static_cast<uint8_t>(std::clamp<long>(std::lround(*value), seq::MinimumGraceMs, seq::MaximumGraceMs));
                            edit([ms](seq::PatternSettings& edited) { edited.GraceMs = ms; });
                        }
                    });
                    panel.Children().Append(spacing);

                    auto softer = Number(res::GetString(L"PatternGraceVelocity"), L"PatternGraceVelocityHelp", seq::MinimumGraceVelocity, seq::MaximumGraceVelocity, pattern.GraceVelocity);
                    softer.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                    {
                        if (auto const value = Changed(args))
                        {
                            auto const percent = static_cast<uint8_t>(std::clamp<long>(std::lround(*value), seq::MinimumGraceVelocity, seq::MaximumGraceVelocity));
                            edit([percent](seq::PatternSettings& edited) { edited.GraceVelocity = percent; });
                        }
                    });
                    panel.Children().Append(softer);

                    auto where = Text(res::GetString(L"PatternTimingWhere"), 11);
                    where.Foreground(strong->App().BrushFor(strong->App().m_palette.Text3));
                    panel.Children().Append(where);

                    sender.as<controls::Flyout>().Content(panel);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the pattern's timing.")
            });

            button.Flyout(flyout);
            m_patternTimingButton = button;
            AppendControlGroup(Widgets().PatternToolbarItems, button);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add the timing button.")
    }

    void ClipEditorController::UpdatePatternTimingButton() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || m_patternTimingButton == nullptr)
            {
                return;
            }

            auto const& pattern = *clip->Pattern;
            auto const grooved = pattern.Groove != seq::GrooveKind::None && pattern.GrooveAmount > 0;
            auto const text = grooved ?
                res::FormatString(L"PatternTimingButtonFormat", std::wstring{ res::GetString(L"PatternGrooveShort" + std::to_wstring(static_cast<int32_t>(pattern.Groove))) }) :
                res::GetString(L"PatternTimingTitle");

            if (auto const content = m_patternTimingButton.Content().try_as<controls::StackPanel>(); content != nullptr && content.Children().Size() > 1)
            {
                if (auto const label = content.Children().GetAt(1).try_as<controls::TextBlock>())
                {
                    label.Text(text);
                }
            }

            automation::AutomationProperties::SetItemStatus(m_patternTimingButton, text);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the pattern's timing.")
    }

    _Use_decl_annotations_
    void ClipEditorController::EditLaneTiming(std::wstring const& clipId, std::wstring const& laneId, bool events, std::function<void(seq::PatternSettings&, size_t)> const& change) noexcept
    {
        try
        {
            if (ClipId() != clipId) { return; }
            EditPattern(std::wstring{ res::GetString(L"UndoLaneTiming") }, [&](seq::PatternSettings& pattern)
            {
                if (events)
                {
                    auto const found = std::find_if(pattern.EventLanes.begin(), pattern.EventLanes.end(), [&laneId](seq::PatternEventLane const& lane) { return lane.Id == laneId; });
                    if (found != pattern.EventLanes.end())
                    {
                        change(pattern, static_cast<size_t>(std::distance(pattern.EventLanes.begin(), found)));
                    }

                    return;
                }

                auto const found = std::find_if(pattern.Lanes.begin(), pattern.Lanes.end(), [&laneId](seq::PatternLane const& lane) { return lane.Id == laneId; });
                if (found != pattern.Lanes.end())
                {
                    change(pattern, static_cast<size_t>(std::distance(pattern.Lanes.begin(), found)));
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane's timing.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ShowLaneTimingFlyout(size_t laneIndex, foundation::Point point, bool events) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || laneIndex >= (events ? clip->Pattern->EventLanes.size() : clip->Pattern->Lanes.size()))
            {
                return;
            }

            auto const& pattern = *clip->Pattern;
            auto const clipId = clip->Id;
            auto const lane = events ? ViewLaneTiming(pattern, pattern.EventLanes[laneIndex]) : ViewLaneTiming(pattern, pattern.Lanes[laneIndex]);
            auto const laneName = events ? EventLaneName(pattern.EventLanes[laneIndex]) : PatternLaneName(pattern.Lanes[laneIndex], pattern.Mode);
            auto const edit = [defer = DeferClipEditorAction(), clipId, laneId = lane.Id, events](std::function<void(seq::PatternSettings&, size_t)> change)
            {
                defer([clipId, laneId, events, change = std::move(change)](ClipEditorController& window) { window.EditLaneTiming(clipId, laneId, events, change); });
            };

            auto panel = Panel(res::FormatString(L"LaneTimingTitleFormat", laneName), res::GetString(L"LaneTimingHelp"));

            // Push or pull, and what it's measured in.
            auto const most = [](bool ticks) { return static_cast<double>(ticks ? seq::MaximumLanePushTicks : seq::MaximumLanePushMs); };
            auto push = Number(res::GetString(lane.PushInTicks ? L"LaneTimingPushTicks" : L"LaneTimingPushMs"), L"LaneTimingPushHelp",
                -most(lane.PushInTicks), most(lane.PushInTicks), lane.Push);
            push.ValueChanged([edit, events](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
            {
                if (auto const value = Changed(args))
                {
                    auto const amount = static_cast<int16_t>(std::clamp(std::lround(*value), -32768L, 32767L));
                    edit([amount, events](seq::PatternSettings& edited, size_t index)
                    {
                        WithTimingLane(edited, events, index, [amount](auto& target) { target.Push = amount; });
                    });
                }
            });

            auto unit = Combo(L"LaneTimingUnit", L"LaneTimingUnitHelp", { res::GetString(L"LaneTimingUnitMs"), res::GetString(L"LaneTimingUnitTicks") }, lane.PushInTicks ? 1 : 0);
            unit.SelectionChanged([edit, push, most, events](foundation::IInspectable const& box, auto&&)
            {
                try
                {
                    auto const selected = box.as<controls::ComboBox>().SelectedIndex();

                    if (selected < 0)
                    {
                        return;
                    }

                    // The same feel at 120 BPM, where a millisecond is 1.92 ticks.
                    auto const ticks = selected == 1;
                    auto const before = std::isfinite(push.Value()) ? push.Value() : 0.0;
                    auto const after = std::clamp(std::round(ticks ? before * 1.92 : before / 1.92), -most(ticks), most(ticks));
                    auto const header = res::GetString(ticks ? L"LaneTimingPushTicks" : L"LaneTimingPushMs");

                    edit([ticks, after, events](seq::PatternSettings& edited, size_t index)
                    {
                        WithTimingLane(edited, events, index, [ticks, after](auto& target)
                        {
                            target.PushInTicks = ticks;
                            target.Push = static_cast<int16_t>(after);
                        });
                    });

                    // The box shows it too. Its own change then finds nothing left to do.
                    push.Header(winrt::box_value(header));
                    automation::AutomationProperties::SetName(push, header);
                    push.Minimum(-most(true));
                    push.Maximum(most(true));
                    push.Value(after);
                    push.Minimum(-most(ticks));
                    push.Maximum(most(ticks));
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change what the push is measured in.")
            });

            panel.Children().Append(push);
            panel.Children().Append(unit);

            // Swing of its own.
            auto swing = Number(res::GetString(L"LaneTimingSwing"), L"LaneTimingSwingHelp", seq::MinimumSwing, seq::MaximumSwing, lane.SwingShown);
            swing.IsEnabled(lane.Swing != 0);
            swing.ValueChanged([edit, events](controls::NumberBox const& box, controls::NumberBoxValueChangedEventArgs const& args)
            {
                if (auto const value = Changed(args); value.has_value() && box.IsEnabled())
                {
                    auto const amount = static_cast<uint8_t>(std::clamp<long>(std::lround(*value), seq::MinimumSwing, seq::MaximumSwing));
                    edit([amount, events](seq::PatternSettings& edited, size_t index)
                    {
                        WithTimingLane(edited, events, index, [amount](auto& target) { target.Swing = amount; });
                    });
                }
            });

            controls::CheckBox own{};
            own.Content(winrt::box_value(res::GetString(L"LaneTimingOwnSwing")));
            own.IsChecked(lane.Swing != 0);
            Describe(own, res::GetString(L"LaneTimingOwnSwing"), res::GetString(L"LaneTimingOwnSwingHelp"));
            own.Click([edit, swing, events](foundation::IInspectable const& box, xaml::RoutedEventArgs const&)
            {
                try
                {
                    auto const checked = box.as<controls::CheckBox>().IsChecked();
                    auto const on = checked != nullptr && checked.Value();
                    auto const amount = static_cast<uint8_t>(std::clamp<long>(std::lround(std::isfinite(swing.Value()) ? swing.Value() : 50.0), seq::MinimumSwing, seq::MaximumSwing));

                    swing.IsEnabled(on);
                    edit([on, amount, events](seq::PatternSettings& edited, size_t index)
                    {
                        WithTimingLane(edited, events, index, [on, amount](auto& target) { target.Swing = on ? amount : uint8_t{ 0 }; });
                    });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane's swing.")
            });

            panel.Children().Append(own);
            panel.Children().Append(swing);

            // A step size of its own, for drum lanes and event lanes.
            if (pattern.Mode == seq::PatternMode::Drums || events)
            {
                auto const patternSize = KnownStepSize(pattern.StepTicks) ? StepSizeName(pattern.StepTicks, L"PatternStepSize") : winrt::hstring{ std::to_wstring(pattern.StepTicks) };

                std::vector<winrt::hstring> sizes{ res::FormatString(L"LaneTimingStepSizeFollowFormat", std::wstring{ patternSize }) };
                std::vector<int64_t> ticks{ 0 };
                int32_t chosen{ 0 };

                for (auto const size : seq::PatternStepSizes)
                {
                    if (size == pattern.StepTicks)
                    {
                        continue;
                    }

                    if (lane.StepTicks == size)
                    {
                        chosen = static_cast<int32_t>(ticks.size());
                    }

                    sizes.push_back(StepSizeName(size, L"PatternStepSize"));
                    ticks.push_back(size);
                }

                auto stepSize = Combo(L"LaneTimingStepSize", L"LaneTimingStepSizeHelp", sizes, chosen);
                stepSize.SelectionChanged([edit, ticks, events](foundation::IInspectable const& box, auto&&)
                {
                    auto const selected = box.as<controls::ComboBox>().SelectedIndex();

                    if (selected >= 0 && static_cast<size_t>(selected) < ticks.size())
                    {
                        auto const size = ticks[static_cast<size_t>(selected)];
                        edit([size, events](seq::PatternSettings& edited, size_t index)
                        {
                            if (events)
                            {
                                seq::SetEventLaneStepTicks(edited, index, size);
                            }
                            else
                            {
                                seq::SetLaneStepTicks(edited, index, size);
                            }
                        });
                    }
                });
                panel.Children().Append(stepSize);
            }

            controls::Flyout flyout{};
            flyout.Content(panel);

            primitives::FlyoutShowOptions options{};
            options.Position(point);
            flyout.ShowAt(m_editorCanvas, options);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the lane's timing.")
    }

    _Use_decl_annotations_
    void ClipEditorController::AddStepTimingSettings(
        seq::PatternStep const& step,
        std::function<void(xaml::UIElement const&, double)> const& section,
        std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit)
    {
        auto timing = Combo(L"PatternRatchetTiming", L"PatternRatchetTimingHelp",
            { res::GetString(L"PatternRatchetTimingEven"), res::GetString(L"PatternRatchetTimingSpeedingUp"), res::GetString(L"PatternRatchetTimingSlowingDown") },
            static_cast<int32_t>(step.Timing));
        timing.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        timing.IsEnabled(step.Ratchet > 1);
        timing.SelectionChanged([stepEdit](foundation::IInspectable const& box, auto&&)
        {
            auto const selected = box.as<controls::ComboBox>().SelectedIndex();

            if (selected >= 0)
            {
                stepEdit(std::wstring{ res::GetString(L"PatternRatchetTiming") }, [selected](seq::PatternStep& edited)
                {
                    edited.Timing = static_cast<seq::RatchetTiming>(selected);
                });
            }
        });
        section(timing, 6);

        auto grace = Combo(L"PatternGrace", L"PatternGraceHelp",
            { res::GetString(L"PatternGraceNone"), res::GetString(L"PatternGraceFlam"), res::GetString(L"PatternGraceDrag") },
            static_cast<int32_t>(step.Grace));
        grace.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        grace.SelectionChanged([stepEdit](foundation::IInspectable const& box, auto&&)
        {
            auto const selected = box.as<controls::ComboBox>().SelectedIndex();

            if (selected >= 0)
            {
                stepEdit(std::wstring{ res::GetString(L"PatternGrace") }, [selected](seq::PatternStep& edited)
                {
                    edited.Grace = static_cast<seq::StepGrace>(selected);
                });
            }
        });
        section(grace, 10);
    }

    _Use_decl_annotations_
    bool ClipEditorController::BeginPatternNudge(input::PointerRoutedEventArgs const& args, foundation::Point position) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;
            using winrt::Windows::UI::Core::CoreVirtualKeyStates;

            auto const control = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Control);

            if ((control & CoreVirtualKeyStates::Down) != CoreVirtualKeyStates::Down || !m_pattern.BeginNudge(position))
            {
                return false;
            }

            UpdatePatternInspector();
            InvalidateEditor();

            m_patternGesture = true;
            m_editorCanvas.CapturePointer(args.Pointer());
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool ClipEditorController::OnPatternTimingKey(winrt::Windows::System::VirtualKey key, bool shift) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;
            using winrt::Windows::UI::Core::CoreVirtualKeyStates;

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || !m_pattern.HasSelection())
            {
                return false;
            }

            auto const& pattern = *clip->Pattern;
            auto const laneIndex = m_pattern.SelectedLane();

            // The menu key and Shift+F10 open the selected lane's menu, which has Lane timing.
            if (key == VirtualKey::Application || (key == VirtualKey::F10 && shift))
            {
                ShowPatternLaneMenu(laneIndex, m_editorCanvas, m_pattern.LaneMenuPoint(laneIndex));
                return true;
            }

            if (key != VirtualKey::Left && key != VirtualKey::Right)
            {
                return false;
            }

            auto const control = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Control);

            if ((control & CoreVirtualKeyStates::Down) != CoreVirtualKeyStates::Down)
            {
                return false;
            }

            // Ctrl+Left and Ctrl+Right nudge a step that's on. A step that's off has nothing to nudge.
            auto const step = seq::FindStep(pattern.Lanes[laneIndex], m_pattern.SelectedStep());

            if (step == nullptr)
            {
                return true;
            }

            auto const stepTicks = seq::LaneStepTicks(pattern, pattern.Lanes[laneIndex]);
            auto const amount = shift ? int64_t{ 1 } : std::max<int64_t>(1, stepTicks / NudgeKeyParts);
            auto const reach = std::min<int64_t>(stepTicks / 2, INT16_MAX);
            auto const nudge = std::clamp<int64_t>(step->Nudge + (key == VirtualKey::Left ? -amount : amount), -reach, reach);

            if (nudge != step->Nudge)
            {
                EditSelectedStep(std::wstring{ res::GetString(L"UndoNudge") }, [nudge](seq::PatternStep& edited) { edited.Nudge = static_cast<int16_t>(nudge); });
            }

            return true;
        }
        catch (...)
        {
            return false;
        }
    }
}
