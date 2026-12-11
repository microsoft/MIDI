// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Strum generator's panel (comp 10; Pete, December 1 2026: "I love the new Strum page...
// I approve these designs"), and the small strum curve the piano roll's Strum tool uses (strum
// proposal; Pete, November 5 2026: "a user could pick the curve style and then when they drag the
// mouse it changes the top of the curve, but retains the overall curve shape").
//
// The panel is seven cards in the four generator areas: Chords from and Voiced for on the left,
// the pattern lane with Rasgueado and tremolo and Muted strokes under it in the middle, and the
// strum curve and Transpose on the right. The pattern card and the strum card share a height.
// Voiced for is in MainWindowStrumNeck.cpp, the lane in MainWindowStrumLane.cpp and the strum
// card in MainWindowStrumCurve.cpp.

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
        constexpr float CurveWidth = 380.0f;
        constexpr float CurveHeight = 104.0f;
        constexpr float CurveLeft = 14.0f;
        constexpr float CurveRight = 70.0f;      // room for the time at the end
        constexpr float CurveTop = 10.0f;
        constexpr float CurveBottom = 10.0f;

        std::wstring SpreadText(_In_ double spread, _In_ bool ticks)
        {
            return ticks ? std::wstring{ res::FormatString(L"StrumSpreadTicksFormat", std::lround(spread)) }
                         : std::wstring{ res::FormatString(L"StrumSpreadMsFormat", std::lround(spread)) };
        }

        // The pattern card and the strum card share a top and a bottom while they're side by
        // side (Pete: "Please align height of boxes 3 and 6 so the layout looks more intentional").
        // Each card's content keeps its own height, so making the cards taller doesn't feed back.
        void MatchCardHeights(_In_ controls::Border const& first, _In_ controls::Border const& second)
        {
            auto const match = [a = winrt::make_weak(first), b = winrt::make_weak(second)](auto&&, auto&&)
            {
                try
                {
                    auto const one = a.get();
                    auto const two = b.get();

                    if (one == nullptr || two == nullptr)
                    {
                        return;
                    }

                    auto const inOne = one.Child().try_as<xaml::FrameworkElement>();
                    auto const inTwo = two.Child().try_as<xaml::FrameworkElement>();

                    if (inOne == nullptr || inTwo == nullptr)
                    {
                        return;
                    }

                    // Below about 1500 pixels the strum card goes under the pattern card.
                    auto const at = two.TransformToVisual(one).TransformPoint(foundation::Point{ 0, 0 });
                    auto const beside = std::abs(at.Y) < 1.0f && at.X > 0.0f;

                    auto const chrome = one.Padding().Top + one.Padding().Bottom + one.BorderThickness().Top + one.BorderThickness().Bottom;
                    auto const height = beside ? std::max(inOne.ActualHeight(), inTwo.ActualHeight()) + chrome : 0.0;

                    if (one.MinHeight() != height)
                    {
                        one.MinHeight(height);
                    }

                    if (two.MinHeight() != height)
                    {
                        two.MinHeight(height);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to line up the Strum's cards.")
            };

            for (auto const& card : { first, second })
            {
                if (auto const inside = card.Child().try_as<xaml::FrameworkElement>())
                {
                    inside.VerticalAlignment(xaml::VerticalAlignment::Top);
                    inside.SizeChanged(match);
                }

                card.SizeChanged(match);
            }
        }
    }

    // ---------------------------------------------------------------- the curve

    _Use_decl_annotations_
    canvasXaml::CanvasControl ClipEditorController::MakeStrumCurve(std::shared_ptr<StrumCurveState> const& state, std::function<void(double)> const& changed, std::function<void(double)> const& committed)
    {
        canvasXaml::CanvasControl canvas{};
        canvas.ClearColor(winrt::Microsoft::UI::Colors::Transparent());
        canvas.Width(CurveWidth);
        canvas.Height(CurveHeight);
        canvas.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        automation::AutomationProperties::SetName(canvas, res::GetString(L"StrumCurveName"));
        automation::AutomationProperties::SetHelpText(canvas, res::GetString(L"StrumCurveHelp"));
        controls::ToolTipService::SetToolTip(canvas, winrt::box_value(res::GetString(L"StrumCurveHelp")));

        auto const weak = WeakEditor();

        canvas.Draw([weak, state](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
        {
            try
            {
                auto strong = weak.get();

                if (strong == nullptr)
                {
                    return;
                }

                auto const& colors = strong->App().m_palette;
                auto const ds = args.DrawingSession();
                auto const width = static_cast<float>(sender.ActualWidth());
                auto const height = static_cast<float>(sender.ActualHeight());
                auto const usable = std::max(1.0f, width - CurveLeft - CurveRight);
                auto const strings = std::max<size_t>(2, state->Strings);
                auto const rowGap = (height - CurveTop - CurveBottom) / static_cast<float>(strings - 1);
                auto const most = std::max(1.0, state->MostSpread);

                ds.FillRoundedRectangle(0, 0, width, height, 6.0f, 6.0f, colors.RollBackground);

                // The strings, lowest at the bottom.
                for (size_t i = 0; i < strings; ++i)
                {
                    auto const y = height - CurveBottom - rowGap * static_cast<float>(i);
                    ds.DrawLine(CurveLeft, y, width - CurveRight + 8.0f, y, seq::WithAlpha(colors.Text3, 0.35), 1.0f);
                }

                // Each string's note where the strum reaches it, joined along the shape.
                std::optional<foundation::Point> previous{};
                foundation::Point last{};

                for (size_t i = 0; i < strings; ++i)
                {
                    auto const x = static_cast<double>(i) / static_cast<double>(strings - 1);
                    auto const at = state->Spread * seq::StrumCurve(state->Shape, x, state->Bend);
                    foundation::Point point{ CurveLeft + static_cast<float>(at / most) * usable, height - CurveBottom - rowGap * static_cast<float>(i) };

                    if (previous.has_value())
                    {
                        ds.DrawLine(previous->X, previous->Y, point.X, point.Y, seq::WithAlpha(colors.SelectionStroke, 0.55), 1.5f);
                    }

                    ds.FillCircle(point.X, point.Y, 3.6f, colors.SelectionStroke);
                    previous = point;
                    last = point;
                }

                // The handle at the top, which a drag moves, and how long the strum takes.
                ds.DrawCircle(last.X, last.Y, state->Dragging ? 7.5f : 6.0f, colors.Text, 1.6f);

                canvasText::CanvasTextFormat format{};
                format.FontFamily(L"Segoe UI Variable Text");
                format.FontSize(12.0f);
                format.WordWrapping(canvasText::CanvasWordWrapping::NoWrap);
                ds.DrawText(winrt::hstring{ SpreadText(state->Spread, state->Ticks) }, last.X + 12.0f, last.Y - 9.0f, colors.Text, format);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to draw the strum curve.")
        });

        auto const spreadAt = [state](canvasXaml::CanvasControl const& sender, input::PointerRoutedEventArgs const& args)
        {
            auto const x = args.GetCurrentPoint(sender).Position().X;
            auto const usable = std::max(1.0, sender.ActualWidth() - CurveLeft - CurveRight);
            return std::clamp(std::round((x - CurveLeft) / usable * state->MostSpread), 0.0, state->MostSpread);
        };

        canvas.PointerPressed([state, spreadAt, changed](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const control = sender.as<canvasXaml::CanvasControl>();
                state->Dragging = true;
                state->Spread = spreadAt(control, args);
                control.CapturePointer(args.Pointer());
                control.Invalidate();

                if (changed)
                {
                    changed(state->Spread);
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start changing the strum.")
        });
        AttachEditorStatusHints(canvas, [](auto const&)
        {
            return seq::status::Hints{ seq::status::Gesture(L"ActionHintDrag", L"ActionHintStrumSpread") };
        });

        canvas.PointerMoved([state, spreadAt, changed](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                if (!state->Dragging)
                {
                    return;
                }

                auto const control = sender.as<canvasXaml::CanvasControl>();
                auto const spread = spreadAt(control, args);

                if (spread != state->Spread)
                {
                    state->Spread = spread;
                    control.Invalidate();

                    if (changed)
                    {
                        changed(spread);
                    }
                }

                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change the strum.")
        });

        // The edit is made once, when the drag ends, so the panel isn't built again under it.
        auto const letGo = [state, committed](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
        {
            try
            {
                if (!state->Dragging)
                {
                    return;
                }

                // Cleared first: letting go of the capture comes straight back here.
                state->Dragging = false;
                auto const control = sender.as<canvasXaml::CanvasControl>();
                control.ReleasePointerCaptures();
                control.Invalidate();

                if (committed)
                {
                    committed(state->Spread);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish changing the strum.")
        };

        canvas.PointerReleased(letGo);
        canvas.PointerCaptureLost(letGo);
        return canvas;
    }

    // ---------------------------------------------------------------- segments

    _Use_decl_annotations_
    xaml::FrameworkElement ClipEditorController::MakeSegmented(winrt::hstring const& name, std::vector<winrt::hstring> const& labels, size_t selected, std::wstring const& focusKey, std::function<void(size_t)> const& choose)
    {
        using namespace strumparts;

        auto const style = LookUpStyle(ResourceRoot(), L"SegmentStyle");
        auto const group = winrt::hstring{ L"segment:" + focusKey };
        auto const buttons = std::make_shared<std::vector<winrt::weak_ref<controls::RadioButton>>>();

        auto strip = Row(0);
        strip.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        automation::AutomationProperties::SetName(strip, name);

        for (size_t i = 0; i < labels.size(); ++i)
        {
            controls::RadioButton segment{};
            segment.Style(style);
            segment.GroupName(group);
            segment.Content(winrt::box_value(labels[i]));
            segment.IsChecked(i == selected);
            automation::AutomationProperties::SetName(segment, labels[i]);
            automation::AutomationProperties::SetHelpText(segment, name);
            automation::AutomationProperties::SetPositionInSet(segment, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(segment, static_cast<int32_t>(labels.size()));
            buttons->push_back(winrt::make_weak(segment));

            auto const key = focusKey + L":" + std::to_wstring(i);
            RefocusIfAsked(segment, key);

            segment.Checked([weak = WeakEditor(), choose, i, selected, key](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    if (i == selected)
                    {
                        return;
                    }

                    // Chosen from the keyboard, the focus comes back to it after the panel is built again.
                    auto const self = weak.get();

                    if (self && sender.as<controls::Control>().FocusState() == xaml::FocusState::Keyboard)
                    {
                        self->AskToRefocus(key);
                    }

                    choose(i);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to choose a segment.")
            });

            // The arrows move to the next segment and choose it, as in a radio group.
            segment.KeyDown([weak = WeakEditor(), buttons, i, focusKey](auto&&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    int32_t by{ 0 };

                    switch (args.Key())
                    {
                    case VirtualKey::Left:
                    case VirtualKey::Up:
                        by = -1;
                        break;

                    case VirtualKey::Right:
                    case VirtualKey::Down:
                        by = 1;
                        break;

                    default:
                        return;
                    }

                    args.Handled(true);
                    auto const next = static_cast<int32_t>(i) + by;

                    if (next < 0 || next >= static_cast<int32_t>(buttons->size()))
                    {
                        return;
                    }

                    if (auto const target = (*buttons)[static_cast<size_t>(next)].get())
                    {
                        if (auto self = weak.get())
                        {
                            self->AskToRefocus(focusKey + L":" + std::to_wstring(next));
                        }

                        target.Focus(xaml::FocusState::Keyboard);
                        target.IsChecked(true);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to move between segments.")
            });

            strip.Children().Append(segment);
        }

        controls::Border frame{};
        frame.BorderBrush(App().ThemeBrush(L"SeqStrokeStrongBrush"));
        frame.Background(App().ThemeBrush(L"SeqChipBrush"));
        frame.BorderThickness(xaml::Thickness{ 1 });
        frame.CornerRadius(xaml::CornerRadius{ 6, 6, 6, 6 });
        frame.Padding(xaml::Thickness{ 2 });
        frame.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        frame.VerticalAlignment(xaml::VerticalAlignment::Center);
        frame.Child(strip);
        return frame;
    }

    // ---------------------------------------------------------------- the generator's settings

    _Use_decl_annotations_
    void ClipEditorController::AddStrumSettings(
        controls::StackPanel const& body,
        seq::GeneratorSettings const& generator,
        std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        using namespace strumparts;

        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const pattern = seq::CleanStrumPattern(generator.StrumPattern);
        auto const smallButton = LookUpStyle(ResourceRoot(), L"SmallButtonStyle");

        GeneratorAreas areas{};

        // ---- 1: where the chords come from, the card every chord generator shares (comp 11)
        areas.Source = MakeSourceCard(generator, GeneratorSourceText{ L"StrumChordsFrom", L"StrumFromChordsHelp", L"ArpFromChordsNone", L"StrumFromTrackHelp", L"StrumLatchHelp" }, edit);

        // ---- 2: the instrument, as pictures, and its neck
        areas.WhatItPlays = MakeStrumVoicedCard(generator, edit);

        // ---- 3: the pattern, a lane of strokes
        auto patternCard = MakeStrumPatternCard(generator, edit);

        controls::StackPanel rhythm{};
        rhythm.Spacing(14);
        rhythm.Children().Append(patternCard);

        // ---- 4 and 5: only when the pattern has strokes they're for

        std::vector<controls::Border> extras{};

        if (seq::PatternUses(pattern, L"RT"))
        {
            auto form = MakeForm(120);

            // Strokes in a step: fewer, the count, more.
            auto count = Row(6);
            auto const burst = std::clamp<int32_t>(generator.StrumBurst, 2, 12);

            auto const addButton = [&](wchar_t const* textKey, wchar_t const* nameKey, int32_t by)
            {
                controls::Button button{};
                button.Style(smallButton);
                button.Content(winrt::box_value(res::GetString(textKey)));
                button.MinWidth(30);
                button.IsEnabled(burst + by >= 2 && burst + by <= 12);
                automation::AutomationProperties::SetName(button, res::GetString(nameKey));
                automation::AutomationProperties::SetHelpText(button, res::GetString(L"StrumBurstHelp"));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(nameKey)));

                auto const key = L"strum:burst:" + std::to_wstring(by);
                RefocusIfAsked(button, key);

                button.Click([weak = WeakEditor(), edit, by, key](auto&&, auto&&)
                {
                    if (auto self = weak.get())
                    {
                        self->AskToRefocus(key);
                    }

                    edit([by](seq::GeneratorSettings& edited) { edited.StrumBurst = static_cast<uint8_t>(std::clamp(edited.StrumBurst + by, 2, 12)); });
                });

                return button;
            };

            count.Children().Append(addButton(L"TransposeLowerText", L"StrumBurstFewer", -1));

            auto value = Text(winrt::hstring{ std::to_wstring(burst) }, App().BrushFor(App().m_palette.Text), 13);
            value.MinWidth(18);
            value.TextAlignment(xaml::TextAlignment::Center);
            value.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            automation::AutomationProperties::SetName(value, res::FormatString(L"StrumBurstSaysFormat", burst));
            count.Children().Append(value);

            count.Children().Append(addButton(L"TransposeHigherText", L"StrumBurstMore", 1));
            AddFormRow(form, res::GetString(L"StrumBurstSteps"), label, count);

            controls::StackPanel content{};
            content.Spacing(8);
            content.Children().Append(form);

            // How an R speeds up or slows down: the strum shapes, one strip under its label.
            std::vector<winrt::hstring> shapes{};

            for (auto const key : StrumShapeKeys)
            {
                shapes.push_back(res::GetString(key));
            }

            auto speedLabel = Text(res::GetString(L"StrumBurstCurve"), label, 12);
            content.Children().Append(speedLabel);
            auto speeds = MakeSegmented(res::GetString(L"StrumBurstCurve"), shapes, static_cast<size_t>(generator.StrumBurstCurve), L"strum:burstcurve", [edit](size_t chosen)
            {
                edit([chosen](seq::GeneratorSettings& edited) { edited.StrumBurstCurve = static_cast<seq::StrumShape>(chosen); });
            });
            controls::ToolTipService::SetToolTip(speeds, winrt::box_value(res::GetString(L"StrumBurstCurveHelp")));
            content.Children().Append(speeds);

            extras.push_back(MakeGeneratorCard(res::GetString(L"StrumBurstTitle"), content, res::GetString(L"StrumBurstWhen")));
        }

        if (seq::PatternUses(pattern, L"xX"))
        {
            auto form = MakeForm(84);
            auto const keySwitch = generator.StrumMute == seq::StrumMuting::KeySwitch;

            auto play = MakeSegmented(res::GetString(L"StrumMuted"), { res::GetString(L"StrumMutedShort"), res::GetString(L"StrumMutedKeySwitch") }, keySwitch ? 1 : 0, L"strum:muting", [edit](size_t chosen)
            {
                edit([chosen](seq::GeneratorSettings& edited) { edited.StrumMute = chosen == 1 ? seq::StrumMuting::KeySwitch : seq::StrumMuting::Short; });
            });
            controls::ToolTipService::SetToolTip(play, winrt::box_value(res::GetString(keySwitch ? L"StrumMutedKeySwitchHelp" : L"StrumMutedShortHelp")));
            AddFormRow(form, res::GetString(L"StrumMutedPlay"), label, play);

            // The keys use the note field every generator shares (comp 11).
            auto const keyField = [&](wchar_t const* labelKey, uint8_t value, std::function<void(seq::GeneratorSettings&, uint8_t)> apply)
            {
                auto field = MakeNoteField(NoteFieldSpec{
                    .Label = res::GetString(labelKey),
                    .Header = false,
                    .Value = value,
                    .Enabled = keySwitch,
                    .Width = 140,
                    .Changed = [edit, apply](uint8_t note) { edit([apply, note](seq::GeneratorSettings& edited) { apply(edited, note); }); } });
                field.HorizontalAlignment(xaml::HorizontalAlignment::Left);
                return field;
            };

            AddFormRow(form, res::GetString(L"StrumMuteKey"), label, keyField(L"StrumMuteKey", generator.StrumMuteKey, [](seq::GeneratorSettings& edited, uint8_t note) { edited.StrumMuteKey = note; }));
            AddFormRow(form, res::GetString(L"StrumOpenKey"), label, keyField(L"StrumOpenKey", generator.StrumOpenKey, [](seq::GeneratorSettings& edited, uint8_t note) { edited.StrumOpenKey = note; }));

            extras.push_back(MakeGeneratorCard(res::GetString(L"StrumMuted"), form, res::GetString(L"StrumMutedWhen")));
        }

        if (!extras.empty())
        {
            controls::Grid pair{};
            pair.ColumnSpacing(14);
            AddColumns(pair, { Star(), Star() });

            for (size_t i = 0; i < extras.size(); ++i)
            {
                controls::Grid::SetColumn(extras[i], static_cast<int32_t>(i));
                pair.Children().Append(extras[i]);
            }

            rhythm.Children().Append(pair);
        }

        areas.Rhythm = rhythm;

        // ---- 6: the strum itself
        auto strumCard = MakeStrumCurveCard(generator, edit);
        areas.HowItPlays = strumCard;

        // ---- 7: up or down, after the shape is voiced, on a keyboard (comp 11)
        areas.Output = MakeTransposeCard(generator.Transpose, [weak = WeakEditor(), clipId = ClipId()]()
        {
            auto s = weak.get();
            return s ? s->PlayingChordNotes(clipId) : std::vector<uint8_t>{};
        }, edit);

        body.Children().Append(MakeGeneratorAreas(areas));
        MatchCardHeights(patternCard, strumCard);
    }
}
