// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Lines, curves and LFO shapes on an automation lane (design section 7): the lane menu's items,
// the two dialogs, and the commands that open them. The math is in LaneShapes.cpp. A track's lane
// works on the loop range, and a clip's own lane on the whole clip.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "LaneShapes.h"
#include "SequenceEventList.h"
#include "SequencePatternEvents.h"
#include "SequenceRender.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double LaneShapeDialogWidth = 340.0;

        wchar_t const* LineShapeKey(_In_ seq::LaneLineShape shape) noexcept
        {
            switch (shape)
            {
            case seq::LaneLineShape::EaseIn: return L"LaneLineShapeEaseIn";
            case seq::LaneLineShape::EaseOut: return L"LaneLineShapeEaseOut";
            case seq::LaneLineShape::SCurve: return L"LaneLineShapeSCurve";
            case seq::LaneLineShape::Exponential: return L"LaneLineShapeExponential";
            default: return L"LaneLineShapeStraight";
            }
        }

        wchar_t const* FillShapeKey(_In_ seq::LaneFillShape shape) noexcept
        {
            switch (shape)
            {
            case seq::LaneFillShape::Triangle: return L"LaneFillShapeTriangle";
            case seq::LaneFillShape::SawUp: return L"LaneFillShapeSawUp";
            case seq::LaneFillShape::SawDown: return L"LaneFillShapeSawDown";
            case seq::LaneFillShape::Square: return L"LaneFillShapeSquare";
            case seq::LaneFillShape::RandomSteps: return L"LaneFillShapeRandom";
            default: return L"LaneFillShapeSine";
            }
        }

        wchar_t const* FillRateKey(_In_ seq::LaneFillRate rate) noexcept
        {
            switch (rate)
            {
            case seq::LaneFillRate::FourBars: return L"LaneFillRateFourBars";
            case seq::LaneFillRate::TwoBars: return L"LaneFillRateTwoBars";
            case seq::LaneFillRate::Half: return L"LaneFillRateHalf";
            case seq::LaneFillRate::Quarter: return L"LaneFillRateQuarter";
            case seq::LaneFillRate::Eighth: return L"LaneFillRateEighth";
            case seq::LaneFillRate::Sixteenth: return L"LaneFillRateSixteenth";
            default: return L"LaneFillRateOneBar";
            }
        }

        // The values a lane shows and takes, the same as its point menu: percent, plus or minus
        // percent from the center for pitch bend, and the program counted from 1.
        struct UnitRange
        {
            double Minimum{ 0.0 };
            double Maximum{ 100.0 };
        };

        UnitRange UnitsOf(_In_ seq::LaneTarget target) noexcept
        {
            switch (target)
            {
            case seq::LaneTarget::Program: return UnitRange{ 1.0, 128.0 };
            case seq::LaneTarget::PitchBend: return UnitRange{ -100.0, 100.0 };
            default: return UnitRange{ 0.0, 100.0 };
            }
        }

        // What someone typed, in range, as a lane value. A blank box keeps the value it started with.
        uint32_t ValueFromBox(_In_ controls::NumberBox const& box, _In_ seq::LaneTarget target, _In_ uint32_t fallback) noexcept
        {
            auto const units = box.Value();

            if (!std::isfinite(units))
            {
                return fallback;
            }

            auto const range = UnitsOf(target);
            return seq::UnitsToLaneValue(target, std::clamp(units, range.Minimum, range.Maximum)).value_or(fallback);
        }

        controls::NumberBox MakeNumberBox(_In_ wchar_t const* headerKey, _In_ double minimum, _In_ double maximum, _In_ double value, _In_ double step)
        {
            controls::NumberBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.Minimum(minimum);
            box.Maximum(maximum);
            box.Value(value);
            box.SmallChange(step);
            box.LargeChange(step * 10.0);
            box.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Inline);
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            return box;
        }

        controls::NumberBox MakeUnitsBox(_In_ wchar_t const* headerKey, _In_ seq::LaneTarget target, _In_ uint32_t value)
        {
            auto const range = UnitsOf(target);
            auto const whole = target == seq::LaneTarget::Program;
            auto units = seq::LaneValueToUnits(target, value);
            units = whole ? std::round(units) : std::round(units * 10.0) / 10.0;

            auto box = MakeNumberBox(headerKey, range.Minimum, range.Maximum, units, 1.0);
            box.ValidationMode(controls::NumberBoxValidationMode::InvalidInputOverwritten);
            return box;
        }

        controls::ComboBox MakeChoices(_In_ wchar_t const* headerKey, _In_ std::vector<wchar_t const*> const& keys, _In_ int32_t selected)
        {
            controls::ComboBox box{};
            box.Header(winrt::box_value(res::GetString(headerKey)));
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            for (auto const key : keys)
            {
                midiapp::AppendChoice(box.Items(), res::GetString(key));
            }

            box.SelectedIndex(selected);
            return box;
        }

        controls::TextBlock MakeCaption(_In_ winrt::hstring const& text)
        {
            controls::TextBlock caption{};
            caption.Text(text);
            caption.TextWrapping(xaml::TextWrapping::Wrap);
            return caption;
        }

        template <typename T, size_t N>
        T ChoiceAt(_In_ T const (&order)[N], _In_ int32_t index, _In_ T fallback) noexcept
        {
            return index >= 0 && static_cast<size_t>(index) < N ? order[index] : fallback;
        }
    }

    // ---------------------------------------------------------------- where a shape goes

    _Use_decl_annotations_
    std::optional<MainWindow::LaneShapeSpan> MainWindow::LaneShapeSpanFor(std::wstring const& ownerId) const
    {
        LaneShapeSpan span{};

        if (auto const track = seq::FindTrack(m_doc, ownerId); track != nullptr)
        {
            // A track's lane is shaped over the loop range: the time the person has marked out.
            span.From = std::min(m_loopStart, m_loopEnd);
            span.To = std::max(m_loopStart, m_loopEnd);

            // Points closer together than the device takes them would only be thrown away.
            if (auto const interval = m_directory->Lookup(track->Destination.Endpoint, track->Destination.Group).AutomationIntervalMilliseconds; interval > 0)
            {
                span.DeviceStepTicks = seq::LaneStepTicks(seq::FastestTempo(m_doc.Tempo), interval);
            }
        }
        else if (auto const clip = seq::FindClip(m_doc, ownerId); clip != nullptr)
        {
            // A clip's own lane is shaped over the whole clip. Which device it reaches depends on
            // where it's placed, so the spacing is the grid's.
            span.From = 0;
            span.To = clip->Length;
            span.WholeClip = true;
        }
        else
        {
            return std::nullopt;
        }

        if (span.To <= span.From)
        {
            return std::nullopt;
        }

        return span;
    }

    _Use_decl_annotations_
    std::optional<std::pair<std::wstring, std::wstring>> MainWindow::ShapeCommandLane(xaml::XamlRoot const& root) const
    {
        // A clip editor's lane, when the editor the command came from has one picked.
        if (auto const editor = FocusedClipEditor(root); editor != nullptr && !editor->ClipId().empty())
        {
            auto const& strip = editor->m_clipLanes;
            auto const clip = seq::FindClip(m_doc, editor->ClipId());

            if (clip != nullptr && !clip->Lanes.empty() && (strip.HasSelection() || strip.HasKeyboardFocus()))
            {
                auto const index = strip.HasSelection() ? strip.SelectedLane() : strip.CurrentLane();

                if (index < clip->Lanes.size())
                {
                    return std::pair{ editor->ClipId(), clip->Lanes[index].Id };
                }
            }
        }

        // Otherwise the track lane last clicked.
        if (!m_selectedLaneTrackId.empty() && !m_selectedLaneId.empty())
        {
            if (auto const track = seq::FindTrack(m_doc, m_selectedLaneTrackId); track != nullptr && seq::FindLane(track->Lanes, m_selectedLaneId) != nullptr)
            {
                return std::pair{ m_selectedLaneTrackId, m_selectedLaneId };
            }
        }

        return std::nullopt;
    }

    // ---------------------------------------------------------------- the lane's menu

    _Use_decl_annotations_
    void MainWindow::AddLaneShapeItems(controls::MenuFlyout const& menu, std::wstring const& ownerId, std::wstring const& laneId)
    {
        auto const weak = get_weak();
        auto const hasSpan = LaneShapeSpanFor(ownerId).has_value();

        // The shape Ctrl+Shift+drag draws.
        controls::MenuFlyoutSubItem shapes{};
        shapes.Text(res::GetString(L"MenuLaneLineShape"));

        for (auto const shape : seq::LaneLineShapeOrder)
        {
            controls::RadioMenuFlyoutItem item{};
            item.Text(res::GetString(LineShapeKey(shape)));
            item.GroupName(L"LaneLineShape");
            item.IsChecked(m_laneLineShape == shape);
            item.Click([weak, shape](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_laneLineShape = shape;
                }
            });
            shapes.Items().Append(item);
        }

        menu.Items().Append(shapes);

        auto const addDialogItem = [&](wchar_t const* textKey, wchar_t const* glyph, bool fill)
        {
            controls::MenuFlyoutItem item{};
            item.Text(res::GetString(textKey));
            item.IsEnabled(hasSpan);

            controls::FontIcon icon{};
            icon.Glyph(glyph);
            item.Icon(icon);

            item.Click([weak, ownerId, laneId, fill](auto&&, auto&&)
            {
                try
                {
                    if (auto s = weak.get())
                    {
                        auto const root = s->Content() != nullptr ? s->Content().XamlRoot() : nullptr;
                        s->ShowLaneShapeDialog(fill, ownerId, laneId, root, s->ReadApplicationCommandContext(root), seq::CommandCompletion{});
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to open a lane shape dialog.")
            });

            menu.Items().Append(item);
        };

        addDialogItem(L"MenuDrawLaneLine", L"\uE76D", false);
        addDialogItem(L"MenuFillLaneWithShape", L"\uE9D9", true);
    }

    // ---------------------------------------------------------------- the commands

    _Use_decl_annotations_
    void MainWindow::RunLaneShapeCommand(bool fill, xaml::XamlRoot const& root, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        try
        {
            auto const lane = ShapeCommandLane(root);

            if (!lane.has_value())
            {
                complete(seq::CommandNotAvailable(L"LaneShapeNoLane"));
                return;
            }

            ShowLaneShapeDialog(fill, lane->first, lane->second, root, std::move(context), complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                complete(seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Starting a lane shape command failed."));
            }
            CATCH_LOG()
        }
    }

    // ---------------------------------------------------------------- the dialogs

    _Use_decl_annotations_
    void MainWindow::ShowLaneShapeDialog(bool fill, std::wstring const& ownerId, std::wstring const& laneId, xaml::XamlRoot const& root, seq::CommandContext context, seq::CommandCompletion complete) noexcept
    {
        auto const show = [](winrt::weak_ref<MainWindow> weak, bool fill, std::wstring ownerId, std::wstring laneId, xaml::XamlRoot root, seq::CommandContext context, seq::CommandCompletion complete) -> winrt::fire_and_forget
        {
            try
            {
                auto strong = weak.get();

                if (strong == nullptr || strong->m_closing)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (root == nullptr || root.Content() == nullptr)
                {
                    complete(seq::CommandNotAvailable(L"ShellHostUnavailable"));
                    co_return;
                }

                if (!strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (context.Document != strong->m_document.Id())
                {
                    complete(seq::CommandStale(seq::StaleReason::DocumentChanged));
                    co_return;
                }

                auto const lanes = strong->LanesOwnedBy(ownerId);
                auto const lane = lanes != nullptr ? seq::FindLane(*lanes, laneId) : nullptr;

                if (lane == nullptr)
                {
                    complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                    co_return;
                }

                auto const span = strong->LaneShapeSpanFor(ownerId);

                if (!span.has_value())
                {
                    strong->ShowMessage(res::GetString(L"LaneShapeNoSpan"));
                    auto refused = seq::CommandNotAvailable(L"LaneShapeNoSpan");
                    refused.MessageShown = true;
                    complete(std::move(refused));
                    co_return;
                }

                auto const target = lane->Target;
                auto const range = UnitsOf(target);
                auto const minimumValue = seq::UnitsToLaneValue(target, range.Minimum).value_or(0u);
                auto const maximumValue = seq::UnitsToLaneValue(target, range.Maximum).value_or(0xFFFFFFFFu);

                controls::StackPanel panel{};
                panel.Spacing(12);
                panel.MinWidth(LaneShapeDialogWidth);

                // Where the shape goes, which the person can't change here: the loop range or the clip.
                auto const label = strong->LaneName(*lane, strong->LanePlayer(ownerId));
                auto const where = span->WholeClip ?
                    res::FormatString(L"LaneShapeSpanClipFormat", label) :
                    res::FormatString(L"LaneShapeSpanFormat", label,
                        seq::FormatBarsBeatsTicks(strong->m_doc.Meter, span->From), seq::FormatBarsBeatsTicks(strong->m_doc.Meter, span->To));
                panel.Children().Append(MakeCaption(where));

                // The line's controls.
                controls::ComboBox lineShape{ nullptr };
                controls::NumberBox startBox{ nullptr };
                controls::NumberBox endBox{ nullptr };

                // The fill's.
                controls::ComboBox fillShape{ nullptr };
                controls::ComboBox fillRate{ nullptr };
                controls::NumberBox lowBox{ nullptr };
                controls::NumberBox highBox{ nullptr };
                controls::NumberBox phaseBox{ nullptr };
                controls::NumberBox seedBox{ nullptr };

                auto const startValue = seq::LaneValueAt(*lane, span->From).value_or(minimumValue);
                auto const endValue = seq::LaneValueAt(*lane, span->To).value_or(maximumValue);

                if (!fill)
                {
                    std::vector<wchar_t const*> keys{};
                    int32_t selected{ 0 };

                    for (auto const shape : seq::LaneLineShapeOrder)
                    {
                        if (shape == strong->m_laneLineShape)
                        {
                            selected = static_cast<int32_t>(keys.size());
                        }

                        keys.push_back(LineShapeKey(shape));
                    }

                    lineShape = MakeChoices(L"LaneLineShapeHeader", keys, selected);
                    startBox = MakeUnitsBox(L"LaneLineStartHeader", target, startValue);
                    endBox = MakeUnitsBox(L"LaneLineEndHeader", target, endValue);

                    panel.Children().Append(lineShape);
                    panel.Children().Append(startBox);
                    panel.Children().Append(endBox);
                }
                else
                {
                    std::vector<wchar_t const*> shapeKeys{};

                    for (auto const shape : seq::LaneFillShapeOrder)
                    {
                        shapeKeys.push_back(FillShapeKey(shape));
                    }

                    std::vector<wchar_t const*> rateKeys{};
                    int32_t oneBar{ 0 };

                    for (auto const rate : seq::LaneFillRateOrder)
                    {
                        if (rate == seq::LaneFillRate::OneBar)
                        {
                            oneBar = static_cast<int32_t>(rateKeys.size());
                        }

                        rateKeys.push_back(FillRateKey(rate));
                    }

                    fillShape = MakeChoices(L"LaneFillShapeHeader", shapeKeys, 0);
                    fillRate = MakeChoices(L"LaneFillRateHeader", rateKeys, oneBar);
                    lowBox = MakeUnitsBox(L"LaneFillLowHeader", target, minimumValue);
                    highBox = MakeUnitsBox(L"LaneFillHighHeader", target, maximumValue);
                    phaseBox = MakeNumberBox(L"LaneFillPhaseHeader", 0.0, 359.0, 0.0, 15.0);
                    seedBox = MakeNumberBox(L"LaneFillSeedHeader", 1.0, 65535.0, 1.0, 1.0);
                    seedBox.Visibility(xaml::Visibility::Collapsed);

                    // The seed only matters to random steps, and the phase doesn't matter to them.
                    fillShape.SelectionChanged([phaseBox, seedBox](winrt::Windows::Foundation::IInspectable const& sender, auto&&)
                    {
                        try
                        {
                            auto const box = sender.try_as<controls::ComboBox>();
                            if (!box) { return; }
                            auto const random = ChoiceAt(seq::LaneFillShapeOrder, box.SelectedIndex(), seq::LaneFillShape::Sine) == seq::LaneFillShape::RandomSteps;
                            seedBox.Visibility(random ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                            phaseBox.Visibility(random ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                        }
                        CATCH_LOG()
                    });

                    panel.Children().Append(fillShape);
                    panel.Children().Append(fillRate);
                    panel.Children().Append(lowBox);
                    panel.Children().Append(highBox);
                    panel.Children().Append(phaseBox);
                    panel.Children().Append(seedBox);
                    panel.Children().Append(MakeCaption(res::GetString(L"LaneFillTempoNote")));
                }

                controls::ContentDialog dialog{};
                dialog.XamlRoot(root);
                dialog.Title(winrt::box_value(res::GetString(fill ? L"LaneFillTitle" : L"LaneLineTitle")));
                dialog.Content(panel);
                dialog.PrimaryButtonText(res::GetString(L"DialogOk"));
                dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Primary);
                dialog.RequestedTheme(strong->RootGrid().ActualTheme());

                // A host that closes under the dialog takes the dialog with it, so the command still
                // gets its answer.
                xaml::FrameworkElement::Unloaded_revoker hostUnloaded{};

                if (auto const host = root.Content().try_as<xaml::FrameworkElement>())
                {
                    hostUnloaded = host.Unloaded(winrt::auto_revoke, [weakDialog = winrt::make_weak(dialog)](auto&&, auto&&) noexcept
                    {
                        try
                        {
                            if (auto const shown = weakDialog.get())
                            {
                                shown.Hide();
                            }
                        }
                        CATCH_LOG()
                    });
                }

                auto const song = strong->m_document.Id();

                // The window can close while the dialog is up. The dialog doesn't keep it open.
                strong = nullptr;

                auto const result = co_await dialog.ShowAsync();
                hostUnloaded.revoke();

                strong = weak.get();

                if (strong == nullptr || !strong->IsShellCommandTargetCurrent(context, root))
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Closing));
                    co_return;
                }

                if (result != controls::ContentDialogResult::Primary)
                {
                    complete(seq::CommandCanceled(seq::CanceledReason::Person));
                    co_return;
                }

                if (seq::CommandResult stale{}; !strong->StillApplies(fill ? L"automation.fillWithShape" : L"automation.drawLine", seq::EditPreconditions{ .Document = song }, &stale))
                {
                    if (stale.Status == seq::CommandStatus::Stale) { stale.MessageShown = true; }
                    complete(std::move(stale));
                    co_return;
                }

                // The loop range or the clip can have changed while the dialog was open.
                auto const now = strong->LaneShapeSpanFor(ownerId);

                if (!now.has_value())
                {
                    complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                    co_return;
                }

                auto applied{ false };
                auto tooMany{ false };
                seq::CommandResult done{};

                if (!fill)
                {
                    auto const shape = ChoiceAt(seq::LaneLineShapeOrder, lineShape.SelectedIndex(), seq::LaneLineShape::Straight);
                    auto const from = ValueFromBox(startBox, target, startValue);
                    auto const to = ValueFromBox(endBox, target, endValue);
                    auto const spacing = seq::LaneShapeSpacingTicks(now->To - now->From, now->DeviceStepTicks);

                    strong->m_laneLineShape = shape;
                    done = strong->EditLanes(ownerId, std::wstring{ res::GetString(L"UndoDrawLine") }, [&](std::vector<seq::AutomationLane>& edited)
                    {
                        if (auto const found = seq::FindLane(edited, laneId); found != nullptr)
                        {
                            seq::ApplyLaneLine(*found, shape, now->From, from, now->To, to, spacing);
                            applied = true;
                        }
                    });
                }
                else
                {
                    seq::LaneFillSettings settings{};
                    settings.Shape = ChoiceAt(seq::LaneFillShapeOrder, fillShape.SelectedIndex(), seq::LaneFillShape::Sine);
                    settings.CycleTicks = seq::LaneFillCycleTicks(strong->m_doc.Meter, now->From,
                        ChoiceAt(seq::LaneFillRateOrder, fillRate.SelectedIndex(), seq::LaneFillRate::OneBar));
                    settings.Low = ValueFromBox(lowBox, target, minimumValue);
                    settings.High = ValueFromBox(highBox, target, maximumValue);
                    settings.Phase = std::isfinite(phaseBox.Value()) ? std::clamp(phaseBox.Value(), 0.0, 359.0) / 360.0 : 0.0;
                    settings.Seed = std::isfinite(seedBox.Value()) ? static_cast<uint32_t>(std::clamp(std::llround(seedBox.Value()), 1LL, 65535LL)) : 1u;

                    // Smooth shapes take a point at least every 1/32 note, or as often as the device
                    // takes them when that's less often. The fill has its own limit on the count.
                    settings.SpacingTicks = std::max(seq::LaneShapeGridTicks, now->DeviceStepTicks);

                    // Nothing is committed when the shape would take too many points.
                    auto const lanesNow = strong->LanesOwnedBy(ownerId);
                    auto const laneNow = lanesNow != nullptr ? seq::FindLane(*lanesNow, laneId) : nullptr;

                    if (laneNow != nullptr)
                    {
                        auto trial = *laneNow;
                        tooMany = !seq::ApplyLaneFill(trial, settings, now->From, now->To);
                    }

                    if (laneNow != nullptr && !tooMany)
                    {
                        done = strong->EditLanes(ownerId, std::wstring{ res::GetString(L"UndoFillLane") }, [&](std::vector<seq::AutomationLane>& edited)
                        {
                            if (auto const found = seq::FindLane(edited, laneId); found != nullptr)
                            {
                                applied = seq::ApplyLaneFill(*found, settings, now->From, now->To);
                            }
                        });
                    }
                }

                if (tooMany)
                {
                    strong->ShowMessage(res::GetString(L"LaneFillTooManyPoints"));
                    auto refused = seq::CommandFailed(L"LaneFillTooManyPoints", L"The filled shape would take too many points.");
                    refused.MessageShown = true;
                    complete(std::move(refused));
                    co_return;
                }

                if (!applied)
                {
                    complete(seq::CommandStale(seq::StaleReason::ObjectGone));
                    co_return;
                }

                complete(std::move(done));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to shape an automation lane.")

            // Every other way out has answered already, so a completion still waiting here means
            // something threw.
            if (complete)
            {
                try
                {
                    auto const window = weak.get();
                    complete(window == nullptr || window->m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                        seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Shaping an automation lane failed."));
                }
                CATCH_LOG()
            }
        };

        try
        {
            show(get_weak(), fill, ownerId, laneId, root, std::move(context), complete);
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            try
            {
                complete(m_closing ? seq::CommandCanceled(seq::CanceledReason::Closing) :
                    seq::CommandFailed(seq::UnexpectedFailureMessageKey, L"Opening a lane shape dialog failed."));
            }
            CATCH_LOG()
        }
    }
}
