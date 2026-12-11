// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Strum's Voiced for card (comp 10, card 2): the instruments as pictures, and for a guitar or
// a ukulele its neck, with the capo, the four frets the shapes stay near, and the shape of the
// chord playing now. The capo and the shaded frets are dragged on the neck, moved with the arrow
// keys, or picked in the two lists under it. A piano, a harp or the chord as written shows the
// chord on a keyboard instead.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "Harmony.h"
#include "MainWindowStrumParts.h"
#include "NoteField.h"
#include "SequenceStrum.h"
#include "StringResources.h"
#include "StrumLane.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double NeckHeight = 118.0;
        constexpr double KeysHeight = 52.0;
        constexpr uint8_t KeysFirst = 36;
        constexpr uint8_t KeysLast = 96;

        enum class TilePicture : uint8_t
        {
            Guitar,
            Ukulele,
            Piano,
            Harp,
            Written,
        };

        // The comp's order: the fretted instruments, then piano, harp, and the chord as written.
        struct InstrumentTile
        {
            ::midisequencer::StrumInstrument Instrument;
            TilePicture Picture;
            wchar_t const* NameKey;
            wchar_t const* HelpKey;
        };

        constexpr std::array<InstrumentTile, 5> Tiles{ {
            { ::midisequencer::StrumInstrument::Guitar, TilePicture::Guitar, L"StrumInstrumentGuitar", L"StrumInstrumentGuitarHelp" },
            { ::midisequencer::StrumInstrument::Ukulele, TilePicture::Ukulele, L"StrumInstrumentUkulele", L"StrumInstrumentUkuleleHelp" },
            { ::midisequencer::StrumInstrument::Piano, TilePicture::Piano, L"StrumInstrumentPiano", L"StrumInstrumentPianoHelp" },
            { ::midisequencer::StrumInstrument::Harp, TilePicture::Harp, L"StrumInstrumentHarp", L"StrumInstrumentHarpHelp" },
            { ::midisequencer::StrumInstrument::AsWritten, TilePicture::Written, L"StrumTileWritten", L"StrumInstrumentAsWrittenHelp" },
        } };

        // The chord the card shows: its notes, bass and name.
        struct ChordShown
        {
            std::vector<uint8_t> Classes{};
            uint8_t Bass{ 0 };
            std::vector<uint8_t> Notes{};
            std::wstring Name{};
        };

        struct NeckState
        {
            ::midisequencer::StrumInstrument Instrument{ ::midisequencer::StrumInstrument::Guitar };
            std::optional<ChordShown> Chord{};
            uint8_t Capo{ 0 };
            uint8_t Position{ 0 };
            ::midisequencer::NeckPart Dragging{ ::midisequencer::NeckPart::Nothing };
            float Grab{ 0.0f };
            uint8_t StartCapo{ 0 };
            uint8_t StartPosition{ 0 };
        };

        std::optional<int64_t> FirstPlacementTick(_In_ ::midisequencer::Sequence const& sequence, _In_ std::wstring const& clipId)
        {
            std::optional<int64_t> found{};

            ::midisequencer::ForEachTrack(sequence, [&](::midisequencer::Track const& track, size_t)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId && (!found.has_value() || placement.Tick < *found))
                    {
                        found = placement.Tick;
                    }
                }

                return true;
            });

            return found;
        }

        void DrawTilePicture(_In_ canvas::CanvasDrawingSession const& ds, _In_ ::midisequencer::Palette const& colors, _In_ TilePicture picture, _In_ bool chosen, _In_ float w, _In_ float h)
        {
            auto const stroke = chosen ? colors.Accent : colors.Text2;
            auto const faint = ::midisequencer::WithAlpha(colors.Text3, 0.6);

            switch (picture)
            {
            case TilePicture::Guitar:
            case TilePicture::Ukulele:
            {
                auto const strings = picture == TilePicture::Guitar ? 6 : 4;
                ds.DrawRoundedRectangle(4, 6, w - 8, h - 12, 3, 3, colors.Divider, 1.0f);

                for (int i = 0; i < strings; ++i)
                {
                    auto const y = 8.0f + static_cast<float>(i) * (h - 16.0f) / static_cast<float>(strings - 1);
                    ds.DrawLine(4, y, w - 4, y, ::midisequencer::WithAlpha(stroke, 0.8), 1.0f);
                }

                for (int f = 1; f < 4; ++f)
                {
                    auto const x = 4.0f + static_cast<float>(f) * (w - 8.0f) / 4.0f;
                    ds.DrawLine(x, 6, x, h - 6, faint, 1.0f);
                }

                break;
            }

            case TilePicture::Piano:
            {
                auto const key = (w - 6.0f) / 9.0f;

                for (int i = 0; i < 9; ++i)
                {
                    ds.FillRoundedRectangle(3.0f + static_cast<float>(i) * key, 4, key - 1.0f, h - 8, 1, 1, colors.KeyWhite);
                }

                for (auto const i : { 0, 1, 3, 4, 5, 7 })
                {
                    ds.FillRectangle(3.0f + (static_cast<float>(i) + 0.7f) * key, 4, key * 0.6f, (h - 8.0f) * 0.6f, colors.KeyBlack);
                }

                if (chosen)
                {
                    ds.DrawRoundedRectangle(2, 3, w - 4, h - 6, 2, 2, stroke, 1.0f);
                }

                break;
            }

            case TilePicture::Harp:
            {
                canvasGeometry::CanvasPathBuilder path{ ds };
                path.BeginFigure(8, h - 4);
                path.AddLine(8, 4);
                path.AddQuadraticBezier(foundation::Numerics::float2{ w / 2.0f, 2.0f }, foundation::Numerics::float2{ w - 8.0f, h * 0.45f });
                path.AddLine(w - 8, h - 4);
                path.EndFigure(canvasGeometry::CanvasFigureLoop::Closed);
                ds.DrawGeometry(canvasGeometry::CanvasGeometry::CreatePath(path), stroke, 1.4f);

                for (int i = 1; i < 8; ++i)
                {
                    auto const x = 8.0f + static_cast<float>(i) * (w - 16.0f) / 8.0f;
                    ds.DrawLine(x, h - 4, x, 4.0f + (x - 8.0f) / (w - 16.0f) * h * 0.45f, ::midisequencer::WithAlpha(stroke, 0.7), 1.0f);
                }

                break;
            }

            case TilePicture::Written:
            {
                for (int i = 0; i < 5; ++i)
                {
                    auto const y = 3.0f + static_cast<float>(i) * (h - 6.0f) / 4.0f;
                    ds.DrawLine(4, y, w - 4, y, faint, 1.0f);
                }

                auto const step = (h - 6.0f) / 8.0f;

                for (auto const [x, y] : { std::pair{ 0.32f, 6 }, std::pair{ 0.32f, 4 }, std::pair{ 0.32f, 2 }, std::pair{ 0.68f, 5 }, std::pair{ 0.68f, 2 } })
                {
                    ds.FillEllipse(w * x, 3.0f + static_cast<float>(y) * step, 4, 3, stroke);
                }

                break;
            }
            }
        }

        std::wstring ShapeText(_In_ ::midisequencer::NeckShapeName const& shape, _In_ std::wstring const& chord)
        {
            if (chord.empty())
            {
                return shape.Open ? std::wstring{ res::GetString(L"StrumShapeOpenAlone") } : std::wstring{ res::FormatString(L"StrumShapeFretAloneFormat", shape.Fret) };
            }

            return shape.Open ? std::wstring{ res::FormatString(L"StrumShapeOpenFormat", chord) } : std::wstring{ res::FormatString(L"StrumShapeFretFormat", chord, shape.Fret) };
        }

        std::wstring NeckSays(_In_ uint8_t capo, _In_ uint8_t position)
        {
            auto const shapes = ::midisequencer::ShapesFret(capo, position);
            std::wstring const capoText{ capo == 0 ? res::GetString(L"StrumNeckNoCapo") : res::FormatString(L"StrumNeckCapoFormat", capo) };
            std::wstring const shapesText{ shapes == 0 ? res::GetString(L"StrumNeckOpenShapes") : res::FormatString(L"StrumNeckShapesFormat", shapes) };
            return std::wstring{ res::FormatString(L"StrumNeckSaysFormat", capoText, shapesText) };
        }
    }

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeStrumVoicedCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const instrument = generator.Instrument;
        auto const fretted = instrument == seq::StrumInstrument::Guitar || instrument == seq::StrumInstrument::Ukulele;

        // ---- the chord playing now: at the playhead while this clip plays, or its first

        std::optional<ChordShown> chord{};

        if (generator.ArpSource == seq::ArpeggiatorSource::Chords && App().m_doc.Harmony.has_value() && !App().m_doc.Harmony->Chords.empty())
        {
            auto const start = FirstPlacementTick(App().m_doc, ClipId()).value_or(0);
            auto const playing = App().m_engine != nullptr && App().m_engine->IsPlaying() && m_editorPlayhead >= 0;
            auto const at = start + (playing ? m_editorPlayhead : 0);
            auto found = seq::ChordAt(*App().m_doc.Harmony, at);

            if (found == nullptr)
            {
                for (auto const& candidate : App().m_doc.Harmony->Chords)
                {
                    if (candidate.Tick >= at)
                    {
                        found = &candidate;
                        break;
                    }
                }
            }

            if (found == nullptr)
            {
                found = &App().m_doc.Harmony->Chords.front();
            }

            ChordShown shown{};
            shown.Classes = seq::ChordPitchClasses(*found);
            shown.Bass = static_cast<uint8_t>(found->Bass.value_or(found->Root) % 12);
            shown.Classes.push_back(shown.Bass);
            shown.Notes = seq::ChordNotes(*found);
            shown.Name = seq::ChordName(*found, seq::KeyAt(*App().m_doc.Harmony, found->Tick));
            chord = std::move(shown);
        }
        else if (auto const notes = PlayingChordNotes(ClipId()); !notes.empty())
        {
            // What it plays, as it was before the transpose.
            ChordShown shown{};
            uint8_t lowest{ 127 };

            for (auto const note : notes)
            {
                auto const before = static_cast<uint8_t>(std::clamp(static_cast<int32_t>(note) - generator.Transpose, 0, 127));
                shown.Classes.push_back(before % 12);
                shown.Notes.push_back(before);
                lowest = std::min(lowest, before);
            }

            shown.Bass = lowest % 12;
            chord = std::move(shown);
        }

        auto const voice = [instrument](std::optional<ChordShown> const& shown, uint8_t capo, uint8_t position)
        {
            return shown.has_value() ? seq::VoiceChord(instrument, shown->Classes, shown->Bass, shown->Notes, capo, position) : std::vector<seq::StrungNote>{};
        };

        // ---- what's shown at the right of the title

        std::wstring detail{ chord.has_value() ? chord->Name : std::wstring{} };

        if (fretted && chord.has_value())
        {
            auto const shape = seq::NeckShape(instrument, voice(chord, generator.StrumCapo, generator.StrumPosition), generator.StrumCapo);
            detail = ShapeText(seq::DescribeNeckShape(shape, generator.StrumCapo), chord->Name);
        }

        controls::StackPanel content{};
        content.Spacing(10);

        // ---- the instruments, a radio group of pictures

        controls::Grid tiles{};
        tiles.ColumnSpacing(6);
        tiles.TabFocusNavigation(input::KeyboardNavigationMode::Once);
        AddColumns(tiles, { Star(), Star(), Star(), Star(), Star() });

        auto const tileStyle = LookUpStyle(ResourceRoot(), L"SourceTileStyle");
        auto const buttons = std::make_shared<std::array<winrt::weak_ref<controls::RadioButton>, Tiles.size()>>();

        for (size_t i = 0; i < Tiles.size(); ++i)
        {
            auto const& tile = Tiles[i];
            auto const chosen = tile.Instrument == instrument;
            auto const name = res::GetString(tile.NameKey);
            auto const help = res::GetString(tile.HelpKey);

            auto picture = MakeGeneratorCanvas([weak, picture = tile.Picture, chosen](canvas::CanvasDrawingSession const& ds, float width, float height)
            {
                if (auto s = weak.get())
                {
                    DrawTilePicture(ds, s->App().m_palette, picture, chosen, width, height);
                }
            });
            picture.Width(40);
            picture.Height(26);
            picture.IsHitTestVisible(false);
            picture.HorizontalAlignment(xaml::HorizontalAlignment::Center);

            controls::StackPanel face{};
            face.Spacing(3);
            face.Children().Append(picture);
            auto caption = Text(name, label, 11);
            caption.TextWrapping(xaml::TextWrapping::NoWrap);
            caption.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            face.Children().Append(caption);

            controls::RadioButton button{};
            button.Style(tileStyle);
            button.Height(58);
            button.Padding(xaml::Thickness{ 2, 4, 2, 4 });
            button.GroupName(L"StrumInstrumentTiles");
            button.Content(face);
            button.IsChecked(chosen);
            automation::AutomationProperties::SetName(button, name);
            automation::AutomationProperties::SetHelpText(button, help);
            automation::AutomationProperties::SetPositionInSet(button, static_cast<int32_t>(i) + 1);
            automation::AutomationProperties::SetSizeOfSet(button, static_cast<int32_t>(Tiles.size()));
            controls::ToolTipService::SetToolTip(button, winrt::box_value(help));
            (*buttons)[i] = winrt::make_weak(button);

            auto const key = L"strum:instrument:" + std::to_wstring(i);
            RefocusIfAsked(button, key);

            button.Checked([edit, chosen, which = tile.Instrument](auto&&, auto&&)
            {
                if (!chosen)
                {
                    edit([which](seq::GeneratorSettings& edited) { edited.Instrument = which; });
                }
            });

            button.KeyDown([weak, buttons, i](auto&&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    auto const key = args.Key();
                    auto const by = key == VirtualKey::Left || key == VirtualKey::Up ? -1 : key == VirtualKey::Right || key == VirtualKey::Down ? 1 : 0;

                    if (by == 0)
                    {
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
                        if (auto s = weak.get())
                        {
                            s->AskToRefocus(L"strum:instrument:" + std::to_wstring(next));
                        }

                        target.Focus(xaml::FocusState::Keyboard);
                        target.IsChecked(true);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to move between instruments.")
            });

            controls::Grid::SetColumn(button, static_cast<int32_t>(i));
            tiles.Children().Append(button);
        }

        content.Children().Append(tiles);

        if (fretted)
        {
            // ---- the neck

            auto state = std::make_shared<NeckState>();
            state->Instrument = instrument;
            state->Chord = chord;
            state->Capo = std::min<uint8_t>(generator.StrumCapo, seq::MostCapo);
            state->Position = std::min<uint8_t>(generator.StrumPosition, seq::MostPosition);

            auto neck = MakeGeneratorCanvas([weak, state, voice](canvas::CanvasDrawingSession const& ds, float width, float height)
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const& colors = s->App().m_palette;
                auto const strings = seq::InstrumentStrings(state->Instrument);
                auto const neck = seq::MakeNeckLayout(width, height, strings);
                auto const top = neck.Top;
                auto const bottom = height - neck.Bottom;
                auto const capo = state->Capo;
                auto const shapes = seq::ShapesFret(capo, state->Position);

                ds.FillRoundedRectangle(neck.Left, top - 6, width - neck.Left - neck.Right, bottom - top + 12, 3, 3, colors.LaneBackground);
                ds.DrawRoundedRectangle(neck.Left, top - 6, width - neck.Left - neck.Right, bottom - top + 12, 3, 3, colors.Divider, 1.0f);

                // Where the shapes stay: four frets, shaded.
                auto const from = std::min<int32_t>(shapes, seq::NeckFretsShown - 1);
                auto const to = std::min<int32_t>(from + seq::NeckWindowFrets, seq::NeckFretsShown);
                auto const windowLeft = seq::FretLineX(neck, from);
                auto const windowRight = seq::FretLineX(neck, to);
                ds.FillRoundedRectangle(windowLeft, top - 8, windowRight - windowLeft, bottom - top + 16, 4, 4, seq::WithAlpha(colors.Accent, 0.12));
                ds.DrawRoundedRectangle(windowLeft, top - 8, windowRight - windowLeft, bottom - top + 16, 4, 4, seq::WithAlpha(colors.Accent, state->Dragging == seq::NeckPart::Window ? 0.9 : 0.5), 1.0f);

                auto const caption = shapes == 0 ? res::GetString(L"StrumNeckWindowOpen") : res::FormatString(L"StrumNeckWindowFormat", shapes);
                ds.DrawText(caption, windowLeft + 4, 0, colors.Accent, CanvasFormat(10, true));

                // The nut, the frets and their dots.
                ds.DrawLine(neck.Left, top - 6, neck.Left, bottom + 6, colors.Text2, 4.0f);

                for (int32_t f = 1; f <= seq::NeckFretsShown; ++f)
                {
                    auto const x = seq::FretLineX(neck, f);
                    ds.DrawLine(x, top - 6, x, bottom + 6, seq::WithAlpha(colors.Text3, 0.5), 1.0f);

                    if (f == 3 || f == 5 || f == 7 || f == 9)
                    {
                        ds.FillCircle(seq::FretMiddleX(neck, f), height - 6, 2.5f, colors.Text3);
                    }
                    else if (f == 12)
                    {
                        ds.FillCircle(seq::FretMiddleX(neck, f) - 4, height - 6, 2.5f, colors.Text3);
                        ds.FillCircle(seq::FretMiddleX(neck, f) + 4, height - 6, 2.5f, colors.Text3);
                    }
                }

                for (uint8_t string = 0; string < strings; ++string)
                {
                    auto const y = seq::StringY(neck, string);
                    ds.DrawLine(neck.Left, y, width - neck.Right, y, seq::WithAlpha(colors.Text2, 0.7), 1.0f + static_cast<float>(strings - string) * 0.2f);
                }

                // The capo, or where one waits at the nut.
                auto const capoX = seq::FretLineX(neck, capo);
                auto const capoColor = capo > 0 ? colors.Text : seq::WithAlpha(colors.Text, state->Dragging == seq::NeckPart::Capo ? 0.6 : 0.25);
                ds.FillRoundedRectangle(capoX - 5, top - 10, 10, bottom - top + 20, 4, 4, capoColor);

                if (capo > 0)
                {
                    auto const capoFormat = CanvasFormat(10);
                    capoFormat.HorizontalAlignment(canvasText::CanvasHorizontalAlignment::Center);
                    ds.DrawText(res::FormatString(L"StrumNeckCapoLabelFormat", capo), capoX, bottom + 6, colors.Text, capoFormat);
                }

                // The chord's shape.
                auto const frets = seq::NeckShape(state->Instrument, voice(state->Chord, capo, state->Position), capo);
                auto const mutedFormat = CanvasFormat(12);

                for (uint8_t string = 0; string < frets.size(); ++string)
                {
                    auto const y = seq::StringY(neck, string);
                    auto const fret = frets[string];

                    if (!state->Chord.has_value())
                    {
                        break;
                    }

                    if (fret < 0)
                    {
                        ds.DrawText(L"\u00D7", neck.Left - 15, y - 9, colors.Mute, mutedFormat);
                    }
                    else if (fret == 0)
                    {
                        ds.DrawCircle(capo > 0 ? capoX - 10 : neck.Left - 9, y, 4, colors.Accent, 1.5f);
                    }
                    else
                    {
                        ds.FillCircle(seq::FretMiddleX(neck, capo + fret), y, 6, colors.Accent);
                    }
                }

                if (s->m_strumPanel.NeckFocused)
                {
                    ds.DrawRoundedRectangle(1, 1, width - 2, height - 2, 4, 4, colors.Accent, 2.0f);
                }
            });

            neck.Height(NeckHeight);
            neck.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            neck.IsTabStop(true);
            neck.UseSystemFocusVisuals(false);
            TakeOwnKeys(neck);
            automation::AutomationProperties::SetName(neck, winrt::hstring{ NeckSays(state->Capo, state->Position) });
            automation::AutomationProperties::SetHelpText(neck, res::GetString(L"StrumNeckKeysHelp"));
            automation::AutomationProperties::SetLiveSetting(neck, automation::Peers::AutomationLiveSetting::Polite);
            controls::ToolTipService::SetToolTip(neck, winrt::box_value(res::GetString(L"StrumNeckHelp")));
            RefocusIfAsked(neck, L"strum:neck");

            auto const commit = [edit, state]()
            {
                auto const capo = state->Capo;
                auto const position = state->Position;
                edit([capo, position](seq::GeneratorSettings& edited)
                {
                    edited.StrumCapo = capo;
                    edited.StrumPosition = position;
                });
            };

            neck.GotFocus([weak](foundation::IInspectable const& sender, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_strumPanel.NeckFocused = sender.as<xaml::UIElement>().FocusState() == xaml::FocusState::Keyboard;
                    sender.as<canvasXaml::CanvasControl>().Invalidate();
                }
            });

            neck.LostFocus([weak](foundation::IInspectable const& sender, auto&&)
            {
                if (auto s = weak.get())
                {
                    s->m_strumPanel.NeckFocused = false;
                    sender.as<canvasXaml::CanvasControl>().Invalidate();
                }
            });

            AttachEditorStatusHints(neck, [state](seq::status::Context const& context)
            {
                auto const canvas = context.Element.as<canvasXaml::CanvasControl>();
                auto const layout = seq::MakeNeckLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), seq::InstrumentStrings(state->Instrument));
                auto const part = seq::HitNeck(layout, state->Capo, state->Position, context.Position.X, context.Position.Y);
                seq::status::Hints hints;
                if (part != seq::NeckPart::Nothing)
                {
                    hints.push_back(seq::status::Gesture(L"ActionHintDrag", part == seq::NeckPart::Capo ? L"ActionHintMoveCapo" : L"ActionHintMoveNeckPosition"));
                }
                if (context.Focused)
                {
                    hints.push_back(seq::status::Gesture(L"ActionHintLeftRight", L"ActionHintMoveNeckPosition"));
                    hints.push_back(seq::status::Gesture(L"ActionHintUpDown", L"ActionHintMoveCapo"));
                }
                return hints;
            });
            neck.PointerPressed([state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    auto const point = args.GetCurrentPoint(canvas);

                    if (!point.Properties().IsLeftButtonPressed())
                    {
                        return;
                    }

                    auto const at = point.Position();
                    auto const neck = seq::MakeNeckLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), seq::InstrumentStrings(state->Instrument));
                    auto const part = seq::HitNeck(neck, state->Capo, state->Position, at.X, at.Y);

                    canvas.Focus(xaml::FocusState::Pointer);

                    if (part == seq::NeckPart::Nothing)
                    {
                        return;
                    }

                    state->Dragging = part;
                    state->StartCapo = state->Capo;
                    state->StartPosition = state->Position;
                    state->Grab = (at.X - neck.Left) / std::max(1.0f, neck.Fret) - static_cast<float>(seq::ShapesFret(state->Capo, state->Position));
                    canvas.CapturePointer(args.Pointer());
                    canvas.Invalidate();
                    args.Handled(true);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to start moving on the neck.")
            });

            neck.PointerMoved([state](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    if (state->Dragging == seq::NeckPart::Nothing)
                    {
                        return;
                    }

                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    auto const x = args.GetCurrentPoint(canvas).Position().X;
                    auto const neck = seq::MakeNeckLayout(static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), seq::InstrumentStrings(state->Instrument));

                    if (state->Dragging == seq::NeckPart::Capo)
                    {
                        state->Capo = seq::CapoAtX(neck, x);
                    }
                    else
                    {
                        state->Position = seq::PositionForWindowAt(neck, state->Capo, x, state->Grab);
                    }

                    canvas.Invalidate();
                    args.Handled(true);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to move on the neck.")
            });

            auto const letGo = [state, commit](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
            {
                try
                {
                    if (state->Dragging == seq::NeckPart::Nothing)
                    {
                        return;
                    }

                    // Cleared first: letting go of the capture comes straight back here.
                    state->Dragging = seq::NeckPart::Nothing;
                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    canvas.ReleasePointerCaptures();
                    canvas.Invalidate();

                    if (state->Capo != state->StartCapo || state->Position != state->StartPosition)
                    {
                        commit();
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to finish moving on the neck.")
            };

            neck.PointerReleased(letGo);
            neck.PointerCaptureLost(letGo);

            // Left and Right move the shaded frets, Up and Down the capo.
            neck.KeyDown([weak, state, commit](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    auto capo = static_cast<int32_t>(state->Capo);
                    auto position = static_cast<int32_t>(state->Position);

                    switch (args.Key())
                    {
                    case VirtualKey::Left: --position; break;
                    case VirtualKey::Right: ++position; break;
                    case VirtualKey::Down: --capo; break;
                    case VirtualKey::Up: ++capo; break;
                    default: return;
                    }

                    args.Handled(true);
                    capo = std::clamp<int32_t>(capo, 0, seq::MostCapo);
                    position = std::clamp<int32_t>(position, 0, seq::MostPosition);

                    if (capo == state->Capo && position == state->Position)
                    {
                        return;
                    }

                    state->Capo = static_cast<uint8_t>(capo);
                    state->Position = static_cast<uint8_t>(position);

                    if (auto s = weak.get())
                    {
                        s->AskToRefocus(L"strum:neck");
                    }

                    commit();
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to move on the neck from the keyboard.")
            });

            content.Children().Append(neck);

            // ---- Capo and Shapes near, the same as the neck for the keyboard

            auto form = MakeForm(96);
            auto const comboStyle = LookUpStyle(ResourceRoot(), L"SmallComboStyle");

            controls::ComboBox capoBox{};
            capoBox.Style(comboStyle);
            capoBox.Width(110);
            capoBox.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            automation::AutomationProperties::SetName(capoBox, res::GetString(L"StrumCapoLabel"));
            automation::AutomationProperties::SetHelpText(capoBox, res::GetString(L"StrumCapoHelp"));
            controls::ToolTipService::SetToolTip(capoBox, winrt::box_value(res::GetString(L"StrumCapoHelp")));

            for (uint8_t fret = 0; fret <= seq::MostCapo; ++fret)
            {
                midiapp::AppendChoice(capoBox.Items(), fret == 0 ? res::GetString(L"StrumCapoNone") : res::FormatString(L"StrumFretFormat", fret));
            }

            capoBox.SelectedIndex(state->Capo);
            capoBox.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
            {
                auto const index = sender.as<controls::ComboBox>().SelectedIndex();

                if (index >= 0)
                {
                    edit([index](seq::GeneratorSettings& edited) { edited.StrumCapo = static_cast<uint8_t>(index); });
                }
            });
            AddFormRow(form, res::GetString(L"StrumCapoLabel"), label, capoBox);

            controls::ComboBox nearBox{};
            nearBox.Style(comboStyle);
            nearBox.Width(110);
            nearBox.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            automation::AutomationProperties::SetName(nearBox, res::GetString(L"StrumShapesNear"));
            automation::AutomationProperties::SetHelpText(nearBox, res::GetString(L"StrumPositionHelp"));
            controls::ToolTipService::SetToolTip(nearBox, winrt::box_value(res::GetString(L"StrumPositionHelp")));

            // Counted from the nut, as the neck shows them.
            for (uint8_t position = 0; position <= seq::MostPosition; ++position)
            {
                midiapp::AppendChoice(nearBox.Items(), position == 0 ? res::GetString(L"StrumShapesOpen") : res::FormatString(L"StrumFretFormat", seq::ShapesFret(state->Capo, position)));
            }

            nearBox.SelectedIndex(state->Position);
            nearBox.SelectionChanged([edit](foundation::IInspectable const& sender, auto&&)
            {
                auto const index = sender.as<controls::ComboBox>().SelectedIndex();

                if (index >= 0)
                {
                    edit([index](seq::GeneratorSettings& edited) { edited.StrumPosition = static_cast<uint8_t>(index); });
                }
            });
            AddFormRow(form, res::GetString(L"StrumShapesNear"), label, nearBox);

            content.Children().Append(form);
            content.Children().Append(Text(res::GetString(instrument == seq::StrumInstrument::Ukulele ? L"StrumNeckHelpUkulele" : L"StrumNeckHelp"), secondary, 11));
        }
        else
        {
            // ---- the chord on a keyboard, as it's voiced

            auto voiced = voice(chord, 0, 0);
            std::vector<int32_t> lit{};

            for (auto const& note : voiced)
            {
                lit.push_back(note.Number);
            }

            auto keys = MakeGeneratorCanvas([weak, lit](canvas::CanvasDrawingSession const& ds, float width, float height)
            {
                if (auto s = weak.get())
                {
                    DrawPianoKeys(ds, s->App().m_palette, KeysFirst, KeysLast, width, height,
                        [&lit](int32_t note) { return std::find(lit.begin(), lit.end(), note) != lit.end(); }, -1);
                }
            });

            keys.Height(KeysHeight);
            keys.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
            automation::AutomationProperties::SetName(keys, res::GetString(L"StrumVoicedKeysName"));
            content.Children().Append(keys);

            auto const helpKey = std::find_if(Tiles.begin(), Tiles.end(), [instrument](InstrumentTile const& tile) { return tile.Instrument == instrument; });
            content.Children().Append(Text(res::GetString(helpKey != Tiles.end() ? helpKey->HelpKey : L"StrumInstrumentPianoHelp"), secondary, 11));
        }

        return MakeGeneratorCard(res::GetString(L"StrumVoicedFor"), content, winrt::hstring{ detail });
    }
}
