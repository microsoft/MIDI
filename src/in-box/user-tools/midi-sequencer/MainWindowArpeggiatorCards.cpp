// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Arpeggiator's cards (comp 12): Octaves with the keys it plays lit on a keyboard, what it
// plays from the keys held now as a roll, and Order as pictures. The roll plays from the keys
// held on the track's source, or the chord at the playhead, or a C major chord as an example,
// and says which. Each frame RefreshArpeggiatorPanel keeps that up with the keys and the playhead.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "Harmony.h"
#include "MainWindowGeneratorPictures.h"
#include "MainWindowStrumParts.h"
#include "NoteField.h"
#include "SequenceArpeggiator.h"
#include "SequenceBlockChords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double PreviewHeight = 250.0;
        constexpr double KeysHeight = 64.0;
        constexpr float BracketRoom = 8.0f;
        constexpr size_t MostPreviewSteps = 64;
        constexpr size_t MostNamesSpoken = 16;
        constexpr float EndGrab = 6.0f;

        // The Chords source's notes have no velocity of their own: about 100 of 127.
        constexpr uint16_t ChordVelocity = 51400;

        struct OrderTile
        {
            wchar_t const* NameKey;
            wchar_t const* HelpKey;
            std::array<int8_t, 6> Contour;
        };

        // In ArpeggiatorOrder's order (comp 12's contours).
        constexpr std::array<OrderTile, 5> OrderTiles{ {
            { L"ArpOrderUp", L"ArpOrderUpHelp", { 0, 1, 2, 3, 4, 5 } },
            { L"ArpOrderDown", L"ArpOrderDownHelp", { 5, 4, 3, 2, 1, 0 } },
            { L"ArpOrderUpAndDown", L"ArpOrderUpAndDownHelp", { 0, 1, 2, 3, 2, 1 } },
            { L"ArpOrderAsHeld", L"ArpOrderAsHeldHelp", { 2, 0, 3, 1, 2, 0 } },
            { L"ArpOrderRandom", L"ArpOrderRandomHelp", { 3, 0, 4, 1, 5, 2 } },
        } };

        int64_t FirstPlacementTick(_In_ seq::Sequence const& sequence, _In_ std::wstring const& trackId, _In_ std::wstring const& clipId)
        {
            std::optional<int64_t> found{};

            auto const look = [&](seq::Track const& track)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId && (!found.has_value() || placement.Tick < *found))
                    {
                        found = placement.Tick;
                    }
                }
            };

            if (auto const track = seq::FindTrack(sequence, trackId); track != nullptr)
            {
                look(*track);
            }

            if (!found.has_value())
            {
                seq::ForEachTrack(sequence, [&](seq::Track const& track, size_t)
                {
                    look(track);
                    return !found.has_value();
                });
            }

            return found.value_or(0);
        }

        wchar_t const* TitleKey(_In_ MainWindow::ArpNotesKind kind) noexcept
        {
            switch (kind)
            {
            case MainWindow::ArpNotesKind::Held: return L"ArpPreviewHeld";
            case MainWindow::ArpNotesKind::Chord: return L"ArpPreviewChord";
            case MainWindow::ArpNotesKind::Track: return L"ArpPreviewTrack";
            default: return L"ArpPreviewExample";
            }
        }

        // "C E G held, 2 octaves".
        std::wstring OctavesDetail(_In_ MainWindow::ArpNotesNow const& now, _In_ uint8_t octaves)
        {
            std::wstring names{};
            std::vector<uint8_t> classes{};

            for (auto const& note : now.Notes)
            {
                auto const pitch = static_cast<uint8_t>(note.Number % 12);

                if (std::find(classes.begin(), classes.end(), pitch) == classes.end() && classes.size() < 12)
                {
                    classes.push_back(pitch);
                    names += (names.empty() ? L"" : L" ") + seq::PlainNoteName(pitch);
                }
            }

            std::wstring const count{ octaves == 1 ? res::GetString(L"ArpOctavesOne") : res::FormatString(L"ArpOctavesManyFormat", octaves) };

            switch (now.Kind)
            {
            case MainWindow::ArpNotesKind::Held: return std::wstring{ res::FormatString(L"ArpOctavesHeldFormat", names, count) };
            case MainWindow::ArpNotesKind::Example: return std::wstring{ res::FormatString(L"ArpOctavesExampleFormat", names, count) };
            default: return std::wstring{ res::FormatString(L"ArpOctavesPlayheadFormat", names, count) };
            }
        }

        // What a screen reader hears for the roll: where the notes come from, then the first of them.
        std::wstring PreviewSays(_In_ MainWindow::ArpNotesKind kind, _In_ std::vector<uint8_t> const& numbers)
        {
            std::wstring notes{};
            auto const spelling = seq::CurrentNoteSpelling();

            for (size_t i = 0; i < numbers.size() && i < MostNamesSpoken; ++i)
            {
                notes += (notes.empty() ? L"" : L", ") + seq::NoteFieldName(numbers[i], false, {}, spelling);
            }

            return std::wstring{ res::FormatString(L"ArpPreviewSaysFormat", std::wstring{ res::GetString(TitleKey(kind)) }, notes) };
        }

        struct LengthDrag
        {
            bool Active{ false };
            uint16_t Length{ 50 };
            uint16_t Start{ 50 };
            size_t Step{ 0 };
        };
    }

    // ---------------------------------------------------------------- what it plays from

    _Use_decl_annotations_
    ClipEditorController::ArpNotesNow ClipEditorController::ArpeggiatorNotesNow(seq::Clip const& clip) const
    {
        ArpNotesNow now{};

        if (!clip.Generator.has_value())
        {
            return now;
        }

        auto const& generator = *clip.Generator;

        if (generator.ArpSource == seq::ArpeggiatorSource::Held && App().m_engine != nullptr)
        {
            if (auto keys = App().m_engine->KeysHeld(TrackId(), generator.ArpLatch); !keys.empty())
            {
                now.Kind = ArpNotesKind::Held;
                now.Notes = std::move(keys);
                return now;
            }
        }

        auto const playing = App().m_engine != nullptr && App().m_engine->IsPlaying() && m_editorPlayhead >= 0 && ClipId() == clip.Id;
        auto const stepTicks = std::max<int64_t>(1, generator.StepTicks);

        // The pass playing, or the one the panel shows when stopped, on the timeline.
        auto const pass = playing ? m_editorPass : ShownGeneratorPass(clip);
        auto const passStart = FirstPlacementTick(App().m_doc, TrackId(), clip.Id) + static_cast<int64_t>(std::min<uint64_t>(pass, seq::MaximumSteppedPasses)) * std::max<int64_t>(1, clip.Length);
        auto const tick = passStart + (playing ? m_editorPlayhead : 0);

        if (generator.ArpSource == seq::ArpeggiatorSource::Track)
        {
            if (auto const track = seq::FindTrack(App().m_doc, generator.ArpTrackId); track != nullptr && !track->IsFolder)
            {
                if (auto sounding = seq::NotesSoundingAt(App().m_doc, *track, tick); !sounding.Notes.empty())
                {
                    now.Kind = ArpNotesKind::Track;
                    now.Notes = std::move(sounding.Notes);
                    now.OrderStep = seq::ArpeggiatorOrderStep(sounding.StartTick, passStart, stepTicks);
                    return now;
                }
            }
        }
        else if (App().m_doc.Harmony.has_value() && !App().m_doc.Harmony->Chords.empty())
        {
            auto found = seq::ChordAt(*App().m_doc.Harmony, tick);

            for (auto const& candidate : App().m_doc.Harmony->Chords)
            {
                if (found != nullptr)
                {
                    break;
                }

                if (candidate.Tick >= tick)
                {
                    found = &candidate;
                }
            }

            if (found == nullptr)
            {
                found = &App().m_doc.Harmony->Chords.front();
            }

            for (auto const number : seq::ChordNotes(*found))
            {
                now.Notes.push_back(seq::HeldNote{ number, ChordVelocity });
            }

            if (!now.Notes.empty())
            {
                now.Kind = ArpNotesKind::Chord;
                now.OrderStep = seq::ArpeggiatorOrderStep(found->Tick, passStart, stepTicks);
                return now;
            }
        }

        now.Kind = ArpNotesKind::Example;
        now.Notes = { seq::HeldNote{ 60, ChordVelocity }, seq::HeldNote{ 64, ChordVelocity }, seq::HeldNote{ 67, ChordVelocity } };
        return now;
    }

    _Use_decl_annotations_
    std::vector<uint8_t> ClipEditorController::ArpeggiatorPlaysNow(seq::Clip const& clip, bool transposed) const
    {
        std::vector<uint8_t> numbers{};

        if (!clip.Generator.has_value())
        {
            return numbers;
        }

        auto const& generator = *clip.Generator;
        auto const transpose = transposed ? std::clamp(generator.Transpose, seq::MinimumTranspose, seq::MaximumTranspose) : int8_t{ 0 };

        for (auto const& note : seq::ArpeggiatorSequence(ArpeggiatorNotesNow(clip).Notes, generator.ArpOrder, generator.ArpOctaves))
        {
            numbers.push_back(seq::TransposeInRange(note.Number, transpose));
        }

        std::sort(numbers.begin(), numbers.end());
        numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
        return numbers;
    }

    void ClipEditorController::RefreshArpeggiatorPanel() noexcept
    {
        try
        {
            if (!EditorShowsGenerator() || m_arpPanel.Title.get() == nullptr)
            {
                return;
            }

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !seq::IsArpeggiator(*clip))
            {
                return;
            }

            auto now = ArpeggiatorNotesNow(*clip);
            auto const pass = ShownGeneratorPass(*clip);

            if (now.Kind == m_arpPanel.Shown.Kind && now.Notes == m_arpPanel.Shown.Notes && now.OrderStep == m_arpPanel.Shown.OrderStep && pass == m_arpPanel.ShownPass)
            {
                return;
            }

            m_arpPanel.Shown = std::move(now);
            m_arpPanel.ShownPass = pass;

            if (auto const title = m_arpPanel.Title.get())
            {
                title.Text(res::GetString(TitleKey(m_arpPanel.Shown.Kind)));
            }

            if (auto const detail = m_arpPanel.Detail.get())
            {
                detail.Text(winrt::hstring{ OctavesDetail(m_arpPanel.Shown, clip->Generator->ArpOctaves) });
            }

            if (auto const preview = m_arpPanel.Preview.get())
            {
                auto const steps = std::min<size_t>(static_cast<size_t>(std::max<int64_t>(1, seq::GeneratorStepCount(*clip))), MostPreviewSteps);
                automation::AutomationProperties::SetName(preview, winrt::hstring{ PreviewSays(m_arpPanel.Shown.Kind,
                    seq::ArpeggiatorPreview(m_arpPanel.Shown.Notes, *clip->Generator, clip->Seed, steps, pass, m_arpPanel.Shown.OrderStep)) });
            }

            for (auto const& canvas : m_generatorCanvases)
            {
                canvas.Invalidate();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show what the arpeggiator plays from.")
    }

    // ---------------------------------------------------------------- Octaves

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeArpOctavesCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const clipId = ClipId();
        auto const clip = seq::FindClip(App().m_doc, clipId);
        auto const now = clip != nullptr ? ArpeggiatorNotesNow(*clip) : ArpNotesNow{};
        auto const octaves = std::clamp<uint8_t>(generator.ArpOctaves, 1, seq::MaximumArpeggiatorOctaves);

        controls::StackPanel content{};
        content.Spacing(10);

        controls::Grid top{};
        top.ColumnSpacing(8);
        AddColumns(top, { xaml::GridLengthHelper::Auto(), Star() });
        top.Children().Append(Heading(res::GetString(L"ArpOctaves"), App().BrushFor(App().m_palette.Text2)));

        auto detail = Text(winrt::hstring{ OctavesDetail(now, octaves) }, App().BrushFor(App().m_palette.Text3), 11);
        detail.TextAlignment(xaml::TextAlignment::Right);
        automation::AutomationProperties::SetLiveSetting(detail, automation::Peers::AutomationLiveSetting::Polite);
        controls::Grid::SetColumn(detail, 1);
        top.Children().Append(detail);
        content.Children().Append(top);
        m_arpPanel.Detail = winrt::make_weak(detail);

        // ---- 1 to 4, one strip as wide as the card

        std::vector<winrt::hstring> counts{};

        for (uint8_t i = 1; i <= seq::MaximumArpeggiatorOctaves; ++i)
        {
            counts.emplace_back(std::to_wstring(i));
        }

        auto strip = MakeSegmented(res::GetString(L"ArpOctaves"), counts, static_cast<size_t>(octaves - 1), L"arp:octaves", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.ArpOctaves = static_cast<uint8_t>(chosen + 1); });
        });
        controls::ToolTipService::SetToolTip(strip, winrt::box_value(res::GetString(L"ArpOctavesHelp")));

        if (auto const frame = strip.try_as<controls::Border>())
        {
            if (auto const segments = frame.Child().try_as<controls::StackPanel>())
            {
                for (auto const& segment : segments.Children())
                {
                    if (auto const button = segment.try_as<controls::RadioButton>())
                    {
                        button.Width(76);
                        button.HorizontalContentAlignment(xaml::HorizontalAlignment::Center);
                    }
                }
            }
        }

        content.Children().Append(strip);

        // ---- the keys it plays over its octaves, lit, under a bracket

        auto keys = MakeGeneratorCanvas([weak, clipId](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const drawn = s ? seq::FindClip(s->App().m_doc, clipId) : nullptr;

            if (drawn == nullptr || !seq::IsArpeggiator(*drawn) || width <= 0 || height <= BracketRoom)
            {
                return;
            }

            auto const numbers = s->ArpeggiatorPlaysNow(*drawn, false);

            if (numbers.empty())
            {
                return;
            }

            // From the C an octave below the lowest, three octaves at least.
            auto const low = numbers.front();
            auto const high = numbers.back();
            auto const first = static_cast<uint8_t>(std::max(0, (low / 12) * 12 - 12));
            auto const last = static_cast<uint8_t>(std::min(127, std::max(first + 36, ((high / 12) + 1) * 12)));
            auto const keyHeight = height - BracketRoom;

            auto const left = seq::PianoKeyBox(first, last, width, keyHeight, low);
            auto const right = seq::PianoKeyBox(first, last, width, keyHeight, high);
            auto const x0 = left.X;
            auto const x1 = right.X + right.Width;
            ds.DrawLine(x0, 2.0f, x1, 2.0f, s->App().m_palette.Accent, 1.5f);
            ds.DrawLine(x0, 2.0f, x0, BracketRoom - 1.0f, s->App().m_palette.Accent, 1.5f);
            ds.DrawLine(x1, 2.0f, x1, BracketRoom - 1.0f, s->App().m_palette.Accent, 1.5f);

            ds.Transform(winrt::Windows::Foundation::Numerics::make_float3x2_translation(0.0f, BracketRoom));
            DrawPianoKeys(ds, s->App().m_palette, first, last, width, keyHeight,
                [&numbers](int32_t note) { return std::binary_search(numbers.begin(), numbers.end(), static_cast<uint8_t>(std::clamp(note, 0, 127))) && note >= 0 && note <= 127; }, -1);
            ds.Transform(winrt::Windows::Foundation::Numerics::float3x2::identity());
        });

        keys.Height(KeysHeight);
        keys.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(keys, res::GetString(L"ArpOctavesKeysName"));
        automation::AutomationProperties::SetHelpText(keys, res::GetString(L"ArpOctavesHelp"));
        content.Children().Append(keys);

        return MakeGeneratorCard(winrt::hstring{}, content);
    }

    // ---------------------------------------------------------------- what it plays

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeArpPreviewCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        using namespace strumparts;

        auto const weak = WeakEditor();
        auto const clipId = ClipId();
        auto const clip = seq::FindClip(App().m_doc, clipId);
        auto const now = clip != nullptr ? ArpeggiatorNotesNow(*clip) : ArpNotesNow{};
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);
        auto const drag = std::make_shared<LengthDrag>();
        drag->Length = generator.NoteLength;
        drag->Start = generator.NoteLength;
        m_arpPanel.Shown = now;
        m_arpPanel.ShownPass = clip != nullptr ? ShownGeneratorPass(*clip) : 0;

        controls::StackPanel content{};
        content.Spacing(10);

        auto title = Heading(res::GetString(TitleKey(now.Kind)), label);
        automation::AutomationProperties::SetLiveSetting(title, automation::Peers::AutomationLiveSetting::Polite);
        content.Children().Append(title);
        m_arpPanel.Title = winrt::make_weak(title);

        // What one pass plays, a note a step, and where each note ends.
        struct Layout
        {
            std::vector<uint8_t> Numbers{};
            int64_t StepTicks{ 1 };
            int64_t Length{ 1 };
            int64_t Playhead{ -1 };
            uint8_t Low{ 60 };
            uint8_t High{ 60 };
        };

        auto const layoutFor = [weak, clipId]() -> std::optional<Layout>
        {
            auto s = weak.get();
            auto const drawn = s ? seq::FindClip(s->App().m_doc, clipId) : nullptr;

            if (drawn == nullptr || !seq::IsArpeggiator(*drawn))
            {
                return std::nullopt;
            }

            Layout layout{};
            layout.StepTicks = std::max<int64_t>(1, drawn->Generator->StepTicks);
            auto const steps = std::min<size_t>(static_cast<size_t>(std::max<int64_t>(1, seq::GeneratorStepCount(*drawn))), MostPreviewSteps);
            auto const notesNow = s->ArpeggiatorNotesNow(*drawn);
            layout.Numbers = seq::ArpeggiatorPreview(notesNow.Notes, *drawn->Generator, drawn->Seed, steps, s->ShownGeneratorPass(*drawn), notesNow.OrderStep);
            layout.Length = static_cast<int64_t>(steps) * layout.StepTicks;

            // Where the pass is, while it plays.
            layout.Playhead = s->PlayingGeneratorStep(*drawn) >= 0 && s->ClipId() == clipId ? s->m_editorPlayhead : -1;

            if (!layout.Numbers.empty())
            {
                auto const [low, high] = std::minmax_element(layout.Numbers.begin(), layout.Numbers.end());
                layout.Low = *low;
                layout.High = *high;
            }

            return layout;
        };

        auto preview = MakeGeneratorCanvas([weak, clipId, layoutFor, drag](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const layout = layoutFor();

            if (!s || !layout.has_value() || width <= 0 || height <= 0)
            {
                return;
            }

            auto const length = std::max<int64_t>(1, layout->StepTicks * drag->Length / 100);
            std::vector<genpictures::RollNote> roll{};

            for (size_t i = 0; i < layout->Numbers.size(); ++i)
            {
                roll.push_back(genpictures::RollNote{ static_cast<int64_t>(i) * layout->StepTicks, length, layout->Numbers[i], 0.85 });
            }

            auto const meter = seq::MeterAtTick(s->App().m_doc.Meter, FirstPlacementTick(s->App().m_doc, s->TrackId(), clipId));
            genpictures::DrawPassRoll(ds, s->App().m_palette, width, height, roll, layout->Length, seq::TicksPerBeat(meter), seq::TicksPerBar(meter), {}, layout->Playhead);
        });

        preview.Height(PreviewHeight);
        preview.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetHelpText(preview, res::GetString(L"ArpPreviewHelp"));
        controls::ToolTipService::SetToolTip(preview, winrt::box_value(res::GetString(L"ArpPreviewHelp")));

        if (auto const layout = layoutFor())
        {
            automation::AutomationProperties::SetName(preview, winrt::hstring{ PreviewSays(now.Kind, layout->Numbers) });
        }

        m_arpPanel.Preview = winrt::make_weak(preview.as<xaml::UIElement>());

        // Dragging the end of a note sets how long every note sounds, once, when it's let go.
        auto const endAt = [layoutFor, drag](canvasXaml::CanvasControl const& canvas, foundation::Point at) -> std::optional<size_t>
        {
            auto const layout = layoutFor();

            if (!layout.has_value() || layout->Numbers.empty())
            {
                return std::nullopt;
            }

            auto const width = static_cast<float>(canvas.ActualWidth());
            auto const height = static_cast<float>(canvas.ActualHeight());
            auto const stepWidth = width * static_cast<float>(layout->StepTicks) / static_cast<float>(layout->Length);
            auto const step = std::min(static_cast<size_t>(std::max(0.0f, at.X / std::max(1.0f, stepWidth))), layout->Numbers.size() - 1);

            for (auto const candidate : { step, step > 0 ? step - 1 : step })
            {
                auto const right = static_cast<float>(candidate) * stepWidth + stepWidth * static_cast<float>(drag->Length) / 100.0f - 1.0f;
                auto const y = genpictures::PassRollY(height, false, layout->Low, layout->High, layout->Numbers[candidate]);

                if (std::abs(at.X - right) <= EndGrab && std::abs(at.Y - y) <= 8.0f)
                {
                    return candidate;
                }
            }

            return std::nullopt;
        };

        AttachEditorStatusHints(preview, [endAt](seq::status::Context const& context)
        {
            return endAt(context.Element.as<canvasXaml::CanvasControl>(), context.Position).has_value() ?
                seq::status::Hints{ seq::status::Gesture(L"ActionHintDrag", L"ActionHintArpLength") } : seq::status::Hints{};
        });

        preview.PointerMoved([layoutFor, drag](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const at = args.GetCurrentPoint(canvas).Position();

                if (!drag->Active)
                {
                    return;
                }

                auto const layout = layoutFor();

                if (!layout.has_value())
                {
                    return;
                }

                // From the start of the note whose end was picked up.
                auto const width = static_cast<float>(canvas.ActualWidth());
                auto const stepWidth = std::max(1.0f, width * static_cast<float>(layout->StepTicks) / static_cast<float>(layout->Length));
                auto const percent = (at.X + 1.0f - static_cast<float>(drag->Step) * stepWidth) / stepWidth * 100.0f;
                drag->Length = static_cast<uint16_t>(std::clamp(std::lround(percent), 1L, 1600L));
                canvas.Invalidate();
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change how long the arpeggiator's notes sound.")
        });

        preview.PointerPressed([drag, endAt](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
        {
            try
            {
                auto const canvas = sender.as<canvasXaml::CanvasControl>();
                auto const point = args.GetCurrentPoint(canvas);

                auto const grabbed = point.Properties().IsLeftButtonPressed() ? endAt(canvas, point.Position()) : std::nullopt;

                if (!grabbed.has_value())
                {
                    return;
                }

                drag->Active = true;
                drag->Step = *grabbed;
                drag->Start = drag->Length;
                canvas.CapturePointer(args.Pointer());
                args.Handled(true);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to start changing how long the arpeggiator's notes sound.")
        });

        auto const letGo = [drag, edit](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const&)
        {
            try
            {
                if (!drag->Active)
                {
                    return;
                }

                // Cleared first: letting go of the capture comes straight back here.
                drag->Active = false;
                sender.as<canvasXaml::CanvasControl>().ReleasePointerCaptures();

                if (drag->Length != drag->Start)
                {
                    auto const length = drag->Length;
                    edit([length](seq::GeneratorSettings& edited) { edited.NoteLength = length; });
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to finish changing how long the arpeggiator's notes sound.")
        };

        preview.PointerReleased(letGo);
        preview.PointerCaptureLost(letGo);
        content.Children().Append(preview);

        // ---- how long each note sounds, lined up like the other panels' forms

        auto form = MakeForm(150);
        auto lengthRow = Row(10);

        controls::NumberBox length{};
        length.Style(LookUpStyle(ResourceRoot(), L"SmallNumberBoxStyle"));
        length.Minimum(1);
        length.Maximum(1600);
        length.SmallChange(5);
        length.LargeChange(25);
        length.Value(generator.NoteLength);
        length.Width(76);
        automation::AutomationProperties::SetName(length, res::GetString(L"ArpEachNoteSoundsName"));
        length.ValueChanged([edit](controls::NumberBox const&, controls::NumberBoxValueChangedEventArgs const& args)
        {
            auto const value = args.NewValue();

            if (std::isfinite(value) && value != args.OldValue())
            {
                edit([value](seq::GeneratorSettings& edited) { edited.NoteLength = static_cast<uint16_t>(std::clamp(std::lround(value), 1L, 1600L)); });
            }
        });
        lengthRow.Children().Append(length);
        lengthRow.Children().Append(Text(res::GetString(L"ArpEachNoteSoundsAfter"), secondary, 11));
        AddFormRow(form, res::GetString(L"ArpEachNoteSounds"), label, lengthRow);
        content.Children().Append(form);

        content.Children().Append(Text(res::GetString(L"ArpKeepsWhatItPlayed"), secondary, 11));
        return MakeGeneratorCard(winrt::hstring{}, content);
    }

    // ---------------------------------------------------------------- Order

    _Use_decl_annotations_
    controls::Border ClipEditorController::MakeArpOrderCard(seq::GeneratorSettings const& generator, GeneratorEdit const& edit)
    {
        std::vector<PictureTile> tiles{};

        for (auto const& tile : OrderTiles)
        {
            std::vector<int32_t> const points(tile.Contour.begin(), tile.Contour.end());

            tiles.push_back(PictureTile{ res::GetString(tile.NameKey), res::GetString(tile.HelpKey),
                [points](canvas::CanvasDrawingSession const& ds, seq::Palette const& colors, float width, float height, bool chosen)
                {
                    genpictures::DrawContour(ds, colors, width, height, chosen, points);
                } });
        }

        auto const order = std::min<size_t>(static_cast<size_t>(generator.ArpOrder), OrderTiles.size() - 1);
        auto const picker = MakePictureTiles(res::GetString(L"ArpOrder"), tiles, OrderTiles.size(), order, foundation::Size{ 54, 30 }, L"arp:order", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.ArpOrder = static_cast<seq::ArpeggiatorOrder>(chosen); });
        });

        return MakeGeneratorCard(res::GetString(L"ArpOrder"), picker);
    }
}
