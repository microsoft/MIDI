// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A pattern's event lanes in the editor: the row that adds one, a lane's menu, its mute button,
// the keys for an event step, and copy and paste of a lane. The rows themselves are drawn and
// pointed at in PatternEditorEvents.cpp, and the selected step's settings are in the inspector
// (MainWindowPattern.cpp). Every change is one undo step through EditPattern, so an edit that
// would make two event lanes send the same message is refused there.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "SequencePattern.h"
#include "SequencePatternEvents.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // The lengths a lane's menu offers, the same as a drum lane's.
        constexpr std::array<uint16_t, 12> EventLaneLengthChoices{ 3, 4, 5, 6, 7, 8, 9, 12, 16, 24, 32, 64 };

        // Ctrl+Left and Ctrl+Right nudge by this part of a step, or a tick at a time with Shift.
        constexpr int64_t NudgeKeyParts = 24;

        bool KeyIsDown(winrt::Windows::System::VirtualKey key)
        {
            using winrt::Windows::UI::Core::CoreVirtualKeyStates;
            auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
            return (state & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
        }

        // A lane is found again by its id: an undo can move it.
        size_t FindEventLane(seq::PatternSettings const& pattern, std::wstring const& laneId) noexcept
        {
            auto const found = std::find_if(pattern.EventLanes.begin(), pattern.EventLanes.end(), [&laneId](seq::PatternEventLane const& lane) { return lane.Id == laneId; });
            return found == pattern.EventLanes.end() ? SIZE_MAX : static_cast<size_t>(std::distance(pattern.EventLanes.begin(), found));
        }

        // What a lane's value runs between, as people see it.
        void ValueRange(seq::LaneTarget target, double& minimum, double& maximum) noexcept
        {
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
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::SetPatternEventStrings(seq::PatternStrings& strings)
    {
        strings.AddEventLane = res::GetString(L"PatternAddEventLane");
        strings.UndoEventSteps = res::GetString(L"UndoEditEventSteps");
        strings.UndoEventValue = res::GetString(L"UndoEventStepValue");

        // The editor belongs to this window and only calls these while it draws.
        strings.EventLaneName = [this](seq::PatternEventLane const& lane) { return EventLaneName(lane); };

        // "CC 74 · Ch 3 · 16 steps". The channel is only there when the track keeps each message's own.
        strings.EventLaneDetail = [this](seq::PatternEventLane const& lane, uint16_t steps)
        {
            auto const bank = lane.Number >> 7;
            auto const index = lane.Number & 0x7F;
            std::wstring target{};

            switch (lane.Target)
            {
            case seq::LaneTarget::Controller: target = res::FormatString(L"LaneShortControllerFormat", lane.Number); break;
            case seq::LaneTarget::PitchBend: target = res::GetString(L"LanePitchBend"); break;
            case seq::LaneTarget::ChannelPressure: target = res::GetString(L"LaneShortPressure"); break;
            case seq::LaneTarget::Program: target = res::GetString(L"LaneShortProgram"); break;
            case seq::LaneTarget::Registered: target = res::FormatString(L"LaneRegisteredFormat", bank, index); break;
            case seq::LaneTarget::Assignable: target = res::FormatString(L"LaneAssignableFormat", bank, index); break;
            default: break;
            }

            if (auto const track = EditorTrack(); track != nullptr && track->Destination.Channel < 0)
            {
                target += L" \u00B7 ";
                target += res::FormatString(L"ChannelShortFormat", lane.Channel + 1);
            }

            return std::wstring{ res::FormatString(L"PatternEventLaneDetailFormat", target, static_cast<uint32_t>(steps)) };
        };

        // In the target's own units: percent, plus or minus from the center for pitch bend, and
        // the program counted from 1.
        strings.EventValue = [this](seq::PatternEventLane const& lane, uint32_t value)
        {
            seq::AutomationLane target{};
            target.Target = lane.Target;
            target.Number = lane.Number;
            return App().LaneValueText(target, value);
        };
    }

    _Use_decl_annotations_
    std::wstring ClipEditorController::EventLaneName(seq::PatternEventLane const& lane) const
    {
        if (!lane.Name.empty())
        {
            return lane.Name;
        }

        seq::AutomationLane target{};
        target.Target = lane.Target;
        target.Number = lane.Number;
        target.Channel = lane.Channel;
        return App().LaneName(target, EditorTrack());
    }

    // ---------------------------------------------------------------- adding, muting, editing

    void ClipEditorController::AddPatternEventLane() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->EventLanes.size() >= seq::MaximumPatternEventLanes)
            {
                return;
            }

            // Keep the originating editor and routing context across the dialog and queued edit.
            auto const later = DeferClipEditorAction();
            auto const checkTarget = CheckClipEditorDialog(false);
            auto const target = App().m_clipEditors.Capture(App().m_document.Id(), ClipId());

            App().ShowAddLaneDialog(ClipId(), [later, checkTarget](MainWindow::PickedLane const& picked)
            {
                if (!checkTarget()) { return; }
                later([picked, checkTarget](ClipEditorController& window)
                {
                    if (!checkTarget()) { return; }
                    window.EditPattern(std::wstring{ res::GetString(L"UndoAddEventLane") }, [picked](seq::PatternSettings& pattern)
                    {
                        if (pattern.EventLanes.size() >= seq::MaximumPatternEventLanes)
                        {
                            return;
                        }

                        auto lane = seq::MakePatternEventLane(picked.Target, picked.Number, picked.Channel, pattern.StepCount);
                        lane.Name = picked.Name;
                        pattern.EventLanes.push_back(std::move(lane));
                    });
                });
            }, target.Context);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add an event lane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::ToggleEventLaneMute(size_t lane) noexcept
    {
        try
        {
            EditPattern(std::wstring{ res::GetString(L"UndoPatternLane") }, [lane](seq::PatternSettings& pattern)
            {
                if (lane < pattern.EventLanes.size())
                {
                    pattern.EventLanes[lane].Muted = !pattern.EventLanes[lane].Muted;
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to mute the event lane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::EditEventLane(std::wstring const& laneId, std::wstring const& name, std::function<bool(seq::PatternSettings&, size_t)> const& change) noexcept
    {
        try
        {
            EditPattern(name, [&](seq::PatternSettings& pattern)
            {
                if (auto const found = FindEventLane(pattern, laneId); found != SIZE_MAX)
                {
                    change(pattern, found);
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the event lane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::EditEventStep(std::wstring const& clipId, std::wstring const& laneId, uint16_t index, std::wstring const& name, std::function<void(seq::PatternEventStep&)> const& change) noexcept
    {
        try
        {
            // Only in the clip it was meant for.
            if (ClipId() != clipId)
            {
                return;
            }

            EditPattern(name, [&](seq::PatternSettings& pattern)
            {
                if (auto const found = FindEventLane(pattern, laneId); found != SIZE_MAX)
                {
                    if (auto const step = seq::FindEventStep(pattern.EventLanes[found], index); step != nullptr)
                    {
                        change(*step);
                    }
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the event step.")
    }

    // ---------------------------------------------------------------- copy and paste

    // The keys and the lane's menu capture this editor's context for the lane, then share one path
    // with the Edit commands, so a docked or floating editor copies and pastes the same way.
    _Use_decl_annotations_
    void ClipEditorController::CopyEventLaneSteps(size_t lane) noexcept
    {
        try
        {
            App().CopyPatternEventLaneSteps(PatternEventLaneContext(lane));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the event lane.")
    }

    _Use_decl_annotations_
    void ClipEditorController::PasteEventLaneSteps(size_t lane, bool asNewLane) noexcept
    {
        try
        {
            App().PastePatternEventLaneSteps(asNewLane, PatternEventLaneContext(lane));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the event lane.")
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::CopyPatternEventLaneSteps(seq::CommandContext const& context) noexcept
    {
        try
        {
            auto applicable = CheckEditCommandContext(context, true, false);

            if (!applicable.IsDone())
            {
                return applicable;
            }

            auto const clip = seq::FindClip(m_doc, context.Editor->ClipId);

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                return seq::CommandNotAvailable(seq::NoClipEditorMessageKey);
            }

            // Found by id: the lane can have moved since the command was captured.
            auto const found = FindEventLane(*clip->Pattern, context.Editing->PatternEventLaneId);

            if (found == SIZE_MAX)
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            auto copy = seq::CopyPatternEventLane(*clip->Pattern, found);

            if (!copy.has_value())
            {
                return seq::CommandNotAvailable(seq::EditSelectionMessageKey);
            }

            auto const name = EventLaneName(copy->Lane);

            // Kept here only: a copy of an event lane never pastes into a note lane, and what's on
            // the Windows clipboard stays as it was.
            m_patternEventLaneClipboard = std::move(copy);
            ShowMessage(res::FormatString(L"PatternStepsCopiedFormat", name));
            return seq::CommandDone();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the event lane.")
        return seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Copying the event lane threw.");
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PastePatternEventLaneSteps(bool asNewLane, seq::CommandContext const& context) noexcept
    {
        try
        {
            auto applicable = CheckEditCommandContext(context, true, false);

            if (!applicable.IsDone())
            {
                return applicable;
            }

            auto const clip = seq::FindClip(m_doc, context.Editor->ClipId);
            auto const& copied = context.Editing->PatternEventCopy;

            if (!copied.has_value() || clip == nullptr || !clip->Pattern.has_value())
            {
                return seq::CommandNotAvailable(seq::PasteFormatMessageKey);
            }

            auto const laneId = context.Editing->PatternEventLaneId;

            if (FindEventLane(*clip->Pattern, laneId) == SIZE_MAX)
            {
                return seq::CommandStale(seq::StaleReason::ObjectGone);
            }

            auto const copy = *copied;

            if (asNewLane)
            {
                if (clip->Pattern->EventLanes.size() >= seq::MaximumPatternEventLanes)
                {
                    ShowMessage(res::GetString(L"PatternPasteLaneNoRoom"));
                    return seq::CommandNotAvailable(L"PatternPasteLaneNoRoom");
                }

                return EditPattern(std::wstring{ res::GetString(L"UndoPasteLane") },
                    [copy](seq::PatternSettings& pattern) { seq::PasteAsNewEventLane(pattern, copy); }, context);
            }

            return EditPattern(std::wstring{ res::GetString(L"UndoPasteSteps") }, [copy, laneId](seq::PatternSettings& pattern)
            {
                if (auto const found = FindEventLane(pattern, laneId); found != SIZE_MAX)
                {
                    seq::PasteEventLaneSteps(pattern, found, copy);
                }
            }, context);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the event lane.")
        return seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting the event lane threw.");
    }

    // ---------------------------------------------------------------- the lane's menu

    _Use_decl_annotations_
    void ClipEditorController::ShowEventLaneMenu(size_t laneIndex, xaml::UIElement const& anchor, foundation::Point point)
    {
        auto const clip = seq::FindClip(App().m_doc, ClipId());

        if (clip == nullptr || !clip->Pattern.has_value() || laneIndex >= clip->Pattern->EventLanes.size())
        {
            return;
        }

        auto const& pattern = *clip->Pattern;
        auto const& lane = pattern.EventLanes[laneIndex];
        auto const laneId = lane.Id;
        auto const count = pattern.EventLanes.size();
        auto const hasSteps = !lane.Steps.empty();
        auto const currentName = EventLaneName(lane);

        auto unnamed = lane;
        unnamed.Name.clear();
        auto const defaultName = EventLaneName(unnamed);

        // The lane is found again by id once the menu has closed.
        auto const later = DeferClipEditorAction();
        auto const edit = [later, laneId](wchar_t const* undoKey, std::function<bool(seq::PatternSettings&, size_t)> change)
        {
            later([laneId, undoKey, change = std::move(change)](ClipEditorController& window)
            {
                window.EditEventLane(laneId, std::wstring{ res::GetString(undoKey) }, change);
            });
        };

        controls::MenuFlyout menu{};

        auto const add = [&menu](winrt::hstring const& text, wchar_t const* glyph, wchar_t const* helpKey, std::function<void()> action, bool enabled = true)
        {
            controls::MenuFlyoutItem item{};
            item.Text(text);
            item.IsEnabled(enabled);

            if (helpKey != nullptr)
            {
                controls::ToolTipService::SetToolTip(item, winrt::box_value(res::GetString(helpKey)));
                automation::AutomationProperties::SetHelpText(item, res::GetString(helpKey));
            }

            if (glyph != nullptr)
            {
                controls::FontIcon icon{};
                icon.Glyph(glyph);
                item.Icon(icon);
            }

            item.Click([action = std::move(action)](auto&&, auto&&) { action(); });
            menu.Items().Append(item);
            return item;
        };

        add(res::GetString(L"MenuRenamePatternLane"), L"\uE8AC", nullptr, [weak = WeakEditor(), edit, currentName, defaultName]()
        {
            if (auto strong = weak.get())
            {
                strong->App().ShowTextPrompt(res::GetString(L"PromptPatternLaneName"), winrt::hstring{ currentName }, [edit, defaultName](std::wstring const& text)
                {
                    edit(L"UndoPatternLane", [text, defaultName](seq::PatternSettings& edited, size_t index)
                    {
                        edited.EventLanes[index].Name = text == defaultName ? std::wstring{} : text.substr(0, 128);
                        return true;
                    });
                });
            }
        });

        // Push or pull, swing and step size for this lane (MainWindowPatternTiming.cpp).
        add(res::GetString(L"MenuPatternLaneTiming"), L"\uE823", nullptr, [later, laneId, point]()
        {
            later([laneId, point](ClipEditorController& window)
            {
                auto const current = seq::FindClip(window.App().m_doc, window.ClipId());

                if (current != nullptr && current->Pattern.has_value())
                {
                    if (auto const found = FindEventLane(*current->Pattern, laneId); found != SIZE_MAX)
                    {
                        window.ShowLaneTimingFlyout(found, point, true);
                    }
                }
            });
        });

        controls::ToggleMenuFlyoutItem mute{};
        mute.Text(res::GetString(L"MenuPatternEventLaneMute"));
        mute.IsChecked(lane.Muted);
        mute.Click([later, laneId](auto&&, auto&&)
        {
            later([laneId](ClipEditorController& window)
            {
                window.EditEventLane(laneId, std::wstring{ res::GetString(L"UndoPatternLane") }, [](seq::PatternSettings& edited, size_t index)
                {
                    edited.EventLanes[index].Muted = !edited.EventLanes[index].Muted;
                    return true;
                });
            });
        });
        menu.Items().Append(mute);

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        for (auto const by : { -1, 1 })
        {
            add(res::GetString(by < 0 ? L"MenuPatternShiftLeft" : L"MenuPatternShiftRight"), by < 0 ? L"\uE76B" : L"\uE76C", L"MenuPatternShiftHelp", [edit, by]()
            {
                edit(L"UndoShiftLane", [by](seq::PatternSettings& edited, size_t index) { return seq::ShiftEventLaneSteps(edited, index, by); });
            }, hasSteps);
        }

        add(res::GetString(L"MenuPatternReverse"), L"\uE8AB", L"MenuPatternReverseHelp", [edit]()
        {
            edit(L"UndoReverseLane", [](seq::PatternSettings& edited, size_t index) { return seq::ReverseEventLaneSteps(edited, index); });
        }, hasSteps);

        add(res::GetString(L"MenuPatternClearLane"), L"\uE894", L"MenuPatternClearLaneHelp", [edit]()
        {
            edit(L"UndoClearPatternLane", [](seq::PatternSettings& edited, size_t index) { return seq::ClearEventLaneSteps(edited, index); });
        }, hasSteps);

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        // Copies stay inside the app, and an event lane's never pastes into a note lane. These run
        // the same Edit commands as the keys, for this lane, in this editor.
        auto const captured = PatternEventLaneContext(laneIndex);
        auto const copied = App().m_patternEventLaneClipboard.has_value();
        auto const command = [&](wchar_t const* textKey, wchar_t const* helpKey, wchar_t const* glyph, std::wstring id, bool enabled)
        {
            auto entry = add(res::GetString(textKey), glyph, helpKey, [weak = WeakEditor(), captured, id]()
            {
                if (auto view = weak.get())
                {
                    view->App().InvokeApplicationCommandInContext(id, commandkit::Source::Menu, captured);
                }
            }, enabled);

            auto keys = App().m_commandRegistry.Effective(id);

            if (keys.empty() && id == L"clipboard.pastePatternSteps")
            {
                keys = App().m_commandRegistry.Effective(L"edit.paste");
            }

            if (!keys.empty())
            {
                entry.KeyboardAcceleratorTextOverride(commandkit::DisplayText(keys.front()));
            }

            if (m_owner)
            {
                automation::AutomationProperties::SetAutomationId(entry, winrt::hstring{ id + L"@pane.clipEditor:" + ClipId() });
            }
        };

        command(L"MenuPatternCopySteps", L"MenuPatternEventLaneCopyHelp", L"\uE8C8", L"edit.copy", true);
        command(L"MenuPatternPasteSteps", L"MenuPatternPasteHelp", L"\uE77F", L"clipboard.pastePatternSteps", copied);
        command(L"MenuPatternPasteLane", L"MenuPatternPasteLaneHelp", L"\uE77F", L"clipboard.pasteAsNewPatternLane", copied && count < seq::MaximumPatternEventLanes);

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        if (pattern.Mode == seq::PatternMode::Drums)
        {
            // A length of its own. Picking one turns on lanes keeping their own length.
            controls::MenuFlyoutSubItem steps{};
            steps.Text(res::GetString(L"MenuPatternLaneSteps"));

            auto const laneSteps = seq::LaneStepCount(pattern, lane);

            for (auto const length : EventLaneLengthChoices)
            {
                controls::RadioMenuFlyoutItem item{};
                item.Text(res::FormatString(L"MenuPatternLaneStepsFormat", static_cast<uint32_t>(length)));
                item.GroupName(L"PatternEventLaneSteps");
                item.IsChecked(laneSteps == length);
                item.Click([edit, length](auto&&, auto&&)
                {
                    edit(L"UndoPatternLane", [length](seq::PatternSettings& edited, size_t index)
                    {
                        edited.EventLanes[index].StepCount = length;
                        edited.LanesKeepLength = true;
                        return true;
                    });
                });

                steps.Items().Append(item);
            }

            menu.Items().Append(steps);
        }

        add(res::GetString(L"MenuMovePatternLaneUp"), L"\uE70E", nullptr, [edit]()
        {
            edit(L"UndoMovePatternLane", [](seq::PatternSettings& edited, size_t index) { return index > 0 && seq::MovePatternEventLane(edited, index, index - 1); });
        }, laneIndex > 0);

        add(res::GetString(L"MenuMovePatternLaneDown"), L"\uE70D", nullptr, [edit]()
        {
            edit(L"UndoMovePatternLane", [](seq::PatternSettings& edited, size_t index) { return seq::MovePatternEventLane(edited, index, index + 2); });
        }, laneIndex + 1 < count);

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        add(res::GetString(L"MenuDeletePatternLane"), L"\uE74D", nullptr, [later, laneId]()
        {
            later([laneId](ClipEditorController& window)
            {
                window.m_pattern.ClearSelection();
                window.EditEventLane(laneId, std::wstring{ res::GetString(L"UndoDeletePatternLane") }, [](seq::PatternSettings& edited, size_t index)
                {
                    edited.EventLanes.erase(edited.EventLanes.begin() + static_cast<ptrdiff_t>(index));
                    return true;
                });
            });
        });

        primitives::FlyoutShowOptions options{};
        options.Position(point);
        menu.ShowAt(anchor, options);
    }

    // ---------------------------------------------------------------- keys

    _Use_decl_annotations_
    bool ClipEditorController::OnPatternEventKey(winrt::Windows::System::VirtualKey key, bool shift) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || !m_pattern.HasEventSelection())
            {
                return false;
            }

            auto const& pattern = *clip->Pattern;
            auto const laneIndex = m_pattern.SelectedEventLane();
            auto const index = m_pattern.SelectedEventStep();
            auto const& lane = pattern.EventLanes[laneIndex];
            auto const laneId = lane.Id;
            auto const step = seq::FindEventStep(lane, index);
            auto const control = KeyIsDown(VirtualKey::Control);
            auto const alt = KeyIsDown(VirtualKey::Menu);

            auto const moved = [this]()
            {
                UpdatePatternInspector();
                InvalidateEditor();
                return true;
            };

            // The menu key and Shift+F10 open the lane's menu.
            if (key == VirtualKey::Application || (key == VirtualKey::F10 && shift))
            {
                ShowEventLaneMenu(laneIndex, m_editorCanvas, m_pattern.EventLaneMenuPoint(laneIndex));
                return true;
            }

            // Ctrl+Left and Ctrl+Right nudge a step that's on. A step that's off has nothing to nudge.
            if ((key == VirtualKey::Left || key == VirtualKey::Right) && control && !alt)
            {
                if (step == nullptr)
                {
                    return true;
                }

                auto const stepTicks = seq::LaneStepTicks(pattern, lane);
                auto const amount = shift ? int64_t{ 1 } : std::max<int64_t>(1, stepTicks / NudgeKeyParts);
                auto const reach = std::min<int64_t>(stepTicks / 2, INT16_MAX);
                auto const nudge = std::clamp<int64_t>(step->Nudge + (key == VirtualKey::Left ? -amount : amount), -reach, reach);

                if (nudge != step->Nudge)
                {
                    EditEventStep(ClipId(), laneId, index, std::wstring{ res::GetString(L"UndoNudge") }, [nudge](seq::PatternEventStep& edited) { edited.Nudge = static_cast<int16_t>(nudge); });
                }

                return true;
            }

            // Alt+Left and Alt+Right shift the lane's steps.
            if ((key == VirtualKey::Left || key == VirtualKey::Right) && alt && !control)
            {
                auto const by = key == VirtualKey::Left ? -1 : 1;
                EditEventLane(laneId, std::wstring{ res::GetString(L"UndoShiftLane") }, [by](seq::PatternSettings& edited, size_t at) { return seq::ShiftEventLaneSteps(edited, at, by); });
                return true;
            }

            // Ctrl+Up and Ctrl+Down change the value of a step that's on: a percent, a program or
            // a bend at a time, or ten with Shift.
            if ((key == VirtualKey::Up || key == VirtualKey::Down) && control && !alt)
            {
                if (step != nullptr)
                {
                    double minimum{};
                    double maximum{};
                    ValueRange(lane.Target, minimum, maximum);

                    auto const amount = (shift ? 10.0 : 1.0) * (key == VirtualKey::Up ? 1.0 : -1.0);
                    auto const units = std::clamp(std::round(seq::LaneValueToUnits(lane.Target, step->Value)) + amount, minimum, maximum);

                    if (auto const value = seq::UnitsToLaneValue(lane.Target, units); value.has_value() && *value != step->Value)
                    {
                        auto const changed = *value;
                        EditEventStep(ClipId(), laneId, index, std::wstring{ res::GetString(L"UndoEventStepValue") }, [changed](seq::PatternEventStep& edited) { edited.Value = changed; });
                    }
                }

                return true;
            }

            // Ctrl+C copies the lane's steps. Ctrl+V pastes them into the selected lane, and
            // Ctrl+Shift+V as a new lane. With nothing copied here, Ctrl+V pastes messages as before.
            // A docked or floating editor leaves these keys to the shell, which runs the same Edit
            // commands with this editor's captured event lane (MainWindowEditCommands.cpp).
            if (control && !alt && !m_owner)
            {
                if (key == VirtualKey::C)
                {
                    CopyEventLaneSteps(laneIndex);
                    return true;
                }

                if (key == VirtualKey::V && App().m_patternEventLaneClipboard.has_value())
                {
                    PasteEventLaneSteps(laneIndex, shift);
                    return true;
                }
            }

            switch (key)
            {
            case VirtualKey::Left:
                m_pattern.MoveEventSelection(-1, 0);
                return moved();

            case VirtualKey::Right:
                m_pattern.MoveEventSelection(1, 0);
                return moved();

            case VirtualKey::Down:
                m_pattern.MoveEventSelection(0, 1);
                return moved();

            case VirtualKey::Up:
            case VirtualKey::PageUp:
                // From the first event lane back to the note lanes.
                if (laneIndex == 0)
                {
                    m_pattern.LeaveEventLanes();
                }
                else
                {
                    m_pattern.MoveEventSelection(0, -1);
                }

                return moved();

            case VirtualKey::PageDown:
                m_pattern.MoveEventSelection(0, 1);
                return moved();

            case VirtualKey::Space:
            case VirtualKey::Enter:
            {
                auto const on = step == nullptr;
                auto const value = seq::DefaultEventValue(lane.Target);

                EditPattern(std::wstring{ res::GetString(L"UndoEditEventSteps") }, [laneIndex, index, on, value](seq::PatternSettings& edited)
                {
                    if (laneIndex < edited.EventLanes.size())
                    {
                        seq::SetEventStepOn(edited.EventLanes[laneIndex], index, on, value);
                    }
                });

                return true;
            }

            case VirtualKey::Delete:
            case VirtualKey::Back:
                if (step != nullptr)
                {
                    EditPattern(std::wstring{ res::GetString(L"UndoEditEventSteps") }, [laneIndex, index](seq::PatternSettings& edited)
                    {
                        if (laneIndex < edited.EventLanes.size())
                        {
                            seq::SetEventStepOn(edited.EventLanes[laneIndex], index, false, 0);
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
}
