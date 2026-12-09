// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Dynamics, variation and editing for patterns (design section 40). A Dynamics button in the
// pattern's header opens the ghost velocity, the accent amounts and Fill every. A Velocity bars
// button shows the strip under the steps. The step settings get a Level (Normal, Accent or Ghost),
// and the lane's menu gets Shift, Reverse, Random fill, Clear, Copy and Paste. Shift+click a step,
// or Shift+Space, goes through its levels; the keys for the rest are in OnPatternDynamicsKey.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipboardAccess.h"

#include "SequencePattern.h"
#include "SequencePatternDynamics.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // Ctrl+Up and Ctrl+Down change a step's velocity by about 8 of 127, or 1 with Shift.
        constexpr int32_t VelocityKeyStep = 8 * 516;
        constexpr int32_t VelocityKeyFineStep = 516;

        // The densities Random fill offers, in percent.
        constexpr std::array<uint8_t, 5> RandomFillDensities{ 10, 25, 40, 50, 75 };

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

        controls::NumberBox Number(wchar_t const* headerKey, wchar_t const* helpKey, double minimum, double maximum, double value)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.SmallChange(1);
            box.LargeChange(5);
            box.Value(value);
            box.Width(200);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            midiapp::UseTouchSpinButtons(box);
            Describe(box, res::GetString(headerKey), res::GetString(helpKey));
            return box;
        }

        bool KeyIsDown(winrt::Windows::System::VirtualKey key)
        {
            using winrt::Windows::UI::Core::CoreVirtualKeyStates;
            auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
            return (state & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
        }
    }

    _Use_decl_annotations_
    void MainWindow::SetPatternDynamicsStrings(seq::PatternStrings& strings)
    {
        strings.BadgeFill = res::GetString(L"PatternBadgeFill");
        strings.BadgeNotFill = res::GetString(L"PatternBadgeNotFill");
        strings.VelocityHint = res::GetString(L"PatternVelocityHint");
        strings.UndoAccentRow = res::GetString(L"UndoAccentRow");
        strings.UndoDrawVelocity = res::GetString(L"UndoDrawVelocity");

        // The editor belongs to this window and only calls this while it draws.
        strings.VelocityTitle = [this](seq::PatternLane const& lane)
        {
            auto const clip = seq::FindClip(m_doc, m_editorClipId);
            auto const mode = clip != nullptr && clip->Pattern.has_value() ? clip->Pattern->Mode : seq::PatternMode::Drums;
            auto const name = mode == seq::PatternMode::Melodic ? std::wstring{ res::GetString(L"PatternNoteRow") } : PatternLaneName(lane, mode);
            return std::wstring{ res::FormatString(L"PatternVelocityTitleFormat", name) };
        };
    }

    void MainWindow::AddPatternDynamicsButtons() noexcept
    {
        try
        {
            auto const style = RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallButtonStyle")).as<xaml::Style>();

            controls::FontIcon icon{};
            icon.Glyph(L"\uE995");
            icon.FontSize(12);

            controls::FontIcon chevron{};
            chevron.Glyph(L"\uE70D");
            chevron.FontSize(9);

            controls::StackPanel content{};
            content.Orientation(controls::Orientation::Horizontal);
            content.Spacing(6);
            content.Children().Append(icon);
            content.Children().Append(Text(res::GetString(L"PatternDynamicsTitle")));
            content.Children().Append(chevron);

            controls::Button button{};
            button.Style(style);
            button.Content(content);
            Describe(button, res::GetString(L"PatternDynamicsTitle"), res::GetString(L"PatternDynamicsButtonHelp"));

            // Built as it opens, from the pattern open then.
            controls::Flyout flyout{};
            flyout.Placement(controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
            flyout.Opening([weak = get_weak()](foundation::IInspectable const& sender, foundation::IInspectable const&)
            {
                try
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    auto const clip = seq::FindClip(strong->m_doc, strong->m_editorClipId);

                    if (clip == nullptr || !clip->Pattern.has_value())
                    {
                        return;
                    }

                    auto const& pattern = *clip->Pattern;
                    auto const clipId = clip->Id;

                    // Each change is one undo step, after the control's event, on the pattern it was opened for.
                    auto const edit = [weak, clipId](std::function<void(seq::PatternSettings&)> change)
                    {
                        if (auto s = weak.get())
                        {
                            s->DispatcherQueue().TryEnqueue([weak, clipId, change]()
                            {
                                try
                                {
                                    if (auto t = weak.get(); t && t->m_editorClipId == clipId)
                                    {
                                        t->EditPattern(std::wstring{ res::GetString(L"UndoPatternDynamics") }, change);
                                    }
                                }
                                MIDIAPP_CATCH_AND_LOG(L"Unable to change the pattern's dynamics.")
                            });
                        }
                    };

                    // A number box that sets one of the pattern's amounts.
                    auto const amount = [&edit](wchar_t const* headerKey, wchar_t const* helpKey, uint8_t minimum, uint8_t maximum, uint8_t value, uint8_t seq::PatternSettings::* field)
                    {
                        auto box = Number(headerKey, helpKey, minimum, maximum, value);
                        box.ValueChanged([edit, minimum, maximum, field](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
                        {
                            auto const value = args.NewValue();

                            if (std::isfinite(value) && value != args.OldValue())
                            {
                                auto const set = static_cast<uint8_t>(std::clamp<long>(std::lround(value), minimum, maximum));
                                edit([set, field](seq::PatternSettings& edited) { edited.*field = set; });
                            }
                        });

                        return box;
                    };

                    controls::StackPanel panel{};
                    panel.Spacing(10);
                    panel.MaxWidth(340);

                    auto heading = Text(res::GetString(L"PatternDynamicsTitle"), 14);
                    heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                    panel.Children().Append(heading);
                    panel.Children().Append(Text(res::GetString(L"PatternDynamicsHelp")));

                    panel.Children().Append(amount(L"PatternGhostVelocity", L"PatternGhostVelocityHelp",
                        seq::MinimumGhostVelocity, seq::MaximumGhostVelocity, pattern.GhostVelocity, &seq::PatternSettings::GhostVelocity));
                    panel.Children().Append(amount(L"PatternAccentAmount", L"PatternAccentAmountHelp", 0, 100, pattern.AccentAmount, &seq::PatternSettings::AccentAmount));

                    if (pattern.Mode == seq::PatternMode::Drums)
                    {
                        panel.Children().Append(amount(L"PatternAccentRowAmount", L"PatternAccentRowAmountHelp", 0, 100, pattern.AccentRowAmount, &seq::PatternSettings::AccentRowAmount));
                    }

                    panel.Children().Append(amount(L"PatternFillEvery", L"PatternFillEveryHelp",
                        seq::MinimumFillEvery, seq::MaximumFillEvery, pattern.FillEvery, &seq::PatternSettings::FillEvery));

                    auto keys = Text(res::GetString(L"PatternDynamicsKeys"), 11);
                    keys.Foreground(strong->BrushFor(strong->m_palette.Text3));
                    panel.Children().Append(keys);

                    sender.as<controls::Flyout>().Content(panel);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the pattern's dynamics.")
            });

            button.Flyout(flyout);
            m_patternDynamicsButton = button;
            PatternToolbarItems().Children().Append(button);

            // The velocity strip under the steps.
            primitives::ToggleButton bars{};
            bars.Style(RootGrid().Resources().Lookup(winrt::box_value(L"SubtleSmallToggleStyle")).try_as<xaml::Style>());
            bars.Content(Text(res::GetString(L"PatternVelocityBars")));
            Describe(bars, res::GetString(L"PatternVelocityBars"), res::GetString(L"PatternVelocityBarsHelp"));
            bars.Click([weak = get_weak()](foundation::IInspectable const& sender, xaml::RoutedEventArgs const&)
            {
                try
                {
                    if (auto strong = weak.get())
                    {
                        auto const checked = sender.as<primitives::ToggleButton>().IsChecked();
                        strong->m_pattern.ShowVelocityStrip(checked != nullptr && checked.Value());
                        strong->InvalidateEditor();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to show the velocity bars.")
            });

            m_patternVelocityToggle = bars;
            PatternToolbarItems().Children().Append(bars);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add the dynamics buttons.")
    }

    void MainWindow::UpdatePatternDynamicsButtons() noexcept
    {
        try
        {
            if (m_patternVelocityToggle != nullptr)
            {
                m_patternVelocityToggle.IsChecked(m_pattern.VelocityStripShown());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the pattern's dynamics.")
    }

    _Use_decl_annotations_
    void MainWindow::AddStepDynamicsSettings(
        seq::PatternStep const& step,
        std::function<void(xaml::UIElement const&, double)> const& section,
        std::function<void(std::wstring, std::function<void(seq::PatternStep&)>)> const& stepEdit)
    {
        controls::ComboBox level{};
        level.Header(winrt::box_value(res::GetString(L"PatternLevel")));
        level.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        midiapp::AppendChoice(level.Items(), res::GetString(L"PatternLevelNormal"));
        midiapp::AppendChoice(level.Items(), res::GetString(L"PatternAccent"));
        midiapp::AppendChoice(level.Items(), res::GetString(L"PatternLevelGhost"));
        level.SelectedIndex(static_cast<int32_t>(seq::LevelOf(step)));
        Describe(level, res::GetString(L"PatternLevel"), res::GetString(L"PatternLevelHelp"));

        level.SelectionChanged([stepEdit](foundation::IInspectable const& box, auto&&)
        {
            auto const selected = box.as<controls::ComboBox>().SelectedIndex();

            if (selected >= 0 && selected <= static_cast<int32_t>(seq::StepLevel::Ghost))
            {
                stepEdit(std::wstring{ res::GetString(L"UndoStepLevel") }, [selected](seq::PatternStep& edited)
                {
                    seq::SetLevel(edited, static_cast<seq::StepLevel>(selected));
                });
            }
        });

        section(level, 10);
    }

    _Use_decl_annotations_
    bool MainWindow::OnPatternLevelClick(seq::PatternHit const& hit) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            auto const clip = seq::FindClip(m_doc, m_editorClipId);

            if (!KeyIsDown(VirtualKey::Shift) || KeyIsDown(VirtualKey::Control) || clip == nullptr || !clip->Pattern.has_value() ||
                hit.Lane >= clip->Pattern->Lanes.size())
            {
                return false;
            }

            auto const& lane = clip->Pattern->Lanes[hit.Lane];
            auto const note = clip->Pattern->Mode == seq::PatternMode::Melodic ? m_pattern.NextNote() : lane.Note;
            auto const wasOff = seq::FindStep(lane, hit.Step) == nullptr;
            auto const laneIndex = hit.Lane;
            auto const index = hit.Step;

            m_pattern.Select(laneIndex, index);

            EditPattern(std::wstring{ res::GetString(L"UndoStepLevel") }, [laneIndex, index, note](seq::PatternSettings& pattern)
            {
                seq::CycleStepLevel(pattern, laneIndex, index, note);
            });

            if (wasOff)
            {
                HearPatternStep(note, 0xFFFF);
            }

            UpdatePatternInspector();
            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    bool MainWindow::OnPatternDynamicsKey(winrt::Windows::System::VirtualKey key, bool shift) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            auto const clip = seq::FindClip(m_doc, m_editorClipId);

            if (clip == nullptr || !clip->Pattern.has_value() || !m_pattern.HasSelection())
            {
                return false;
            }

            auto const& pattern = *clip->Pattern;
            auto const laneIndex = m_pattern.SelectedLane();
            auto const index = m_pattern.SelectedStep();
            auto const control = KeyIsDown(VirtualKey::Control);
            auto const alt = KeyIsDown(VirtualKey::Menu);
            auto const step = seq::FindStep(pattern.Lanes[laneIndex], index);

            // Shift+Space and Shift+Enter go through the step's levels, as Shift+click does.
            if ((key == VirtualKey::Space || key == VirtualKey::Enter) && shift && !control && !alt)
            {
                auto const note = pattern.Mode == seq::PatternMode::Melodic ? m_pattern.NextNote() : pattern.Lanes[laneIndex].Note;
                auto const wasOff = step == nullptr;

                EditPattern(std::wstring{ res::GetString(L"UndoStepLevel") }, [laneIndex, index, note](seq::PatternSettings& edited)
                {
                    seq::CycleStepLevel(edited, laneIndex, index, note);
                });

                if (wasOff)
                {
                    HearPatternStep(note, 0xFFFF);
                }

                return true;
            }

            // Ctrl+Up and Ctrl+Down: the step's velocity.
            if ((key == VirtualKey::Up || key == VirtualKey::Down) && control && !alt)
            {
                if (step != nullptr)
                {
                    auto const amount = (shift ? VelocityKeyFineStep : VelocityKeyStep) * (key == VirtualKey::Up ? 1 : -1);
                    auto const velocity = static_cast<uint16_t>(std::clamp(static_cast<int32_t>(step->Velocity) + amount, 1, 65535));

                    if (velocity != step->Velocity)
                    {
                        EditSelectedStep(std::wstring{ res::GetString(L"UndoStepVelocity") }, [velocity](seq::PatternStep& edited) { edited.Velocity = velocity; });
                    }
                }

                return true;
            }

            // Alt+Left and Alt+Right shift the lane's steps.
            if ((key == VirtualKey::Left || key == VirtualKey::Right) && alt && !control)
            {
                auto const by = key == VirtualKey::Left ? -1 : 1;
                EditPattern(std::wstring{ res::GetString(L"UndoShiftLane") }, [laneIndex, by](seq::PatternSettings& edited) { seq::ShiftLaneSteps(edited, laneIndex, by); });
                return true;
            }

            // A marks the accent row where the selected step starts.
            if (key == VirtualKey::A && !control && !alt && !shift && pattern.Mode == seq::PatternMode::Drums)
            {
                auto const at = m_pattern.PatternStepAt(laneIndex, index);
                EditPattern(std::wstring{ res::GetString(L"UndoAccentRow") }, [at](seq::PatternSettings& edited) { seq::ToggleAccentRow(edited, at); });
                return true;
            }

            // Ctrl+C copies the lane's steps. Ctrl+V pastes them into the selected lane, and
            // Ctrl+Shift+V as a new lane. With nothing copied here, Ctrl+V pastes messages as before.
            if (key == VirtualKey::C && control && !alt)
            {
                CopyPatternLaneSteps(laneIndex);
                return true;
            }

            if (key == VirtualKey::V && control && !alt && m_patternLaneClipboard.has_value())
            {
                PastePatternLaneSteps(laneIndex, shift);
                return true;
            }

            return false;
        }
        catch (...)
        {
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::EditPatternLane(std::wstring const& laneId, std::wstring const& name, std::function<bool(seq::PatternSettings&, size_t)> const& change) noexcept
    {
        try
        {
            // The lane is found by id: an undo can move it.
            EditPattern(name, [&](seq::PatternSettings& pattern)
            {
                auto const found = std::find_if(pattern.Lanes.begin(), pattern.Lanes.end(), [&laneId](seq::PatternLane const& lane) { return lane.Id == laneId; });

                if (found != pattern.Lanes.end())
                {
                    change(pattern, static_cast<size_t>(std::distance(pattern.Lanes.begin(), found)));
                }
            });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::CopyPatternLaneSteps(size_t lane, std::optional<seq::CommandContext> context,
        seq::CommandCompletion complete)
    {
        auto strong = get_strong();
        try
        {
            auto command = context ? std::move(*context) : CaptureEditCommandContext(CaptureApplicationCommandContext());
            auto applicable = CheckEditCommandContext(command, true, false);
            if (!applicable.IsDone()) { complete(std::move(applicable)); co_return; }
            auto const clip = seq::FindClip(m_doc, command.Editor->ClipId);

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                complete(seq::CommandNotAvailable(seq::NoClipEditorMessageKey));
                co_return;
            }
            if (context)
            {
                auto const found = std::find_if(clip->Pattern->Lanes.begin(), clip->Pattern->Lanes.end(),
                    [&](seq::PatternLane const& value) { return value.Id == command.Editing->PatternLaneId; });
                if (found == clip->Pattern->Lanes.end()) { complete(seq::CommandStale(seq::StaleReason::ObjectGone)); co_return; }
                lane = static_cast<size_t>(std::distance(clip->Pattern->Lanes.begin(), found));
            }

            auto copy = seq::CopyPatternLane(*clip->Pattern, lane);

            if (!copy.has_value())
            {
                complete(seq::CommandNotAvailable(seq::EditSelectionMessageKey));
                co_return;
            }

            // A picture of the lane for people goes on the Windows clipboard. Pasting reads only
            // the copy kept here.
            auto const name = clip->Pattern->Mode == seq::PatternMode::Melodic ? std::wstring{ res::GetString(L"PatternNoteRow") } : PatternLaneName(copy->Lane, clip->Pattern->Mode);
            auto const text = seq::PatternLaneText(*copy, name);
            winrt::Windows::ApplicationModel::DataTransfer::DataPackage package{};
            package.SetText(text);
            auto const published = co_await seq::clipboard::PublishAsync(std::move(package));
            auto result = seq::FinishClipboardCommand(published, false, [&]()
            {
                return CheckEditCommandContext(command, true, false);
            }, [&]()
            {
                m_patternLaneClipboard = std::move(copy);
                return seq::CommandDone();
            });
            if (!result.IsDone())
            {
                ShowMessage(res::GetString(result.MessageKey));
                complete(std::move(result));
                co_return;
            }

            ShowMessage(res::FormatString(L"PatternStepsCopiedFormat", name));
            complete(std::move(result));
            co_return;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the lane.")
        ShowMessage(res::GetString(seq::ClipboardCopyFailedMessageKey));
        complete(seq::ClipboardPublicationFailed(false));
    }

    _Use_decl_annotations_
    seq::CommandResult MainWindow::PastePatternLaneSteps(size_t lane, bool asNewLane,
        std::optional<seq::CommandContext> context) noexcept
    {
        try
        {
            if (context)
            {
                auto applicable = CheckEditCommandContext(*context, true, false);
                if (!applicable.IsDone()) { return applicable; }
            }
            auto const clip = seq::FindClip(m_doc, context ? context->Editor->ClipId : m_editorClipId);
            auto const copied = context ? context->Editing->PatternCopy : m_patternLaneClipboard;

            if (!copied || clip == nullptr || !clip->Pattern.has_value())
            {
                return seq::CommandNotAvailable(seq::PasteFormatMessageKey);
            }
            if (context)
            {
                auto const found = std::find_if(clip->Pattern->Lanes.begin(), clip->Pattern->Lanes.end(),
                    [&](seq::PatternLane const& value) { return value.Id == context->Editing->PatternLaneId; });
                if (found == clip->Pattern->Lanes.end()) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                lane = static_cast<size_t>(std::distance(clip->Pattern->Lanes.begin(), found));
                if (asNewLane && clip->Pattern->Mode != seq::PatternMode::Drums)
                {
                    return seq::CommandNotAvailable(seq::PasteFormatMessageKey);
                }
            }
            if (lane >= clip->Pattern->Lanes.size()) { return seq::CommandNotAvailable(seq::EditSelectionMessageKey); }

            auto const copy = *copied;

            // A melodic pattern has one lane, so there it pastes into that lane.
            if (asNewLane && clip->Pattern->Mode == seq::PatternMode::Drums)
            {
                if (clip->Pattern->Lanes.size() >= seq::MaximumPatternLanes)
                {
                    ShowMessage(res::GetString(L"PatternPasteLaneNoRoom"));
                    return seq::CommandNotAvailable(L"PatternPasteLaneNoRoom");
                }

                return EditPattern(std::wstring{ res::GetString(L"UndoPasteLane") },
                    [copy](seq::PatternSettings& pattern) { seq::PasteAsNewLane(pattern, copy); }, context);
            }

            auto const laneId = clip->Pattern->Lanes[lane].Id;
            return EditPattern(std::wstring{ res::GetString(L"UndoPasteSteps") }, [copy, laneId](seq::PatternSettings& pattern)
            {
                auto const found = std::find_if(pattern.Lanes.begin(), pattern.Lanes.end(),
                    [&](seq::PatternLane const& value) { return value.Id == laneId; });
                if (found != pattern.Lanes.end())
                {
                    seq::PasteLaneSteps(pattern, static_cast<size_t>(std::distance(pattern.Lanes.begin(), found)), copy);
                }
            }, context);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to paste the steps.")
        return seq::CommandFailed(seq::ClipboardFailedMessageKey, L"Pasting the pattern lane threw.");
    }

    _Use_decl_annotations_
    void MainWindow::AddLaneEditingItems(controls::MenuFlyout const& menu, size_t laneIndex)
    {
        auto const clip = seq::FindClip(m_doc, m_editorClipId);

        if (clip == nullptr || !clip->Pattern.has_value() || laneIndex >= clip->Pattern->Lanes.size())
        {
            return;
        }

        auto const& pattern = *clip->Pattern;
        auto const laneId = pattern.Lanes[laneIndex].Id;
        auto const hasSteps = !pattern.Lanes[laneIndex].Steps.empty();
        auto const note = pattern.Mode == seq::PatternMode::Melodic ? m_pattern.NextNote() : pattern.Lanes[laneIndex].Note;
        auto weak = get_weak();

        // Run from the menu, after it has closed.
        auto const later = [weak](std::function<void(MainWindow&)> action)
        {
            if (auto strong = weak.get())
            {
                strong->DispatcherQueue().TryEnqueue([weak, action]()
                {
                    try
                    {
                        if (auto again = weak.get())
                        {
                            action(*again);
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane.")
                });
            }
        };

        auto const item = [&menu](wchar_t const* textKey, wchar_t const* helpKey, wchar_t const* glyph, wchar_t const* keysKey, bool enabled, std::function<void()> action)
        {
            controls::MenuFlyoutItem entry{};
            entry.Text(res::GetString(textKey));
            entry.IsEnabled(enabled);
            controls::ToolTipService::SetToolTip(entry, winrt::box_value(res::GetString(helpKey)));
            automation::AutomationProperties::SetHelpText(entry, res::GetString(helpKey));

            if (keysKey != nullptr)
            {
                entry.KeyboardAcceleratorTextOverride(res::GetString(keysKey));
            }

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            entry.Icon(icon);
            entry.Click([action](auto&&, auto&&) { action(); });
            menu.Items().Append(entry);
        };

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        for (auto const by : { -1, 1 })
        {
            item(by < 0 ? L"MenuPatternShiftLeft" : L"MenuPatternShiftRight", L"MenuPatternShiftHelp", by < 0 ? L"\uE76B" : L"\uE76C",
                by < 0 ? L"MenuPatternShiftLeftKeys" : L"MenuPatternShiftRightKeys", hasSteps, [later, laneId, by]()
            {
                later([laneId, by](MainWindow& window)
                {
                    window.EditPatternLane(laneId, std::wstring{ res::GetString(L"UndoShiftLane") }, [by](seq::PatternSettings& pattern, size_t index) { return seq::ShiftLaneSteps(pattern, index, by); });
                });
            });
        }

        item(L"MenuPatternReverse", L"MenuPatternReverseHelp", L"\uE8AB", nullptr, hasSteps, [later, laneId]()
        {
            later([laneId](MainWindow& window)
            {
                window.EditPatternLane(laneId, std::wstring{ res::GetString(L"UndoReverseLane") }, [](seq::PatternSettings& pattern, size_t index) { return seq::ReverseLaneSteps(pattern, index); });
            });
        });

        // Random fill, at a density. Each pick rolls a new seed, so picking it again gives a new
        // fill, and undo brings back the steps before.
        controls::MenuFlyoutSubItem random{};
        random.Text(res::GetString(L"MenuPatternRandomFill"));
        controls::ToolTipService::SetToolTip(random, winrt::box_value(res::GetString(L"MenuPatternRandomFillHelp")));
        automation::AutomationProperties::SetHelpText(random, res::GetString(L"MenuPatternRandomFillHelp"));

        controls::FontIcon dice{};
        dice.Glyph(L"\uE8B1");
        random.Icon(dice);

        for (auto const density : RandomFillDensities)
        {
            controls::MenuFlyoutItem entry{};
            entry.Text(res::FormatString(L"MenuPatternRandomFillFormat", static_cast<uint32_t>(density)));
            entry.Click([later, laneId, density, note](auto&&, auto&&)
            {
                later([laneId, density, note](MainWindow& window)
                {
                    auto const seed = seq::MakeSeed();
                    window.EditPatternLane(laneId, std::wstring{ res::GetString(L"UndoRandomFill") }, [density, seed, note](seq::PatternSettings& pattern, size_t index)
                    {
                        return seq::RandomFillLane(pattern, index, density, seed, note);
                    });
                });
            });

            random.Items().Append(entry);
        }

        menu.Items().Append(random);

        item(L"MenuPatternClearLane", L"MenuPatternClearLaneHelp", L"\uE894", nullptr, hasSteps, [later, laneId]()
        {
            later([laneId](MainWindow& window)
            {
                window.EditPatternLane(laneId, std::wstring{ res::GetString(L"UndoClearPatternLane") }, [](seq::PatternSettings& pattern, size_t index) { return seq::ClearLaneSteps(pattern, index); });
            });
        });

        menu.Items().Append(controls::MenuFlyoutSeparator{});

        item(L"MenuPatternCopySteps", L"MenuPatternCopyHelp", L"\uE8C8", L"MenuPatternCopyKeys", true, [later, laneId]()
        {
            later([laneId](MainWindow& window)
            {
                if (auto const clip = seq::FindClip(window.m_doc, window.m_editorClipId); clip != nullptr && clip->Pattern.has_value())
                {
                    auto const& lanes = clip->Pattern->Lanes;
                    auto const found = std::find_if(lanes.begin(), lanes.end(), [&laneId](seq::PatternLane const& lane) { return lane.Id == laneId; });

                    if (found != lanes.end())
                    {
                        window.CopyPatternLaneSteps(static_cast<size_t>(std::distance(lanes.begin(), found)));
                    }
                }
            });
        });

        auto const copied = m_patternLaneClipboard.has_value();

        for (auto const asNewLane : { false, true })
        {
            if (asNewLane && pattern.Mode != seq::PatternMode::Drums)
            {
                continue;
            }

            item(asNewLane ? L"MenuPatternPasteLane" : L"MenuPatternPasteSteps", asNewLane ? L"MenuPatternPasteLaneHelp" : L"MenuPatternPasteHelp", L"\uE77F",
                asNewLane ? L"MenuPatternPasteLaneKeys" : L"MenuPatternPasteKeys", copied && (!asNewLane || pattern.Lanes.size() < seq::MaximumPatternLanes),
                [later, laneId, asNewLane]()
            {
                later([laneId, asNewLane](MainWindow& window)
                {
                    if (auto const clip = seq::FindClip(window.m_doc, window.m_editorClipId); clip != nullptr && clip->Pattern.has_value())
                    {
                        auto const& lanes = clip->Pattern->Lanes;
                        auto const found = std::find_if(lanes.begin(), lanes.end(), [&laneId](seq::PatternLane const& lane) { return lane.Id == laneId; });

                        if (found != lanes.end())
                        {
                            window.PastePatternLaneSteps(static_cast<size_t>(std::distance(lanes.begin(), found)), asNewLane);
                        }
                    }
                });
            });
        }
    }
}
