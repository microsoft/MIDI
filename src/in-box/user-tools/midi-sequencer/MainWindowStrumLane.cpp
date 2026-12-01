// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Strum's Pattern card (comp 10, card 3): the pattern as a lane, a cell for each step with a
// picture of its stroke, a bar for how loud it is, the two loudness levels as dashed lines with
// handles on the axis, and the Sounds row under it with how long each stroke rings. A click goes
// Down, Up, Ring on; a Paint chip paints its stroke across the cells clicked or dragged over; the
// right-click menu has every stroke. The keyboard moves along the cells and types the pattern's
// letters. The pattern string is still the model, and each change is one undo step. Edit as text
// shows the letters in a box instead.

#include "pch.h"
#include "MainWindow.xaml.h"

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

        bool IsStringStroke(_In_ wchar_t stroke) noexcept
        {
            return stroke >= L'1' && stroke <= L'4';
        }

        winrt::hstring StrokeSpoken(_In_ wchar_t stroke)
        {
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

        // The bar that has the note length's handle: the first that isn't muted.
        std::optional<::midisequencer::StrokeSound> LengthBar(_In_ LaneState const& state)
        {
            if (state.Ring)
            {
                return std::nullopt;
            }

            for (auto const& sound : ::midisequencer::StrokeSounds(state.Pattern, false, state.NoteLength))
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

            default:
                break;
            }
        }
    }

    _Use_decl_annotations_
    controls::Border MainWindow::MakeStrumPatternCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = get_weak();
        auto const label = BrushFor(m_palette.Text2);
        auto const secondary = BrushFor(m_palette.Text3);
        auto const comboStyle = LookUpStyle(RootGrid(), L"SmallComboStyle");
        auto const asText = m_strumPanel.PatternAsText;

        auto state = std::make_shared<LaneState>();
        state->Pattern = seq::CleanStrumPattern(generator.StrumPattern);

        if (state->Pattern.empty())
        {
            state->Pattern = L"-";
        }

        state->StepTicks = generator.StepTicks;
        state->High = generator.VelocityHigh;
        state->Low = generator.VelocityLow;
        state->Strokes = seq::PercentOfVelocity(generator.VelocityHigh);
        state->Soft = seq::PercentOfVelocity(generator.VelocityLow);
        state->Ring = generator.StrumRing;
        state->NoteLength = generator.NoteLength;
        m_strumPanel.LaneStep = std::min(m_strumPanel.LaneStep, state->Pattern.size() - 1);

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the title row: where it starts from, the step, how long, and text or lane

        controls::Grid top{};
        top.ColumnSpacing(8);
        AddColumns(top, { xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto(),
            xaml::GridLengthHelper::Auto(), Star(), xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto() });

        auto const place = [&top](xaml::FrameworkElement const& element, int32_t column)
        {
            element.VerticalAlignment(xaml::VerticalAlignment::Center);
            controls::Grid::SetColumn(element, column);
            top.Children().Append(element);
        };

        auto heading = Heading(res::GetString(L"StrumPattern"), label);
        heading.Margin(xaml::Thickness{ 0, 0, 8, 0 });
        place(heading, 0);

        auto startLabel = Text(res::GetString(L"StrumStartFrom"), secondary, 11);
        startLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        place(startLabel, 1);

        auto const& styles = seq::StrumStyles();
        controls::ComboBox style{};
        style.Style(comboStyle);
        style.Width(160);
        style.PlaceholderText(res::GetString(L"StrumStyleOwn"));
        automation::AutomationProperties::SetName(style, res::GetString(L"StrumStyle"));
        int32_t styleIndex{ -1 };

        for (size_t i = 0; i < styles.size(); ++i)
        {
            style.Items().Append(winrt::box_value(res::GetString(styles[i].NameKey)));

            if (generator.StrumPattern == styles[i].Pattern && generator.StepTicks == styles[i].StepTicks)
            {
                styleIndex = static_cast<int32_t>(i);
            }
        }

        style.SelectedIndex(styleIndex);
        style.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const index = sender.as<controls::ComboBox>().SelectedIndex();
            auto const& all = seq::StrumStyles();

            if (index >= 0 && static_cast<size_t>(index) < all.size())
            {
                auto const chosen = all[static_cast<size_t>(index)];
                edit([chosen](seq::GeneratorSettings& edited) { seq::UseStrumStyle(edited, chosen); });
            }
        });
        place(style, 2);

        auto stepLabel = Text(res::GetString(L"StrumEachStep"), secondary, 11);
        stepLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        stepLabel.Margin(xaml::Thickness{ 6, 0, 0, 0 });
        place(stepLabel, 3);

        controls::ComboBox step{};
        step.Style(comboStyle);
        step.Width(96);
        automation::AutomationProperties::SetName(step, res::GetString(L"StrumEachStep"));
        int32_t stepIndex{ -1 };

        for (size_t i = 0; i < std::size(seq::PatternStepSizes); ++i)
        {
            step.Items().Append(winrt::box_value(res::GetString(L"PatternStepSize" + std::to_wstring(seq::PatternStepSizes[i]))));

            if (seq::PatternStepSizes[i] == generator.StepTicks)
            {
                stepIndex = static_cast<int32_t>(i);
            }
        }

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

        // "2 bars · 16 steps", in the meter where the clip starts.
        {
            auto const steps = state->Pattern.size();
            auto const ticks = static_cast<int64_t>(steps) * std::max<int64_t>(1, generator.StepTicks);
            int64_t start{ 0 };

            seq::ForEachTrack(m_doc, [&](seq::Track const& track, size_t)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == m_editorClipId)
                    {
                        start = placement.Tick;
                        return false;
                    }
                }

                return true;
            });

            auto const bar = std::max<int64_t>(1, seq::TicksPerBar(seq::MeterAtTick(m_doc.Meter, start)));
            std::wstring length{};

            if (ticks % bar == 0)
            {
                auto const bars = ticks / bar;
                length = bars == 1 ? std::wstring{ res::GetString(L"StrumSpanBar") } : std::wstring{ res::FormatString(L"StrumSpanBarsFormat", bars) };
            }
            else
            {
                auto const beats = static_cast<double>(ticks) / static_cast<double>(seq::TicksPerQuarterNote);
                auto const shown = std::abs(beats - std::round(beats)) < 0.01 ? std::format(L"{}", std::lround(beats)) : std::format(L"{:.1f}", beats);
                length = beats == 1.0 ? std::wstring{ res::GetString(L"StrumSpanBeat") } : std::wstring{ res::FormatString(L"StrumSpanBeatsFormat", shown) };
            }

            std::wstring const count{ steps == 1 ? res::GetString(L"StrumSpanStep") : res::FormatString(L"StrumSpanStepsFormat", steps) };
            auto span = Text(res::FormatString(L"StrumSpanJoinFormat", length, count), secondary, 11);
            span.TextWrapping(xaml::TextWrapping::NoWrap);
            place(span, 6);
        }

        primitives::ToggleButton textToggle{};
        textToggle.Style(LookUpStyle(RootGrid(), L"SmallToggleStyle"));
        textToggle.Content(winrt::box_value(res::GetString(L"StrumEditAsText")));
        textToggle.IsChecked(asText);
        automation::AutomationProperties::SetName(textToggle, res::GetString(L"StrumEditAsText"));
        RefocusIfAsked(textToggle, L"strum:astext");
        textToggle.Click([weak](auto&&, auto&&)
        {
            if (auto s = weak.get())
            {
                s->m_strumPanel.PatternAsText = !s->m_strumPanel.PatternAsText;
                s->AskToRefocus(L"strum:astext");
                s->QueueGeneratorPanelUpdate();
            }
        });
        place(textToggle, 7);

        content.Children().Append(top);

        if (asText)
        {
            // ---- the letters, as before the lane

            controls::TextBox box{};
            automation::AutomationProperties::SetName(box, res::GetString(L"StrumPattern"));
            automation::AutomationProperties::SetHelpText(box, res::GetString(L"StrumPatternHelp"));
            box.Text(winrt::hstring{ generator.StrumPattern });
            box.MaxLength(static_cast<int32_t>(seq::MaximumStrumPattern));
            box.FontFamily(media::FontFamily{ L"Cascadia Mono,Consolas" });
            box.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

            auto const commitText = [edit](controls::TextBox const& sender)
            {
                auto const text = seq::CleanStrumPattern(std::wstring_view{ sender.Text() });

                if (!text.empty())
                {
                    edit([text](seq::GeneratorSettings& edited) { edited.StrumPattern = text; });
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
            content.Children().Append(Text(res::GetString(L"StrumPatternHelp"), secondary, 11));
        }
        else
        {
            // ---- the lane

            auto const say = [state](size_t focus)
            {
                auto const at = std::min(focus, state->Pattern.size() - 1);
                return res::FormatString(L"StrumLaneSaysFormat", at + 1, state->Pattern.size(), std::wstring{ StrokeSpoken(state->Pattern[at]) },
                    std::lround(state->Strokes), std::lround(state->Soft));
            };

            auto lane = MakeGeneratorCanvas([weak, state](canvas::CanvasDrawingSession const& ds, float width, float height)
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const& colors = s->m_palette;
                auto const& pattern = state->Pattern;
                auto const lane = seq::MakeStrokeLaneLayout(width, height, pattern.size());
                auto const focus = s->m_strumPanel.LaneStep;
                auto const focused = s->m_strumPanel.LaneFocused;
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

                    auto const look = seq::LookOfStroke(pattern[i]);

                    if (look.Glyph == seq::StrokeGlyph::Ring)
                    {
                        continue;
                    }

                    auto const level = static_cast<float>(seq::StrokeVelocity(pattern[i], state->High, state->Low) / 65535.0);
                    auto const bar = (lane.LaneHeight - 8.0f) * level;
                    ds.FillRoundedRectangle(x + 8, lane.LaneTop + lane.LaneHeight - 4 - bar, std::max(2.0f, lane.Cell - 16), bar, 3, 3, seq::WithAlpha(colors.Accent, 0.16));

                    auto const color = look.Glyph == seq::StrokeGlyph::Muted ? colors.Mute : colors.Accent;
                    DrawStroke(ds, look, x + lane.Cell / 2, lane.LaneTop + lane.LaneHeight / 2 - 4, std::min(lane.Cell * 0.55f, 30.0f), color);
                }

                // The step the keyboard is on.
                if (focus < pattern.size())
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

                drawLevel(state->Strokes, L"StrumLevelStrokes", 1.0, state->Dragging == seq::LanePart::StrokesLevel);
                drawLevel(state->Soft, L"StrumLevelSoft", 0.6, state->Dragging == seq::LanePart::SoftLevel);

                // How long each stroke sounds.
                ds.DrawText(res::GetString(L"StrumSounds"), 0, lane.SoundsTop + 4, colors.Text3, axisFormat);
                auto const handle = LengthBar(*state);

                for (auto const& sound : seq::StrokeSounds(pattern, state->Ring, state->NoteLength))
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
            automation::AutomationProperties::SetName(lane, say(m_strumPanel.LaneStep));
            automation::AutomationProperties::SetHelpText(lane, res::GetString(L"StrumLaneHelp"));
            automation::AutomationProperties::SetLiveSetting(lane, automation::Peers::AutomationLiveSetting::Polite);
            RefocusIfAsked(lane, L"strum:lane");

            auto const commitPattern = [weak, edit](std::wstring const& pattern, bool keyboard)
            {
                if (auto s = weak.get(); s && keyboard)
                {
                    s->AskToRefocus(L"strum:lane");
                }

                edit([pattern](seq::GeneratorSettings& edited) { edited.StrumPattern = pattern; });
            };

            auto const commitLevel = [weak, edit](bool strokes, double percent, bool keyboard)
            {
                if (auto s = weak.get(); s && keyboard)
                {
                    s->AskToRefocus(L"strum:lane");
                }

                auto const velocity = seq::VelocityOfPercent(percent);
                edit([strokes, velocity](seq::GeneratorSettings& edited) { (strokes ? edited.VelocityHigh : edited.VelocityLow) = velocity; });
            };

            // What a click, Enter or Space does to a step: the paint, or the next in the cycle.
            auto const strokeFor = [weak](wchar_t current)
            {
                auto s = weak.get();
                return s && s->m_strumPanel.Paint != 0 ? s->m_strumPanel.Paint : seq::NextStrokeOnClick(current);
            };

            // ---- the right-click menu: every stroke, and adding or taking out a step

            auto const showMenu = [weak, state, commitPattern](canvasXaml::CanvasControl const& canvas, size_t at, foundation::Point point, bool keyboard)
            {
                controls::MenuFlyout menu{};

                auto const setTo = [state, commitPattern, at, keyboard](wchar_t stroke)
                {
                    return [state, commitPattern, at, keyboard, stroke](auto&&, auto&&)
                    {
                        commitPattern(seq::SetStrumStep(state->Pattern, at, stroke), keyboard);
                    };
                };

                controls::MenuFlyoutSubItem strings{};
                strings.Text(res::GetString(L"StrokeStringMenu"));

                for (auto const& text : StrokeTexts)
                {
                    controls::MenuFlyoutItem item{};
                    item.Text(StrokeSpoken(text.Stroke));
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

                menu.Items().Append(controls::MenuFlyoutSeparator{});

                controls::MenuFlyoutItem add{};
                add.Text(res::GetString(L"StrumStepInsert"));
                add.IsEnabled(state->Pattern.size() < seq::MaximumStrumPattern);
                add.Click([state, commitPattern, at, keyboard](auto&&, auto&&) { commitPattern(seq::InsertStrumStep(state->Pattern, at), keyboard); });
                menu.Items().Append(add);

                controls::MenuFlyoutItem remove{};
                remove.Text(res::GetString(L"StrumStepRemove"));
                remove.IsEnabled(state->Pattern.size() > 1);
                remove.Click([weak, state, commitPattern, at, keyboard](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->m_strumPanel.LaneStep = at > 0 && at + 1 >= state->Pattern.size() ? at - 1 : at;
                    }

                    commitPattern(seq::RemoveStrumStep(state->Pattern, at), keyboard);
                });
                menu.Items().Append(remove);

                primitives::FlyoutShowOptions options{};
                options.Position(point);
                menu.ShowAt(canvas, options);
            };

            lane.GotFocus([weak](foundation::IInspectable const& sender, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_strumPanel.LaneFocused = sender.as<xaml::UIElement>().FocusState() == xaml::FocusState::Keyboard;
                    sender.as<canvasXaml::CanvasControl>().Invalidate();
                }
            });

            lane.LostFocus([weak](foundation::IInspectable const& sender, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_strumPanel.LaneFocused = false;
                    sender.as<canvasXaml::CanvasControl>().Invalidate();
                }
            });

            lane.PointerPressed([weak, state, strokeFor, showMenu, say](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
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

                    if (point.Properties().IsRightButtonPressed())
                    {
                        if (hit.Part == seq::LanePart::Step)
                        {
                            s->m_strumPanel.LaneStep = hit.Step;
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
                        s->m_strumPanel.LaneStep = hit.Step;
                        state->PaintWith = strokeFor(state->Pattern[hit.Step]);
                        state->Pattern = seq::SetStrumStep(state->Pattern, hit.Step, state->PaintWith);
                        state->LastStep = hit.Step;
                        automation::AutomationProperties::SetName(canvas, say(hit.Step));
                    }

                    canvas.CapturePointer(args.Pointer());
                    canvas.Invalidate();
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to start changing the strum pattern.")
            });

            lane.PointerMoved([weak, state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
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
                                s->m_strumPanel.LaneStep = step;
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
                            state->NoteLength = seq::NoteLengthAt(layout, bar->Step, at.X);
                        }

                        break;

                    default:
                        break;
                    }

                    canvas.Invalidate();
                    args.Handled(true);
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the strum pattern.")
            });

            // One edit when the drag ends, so a paint across many steps is one undo step.
            auto const letGo = [state, edit, commitPattern, commitLevel](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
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
                        if (state->NoteLength != state->StartLength)
                        {
                            auto const length = state->NoteLength;
                            edit([length](seq::GeneratorSettings& edited) { edited.NoteLength = length; });
                        }

                        break;

                    default:
                        break;
                    }
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to finish changing the strum pattern.")
            };

            lane.PointerReleased(letGo);
            lane.PointerCaptureLost(letGo);

            // ---- the keyboard: arrows move, letters type, Delete rings, Insert and Backspace add and take out

            lane.KeyDown([weak, state, strokeFor, commitPattern, commitLevel, say](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;
                    using winrt::Windows::System::VirtualKeyModifiers;

                    auto s = weak.get();

                    if (!s)
                    {
                        return;
                    }

                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    auto const size = state->Pattern.size();
                    auto& focus = s->m_strumPanel.LaneStep;
                    focus = std::min(focus, size - 1);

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
                        commitPattern(seq::SetStrumStep(state->Pattern, focus, L'-'), true);
                        break;

                    case VirtualKey::Enter:
                    case VirtualKey::Space:
                        commitPattern(seq::SetStrumStep(state->Pattern, focus, strokeFor(state->Pattern[focus])), true);
                        break;

                    case VirtualKey::Insert:
                        commitPattern(seq::InsertStrumStep(state->Pattern, focus), true);
                        break;

                    case VirtualKey::Back:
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
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to change the strum pattern from the keyboard.")
            });

            lane.CharacterReceived([weak, state, commitPattern](foundation::IInspectable const&, input::CharacterReceivedRoutedEventArgs const& args)
            {
                try
                {
                    auto const stroke = seq::StrokeForTyped(args.Character());
                    auto s = weak.get();

                    if (!stroke.has_value() || !s)
                    {
                        return;
                    }

                    args.Handled(true);

                    // Typing goes on to the next step, as in a text box.
                    auto& focus = s->m_strumPanel.LaneStep;
                    auto const at = std::min(focus, state->Pattern.size() - 1);
                    focus = std::min(at + 1, state->Pattern.size() - 1);
                    commitPattern(seq::SetStrumStep(state->Pattern, at, *stroke), true);
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to type a strum stroke.")
            });

            lane.ContextRequested([weak, state, showMenu](foundation::IInspectable const& sender, input::ContextRequestedEventArgs const& args)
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

                    if (!s)
                    {
                        return;
                    }

                    args.Handled(true);
                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    auto const steps = state->Pattern.size();
                    auto const layout = seq::MakeStrokeLaneLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), steps);
                    auto const at = std::min(s->m_strumPanel.LaneStep, steps - 1);
                    showMenu(canvas, at, foundation::Point{ seq::StepLeft(layout, at) + layout.Cell / 2, layout.LaneTop + 20 }, true);
                }
                MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to open the stroke menu.")
            });

            content.Children().Append(lane);

            // ---- the Paint chips

            winrt::midisequencer::WrapPanel paint{};
            automation::AutomationProperties::SetName(paint, res::GetString(L"StrumPaint"));

            auto paintLabel = Text(res::GetString(L"StrumPaint"), secondary, 11);
            paintLabel.Margin(xaml::Thickness{ 0, 3, 8, 4 });
            controls::ToolTipService::SetToolTip(paintLabel, winrt::box_value(res::GetString(L"StrumPaintHelp")));
            paint.Children().Append(paintLabel);

            auto const chipStyle = LookUpStyle(RootGrid(), L"ChipToggleStyle");
            auto const chips = std::make_shared<std::vector<std::pair<winrt::weak_ref<primitives::ToggleButton>, wchar_t>>>();

            auto const showPaint = [weak, chips]()
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const now = s->m_strumPanel.Paint;

                for (auto const& [chip, stroke] : *chips)
                {
                    if (auto const button = chip.get())
                    {
                        button.IsChecked(stroke == L'S' ? IsStringStroke(now) : stroke == now);
                    }
                }
            };

            auto const choosePaint = [weak, showPaint](wchar_t stroke)
            {
                if (auto s = weak.get())
                {
                    s->m_strumPanel.Paint = s->m_strumPanel.Paint == stroke ? 0 : stroke;
                }

                showPaint();
            };

            for (auto const& text : StrokeTexts)
            {
                if (IsStringStroke(text.Stroke) && text.Stroke != L'1')
                {
                    continue;
                }

                auto const isString = IsStringStroke(text.Stroke);
                auto const chipStroke = isString ? L'S' : text.Stroke;

                primitives::ToggleButton chip{};
                chip.Style(chipStyle);
                chip.Content(winrt::box_value(res::GetString(isString ? L"StrumPaintString" : text.ChipKey)));
                chip.Margin(xaml::Thickness{ 0, 0, 6, 4 });
                automation::AutomationProperties::SetName(chip, isString ? res::GetString(L"StrokeStringMenu") : res::GetString(text.NameKey));
                automation::AutomationProperties::SetHelpText(chip, res::GetString(L"StrumPaintHelp"));
                chips->emplace_back(winrt::make_weak(chip), chipStroke);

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
                                item.Text(StrokeSpoken(stroke));
                                item.Click([choosePaint, stroke](auto&&, auto&&) { choosePaint(stroke); });
                                menu.Items().Append(item);
                            }

                            menu.ShowAt(sender.as<xaml::FrameworkElement>());
                        }
                        MIDI_SEQUENCER_CATCH_AND_LOG(L"Unable to show the strings to paint.")
                    });
                }
                else
                {
                    chip.Click([choosePaint, chipStroke](auto&&, auto&&) { choosePaint(chipStroke); });
                }

                paint.Children().Append(chip);
            }

            showPaint();
            content.Children().Append(paint);
        }

        // ---- let strings ring, or how long each note sounds

        auto ringRow = Row(10);

        controls::ToggleSwitch ring{};
        ring.IsOn(generator.StrumRing);
        ring.OnContent(winrt::box_value(res::GetString(L"StrumRing")));
        ring.OffContent(winrt::box_value(res::GetString(L"StrumRing")));
        ring.MinWidth(0);
        automation::AutomationProperties::SetName(ring, res::GetString(L"StrumRing"));
        automation::AutomationProperties::SetHelpText(ring, res::GetString(L"StrumRingHelp"));
        controls::ToolTipService::SetToolTip(ring, winrt::box_value(res::GetString(L"StrumRingHelp")));
        RefocusIfAsked(ring, L"strum:ring");
        ring.Toggled([weak, edit](foundation::IInspectable const& sender, auto&&)
        {
            auto const toggle = sender.as<controls::ToggleSwitch>();
            auto const on = toggle.IsOn();

            if (auto s = weak.get(); s && toggle.FocusState() == xaml::FocusState::Keyboard)
            {
                s->AskToRefocus(L"strum:ring");
            }

            edit([on](seq::GeneratorSettings& edited) { edited.StrumRing = on; });
        });
        ringRow.Children().Append(ring);

        auto offLabel = Text(res::GetString(L"StrumOffLength"), secondary, 11);
        offLabel.TextWrapping(xaml::TextWrapping::NoWrap);
        ringRow.Children().Append(offLabel);

        controls::NumberBox length{};
        length.Style(LookUpStyle(RootGrid(), L"SmallNumberBoxStyle"));
        length.Minimum(1);
        length.Maximum(1600);
        length.SmallChange(5);
        length.LargeChange(25);
        length.Value(generator.NoteLength);
        length.Width(76);
        length.IsEnabled(!generator.StrumRing);
        automation::AutomationProperties::SetName(length, res::GetString(L"StrumNoteLengthName"));
        length.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
        {
            auto const value = args.NewValue();

            if (std::isfinite(value) && value != args.OldValue())
            {
                edit([value](seq::GeneratorSettings& edited) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
            }
        });
        ringRow.Children().Append(length);

        auto afterLabel = Text(res::GetString(asText ? L"StrumOffLengthAfterText" : L"StrumOffLengthAfter"), secondary, 11);
        ringRow.Children().Append(afterLabel);
        content.Children().Append(ringRow);

        return MakeGeneratorCard(winrt::hstring{}, content);
    }
}
