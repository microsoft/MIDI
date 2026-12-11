// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The lane of steps the Strum's pattern (comp 10, card 3) and Block chords' hits (comp 12) share:
// a cell for each step with a picture of its stroke or hit, a bar for how loud it is, the two
// loudness levels as dashed lines with handles on the axis, and the Sounds row under it with how
// long each one sounds. A click cycles a step; a Paint chip paints its stroke across the cells
// clicked or dragged over; the right-click menu has every stroke. The keyboard moves along the
// cells and types the pattern's letters. The pattern string is still the model, and each change
// is one undo step. A lane that only shows what a rhythm plays keeps its steps as they are, but
// its levels and its Sounds row can still be changed.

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
        constexpr double LaneHeight = 214.0;
        constexpr int32_t LevelKeyStep = 5;

        struct StrokeText
        {
            wchar_t Stroke;
            wchar_t const* NameKey;
            wchar_t const* ChipKey;
        };

        // Every stroke, in the order of the menu and the Paint chips. The strings share a chip.
        constexpr std::array<StrokeText, 16> StrokeTexts{ {
            { L'D', L"StrokeDown", L"StrumPaintDown" },
            { L'U', L"StrokeUp", L"StrumPaintUp" },
            { L'd', L"StrokeSoftDown", L"StrumPaintSoftDown" },
            { L'u', L"StrokeSoftUp", L"StrumPaintSoftUp" },
            { L'x', L"StrokeMuted", L"StrumPaintMuted" },
            { L'R', L"StrokeRasgueado", L"StrumPaintRasgueado" },
            { L'T', L"StrokeTremolo", L"StrumPaintTremolo" },
            { L'B', L"StrokeBass", L"StrumPaintBass" },
            { L'P', L"StrokePinch", L"StrumPaintPinch" },
            { L'1', nullptr, nullptr },
            { L'2', nullptr, nullptr },
            { L'3', nullptr, nullptr },
            { L'4', nullptr, nullptr },
            { L'G', L"StrokeGlissandoUp", L"StrumPaintGlissandoUp" },
            { L'g', L"StrokeGlissandoDown", L"StrumPaintGlissandoDown" },
            { L'-', L"StrokeRing", L"StrumPaintRing" },
        } };

        // Block chords' hits, in the same order as ::midisequencer::PaintHits.
        constexpr std::array<StrokeText, 3> HitTexts{ {
            { L'X', L"StrokeHit", L"BlockPaintHit" },
            { L'x', L"StrokeSoftHit", L"BlockPaintSoftHit" },
            { L'-', L"StrokeNothingNew", L"BlockPaintNothingNew" },
        } };

        bool IsStringStroke(_In_ wchar_t stroke) noexcept
        {
            return stroke >= L'1' && stroke <= L'4';
        }

        winrt::hstring StepSpoken(_In_ bool hits, _In_ wchar_t stroke)
        {
            if (hits)
            {
                for (auto const& text : HitTexts)
                {
                    if (text.Stroke == stroke)
                    {
                        return res::GetString(text.NameKey);
                    }
                }

                return res::GetString(L"StrokeNothingNew");
            }

            if (IsStringStroke(stroke))
            {
                return res::FormatString(L"StrokeStringFormat", static_cast<int32_t>(stroke - L'0'));
            }

            for (auto const& text : StrokeTexts)
            {
                if (text.Stroke == stroke || (stroke == L'X' && text.Stroke == L'x'))
                {
                    return res::GetString(text.NameKey);
                }
            }

            return res::GetString(L"StrokeRing");
        }

        struct LaneState
        {
            ::midisequencer::LaneMode Mode{ ::midisequencer::LaneMode::Strokes };
            bool Editable{ true };
            double UnitSteps{ 1.0 };
            std::wstring Pattern{};
            int64_t StepTicks{ ::midisequencer::TicksPerQuarterNote / 2 };
            double Strokes{ 80.0 };
            double Soft{ 50.0 };
            uint16_t High{ 52000 };
            uint16_t Low{ 30000 };
            bool Ring{ true };
            uint16_t NoteLength{ 50 };

            ::midisequencer::LanePart Dragging{ ::midisequencer::LanePart::Nothing };
            wchar_t PaintWith{ L'D' };
            std::wstring Before{};
            size_t LastStep{ 0 };
            double StartLevel{ 0.0 };
            uint16_t StartLength{ 0 };
        };

        std::vector<::midisequencer::StrokeSound> Sounds(_In_ LaneState const& state)
        {
            return state.Mode == ::midisequencer::LaneMode::Hits
                ? ::midisequencer::HitSounds(state.Pattern, state.Ring, state.NoteLength, state.UnitSteps)
                : ::midisequencer::StrokeSounds(state.Pattern, state.Ring, state.NoteLength);
        }

        // The bar that has the note length's handle: the first that isn't muted.
        std::optional<::midisequencer::StrokeSound> LengthBar(_In_ LaneState const& state)
        {
            if (state.Ring)
            {
                return std::nullopt;
            }

            for (auto const& sound : Sounds(state))
            {
                if (!sound.Muted)
                {
                    return sound;
                }
            }

            return std::nullopt;
        }

        // A stroke's picture, as the comp draws it (gen.js drawGlyph).
        void DrawStroke(_In_ canvas::CanvasDrawingSession const& ds, _In_ ::midisequencer::StrokeLook const& look, _In_ float cx, _In_ float cy, _In_ float s, _In_ winrt::Windows::UI::Color color)
        {
            using ::midisequencer::StrokeGlyph;

            if (look.Soft)
            {
                color = ::midisequencer::WithAlpha(color, 0.62);
            }

            canvasGeometry::CanvasStrokeStyle round{};
            round.StartCap(canvasGeometry::CanvasCapStyle::Round);
            round.EndCap(canvasGeometry::CanvasCapStyle::Round);
            round.LineJoin(canvasGeometry::CanvasLineJoin::Round);

            auto const line = [&](float x1, float y1, float x2, float y2, float width)
            {
                ds.DrawLine(x1, y1, x2, y2, color, width, round);
            };

            auto const head = [&](float x, float y, bool up)
            {
                auto const back = up ? s * 0.3f : -s * 0.3f;
                line(x - s * 0.28f, y + back, x, y, 2.4f);
                line(x, y, x + s * 0.28f, y + back, 2.4f);
            };

            auto const curve = [&](float x1, float y1, float qx, float qy, float x2, float y2)
            {
                canvasGeometry::CanvasPathBuilder path{ ds };
                path.BeginFigure(x1, y1);
                path.AddQuadraticBezier(foundation::Numerics::float2{ qx, qy }, foundation::Numerics::float2{ x2, y2 });
                path.EndFigure(canvasGeometry::CanvasFigureLoop::Open);
                ds.DrawGeometry(canvasGeometry::CanvasGeometry::CreatePath(path), color, 2.0f, round);
            };

            switch (look.Glyph)
            {
            case StrokeGlyph::Down:
                line(cx, cy - s * 0.55f, cx, cy + s * 0.55f, 2.4f);
                head(cx, cy + s * 0.55f, false);
                break;

            case StrokeGlyph::Up:
                line(cx, cy + s * 0.55f, cx, cy - s * 0.55f, 2.4f);
                head(cx, cy - s * 0.55f, true);
                break;

            case StrokeGlyph::Muted:
                line(cx - s * 0.32f, cy - s * 0.32f, cx + s * 0.32f, cy + s * 0.32f, 2.4f);
                line(cx + s * 0.32f, cy - s * 0.32f, cx - s * 0.32f, cy + s * 0.32f, 2.4f);
                break;

            case StrokeGlyph::Rasgueado:
                for (int i = 0; i < 4; ++i)
                {
                    auto const x = cx - s * 0.42f + static_cast<float>(i) * s * 0.28f;
                    line(x, cy - s * 0.5f, x, cy + s * 0.35f, 1.8f);
                }

                head(cx, cy + s * 0.58f, false);
                break;

            case StrokeGlyph::Tremolo:
                for (int i = 0; i < 6; ++i)
                {
                    auto const from = i % 2 == 0 ? 1.0f : -1.0f;
                    line(cx - s * 0.5f + static_cast<float>(i) * s * 0.2f, cy + from * s * 0.35f, cx - s * 0.5f + static_cast<float>(i + 1) * s * 0.2f, cy - from * s * 0.35f, 1.8f);
                }

                break;

            case StrokeGlyph::Bass:
                ds.FillCircle(cx, cy + s * 0.25f, s * 0.22f, color);
                line(cx + s * 0.22f, cy + s * 0.25f, cx + s * 0.22f, cy - s * 0.55f, 1.8f);
                break;

            case StrokeGlyph::Pinch:
                ds.FillCircle(cx - s * 0.2f, cy + s * 0.3f, s * 0.17f, color);
                ds.FillCircle(cx + s * 0.2f, cy - s * 0.3f, s * 0.17f, color);
                break;

            case StrokeGlyph::GlissandoUp:
                curve(cx - s * 0.5f, cy + s * 0.5f, cx, cy + s * 0.4f, cx + s * 0.45f, cy - s * 0.5f);
                head(cx + s * 0.45f, cy - s * 0.5f, true);
                break;

            case StrokeGlyph::GlissandoDown:
                curve(cx - s * 0.5f, cy - s * 0.5f, cx, cy - s * 0.4f, cx + s * 0.45f, cy + s * 0.5f);
                head(cx + s * 0.45f, cy + s * 0.5f, false);
                break;

            case StrokeGlyph::String:
            {
                auto format = strumparts::CanvasFormat(15, true);
                format.HorizontalAlignment(canvasText::CanvasHorizontalAlignment::Center);
                format.VerticalAlignment(canvasText::CanvasVerticalAlignment::Center);
                ds.DrawText(winrt::hstring{ std::to_wstring(look.String) }, foundation::Rect{ cx - 12, cy - 12, 24, 24 }, color, format);
                break;
            }

            case StrokeGlyph::Hit:
                ds.FillRoundedRectangle(cx - s * 0.4f, cy - s * 0.4f, s * 0.8f, s * 0.8f, 3, 3, color);
                break;

            default:
                break;
            }
        }
    }

    // ---------------------------------------------------------------- the lane

    _Use_decl_annotations_
    canvasXaml::CanvasControl ClipEditorController::MakeStrokeLane(StrokeLaneSpec const& spec)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const panel = spec.Panel;
        auto const hits = spec.Hits;
        auto const focusKey = spec.FocusKey;

        auto state = std::make_shared<LaneState>();
        state->Mode = hits ? seq::LaneMode::Hits : seq::LaneMode::Strokes;
        state->Editable = spec.Editable;
        state->UnitSteps = spec.UnitSteps;
        state->Pattern = spec.Pattern.empty() ? std::wstring{ L"-" } : spec.Pattern.substr(0, seq::MaximumStrumPattern);
        state->StepTicks = spec.StepTicks;
        state->High = spec.High;
        state->Low = spec.Low;
        state->Strokes = seq::PercentOfVelocity(spec.High);
        state->Soft = seq::PercentOfVelocity(spec.Low);
        state->Ring = spec.Ring;
        state->NoteLength = spec.NoteLength;

        auto& own = this->*panel;
        own.LaneStep = std::min(own.LaneStep, state->Pattern.size() - 1);

        auto const say = [state, hits](size_t focus)
        {
            auto const at = std::min(focus, state->Pattern.size() - 1);
            return res::FormatString(hits ? L"BlockLaneSaysFormat" : L"StrumLaneSaysFormat", at + 1, state->Pattern.size(), std::wstring{ StepSpoken(hits, state->Pattern[at]) },
                std::lround(state->Strokes), std::lround(state->Soft));
        };

        auto lane = MakeGeneratorCanvas([weak, state, panel, hits](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();

            if (!s)
            {
                return;
            }

            auto const& colors = s->App().m_palette;
            auto const& pattern = state->Pattern;
            auto const lane = seq::MakeStrokeLaneLayout(width, height, pattern.size());
            auto const focus = ((*s).*panel).LaneStep;
            auto const focused = ((*s).*panel).LaneFocused;
            auto const small = CanvasFormat(11);
            auto const beat = CanvasFormat(11, true);
            auto const axisFormat = CanvasFormat(10);

            // Beat numbers and "&" along the top.
            for (size_t i = 0; i < pattern.size(); ++i)
            {
                auto const x = seq::StepLeft(lane, i);
                auto const number = seq::StepBeatLabel(i, state->StepTicks);

                if (number > 0)
                {
                    ds.DrawText(winrt::hstring{ std::to_wstring(number) }, x + 4, 0, colors.Text2, beat);
                }
                else if (number == 0 && lane.Cell >= 14.0f)
                {
                    ds.DrawText(res::GetString(L"StrumOffBeat"), x + 4, 0, colors.Text3, small);
                }
            }

            // The cells: a bar for how loud, and the stroke's picture on it.
            for (size_t i = 0; i < pattern.size(); ++i)
            {
                auto const x = seq::StepLeft(lane, i);
                auto const onBeat = seq::StepBeatLabel(i, state->StepTicks) > 0;

                if (onBeat)
                {
                    ds.FillRoundedRectangle(x + 2, lane.LaneTop, lane.Cell - 4, lane.LaneHeight, 5, 5, colors.LaneBackground);
                }

                ds.DrawRoundedRectangle(x + 2, lane.LaneTop, lane.Cell - 4, lane.LaneHeight, 5, 5, colors.Divider, 1.0f);

                auto const look = seq::LookOfStep(state->Mode, pattern[i]);

                if (look.Glyph == seq::StrokeGlyph::Ring)
                {
                    continue;
                }

                auto const level = static_cast<float>(seq::StepVelocity(state->Mode, pattern[i], state->High, state->Low) / 65535.0);
                auto const bar = (lane.LaneHeight - 8.0f) * level;
                ds.FillRoundedRectangle(x + 8, lane.LaneTop + lane.LaneHeight - 4 - bar, std::max(2.0f, lane.Cell - 16), bar, 3, 3, seq::WithAlpha(colors.Accent, hits ? 0.22 : 0.16));

                auto const color = look.Glyph == seq::StrokeGlyph::Muted ? colors.Mute : colors.Accent;
                DrawStroke(ds, look, x + lane.Cell / 2, lane.LaneTop + lane.LaneHeight / 2 - 4, std::min(lane.Cell * 0.55f, 30.0f), color);
            }

            // The step the keyboard is on. A lane that only shows what the rhythm plays marks it
            // only while the keyboard is in it, since a click there picks nothing.
            if (focus < pattern.size() && (state->Editable || focused))
            {
                auto const x = seq::StepLeft(lane, focus);
                ds.DrawRoundedRectangle(x + 2, lane.LaneTop, lane.Cell - 4, lane.LaneHeight, 5, 5,
                    focused ? colors.Accent : seq::WithAlpha(colors.Accent, 0.45), focused ? 2.0f : 1.0f);
            }

            // The two loudness levels, across the lane, with handles on the axis.
            canvasGeometry::CanvasStrokeStyle dashed{};
            dashed.CustomDashStyle({ 3.0f, 4.0f });

            auto const drawLevel = [&](double percent, wchar_t const* nameKey, double opacity, bool dragging)
            {
                auto const y = seq::LevelY(lane, percent);
                ds.DrawLine(lane.Axis - 4, y, width, y, seq::WithAlpha(colors.Accent, 0.55 * opacity), 1.0f, dashed);

                canvasGeometry::CanvasPathBuilder path{ ds };
                path.BeginFigure(lane.Axis - 12, y - 6);
                path.AddLine(lane.Axis - 3, y);
                path.AddLine(lane.Axis - 12, y + 6);
                path.EndFigure(canvasGeometry::CanvasFigureLoop::Closed);
                ds.FillGeometry(canvasGeometry::CanvasGeometry::CreatePath(path), seq::WithAlpha(colors.Accent, dragging ? 1.0 : opacity));

                ds.DrawText(res::GetString(nameKey), 0, y - 13, colors.Text3, axisFormat);
                ds.DrawText(res::FormatString(L"StrumPercentFormat", std::lround(percent)), 0, y, colors.Text2, axisFormat);
            };

            drawLevel(state->Strokes, hits ? L"BlockLevelHits" : L"StrumLevelStrokes", 1.0, state->Dragging == seq::LanePart::StrokesLevel);
            drawLevel(state->Soft, hits ? L"BlockLevelSoft" : L"StrumLevelSoft", 0.6, state->Dragging == seq::LanePart::SoftLevel);

            // How long each stroke sounds.
            ds.DrawText(res::GetString(L"StrumSounds"), 0, lane.SoundsTop + 4, colors.Text3, axisFormat);
            auto const handle = LengthBar(*state);

            for (auto const& sound : Sounds(*state))
            {
                auto const left = seq::SoundLeft(lane, sound);
                auto const right = std::min(seq::SoundRight(lane, sound), width);
                ds.FillRoundedRectangle(left, lane.SoundsTop, std::max(2.0f, right - left), lane.SoundsHeight, 4, 4,
                    sound.Muted ? seq::WithAlpha(colors.Mute, 0.55) : seq::WithAlpha(colors.Accent, 0.38));
            }

            if (handle.has_value())
            {
                auto const right = std::min(seq::SoundRight(lane, *handle), width - 3);
                ds.FillRoundedRectangle(right - 3, lane.SoundsTop - 3, 6, lane.SoundsHeight + 6, 2, 2, colors.Text);
            }
        });

        lane.Height(LaneHeight);
        lane.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        lane.IsTabStop(true);
        lane.UseSystemFocusVisuals(false);
        TakeOwnKeys(lane);
        automation::AutomationProperties::SetName(lane, say(own.LaneStep));
        automation::AutomationProperties::SetHelpText(lane, res::GetString(!hits ? L"StrumLaneHelp" : spec.Editable ? L"BlockLaneHelp" : L"BlockLaneReadOnlyHelp"));
        automation::AutomationProperties::SetLiveSetting(lane, automation::Peers::AutomationLiveSetting::Polite);
        RefocusIfAsked(lane, focusKey);

        auto const commitPattern = [weak, focusKey, commit = spec.CommitPattern](std::wstring const& pattern, bool keyboard)
        {
            if (auto s = weak.get(); s && keyboard)
            {
                s->AskToRefocus(focusKey);
            }

            if (commit)
            {
                commit(pattern);
            }
        };

        auto const commitLevel = [weak, focusKey, commit = spec.CommitLevel](bool strokes, double percent, bool keyboard)
        {
            if (auto s = weak.get(); s && keyboard)
            {
                s->AskToRefocus(focusKey);
            }

            if (commit)
            {
                commit(strokes, seq::VelocityOfPercent(percent));
            }
        };

        // What a click, Enter or Space does to a step: the paint, or the next in the cycle.
        auto const strokeFor = [weak, panel, state](wchar_t current)
        {
            auto s = weak.get();
            auto const paint = s ? ((*s).*panel).Paint : wchar_t{ 0 };
            return paint != 0 ? paint : seq::NextStepOnClick(state->Mode, current);
        };

        // ---- the right-click menu: every stroke, and adding or taking out a step

        auto const showMenu = [weak, panel, state, hits, commitPattern](canvasXaml::CanvasControl const& canvas, size_t at, foundation::Point point, bool keyboard)
        {
            if (!state->Editable)
            {
                return;
            }

            controls::MenuFlyout menu{};

            auto const setTo = [state, commitPattern, at, keyboard](wchar_t stroke)
            {
                return [state, commitPattern, at, keyboard, stroke](auto&&, auto&&)
                {
                    commitPattern(seq::SetStrumStep(state->Pattern, at, stroke), keyboard);
                };
            };

            if (hits)
            {
                for (auto const& text : HitTexts)
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(res::GetString(text.NameKey));
                    item.Click(setTo(text.Stroke));
                    menu.Items().Append(item);
                }
            }
            else
            {
                controls::MenuFlyoutSubItem strings{};
                strings.Text(res::GetString(L"StrokeStringMenu"));

                for (auto const& text : StrokeTexts)
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(StepSpoken(false, text.Stroke));
                    item.Click(setTo(text.Stroke));

                    if (IsStringStroke(text.Stroke))
                    {
                        strings.Items().Append(item);

                        if (text.Stroke == L'4')
                        {
                            menu.Items().Append(strings);
                        }
                    }
                    else
                    {
                        menu.Items().Append(item);
                    }
                }
            }

            menu.Items().Append(controls::MenuFlyoutSeparator{});

            controls::MenuFlyoutItem add{};
            add.Text(res::GetString(L"StrumStepInsert"));
            add.IsEnabled(state->Pattern.size() < seq::MaximumStrumPattern);
            add.Click([state, commitPattern, at, keyboard](auto&&, auto&&) { commitPattern(seq::InsertStrumStep(state->Pattern, at), keyboard); });
            menu.Items().Append(add);

            controls::MenuFlyoutItem remove{};
            remove.Text(res::GetString(L"StrumStepRemove"));
            remove.IsEnabled(state->Pattern.size() > 1);
            remove.Click([weak, panel, state, commitPattern, at, keyboard](auto&&, auto&&)
            {
                if (auto s = weak.get())
                {
                    ((*s).*panel).LaneStep = at > 0 && at + 1 >= state->Pattern.size() ? at - 1 : at;
                }

                commitPattern(seq::RemoveStrumStep(state->Pattern, at), keyboard);
            });
            menu.Items().Append(remove);

            primitives::FlyoutShowOptions options{};
            options.Position(point);
            menu.ShowAt(canvas, options);
        };

        lane.GotFocus([weak, panel](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                ((*s).*panel).LaneFocused = sender.as<xaml::UIElement>().FocusState() == xaml::FocusState::Keyboard;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            }
        });

        lane.LostFocus([weak, panel](foundation::IInspectable const& sender, auto&&)
        {
            if (auto s = weak.get())
            {
                ((*s).*panel).LaneFocused = false;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            }
        });

        AttachEditorStatusHints(lane, [weak, panel, state](seq::status::Context const& context)
        {
            auto const canvas = context.Element.as<canvasXaml::CanvasControl>();
            auto const layout = seq::MakeStrokeLaneLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), state->Pattern.size());
            auto const bar = LengthBar(*state);
            auto const handle = bar ? std::optional<float>{ seq::SoundRight(layout, *bar) } : std::nullopt;
            auto const hit = seq::HitStrokeLane(layout, context.Position.X, context.Position.Y, state->Strokes, state->Soft, handle);
            using seq::status::Gesture;
            if (hit.Part == seq::LanePart::Nothing) { return seq::status::Hints{}; }
            seq::status::Hints hints;
            if (hit.Part == seq::LanePart::Step)
            {
                if (!state->Editable) { return seq::status::Hints{ Gesture(L"ActionHintClick", L"ActionHintReadOnlyRhythm") }; }
                hints.push_back(Gesture(L"ActionHintDrag", L"ActionHintPaintStrokes"));
                hints.push_back(Gesture(L"ActionHintRightClick", L"ActionHintOpenMenu"));
                auto view = weak.get();
                if (context.Focused && view && ((*view).*panel).LaneStep == hit.Step)
                {
                    hints.push_back(Gesture(L"ActionHintArrows", L"ActionHintChooseStep"));
                    hints.push_back(Gesture(L"ActionHintEnterSpace", L"ActionHintChangeStroke"));
                }
            }
            else
            {
                hints.push_back(Gesture(L"ActionHintDrag", hit.Part == seq::LanePart::SoftLevel ? L"ActionHintSoftLevel" :
                    hit.Part == seq::LanePart::NoteLength ? L"ActionHintStrokeLength" : L"ActionHintStrokeLevel"));
            }
            return hints;
        });
        lane.PointerPressed([weak, panel, state, strokeFor, showMenu, say](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const point = args.GetCurrentPoint(canvas);
                auto const at = point.Position();
                auto const layout = seq::MakeStrokeLaneLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), state->Pattern.size());
                auto const bar = LengthBar(*state);
                auto const handle = bar.has_value() ? std::optional<float>{ seq::SoundRight(layout, *bar) } : std::nullopt;
                auto const hit = seq::HitStrokeLane(layout, at.X, at.Y, state->Strokes, state->Soft, handle);

                canvas.Focus(xaml::FocusState::Pointer);

                if (hit.Part == seq::LanePart::Nothing)
                {
                    return;
                }

                args.Handled(true);

                // A lane that only shows what the rhythm plays says how to change a hit, and that's all.
                if (hit.Part == seq::LanePart::Step && !state->Editable)
                {
                    controls::TextBlock text{};
                    text.Text(res::GetString(L"BlockLaneReadOnlyTip"));
                    text.TextWrapping(xaml::TextWrapping::Wrap);
                    text.MaxWidth(260);

                    controls::Flyout tip{};
                    tip.Content(text);

                    primitives::FlyoutShowOptions options{};
                    options.Position(at);
                    options.ShowMode(primitives::FlyoutShowMode::Transient);
                    tip.ShowAt(canvas, options);
                    return;
                }

                if (point.Properties().IsRightButtonPressed())
                {
                    if (hit.Part == seq::LanePart::Step)
                    {
                        ((*s).*panel).LaneStep = hit.Step;
                        canvas.Invalidate();
                        showMenu(canvas, hit.Step, at, false);
                    }

                    return;
                }

                if (!point.Properties().IsLeftButtonPressed())
                {
                    return;
                }

                state->Dragging = hit.Part;
                state->Before = state->Pattern;
                state->StartLevel = hit.Part == seq::LanePart::SoftLevel ? state->Soft : state->Strokes;
                state->StartLength = state->NoteLength;

                if (hit.Part == seq::LanePart::Step)
                {
                    ((*s).*panel).LaneStep = hit.Step;
                    state->PaintWith = strokeFor(state->Pattern[hit.Step]);
                    state->Pattern = seq::SetStrumStep(state->Pattern, hit.Step, state->PaintWith);
                    state->LastStep = hit.Step;
                    automation::AutomationProperties::SetName(canvas, say(hit.Step));
                }

                canvas.CapturePointer(args.Pointer());
                canvas.Invalidate();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start changing the lane.")
        });

        lane.PointerMoved([weak, panel, state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                if (state->Dragging == seq::LanePart::Nothing)
                {
                    return;
                }

                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const at = args.GetCurrentPoint(canvas).Position();
                auto const layout = seq::MakeStrokeLaneLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), state->Pattern.size());

                switch (state->Dragging)
                {
                case seq::LanePart::Step:
                {
                    auto const step = std::min(static_cast<size_t>(std::max(0.0f, (at.X - layout.Axis) / layout.Cell)), state->Pattern.size() - 1);

                    if (step != state->LastStep)
                    {
                        state->LastStep = step;
                        state->Pattern = seq::SetStrumStep(state->Pattern, step, state->PaintWith);

                        if (auto s = weak.get())
                        {
                            ((*s).*panel).LaneStep = step;
                        }
                    }

                    break;
                }

                case seq::LanePart::StrokesLevel:
                    state->Strokes = std::max(seq::LevelAtY(layout, at.Y), state->Soft);
                    state->High = seq::VelocityOfPercent(state->Strokes);
                    break;

                case seq::LanePart::SoftLevel:
                    state->Soft = std::min(seq::LevelAtY(layout, at.Y), state->Strokes);
                    state->Low = seq::VelocityOfPercent(state->Soft);
                    break;

                case seq::LanePart::NoteLength:
                    if (auto const bar = LengthBar(*state))
                    {
                        state->NoteLength = seq::NoteLengthAt(layout, bar->Step, at.X, bar->Unit);
                    }

                    break;

                default:
                    break;
                }

                canvas.Invalidate();
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane.")
        });

        // One edit when the drag ends, so a paint across many steps is one undo step.
        auto const letGo = [state, commitPattern, commitLevel, commitLength = spec.CommitLength](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
        {
            try
            {
                auto const dragging = state->Dragging;

                if (dragging == seq::LanePart::Nothing)
                {
                    return;
                }

                // Cleared first: letting go of the capture comes straight back here.
                state->Dragging = seq::LanePart::Nothing;
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                canvas.ReleasePointerCaptures();
                canvas.Invalidate();

                switch (dragging)
                {
                case seq::LanePart::Step:
                    if (state->Pattern != state->Before)
                    {
                        commitPattern(state->Pattern, false);
                    }

                    break;

                case seq::LanePart::StrokesLevel:
                    if (state->Strokes != state->StartLevel)
                    {
                        commitLevel(true, state->Strokes, false);
                    }

                    break;

                case seq::LanePart::SoftLevel:
                    if (state->Soft != state->StartLevel)
                    {
                        commitLevel(false, state->Soft, false);
                    }

                    break;

                case seq::LanePart::NoteLength:
                    if (state->NoteLength != state->StartLength && commitLength)
                    {
                        commitLength(state->NoteLength);
                    }

                    break;

                default:
                    break;
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish changing the lane.")
        };

        lane.PointerReleased(letGo);
        lane.PointerCaptureLost(letGo);

        // ---- the keyboard: arrows move, letters type, Delete rings, Insert and Backspace add and take out

        lane.KeyDown([weak, panel, state, strokeFor, commitPattern, commitLevel, say](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                using winrt::Windows::System::VirtualKey;

                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const size = state->Pattern.size();
                auto& focus = ((*s).*panel).LaneStep;
                focus = std::min(focus, size - 1);
                auto const editable = state->Editable;

                auto const shift = (winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(VirtualKey::Shift) &
                    winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;

                auto const moveTo = [&](size_t step)
                {
                    focus = std::min(step, size - 1);
                    automation::AutomationProperties::SetName(canvas, say(focus));
                    AnnounceName(canvas);
                    canvas.Invalidate();
                };

                switch (args.Key())
                {
                case VirtualKey::Left:
                    moveTo(focus > 0 ? focus - 1 : 0);
                    break;

                case VirtualKey::Right:
                    moveTo(focus + 1);
                    break;

                case VirtualKey::Home:
                    moveTo(0);
                    break;

                case VirtualKey::End:
                    moveTo(size - 1);
                    break;

                case VirtualKey::Delete:
                    if (!editable)
                    {
                        return;
                    }

                    commitPattern(seq::SetStrumStep(state->Pattern, focus, L'-'), true);
                    break;

                case VirtualKey::Enter:
                case VirtualKey::Space:
                    if (!editable)
                    {
                        return;
                    }

                    commitPattern(seq::SetStrumStep(state->Pattern, focus, strokeFor(state->Pattern[focus])), true);
                    break;

                case VirtualKey::Insert:
                    if (!editable)
                    {
                        return;
                    }

                    commitPattern(seq::InsertStrumStep(state->Pattern, focus), true);
                    break;

                case VirtualKey::Back:
                    if (!editable)
                    {
                        return;
                    }

                    if (size > 1)
                    {
                        auto const removed = seq::RemoveStrumStep(state->Pattern, focus);
                        focus = std::min(focus, removed.size() - 1);
                        commitPattern(removed, true);
                    }

                    break;

                case VirtualKey::PageUp:
                case VirtualKey::PageDown:
                {
                    auto const by = args.Key() == VirtualKey::PageUp ? LevelKeyStep : -LevelKeyStep;
                    auto const soft = shift;
                    auto const now = soft ? state->Soft : state->Strokes;
                    auto const next = soft ? std::clamp(now + by, 1.0, state->Strokes) : std::clamp(now + by, std::max(1.0, state->Soft), 100.0);

                    if (next != now)
                    {
                        commitLevel(!soft, next, true);
                    }

                    break;
                }

                default:
                    return;
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the lane from the keyboard.")
        });

        lane.CharacterReceived([weak, panel, state, commitPattern](foundation::IInspectable const&, input::CharacterReceivedRoutedEventArgs const& args)
        {
            try
            {
                auto const stroke = seq::StepForTyped(state->Mode, args.Character());
                auto s = weak.get();

                if (!stroke.has_value() || !s || !state->Editable)
                {
                    return;
                }

                args.Handled(true);

                // Typing goes on to the next step, as in a text box.
                auto& focus = ((*s).*panel).LaneStep;
                auto const at = std::min(focus, state->Pattern.size() - 1);
                focus = std::min(at + 1, state->Pattern.size() - 1);
                commitPattern(seq::SetStrumStep(state->Pattern, at, *stroke), true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to type a step.")
        });

        lane.ContextRequested([weak, panel, state, showMenu](foundation::IInspectable const& sender, input::ContextRequestedEventArgs const& args)
        {
            try
            {
                // A right click opened its own menu already.
                foundation::Point pointer{};

                if (args.TryGetPosition(nullptr, pointer))
                {
                    args.Handled(true);
                    return;
                }

                auto s = weak.get();

                if (!s || !state->Editable)
                {
                    return;
                }

                args.Handled(true);
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const steps = state->Pattern.size();
                auto const layout = seq::MakeStrokeLaneLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), steps);
                auto const at = std::min(((*s).*panel).LaneStep, steps - 1);
                showMenu(canvas, at, foundation::Point{ seq::StepLeft(layout, at) + layout.Cell / 2, layout.LaneTop + 20 }, true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to open the stroke menu.")
        });

        return lane;
    }

    // ---------------------------------------------------------------- the Paint chips

    _Use_decl_annotations_
    xaml::FrameworkElement ClipEditorController::MakeLanePaint(bool hits, StrumPanelState ClipEditorController::* panel, bool enabled)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const helpKey = hits ? L"BlockPaintHelp" : L"StrumPaintHelp";

        winrt::midisequencer::WrapPanel paint{};
        automation::AutomationProperties::SetName(paint, res::GetString(L"StrumPaint"));

        auto paintLabel = Text(res::GetString(L"StrumPaint"), secondary, 11);
        paintLabel.Margin(xaml::Thickness{ 0, 3, 8, 4 });
        controls::ToolTipService::SetToolTip(paintLabel, winrt::box_value(res::GetString(helpKey)));
        paint.Children().Append(paintLabel);

        auto const chipStyle = LookUpStyle(ResourceRoot(), L"ChipToggleStyle");
        auto const chips = std::make_shared<std::vector<std::pair<winrt::weak_ref<primitives::ToggleButton>, wchar_t>>>();

        auto const showPaint = [weak, panel, chips]()
        {
            auto s = weak.get();

            if (!s)
            {
                return;
            }

            auto const now = ((*s).*panel).Paint;

            for (auto const& [chip, stroke] : *chips)
            {
                if (auto const button = chip.get())
                {
                    button.IsChecked(stroke == L'S' ? IsStringStroke(now) : stroke == now);
                }
            }
        };

        auto const choosePaint = [weak, panel, showPaint](wchar_t stroke)
        {
            if (auto s = weak.get())
            {
                auto& paintWith = ((*s).*panel).Paint;
                paintWith = paintWith == stroke ? 0 : stroke;
            }

            showPaint();
        };

        auto const addChip = [&](winrt::hstring const& content, winrt::hstring const& name, wchar_t chipStroke)
        {
            primitives::ToggleButton chip{};
            chip.Style(chipStyle);
            chip.Content(winrt::box_value(content));
            chip.Margin(xaml::Thickness{ 0, 0, 6, 4 });
            chip.IsEnabled(enabled);
            automation::AutomationProperties::SetName(chip, name);
            automation::AutomationProperties::SetHelpText(chip, res::GetString(helpKey));
            chips->emplace_back(winrt::make_weak(chip), chipStroke);
            paint.Children().Append(chip);
            return chip;
        };

        if (hits)
        {
            for (auto const& text : HitTexts)
            {
                auto chip = addChip(res::GetString(text.ChipKey), res::GetString(text.NameKey), text.Stroke);
                chip.Click([choosePaint, stroke = text.Stroke](auto&&, auto&&) { choosePaint(stroke); });
            }
        }
        else
        {
            for (auto const& text : StrokeTexts)
            {
                if (IsStringStroke(text.Stroke) && text.Stroke != L'1')
                {
                    continue;
                }

                auto const isString = IsStringStroke(text.Stroke);
                auto const chipStroke = isString ? L'S' : text.Stroke;
                auto chip = addChip(res::GetString(isString ? L"StrumPaintString" : text.ChipKey),
                    isString ? res::GetString(L"StrokeStringMenu") : res::GetString(text.NameKey), chipStroke);

                if (isString)
                {
                    // The four strings, from a menu on the one chip.
                    chip.Click([choosePaint, showPaint](foundation::IInspectable const& sender, auto&&)
                    {
                        try
                        {
                            showPaint();

                            controls::MenuFlyout menu{};

                            for (wchar_t stroke = L'1'; stroke <= L'4'; ++stroke)
                            {
                                controls::MenuFlyoutItem item{};
                                item.Text(StepSpoken(false, stroke));
                                item.Click([choosePaint, stroke](auto&&, auto&&) { choosePaint(stroke); });
                                menu.Items().Append(item);
                            }

                            menu.ShowAt(sender.as<xaml::FrameworkElement>());
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to show the strings to paint.")
                    });
                }
                else
                {
                    chip.Click([choosePaint, chipStroke](auto&&, auto&&) { choosePaint(chipStroke); });
                }
            }
        }

        showPaint();
        return paint;
    }
}
