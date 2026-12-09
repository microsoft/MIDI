// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The Block chords generator's panel (comp 12; Pete, December 1 2026: "I approve these designs.
// Please implement."), in the four generator areas: Chords from and What to play on the left, the
// Plays card with its lane of hits in the middle (MainWindowBlockChordsPlays.cpp), and what one
// pass plays over Transpose on the right. Those two line up with the Plays card's bottom while
// they're beside it.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "GeneratorParts.h"
#include "Harmony.h"
#include "MainWindowGeneratorPictures.h"
#include "MainWindowStrumParts.h"
#include "SequenceBlockChords.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double PreviewHeight = 230.0;
        constexpr double ColumnGap = 14.0;
        constexpr size_t MostNotesDrawn = 4096;

        // What to play, in BlockPlay's order: a ladder of root, third, fifth and top with the
        // notes it plays lit, or a rising contour for one note at a time.
        struct PlayTile
        {
            wchar_t const* NameKey;
            wchar_t const* HelpKey;
            std::array<int8_t, 4> Lit;      // -1 ends the list
            wchar_t const* MarkKey;
            bool Contour;
        };

        constexpr std::array<PlayTile, 10> PlayTiles{ {
            { L"BlockTileFullChord", L"BlockPlayFullChord", { 0, 1, 2, 3 }, nullptr, false },
            { L"BlockTileRoot", L"BlockPlayRoot", { 0, -1, -1, -1 }, nullptr, false },
            { L"BlockTileHighest", L"BlockPlayHighest", { 3, -1, -1, -1 }, nullptr, false },
            { L"BlockTileLowest", L"BlockPlayLowest", { 0, -1, -1, -1 }, L"BlockTileLowestMark", false },
            { L"BlockTileRandom", L"BlockPlayRandom", { 2, -1, -1, -1 }, L"BlockTileRandomMark", false },
            { L"BlockTilePower", L"BlockPlayRootAndFifth", { 0, 2, -1, -1 }, nullptr, false },
            { L"BlockTileBass", L"BlockPlayBass", { 0, -1, -1, -1 }, L"BlockTileBassMark", false },
            { L"BlockTileThird", L"BlockPlayThird", { 1, -1, -1, -1 }, nullptr, false },
            { L"BlockTileNoRoot", L"BlockPlayWithoutRoot", { 1, 2, 3, -1 }, nullptr, false },
            { L"BlockTileInTurn", L"BlockPlayEachInTurn", { 0, 1, 2, 3 }, nullptr, true },
        } };

        // The voicings, in BlockVoicing's order, on a ladder of six rungs.
        struct VoicingTile
        {
            wchar_t const* NameKey;
            std::array<int8_t, 3> Lit;
        };

        constexpr std::array<VoicingTile, 4> VoicingTiles{ {
            { L"BlockVoicingAsWritten", { 0, 1, 2 } },
            { L"BlockVoicingClose", { 1, 2, 3 } },
            { L"BlockVoicingOpen", { 0, 2, 4 } },
            { L"BlockVoicingDrop2", { 0, 2, 3 } },
        } };

        template <size_t N>
        std::vector<int32_t> Rungs(_In_ std::array<int8_t, N> const& lit)
        {
            std::vector<int32_t> rungs{};

            for (auto const rung : lit)
            {
                if (rung >= 0)
                {
                    rungs.push_back(rung);
                }
            }

            return rungs;
        }

        std::optional<seq::Placement> FirstPlacement(_In_ seq::Sequence const& sequence, _In_ std::wstring const& trackId, _In_ std::wstring const& clipId)
        {
            std::optional<seq::Placement> found{};

            auto const look = [&](seq::Track const& track)
            {
                for (auto const& placement : track.Timeline)
                {
                    if (placement.ClipId == clipId && (!found.has_value() || placement.Tick < found->Tick))
                    {
                        found = placement;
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

            return found;
        }

        // Column 3's two cards end where the Plays card ends, while they're beside it. Each sets
        // only the first card's MinHeight, so the sizes don't feed back.
        void LineUpWithPlays(_In_ controls::Border const& plays, _In_ controls::Border const& preview, _In_ controls::Border const& transpose)
        {
            auto const fit = [a = winrt::make_weak(plays), b = winrt::make_weak(preview), c = winrt::make_weak(transpose)](auto&&, auto&&)
            {
                try
                {
                    auto const playsCard = a.get();
                    auto const previewCard = b.get();
                    auto const transposeCard = c.get();

                    if (playsCard == nullptr || previewCard == nullptr || transposeCard == nullptr)
                    {
                        return;
                    }

                    auto const at = previewCard.TransformToVisual(playsCard).TransformPoint(foundation::Point{ 0, 0 });
                    auto const beside = std::abs(at.Y) < 1.0f && at.X > 0.0f;
                    auto const height = beside ? std::max(0.0, playsCard.ActualHeight() - ColumnGap - transposeCard.ActualHeight()) : 0.0;

                    if (std::abs(previewCard.MinHeight() - height) > 0.5)
                    {
                        previewCard.MinHeight(height);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to line up the Block chords cards.")
            };

            plays.SizeChanged(fit);
            transpose.SizeChanged(fit);
        }
    }

    // ---------------------------------------------------------------- one pass

    _Use_decl_annotations_
    std::vector<seq::Note> ClipEditorController::BlockPassNotes(seq::Clip const& clip, bool humanize) const
    {
        std::vector<seq::Note> notes{};

        if (!seq::IsBlockChords(clip))
        {
            return notes;
        }

        auto played = clip;

        if (!humanize)
        {
            played.Generator->Humanize = {};
        }

        auto const start = FirstPlacement(App().m_doc, TrackId(), clip.Id).value_or(seq::Placement{ clip.Id, 0, 0 }).Tick;
        auto const length = std::max<int64_t>(1, clip.Length);

        seq::ForEachBlockChordNote(App().m_doc, played, start, start + length, 0, start, start + length, [&notes, start](seq::Note const& note)
        {
            if (notes.size() < MostNotesDrawn)
            {
                auto moved = note;
                moved.Tick -= start;
                notes.push_back(moved);
            }
        });

        return notes;
    }

    _Use_decl_annotations_
    bool ClipEditorController::ChordsToPlay(seq::Clip const& clip) const
    {
        auto const start = FirstPlacement(App().m_doc, TrackId(), clip.Id).value_or(seq::Placement{ clip.Id, 0, 0 }).Tick;
        return seq::HasChordsToPlay(App().m_doc, clip, start, start + std::max<int64_t>(1, clip.Length));
    }

    // ---------------------------------------------------------------- the generator's settings

    _Use_decl_annotations_
    void ClipEditorController::AddBlockChordsSettings(
        controls::StackPanel const& body,
        seq::Clip const& clip,
        std::function<void(std::function<void(seq::GeneratorSettings&)>)> const& edit)
    {
        using namespace strumparts;

        auto const& generator = *clip.Generator;
        auto const weak = WeakEditor();
        auto const clipId = clip.Id;
        auto const label = App().BrushFor(App().m_palette.Text2);
        auto const secondary = App().BrushFor(App().m_palette.Text3);

        GeneratorAreas areas{};

        // ---- 1: where the chords come from, the card the chord generators share (comp 11). Keys you hold is dimmed here.
        areas.Source = MakeSourceCard(generator, GeneratorSourceText{ L"StrumChordsFrom", L"BlockChordsFromChordsHelp", L"BlockChordsFromChordsNone", L"BlockChordsFromTrackHelp", nullptr }, edit);

        // ---- 2: what to play of each chord, and how it's stacked, as pictures

        controls::StackPanel what{};
        what.Spacing(10);

        controls::Grid top{};
        top.ColumnSpacing(12);
        AddColumns(top, { xaml::GridLengthHelper::Auto(), Star() });

        auto heading = Heading(res::GetString(L"BlockChordsPlay"), label);
        heading.TextWrapping(xaml::TextWrapping::Wrap);
        heading.MaxWidth(64);
        heading.VerticalAlignment(xaml::VerticalAlignment::Top);
        top.Children().Append(heading);

        auto detail = Text(res::GetString(L"BlockChordsPlayDetail"), secondary, 11);
        detail.VerticalAlignment(xaml::VerticalAlignment::Top);
        controls::Grid::SetColumn(detail, 1);
        top.Children().Append(detail);
        what.Children().Append(top);

        std::vector<PictureTile> plays{};

        for (auto const& tile : PlayTiles)
        {
            auto const lit = Rungs(tile.Lit);
            auto const mark = tile.MarkKey != nullptr ? res::GetString(tile.MarkKey) : winrt::hstring{};
            auto const contour = tile.Contour;

            plays.push_back(PictureTile{ res::GetString(tile.NameKey), res::GetString(tile.HelpKey),
                [lit, mark, contour](canvas::CanvasDrawingSession const& ds, seq::Palette const& colors, float width, float height, bool chosen)
                {
                    if (contour)
                    {
                        genpictures::DrawContour(ds, colors, width, height, chosen, lit);
                    }
                    else
                    {
                        genpictures::DrawLadder(ds, colors, width, height, chosen, 4, lit, mark);
                    }
                } });
        }

        auto const play = std::min<size_t>(static_cast<size_t>(generator.BlockNotes), PlayTiles.size() - 1);
        what.Children().Append(MakePictureTiles(res::GetString(L"BlockChordsPlay"), plays, 5, play, foundation::Size{ 44, 26 }, L"block:play", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.BlockNotes = static_cast<seq::BlockPlay>(chosen); });
        }));

        auto voicingHeading = Heading(res::GetString(L"BlockChordsVoicing"), label);
        voicingHeading.Margin(xaml::Thickness{ 0, 4, 0, 0 });
        what.Children().Append(voicingHeading);

        std::vector<PictureTile> voicings{};

        for (auto const& tile : VoicingTiles)
        {
            auto const lit = Rungs(tile.Lit);

            voicings.push_back(PictureTile{ res::GetString(tile.NameKey), res::GetString(std::wstring{ tile.NameKey } + L"Help"),
                [lit](canvas::CanvasDrawingSession const& ds, seq::Palette const& colors, float width, float height, bool chosen)
                {
                    genpictures::DrawLadder(ds, colors, width, height, chosen, 6, lit, winrt::hstring{});
                } });
        }

        auto const voicing = std::min<size_t>(static_cast<size_t>(generator.BlockVoice), VoicingTiles.size() - 1);
        what.Children().Append(MakePictureTiles(res::GetString(L"BlockChordsVoicing"), voicings, 4, voicing, foundation::Size{ 44, 32 }, L"block:voicing", [edit](size_t chosen)
        {
            edit([chosen](seq::GeneratorSettings& edited) { edited.BlockVoice = static_cast<seq::BlockVoicing>(chosen); });
        }));

        areas.WhatItPlays = MakeGeneratorCard(winrt::hstring{}, what);

        // ---- 3: when it plays, the lane of hits and how long and how loud
        auto playsCard = MakeBlockPlaysCard(clip, edit);
        areas.Rhythm = playsCard;

        // ---- 4: what one pass plays, where the clip first plays

        auto const emptyText = res::GetString(L"BlockChordsPreviewEmpty");

        auto preview = MakeGeneratorCanvas([weak, clipId, emptyText](canvas::CanvasDrawingSession const& ds, float width, float height)
        {
            auto s = weak.get();
            auto const drawn = s ? seq::FindClip(s->App().m_doc, clipId) : nullptr;

            if (drawn == nullptr || !seq::IsBlockChords(*drawn) || width <= 16.0f || height <= 16.0f)
            {
                return;
            }

            auto const& colors = s->App().m_palette;
            auto const notes = s->BlockPassNotes(*drawn, true);
            auto const start = FirstPlacement(s->App().m_doc, s->TrackId(), clipId).value_or(seq::Placement{ clipId, 0, 0 }).Tick;
            auto const length = std::max<int64_t>(1, drawn->Length);
            auto const meter = seq::MeterAtTick(s->App().m_doc.Meter, start);

            if (notes.empty())
            {
                ds.FillRoundedRectangle(0, 0, width, height, 6.0f, 6.0f, colors.RollBackground);
                auto format = CanvasFormat(12);
                format.WordWrapping(canvasText::CanvasWordWrapping::Wrap);
                ds.DrawText(emptyText, 8.0f, 8.0f, width - 16.0f, height - 16.0f, colors.Text3, format);
                return;
            }

            std::vector<genpictures::RollNote> roll{};

            for (auto const& note : notes)
            {
                roll.push_back(genpictures::RollNote{ note.Tick, note.Length, note.Number, note.Velocity / 65535.0 });
            }

            // The chord names along the top, from the row.
            std::vector<genpictures::RollLabel> labels{};

            if (drawn->Generator->ArpSource == seq::ArpeggiatorSource::Chords && s->App().m_doc.Harmony.has_value())
            {
                for (auto const& chord : seq::ChordsBetween(&*s->App().m_doc.Harmony, start, start + length, 32).Shown)
                {
                    labels.push_back(genpictures::RollLabel{ std::max<int64_t>(0, chord.Tick - start), seq::ChordName(chord, seq::KeyAt(*s->App().m_doc.Harmony, chord.Tick)) });
                }
            }

            genpictures::DrawPassRoll(ds, colors, width, height, roll, length, seq::TicksPerBeat(meter), seq::TicksPerBar(meter), labels);
        });

        preview.Height(PreviewHeight);
        preview.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        automation::AutomationProperties::SetName(preview, res::GetString(L"BlockChordsPreviewName"));
        automation::AutomationProperties::SetHelpText(preview, res::GetString(L"BlockChordsPreviewHelp"));

        controls::StackPanel previewContent{};
        previewContent.Spacing(10);
        previewContent.Children().Append(preview);
        previewContent.Children().Append(Text(res::GetString(L"BlockChordsPreviewHelp"), secondary, 11));

        auto previewCard = MakeGeneratorCard(res::GetString(L"BlockChordsPreviewName"), previewContent);
        areas.HowItPlays = previewCard;

        // ---- 5: up or down, after the chord is voiced, on a keyboard (comp 11)
        auto transposeCard = MakeTransposeCard(generator.Transpose, [weak, clipId]()
        {
            auto s = weak.get();
            return s ? s->PlayingChordNotes(clipId) : std::vector<uint8_t>{};
        }, edit, generator.OctaveBounce);
        areas.Output = transposeCard;

        body.Children().Append(MakeGeneratorAreas(areas));
        LineUpWithPlays(playsCard, previewCard, transposeCard);
    }
}
