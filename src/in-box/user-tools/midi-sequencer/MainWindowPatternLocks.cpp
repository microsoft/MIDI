// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Step locks in the selected step's settings (SequencePatternLocks.h): each lock's target, number,
// value and, for a channel controller, what it goes back to afterward. Add lock and Remove lock
// change the step. Every change is one undo step, like the step's other settings.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "SequencePatternEvents.h"
#include "SequencePatternLocks.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // The targets in the order the list shows them.
        constexpr std::array<seq::LaneTarget, 3> LockKinds{ seq::LaneTarget::Controller, seq::LaneTarget::Registered, seq::LaneTarget::Assignable };

        // What a new lock changes first: brightness, then resonance, pan, volume and modulation.
        constexpr std::array<uint8_t, 5> FirstLockControllers{ 74, 71, 10, 7, 1 };

        uint8_t MostNumber(_In_ seq::LaneTarget target) noexcept
        {
            return target == seq::LaneTarget::Controller ? uint8_t{ 127 } : uint8_t{ 255 };
        }

        // Changes the lock with this target and number in place, so the list keeps its order. Does
        // nothing when the step has no such lock, or another lock already has the new target and number.
        void ReplaceLock(_Inout_ seq::PatternStep& step, _In_ seq::LaneTarget target, _In_ uint8_t number, _In_ seq::StepLock const& replacement) noexcept
        {
            auto const moves = replacement.Target != target || replacement.Number != number;

            if (moves && seq::FindStepLock(step, replacement.Target, replacement.Number) != nullptr)
            {
                return;
            }

            for (size_t i = 0; i < std::min<size_t>(step.LockCount, step.Locks.size()); ++i)
            {
                if (step.Locks[i].Target == target && step.Locks[i].Number == number)
                {
                    step.Locks[i] = replacement;
                    return;
                }
            }
        }

        // A controller the step doesn't lock yet, starting with the usual ones.
        uint8_t FreeController(_In_ seq::PatternStep const& step) noexcept
        {
            for (auto const controller : FirstLockControllers)
            {
                if (seq::FindStepLock(step, seq::LaneTarget::Controller, controller) == nullptr)
                {
                    return controller;
                }
            }

            for (uint16_t controller = 0; controller <= 127; ++controller)
            {
                if (seq::FindStepLock(step, seq::LaneTarget::Controller, static_cast<uint8_t>(controller)) == nullptr)
                {
                    return static_cast<uint8_t>(controller);
                }
            }

            return 0;
        }

        double Percent(_In_ uint32_t value) noexcept
        {
            return std::round(seq::LaneValueToUnits(seq::LaneTarget::Controller, value) * 10.0) / 10.0;
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::AddStepLockSettings(
        seq::PatternSettings const& pattern,
        seq::PatternStep const& step,
        std::function<void(xaml::UIElement const&, double)> const& section,
        std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit)
    {
        auto const heading = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const later = DeferClipEditorAction();

        auto const text = [](winrt::hstring const& value, media::Brush const& brush)
        {
            controls::TextBlock block{};
            block.Text(value);
            block.FontSize(12);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            block.Foreground(brush);
            return block;
        };

        auto const describe = [](xaml::UIElement const& element, winrt::hstring const& name, winrt::hstring const& help)
        {
            automation::AutomationProperties::SetName(element, name);
            automation::AutomationProperties::SetHelpText(element, help);
            controls::ToolTipService::SetToolTip(element, winrt::box_value(help));
        };

        auto const numberBox = [](winrt::hstring const& header, double minimum, double maximum, double value, double smallChange)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(header));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(smallChange);
            box.LargeChange(smallChange * 10);
            box.Value(value);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            midiapp::UseTouchSpinButtons(box);
            return box;
        };

        section(text(res::GetString(L"PatternLocks"), heading), 14);
        section(text(res::GetString(L"PatternLocksHelp"), secondary), 2);

        for (size_t i = 0; i < std::min<size_t>(step.LockCount, step.Locks.size()); ++i)
        {
            auto const lock = step.Locks[i];
            auto const target = lock.Target;
            auto const number = lock.Number;

            controls::StackPanel panel{};
            panel.Spacing(4);

            // What it sends.
            controls::ComboBox kind{};
            kind.Header(winrt::box_value(res::FormatString(L"PatternLockFormat", static_cast<uint32_t>(i + 1))));
            kind.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            midiapp::AppendChoice(kind.Items(), res::GetString(L"PatternLockKindController"));
            midiapp::AppendChoice(kind.Items(), res::GetString(L"PatternLockKindRegistered"));
            midiapp::AppendChoice(kind.Items(), res::GetString(L"PatternLockKindAssignable"));
            kind.SelectedIndex(static_cast<int32_t>(std::distance(LockKinds.begin(), std::find(LockKinds.begin(), LockKinds.end(), target))));
            describe(kind, res::FormatString(L"PatternLockFormat", static_cast<uint32_t>(i + 1)), res::GetString(L"PatternLockKindHelp"));
            kind.SelectionChanged([stepEdit, lock](foundation::IInspectable const& sender, auto&&)
            {
                auto const selected = sender.as<controls::ComboBox>().SelectedIndex();

                if (selected < 0 || static_cast<size_t>(selected) >= LockKinds.size() || LockKinds[static_cast<size_t>(selected)] == lock.Target)
                {
                    return;
                }

                auto changed = lock;
                changed.Target = LockKinds[static_cast<size_t>(selected)];
                changed.Number = std::min(lock.Number, MostNumber(changed.Target));

                stepEdit(std::wstring{ res::GetString(L"UndoStepLock") }, [lock, changed](seq::PatternStep& edited)
                {
                    ReplaceLock(edited, lock.Target, lock.Number, changed);
                });
            });
            panel.Children().Append(kind);

            // Which controller.
            auto numberEntry = numberBox(res::GetString(target == seq::LaneTarget::Controller ? L"PatternLockController" : L"PatternLockPerNoteNumber"),
                0, MostNumber(target), number, 1);
            numberEntry.ValueChanged([stepEdit, lock](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
            {
                auto const typed = args.NewValue();

                if (!std::isfinite(typed) || typed == args.OldValue())
                {
                    return;
                }

                auto changed = lock;
                changed.Number = static_cast<uint8_t>(std::clamp<long>(std::lround(typed), 0, MostNumber(lock.Target)));

                stepEdit(std::wstring{ res::GetString(L"UndoStepLock") }, [lock, changed](seq::PatternStep& edited)
                {
                    ReplaceLock(edited, lock.Target, lock.Number, changed);
                });
            });
            panel.Children().Append(numberEntry);

            // Its value, in percent like an event lane's.
            auto valueEntry = numberBox(res::GetString(L"PatternLockValue"), 0, 100, Percent(lock.Value), 1);
            valueEntry.ValueChanged([stepEdit, lock](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
            {
                auto const typed = args.NewValue();
                auto const value = std::isfinite(typed) && typed != args.OldValue() ? seq::UnitsToLaneValue(seq::LaneTarget::Controller, typed) : std::nullopt;

                if (!value.has_value())
                {
                    return;
                }

                auto changed = lock;
                changed.Value = *value;

                stepEdit(std::wstring{ res::GetString(L"UndoStepLock") }, [lock, changed](seq::PatternStep& edited)
                {
                    ReplaceLock(edited, lock.Target, lock.Number, changed);
                });
            });
            panel.Children().Append(valueEntry);

            // A channel controller goes back afterward. It's the pattern's own setting, for every
            // step that locks the controller. On a MIDI 1.0 device a per-note controller becomes a
            // channel controller when there's one with the same meaning, and is left out when not.
            if (auto const controller = seq::LockChannelController(lock, false); controller.has_value())
            {
                if (target != seq::LaneTarget::Controller)
                {
                    panel.Children().Append(text(res::FormatString(L"PatternLockMidi1FallbackFormat", static_cast<uint32_t>(*controller)), secondary));
                }

                auto restore = numberBox(res::FormatString(L"PatternLockRestoreFormat", static_cast<uint32_t>(*controller)), 0, 100,
                    Percent(seq::LockRestoreValue(pattern, *controller)), 1);
                describe(restore, res::FormatString(L"PatternLockRestoreFormat", static_cast<uint32_t>(*controller)), res::GetString(L"PatternLockRestoreHelp"));
                restore.ValueChanged([later, cc = *controller](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                {
                    auto const typed = args.NewValue();
                    auto const value = std::isfinite(typed) && typed != args.OldValue() ? seq::UnitsToLaneValue(seq::LaneTarget::Controller, typed) : std::nullopt;

                    if (!value.has_value())
                    {
                        return;
                    }

                    later([cc, restored = *value](ClipEditorController& window)
                    {
                        window.EditPattern(std::wstring{ res::GetString(L"UndoLockRestore") }, [cc, restored](seq::PatternSettings& edited)
                        {
                            seq::SetLockRestore(edited, cc, restored);
                        });
                    });
                });
                panel.Children().Append(restore);
            }
            else
            {
                panel.Children().Append(text(res::GetString(L"PatternLockMidi1LeftOut"), secondary));
            }

            controls::Button remove{};
            remove.Content(winrt::box_value(res::GetString(L"PatternLockRemove")));
            automation::AutomationProperties::SetName(remove, res::FormatString(L"PatternLockRemoveNameFormat", static_cast<uint32_t>(i + 1)));
            remove.Click([stepEdit, target, number](auto&&, auto&&)
            {
                stepEdit(std::wstring{ res::GetString(L"UndoRemoveStepLock") }, [target, number](seq::PatternStep& edited)
                {
                    seq::RemoveStepLock(edited, target, number);
                });
            });
            panel.Children().Append(remove);

            section(panel, 8);
        }

        controls::Button add{};
        add.Content(winrt::box_value(res::GetString(L"PatternLockAdd")));
        add.IsEnabled(step.LockCount < seq::MaximumStepLocks);
        describe(add, res::GetString(L"PatternLockAdd"), res::FormatString(L"PatternLockAddHelpFormat", static_cast<uint32_t>(seq::MaximumStepLocks)));
        add.Click([stepEdit](auto&&, auto&&)
        {
            stepEdit(std::wstring{ res::GetString(L"UndoAddStepLock") }, [](seq::PatternStep& edited)
            {
                seq::StepLock lock{};
                lock.Target = seq::LaneTarget::Controller;
                lock.Number = FreeController(edited);
                seq::SetStepLock(edited, lock);
            });
        });
        section(add, 8);
    }
}
