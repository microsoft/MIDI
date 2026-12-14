// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Strum's strum card (comp 10, card 6): the shape chips, and the curve, which now shows the
// whole strum. Each string's note sits where it sounds against the beat, with the time along the
// bottom and the strings named up the side. The green beat line is where On the beat puts the
// first, middle or last note; Bass on the beat pins the lowest dot to it with the rest after it,
// and dims On the beat. Dot sizes show louder
// first strings, set with the slider at the right. Faint extra strums show how far a loose hand
// wanders. The end dot sets the strum time and the diamond the bend; the arrow keys do the same.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "MainWindowStrumParts.h"
#include "SequenceStrum.h"
#include "StringResources.h"
#include "StrumLane.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double CurveHeight = 212.0;
        constexpr float PlotLeft = 70.0f;
        constexpr float PlotRight = 92.0f;
        constexpr float PlotTop = 22.0f;
        constexpr float PlotBottom = 34.0f;

        constexpr float TimeGrab = 12.0f;
        constexpr float BendGrab = 10.0f;
        constexpr int32_t BendKeyStep = 5;

        enum class CurveDrag : uint8_t
        {
            Nothing,
            Time,
            Bend,
        };

        struct CurveState
        {
            ::midisequencer::StrumShape Shape{ ::midisequencer::StrumShape::SpeedingUp };
            uint8_t Bend{ 50 };
            double Spread{ 35.0 };
            double Most{ 150.0 };
            bool Ticks{ false };
            size_t Strings{ 6 };
            std::vector<std::wstring> Names{};
            ::midisequencer::StrumLands Lands{ ::midisequencer::StrumLands::First };
            bool KeepBass{ false };
            double Tilt{ 0.0 };
            double Hand{ 0.0 };

            CurveDrag Dragging{ CurveDrag::Nothing };
            float StartX{ 0.0f };
            float StartY{ 0.0f };
            uint8_t StartBend{ 0 };
            double StartSpread{ 0.0 };
        };

        // Where everything on the curve is, for drawing and for finding what's under the pointer.
        struct CurveGeometry
        {
            ::midisequencer::CurveSpan Span{};
            float Usable{ 1.0f };
            float RowGap{ 1.0f };
            std::vector<::midisequencer::CurveDot> Dots{};
            std::vector<foundation::Point> Points{};
            size_t TimeDot{ 0 };
            size_t BendDot{ 0 };

            float XOf(_In_ double at) const noexcept
            {
                return PlotLeft + static_cast<float>((at - Span.From) / (Span.To - Span.From)) * Usable;
            }

            double AtOf(_In_ float x) const noexcept
            {
                return Span.From + static_cast<double>((x - PlotLeft) / Usable) * (Span.To - Span.From);
            }
        };

        CurveGeometry Measure(_In_ CurveState const& state, _In_ float width, _In_ float height)
        {
            CurveGeometry geometry{};
            geometry.Span = ::midisequencer::StrumCurveSpan(state.Lands, state.Most);
            geometry.Usable = std::max(1.0f, width - PlotLeft - PlotRight);
            geometry.RowGap = (height - PlotTop - PlotBottom) / static_cast<float>(std::max<size_t>(2, state.Strings) - 1);
            geometry.Dots = ::midisequencer::StrumCurveDots(state.Shape, state.Bend / 100.0, state.Spread, state.Strings, state.Lands, state.KeepBass, state.Tilt);
            geometry.TimeDot = ::midisequencer::StrumTimeDot(state.Lands, state.KeepBass, state.Strings);

            auto const middle = (state.Strings - 1) / 2;
            geometry.BendDot = geometry.Dots[middle].Pinned ? middle + 1 : middle;

            for (size_t i = 0; i < geometry.Dots.size(); ++i)
            {
                geometry.Points.push_back(foundation::Point{ geometry.XOf(geometry.Dots[i].At), height - PlotBottom - geometry.RowGap * static_cast<float>(i) });
            }

            return geometry;
        }

        float Distance(_In_ foundation::Point a, _In_ foundation::Point b) noexcept
        {
            return std::hypot(a.X - b.X, a.Y - b.Y);
        }

        std::wstring StrumTimeText(_In_ double spread, _In_ bool ticks)
        {
            return std::wstring{ res::FormatString(ticks ? L"StrumSpreadTicksFormat" : L"StrumSpreadMsFormat", std::lround(spread)) };
        }

        winrt::hstring CurveSays(_In_ CurveState const& state)
        {
            std::wstring const time{ res::FormatString(state.Ticks ? L"StrumTimeTicksSpoken" : L"StrumTimeMsSpoken", std::lround(state.Spread)) };
            return res::FormatString(L"StrumCurveSaysFormat", time, static_cast<int32_t>(state.Bend));
        }

        // The same few faint strums every time, so the drawing doesn't flicker.
        struct Wander
        {
            uint32_t Seed{ 7 };

            double Next() noexcept
            {
                Seed = Seed * 1664525u + 1013904223u;
                return static_cast<double>(Seed >> 8) / 16777216.0;
            }
        };
    }

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeStrumCurveCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const inTicks = generator.StrumInTicks;

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the title, and the strum's unit

        controls::Grid top{};
        AddColumns(top, { Star(), xaml::GridLengthHelper::Auto() });
        top.Children().Append(Heading(res::GetString(L"StrumTheStrum"), label));

        auto unit = MakeSegmented(res::GetString(L"StrumMeasure"), { res::GetString(L"StrumMeasureMs"), res::GetString(L"StrumMeasureTicksShort") }, inTicks ? 1 : 0, L"strum:unit", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.StrumInTicks = chosen == 1; });
        });
        controls::ToolTipService::SetToolTip(unit, winrt::box_value(res::GetString(L"StrumMeasureHelp")));
        controls::Grid::SetColumn(unit, 1);
        top.Children().Append(unit);
        content.Children().Append(top);

        // ---- the shapes

        winrt::midisequencer::WrapPanel shapes{};
        automation::AutomationProperties::SetName(shapes, res::GetString(L"StrumShape"));

        for (size_t i = 0; i < StrumShapeKeys.size(); ++i)
        {
            auto const help = res::GetString(std::wstring{ StrumShapeKeys[i] } + L"Help");
            auto chip = MakeChip(res::GetString(StrumShapeKeys[i]), static_cast<size_t>(generator.StrumCurve) == i, [edit, i](bool)
            {
                edit([i](seq::GeneratorSettings& edited) { edited.StrumCurve = static_cast<seq::StrumShape>(i); });
            });
            chip.Margin(xaml::Thickness{ 0, 0, 6, 0 });
            automation::AutomationProperties::SetHelpText(chip, help);
            automation::AutomationProperties::SetPositionInSet(chip, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(chip, static_cast<int32_t>(StrumShapeKeys.size()));
            controls::ToolTipService::SetToolTip(chip, winrt::box_value(help));
            shapes.Children().Append(chip);
        }

        AttachGeneratorControllerMenu(shapes, seq::GeneratorControlStrumShape);
        content.Children().Append(shapes);

        // ---- the curve

        auto state = std::make_shared<CurveState>();
        state->Shape = generator.StrumCurve;
        state->Bend = std::min<uint8_t>(generator.StrumBend, 100);
        state->Ticks = inTicks;
        state->Spread = inTicks ? generator.StrumSpreadTicks : generator.StrumSpreadMs;
        state->Most = inTicks ? (state->Spread <= 240.0 ? 240.0 : seq::MaximumStrumSpreadTicks) : (state->Spread <= 150.0 ? 150.0 : seq::MaximumStrumSpreadMs);
        state->Lands = seq::StrumLandsInUse(generator.StrumLand, generator.StrumKeepBass);
        state->KeepBass = generator.StrumKeepBass;
        state->Tilt = std::clamp<int32_t>(generator.StrumTilt, -50, 50);
        state->Hand = std::min<uint8_t>(generator.StrumHand, 100);

        // The strings by name on a guitar or a ukulele; a harp shows eight, anything else four.
        std::wstring names{};

        switch (generator.Instrument)
        {
        case seq::StrumInstrument::Guitar:
            names = res::GetString(L"StrumGuitarStringNames");
            break;

        case seq::StrumInstrument::Ukulele:
            names = res::GetString(L"StrumUkuleleStringNames");
            break;

        default:
            break;
        }

        for (size_t from = 0; !names.empty() && from <= names.size();)
        {
            auto const comma = names.find(L',', from);
            state->Names.push_back(names.substr(from, comma == std::wstring::npos ? std::wstring::npos : comma - from));

            if (comma == std::wstring::npos)
            {
                break;
            }

            from = comma + 1;
        }

        state->Strings = !state->Names.empty() ? state->Names.size() : generator.Instrument == seq::StrumInstrument::Harp ? 8 : 4;

        auto curve = MakeGeneratorCanvas([weak, state](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();

            if (!s || width <= PlotLeft + PlotRight)
            {
                return;
            }

            auto const& colors = s->App().m_palette;
            auto const geometry = Measure(*state, width, height);
            auto const small = CanvasFormat(10);
            auto const bottom = height - PlotBottom;

            ds.FillRoundedRectangle(0, 0, width, height, 6, 6, colors.LaneBackground);

            // The time along the bottom.
            auto const step = state->Most <= 160.0 ? 20.0 : state->Most <= 300.0 ? 40.0 : 100.0;
            auto centered = CanvasFormat(10);
            centered.HorizontalAlignment(canvasText::CanvasHorizontalAlignment::Center);

            for (auto at = std::ceil(geometry.Span.From / step) * step; at <= geometry.Span.To + 0.01; at += step)
            {
                auto const x = geometry.XOf(at);
                ds.DrawLine(x, PlotTop - 6, x, bottom + 4, colors.Divider, 1.0f);
                ds.DrawText(winrt::hstring{ std::to_wstring(std::lround(at)) }, x, bottom + 8, colors.Text3, centered);
            }

            ds.DrawText(res::GetString(state->Ticks ? L"StrumAxisTicks" : L"StrumAxisMs"), width - PlotRight + 10, bottom + 8, colors.Text3, small);

            // The strings, lowest at the bottom, named.
            auto nameFormat = CanvasFormat(11);
            nameFormat.HorizontalAlignment(canvasText::CanvasHorizontalAlignment::Right);

            for (size_t i = 0; i < state->Strings; ++i)
            {
                auto const y = bottom - geometry.RowGap * static_cast<float>(i);
                ds.DrawLine(PlotLeft - 8, y, width - PlotRight + 6, y, seq::WithAlpha(colors.Text3, 0.35), 1.0f);

                if (i < state->Names.size())
                {
                    ds.DrawText(winrt::hstring{ state->Names[i] }, PlotLeft - 16, y - 8, colors.Text2, nameFormat);
                }
            }

            // The beat.
            auto const beatX = geometry.XOf(0.0);
            ds.DrawLine(beatX, PlotTop - 14, beatX, bottom + 6, colors.Play, 2.0f);
            ds.DrawText(res::GetString(L"StrumBeatLabel"), beatX + 5, PlotTop - 18, colors.Play, CanvasFormat(10, true));

            // How far a loose hand wanders: a few faint strums around the real one.
            if (state->Hand > 0)
            {
                Wander wander{};
                auto const loose = state->Hand / 100.0;

                for (int ghost = 0; ghost < 5; ++ghost)
                {
                    auto const off = (wander.Next() - 0.5) * 2.0 * loose * state->Most * 0.04;
                    auto const stretch = 1.0 + (wander.Next() - 0.5) * loose * 0.5;
                    std::optional<foundation::Point> previous{};

                    for (size_t i = 0; i < geometry.Dots.size(); ++i)
                    {
                        foundation::Point point{ geometry.XOf(geometry.Dots[i].At * stretch + off), geometry.Points[i].Y };

                        if (previous.has_value())
                        {
                            ds.DrawLine(previous->X, previous->Y, point.X, point.Y, seq::WithAlpha(colors.Accent, 0.16), 1.2f);
                        }

                        previous = point;
                    }
                }
            }

            // Each string's note, joined along the shape; the dot's size is how loud it is.
            for (size_t i = 1; i < geometry.Points.size(); ++i)
            {
                auto const a = geometry.Points[i - 1];
                auto const b = geometry.Points[i];
                ds.DrawLine(a.X, a.Y, b.X, b.Y, seq::WithAlpha(colors.Accent, 0.6), 1.6f);
            }

            for (size_t i = 0; i < geometry.Points.size(); ++i)
            {
                auto const loud = static_cast<float>(std::clamp(0.7 * geometry.Dots[i].Loudness, 0.25, 1.0));
                ds.FillCircle(geometry.Points[i].X, geometry.Points[i].Y, 3.0f + loud * 5.0f, geometry.Dots[i].Pinned ? colors.Play : colors.Accent);
            }

            // The dot that sets the time, and the diamond that sets the bend.
            auto const time = geometry.Points[geometry.TimeDot];
            ds.DrawCircle(time.X, time.Y, state->Dragging == CurveDrag::Time ? 10.5f : 9.0f, colors.Text, 1.8f);
            ds.DrawText(winrt::hstring{ StrumTimeText(state->Spread, state->Ticks) }, time.X + 14, time.Y - 9, colors.Text, CanvasFormat(12, true));

            if (geometry.BendDot < geometry.Points.size())
            {
                auto const bend = geometry.Points[geometry.BendDot];
                auto const r = state->Dragging == CurveDrag::Bend ? 8.5f : 7.0f;
                canvasGeometry::CanvasPathBuilder path{ ds };
                path.BeginFigure(bend.X, bend.Y - r);
                path.AddLine(bend.X + r, bend.Y);
                path.AddLine(bend.X, bend.Y + r);
                path.AddLine(bend.X - r, bend.Y);
                path.EndFigure(canvasGeometry::CanvasFigureLoop::Closed);
                auto const diamond = canvasGeometry::CanvasGeometry::CreatePath(path);
                ds.FillGeometry(diamond, colors.LaneBackground);
                ds.DrawGeometry(diamond, colors.Text, 1.6f);
                ds.DrawText(res::FormatString(L"StrumBendFormat", static_cast<int32_t>(state->Bend)), bend.X + 12, bend.Y + 2, colors.Text2, small);
            }

            // Over the slider at the right.
            ds.DrawText(res::GetString(L"StrumLouderLabel"), width - PlotRight + 10, 4, colors.Text3, small);

            if (s->m_strumPanel.CurveFocused)
            {
                ds.DrawRoundedRectangle(1, 1, width - 2, height - 2, 6, 6, colors.Accent, 2.0f);
            }
        });

        curve.Height(CurveHeight);
        curve.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        curve.IsTabStop(true);
        curve.UseSystemFocusVisuals(false);
        TakeOwnKeys(curve);
        automation::AutomationProperties::SetName(curve, CurveSays(*state));
        automation::AutomationProperties::SetHelpText(curve, res::GetString(L"StrumCurveKeysHelp"));
        controls::ToolTipService::SetToolTip(curve, winrt::box_value(res::GetString(L"StrumCurveFormHelp")));
        RefocusIfAsked(curve, L"strum:curve");

        auto const commitTime = [weak, edit, inTicks](double spread, bool keyboard)
        {
            if (auto s = weak.get(); s && keyboard)
            {
                s->AskToRefocus(L"strum:curve");
            }

            auto const value = static_cast<uint16_t>(std::lround(spread));
            edit([value, inTicks](seq::GeneratorSettings& edited) { (inTicks ? edited.StrumSpreadTicks : edited.StrumSpreadMs) = value; });
        };

        auto const commitBend = [weak, edit](uint8_t bend, bool keyboard)
        {
            if (auto s = weak.get(); s && keyboard)
            {
                s->AskToRefocus(L"strum:curve");
            }

            edit([bend](seq::GeneratorSettings& edited) { edited.StrumBend = bend; });
        };

        curve.GotFocus([weak](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_strumPanel.CurveFocused = sender.as<xaml::UIElement>().FocusState() == xaml::FocusState::Keyboard;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            }
        });

        curve.LostFocus([weak](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_strumPanel.CurveFocused = false;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            }
        });

        AttachEditorStatusHints(curve, [state](seq::status::Context const& context)
        {
            auto const canvas = context.Element.as<canvasXaml::CanvasControl>();
            auto const width = static_cast<float>(canvas.ActualWidth());
            auto const geometry = Measure(*state, width, static_cast<float>(canvas.ActualHeight()));
            auto const at = context.Position;
            auto const time = Distance(at, geometry.Points[geometry.TimeDot]) <= TimeGrab;
            auto const bend = !time && geometry.BendDot < geometry.Points.size() && Distance(at, geometry.Points[geometry.BendDot]) <= BendGrab;
            seq::status::Hints hints;
            if (time || bend || (at.X >= PlotLeft && at.X <= width - PlotRight))
            {
                hints.push_back(seq::status::Gesture(L"ActionHintDrag", bend ? L"ActionHintStrumBend" : L"ActionHintStrumSpread"));
            }
            if (context.Focused)
            {
                hints.push_back(seq::status::Gesture(context.Shift ? L"ActionHintShiftLeftRight" : L"ActionHintLeftRight", L"ActionHintStrumSpread"));
                hints.push_back(seq::status::Gesture(L"ActionHintUpDown", L"ActionHintStrumBend"));
            }
            return hints;
        });
        curve.PointerPressed([state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const point = args.GetCurrentPoint(canvas);

                canvas.Focus(xaml::FocusState::Pointer);

                if (!point.Properties().IsLeftButtonPressed())
                {
                    return;
                }

                auto const at = point.Position();
                auto const width = static_cast<float>(canvas.ActualWidth());
                auto const geometry = Measure(*state, width, static_cast<float>(canvas.ActualHeight()));

                state->StartX = at.X;
                state->StartY = at.Y;
                state->StartBend = state->Bend;
                state->StartSpread = state->Spread;

                if (Distance(at, geometry.Points[geometry.TimeDot]) <= TimeGrab)
                {
                    state->Dragging = CurveDrag::Time;
                }
                else if (geometry.BendDot < geometry.Points.size() && Distance(at, geometry.Points[geometry.BendDot]) <= BendGrab)
                {
                    state->Dragging = CurveDrag::Bend;
                }
                else if (at.X >= PlotLeft && at.X <= width - PlotRight)
                {
                    // Anywhere else on the curve moves the time dot there, as the old curve did.
                    state->Dragging = CurveDrag::Time;
                    state->Spread = seq::SpreadForTimeDot(state->Shape, state->Bend / 100.0, state->Lands, geometry.AtOf(at.X), state->Most);
                }
                else
                {
                    return;
                }

                canvas.CapturePointer(args.Pointer());
                canvas.Invalidate();
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start changing the strum.")
        });

        curve.PointerMoved([state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                if (state->Dragging == CurveDrag::Nothing)
                {
                    return;
                }

                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const at = args.GetCurrentPoint(canvas).Position();

                if (state->Dragging == CurveDrag::Time)
                {
                    auto const geometry = Measure(*state, static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()));
                    state->Spread = seq::SpreadForTimeDot(state->Shape, state->Bend / 100.0, state->Lands, geometry.AtOf(at.X), state->Most);
                }
                else
                {
                    state->Bend = seq::BendAfterDrag(state->StartBend, at.X - state->StartX, at.Y - state->StartY);
                }

                canvas.Invalidate();
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the strum.")
        });

        // The edit is made once, when the drag ends, so the panel isn't built again under it.
        auto const letGo = [state, commitTime, commitBend](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
        {
            try
            {
                auto const dragging = state->Dragging;

                if (dragging == CurveDrag::Nothing)
                {
                    return;
                }

                // Cleared first: letting go of the capture comes straight back here.
                state->Dragging = CurveDrag::Nothing;
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                canvas.ReleasePointerCaptures();
                canvas.Invalidate();

                if (dragging == CurveDrag::Time && state->Spread != state->StartSpread)
                {
                    commitTime(state->Spread, false);
                }
                else if (dragging == CurveDrag::Bend && state->Bend != state->StartBend)
                {
                    commitBend(state->Bend, false);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish changing the strum.")
        };

        curve.PointerReleased(letGo);
        curve.PointerCaptureLost(letGo);

        // Left and Right change the time (with Shift, by ten), Up and Down the bend.
        curve.KeyDown([state, commitTime, commitBend](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                using winrt::Windows::System::VirtualKey;

                auto const shift = (winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift) &
                    winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
                auto const most = state->Ticks ? static_cast<double>(seq::MaximumStrumSpreadTicks) : static_cast<double>(seq::MaximumStrumSpreadMs);
                auto const by = shift ? 10.0 : 1.0;

                switch (args.Key())
                {
                case VirtualKey::Left:
                case VirtualKey::Right:
                {
                    auto const spread = std::clamp(state->Spread + (args.Key() == VirtualKey::Right ? by : -by), 0.0, most);

                    if (spread != state->Spread)
                    {
                        commitTime(spread, true);
                    }

                    break;
                }

                case VirtualKey::Up:
                case VirtualKey::Down:
                {
                    auto const bend = static_cast<uint8_t>(std::clamp<int32_t>(state->Bend + (args.Key() == VirtualKey::Up ? BendKeyStep : -BendKeyStep), 0, 100));

                    if (bend != state->Bend)
                    {
                        commitBend(bend, true);
                    }

                    break;
                }

                default:
                    return;
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the strum from the keyboard.")
        });

        // Louder first strings: a slider at the right of the curve.
        auto tiltValue = Text(winrt::hstring{}, label, 10);
        tiltValue.HorizontalAlignment(xaml::HorizontalAlignment::Center);

        auto tilt = MakeGeneratorSlider(res::GetString(L"StrumTilt"), 50, state->Tilt, tiltValue, [weak, edit](double value)
        {
            if (auto s = weak.get())
            {
                s->AskToRefocus(L"strum:tilt");
            }

            auto const tilt = static_cast<int8_t>(std::clamp(std::lround(value), -50L, 50L));
            edit([tilt](seq::GeneratorSettings& edited) { edited.StrumTilt = tilt; });
        });

        tilt.Minimum(-50);
        tilt.Value(state->Tilt);
        tilt.Orientation(controls::Orientation::Vertical);
        tilt.Height(CurveHeight - PlotTop - PlotBottom - 12);
        tilt.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        automation::AutomationProperties::SetHelpText(tilt, res::GetString(L"StrumTiltHelp"));
        controls::ToolTipService::SetToolTip(tilt, winrt::box_value(res::GetString(L"StrumTiltHelp")));
        RefocusIfAsked(tilt, L"strum:tilt");

        tilt.ValueChanged([state, curve = winrt::make_weak(curve)](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            state->Tilt = args.NewValue();

            if (auto const canvas = curve.get())
            {
                canvas.Invalidate();
            }
        });

        controls::StackPanel side{};
        side.Width(PlotRight - 20);
        side.Spacing(2);
        side.HorizontalAlignment(xaml::HorizontalAlignment::Right);
        side.VerticalAlignment(xaml::VerticalAlignment::Top);
        side.Margin(xaml::Thickness{ 0, PlotTop - 2, 10, 0 });
        side.Children().Append(tilt);
        side.Children().Append(tiltValue);

        controls::Grid drawing{};
        drawing.Children().Append(curve);
        drawing.Children().Append(side);
        content.Children().Append(drawing);

        // ---- On the beat, bass on the beat, and how loose the hand is

        controls::Grid form{};
        form.ColumnSpacing(12);
        form.RowSpacing(8);
        AddColumns(form, { Pixels(84), xaml::GridLengthHelper::Auto(), Pixels(40), Star() });

        auto lands = MakeSegmented(res::GetString(L"StrumLands"),
            { res::GetString(L"StrumLandsFirst"), res::GetString(L"StrumLandsMiddleShort"), res::GetString(L"StrumLandsLastShort") },
            static_cast<size_t>(generator.StrumLand), L"strum:lands", [edit](size_t chosen)
            {
                edit([chosen](seq::GeneratorSettings& edited) { edited.StrumLand = static_cast<seq::StrumLands>(chosen); });
            });
        controls::ToolTipService::SetToolTip(lands, winrt::box_value(res::GetString(L"StrumLandsHelp")));

        // Bass on the beat decides where the strum starts, so On the beat is dimmed and keeps its
        // choice for when it's turned off. A dimmed button shows no tip, so the strip shows it.
        if (generator.StrumKeepBass)
        {
            auto const why = res::GetString(L"StrumLandsBassOnBeat");

            if (auto const strip = lands.try_as<controls::Panel>())
            {
                strip.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });

                for (auto const& child : strip.Children())
                {
                    if (auto const segment = child.try_as<controls::Control>())
                    {
                        segment.IsEnabled(false);
                        automation::AutomationProperties::SetHelpText(segment, why);
                    }
                }
            }

            controls::ToolTipService::SetToolTip(lands, winrt::box_value(why));
        }

        AddFormRow(form, res::GetString(L"StrumLands"), label, lands);

        controls::ToggleSwitch bass{};
        bass.IsOn(generator.StrumKeepBass);
        bass.OnContent(winrt::box_value(res::GetString(L"StrumBassOnBeat")));
        bass.OffContent(winrt::box_value(res::GetString(L"StrumBassOnBeat")));
        bass.MinWidth(0);
        automation::AutomationProperties::SetName(bass, res::GetString(L"StrumBassName"));
        automation::AutomationProperties::SetHelpText(bass, res::GetString(L"StrumKeepBassHelp"));
        controls::ToolTipService::SetToolTip(bass, winrt::box_value(res::GetString(L"StrumKeepBassHelp")));
        RefocusIfAsked(bass, L"strum:bass");
        bass.Toggled([weak, edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const toggle = sender.as<controls::ToggleSwitch>();
            auto const on = toggle.IsOn();

            if (auto s = weak.get(); s && toggle.FocusState() == xaml::FocusState::Keyboard)
            {
                s->AskToRefocus(L"strum:bass");
            }

            edit([on](seq::GeneratorSettings& edited) { edited.StrumKeepBass = on; });
        });
        AddFormRow(form, res::GetString(L"StrumBassLabel"), label, bass, 2);

        // Loose hand: Tight, the slider, Loose, and the value.
        auto loose = Row(8);
        loose.Children().Append(Text(res::GetString(L"StrumHandTight"), secondary, 11));

        auto handValue = Text(winrt::hstring{}, App().BrushFor(App().m_palette.Text), 11);
        handValue.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());

        auto hand = MakeGeneratorSlider(res::GetString(L"StrumHand"), 100, state->Hand, handValue, [weak, edit](double value)
        {
            if (auto s = weak.get())
            {
                s->AskToRefocus(L"strum:hand");
            }

            auto const hand = static_cast<uint8_t>(std::clamp(std::lround(value), 0L, 100L));
            edit([hand](seq::GeneratorSettings& edited) { edited.StrumHand = hand; });
        });

        hand.Width(130);
        automation::AutomationProperties::SetHelpText(hand, res::GetString(L"StrumHandHelp"));
        controls::ToolTipService::SetToolTip(hand, winrt::box_value(res::GetString(L"StrumHandHelp")));
        RefocusIfAsked(hand, L"strum:hand");

        hand.ValueChanged([state, curve = winrt::make_weak(curve)](auto&&, primitives::RangeBaseValueChangedEventArgs const& args)
        {
            state->Hand = args.NewValue();

            if (auto const canvas = curve.get())
            {
                canvas.Invalidate();
            }
        });

        loose.Children().Append(hand);
        loose.Children().Append(Text(res::GetString(L"StrumHandLoose"), secondary, 11));
        loose.Children().Append(handValue);
        AddFormRow(form, res::GetString(L"StrumLooseHand"), label, loose);

        auto help = Text(res::GetString(L"StrumCurveFormHelp"), secondary, 11);
        controls::Grid::SetRow(help, 1);
        controls::Grid::SetColumn(help, 2);
        controls::Grid::SetColumnSpan(help, 2);
        form.Children().Append(help);

        content.Children().Append(form);
        return MakeGeneratorCard(winrt::hstring{}, content);
    }
}
