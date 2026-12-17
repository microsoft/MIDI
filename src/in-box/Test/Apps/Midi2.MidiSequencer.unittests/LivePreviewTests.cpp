// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "LivePreviewTests.h"

#include "HarmonyFollow.h"
#include "HeardRecord.h"
#include "LivePreview.h"
#include "SequenceGenerator.h"
#include "SequencePattern.h"
#include "SequenceRender.h"

#include <optional>
#include <utility>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    using Steps = std::vector<std::vector<uint8_t>>;
    using Heard = std::vector<std::pair<int64_t, uint8_t>>;

    KeyChange Key(uint8_t root, ScaleKind scale, int64_t tick = 0)
    {
        return KeyChange{ tick, root, scale };
    }

    // A sequence with one track that places the clip once at tick 0.
    Sequence OneClip(Clip clip, int64_t placementLength)
    {
        Sequence sequence{};
        clip.Id = L"clip";
        sequence.Clips.push_back(std::move(clip));

        Track track{};
        track.Id = L"track";
        track.Timeline.push_back(Placement{ L"clip", 0, placementLength });
        sequence.Tracks.push_back(std::move(track));
        return sequence;
    }

    // The tick and note number of each note on the track plays, as rendered with options.
    Heard NotesOn(Sequence const& sequence, int64_t toTick, RenderOptions const& options = {})
    {
        std::vector<RenderedMessage> messages{};
        RenderTrack(sequence, sequence.Tracks.front(), 0, toTick, messages, options);

        Heard notes{};

        for (auto const& message : messages)
        {
            if (message.Kind == RenderedKind::NoteOn)
            {
                notes.emplace_back(message.Tick, static_cast<uint8_t>((message.Words[0] >> 8) & 0x7F));
            }
        }

        return notes;
    }

    // A generator's drawing of its first pass, as song ticks and note numbers.
    Heard Drawn(Sequence const& song, std::optional<Placement> const& placement, LivePlayContext const* live = nullptr)
    {
        Heard drawn{};

        for (auto const& note : GeneratorDrawingNotes(song, song.Clips.front(), placement, 0, 0, live))
        {
            drawn.emplace_back(note.Tick + (placement ? placement->Tick : 0), note.Number);
        }

        return drawn;
    }

    // A melodic pattern written in C major that follows the key.
    Clip FollowingPattern(uint16_t stepCount)
    {
        Clip clip{};
        clip.Kind = ClipKind::Pattern;
        clip.Pattern = MakeMelodicPattern();
        SetPatternStepCount(*clip.Pattern, stepCount);
        clip.Pattern->StepTicks = Beat;
        clip.Length = Beat * stepCount;
        clip.Loop = true;
        clip.FollowKey = true;
        clip.WrittenRoot = 0;
        clip.WrittenScale = ScaleKind::Major;
        return clip;
    }

    // A Chance melody generator that plays a note on every step, from the song's key.
    Clip KeyReadingGenerator()
    {
        Clip clip{};
        clip.Kind = ClipKind::Generator;
        clip.Length = Bar;
        clip.Loop = true;
        clip.Generator = MakeChanceMelodyGenerator();
        auto& settings = *clip.Generator;
        settings.StepTicks = Beat / 2;
        settings.ScaleRoot = 0;
        settings.Scale = ScaleKind::Major;
        settings.LowNote = 60;
        settings.HighNote = 71;
        settings.Busy = 100;
        settings.SongKey = true;
        settings.NoteLength = 150;
        return clip;
    }
}

void LivePreviewTests::TheAsPlayedRowMovesWithLiveTranspose()
{
    // E and A, in C major.
    auto clip = FollowingPattern(2);
    SetStepOn(clip.Pattern->Lanes.front(), 0, true, 64);
    SetStepOn(clip.Pattern->Lanes.front(), 1, true, 69);

    auto song = OneClip(clip, clip.Length);
    song.Harmony.emplace();
    song.Harmony->Keys = { Key(0, ScaleKind::Major) };
    auto const& written = song.Clips.front();
    auto const& placed = song.Tracks.front().Timeline.front();
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0) == Steps{ { 64 }, { 69 } }));

    // Up 2 semitones: F♯ and B.
    LivePlayContext live{};
    live.Harmony.Shift = 2;
    live.Transposes = true;
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0, &live) == Steps{ { 66 }, { 71 } }));

    // D from middle C, by scale steps: one step up C major, F and B.
    live.Harmony.ShiftInScaleSteps = true;
    live.Harmony.NoTransposeKey = 60;
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0, &live) == Steps{ { 65 }, { 71 } }));

    // A track live transpose doesn't move plays as written.
    live.Transposes = false;
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0, &live) == Steps{ { 64 }, { 69 } }));

    // A notes clip's outlines move the same way, and the steps as written stay as they were.
    Clip notes{};
    notes.Kind = ClipKind::Notes;
    notes.Length = Bar;
    notes.FollowKey = true;
    notes.WrittenRoot = 0;
    notes.WrittenScale = ScaleKind::Major;
    notes.Notes = { Note{ 0, Beat, 0, 64, 40000 }, Note{ Beat, Beat, 0, 69, 40000 } };
    live.Transposes = true;
    VERIFY_IS_TRUE((PlayedNumbers(song, notes, 0, &live) == std::vector<uint8_t>{ 65, 71 }));
    live.Harmony.ShiftInScaleSteps = false;
    VERIFY_IS_TRUE((PlayedNumbers(song, notes, 0, &live) == std::vector<uint8_t>{ 66, 71 }));
    VERIFY_IS_TRUE((PlayedNumbers(song, notes, 0) == std::vector<uint8_t>{ 64, 69 }));
    VERIFY_ARE_EQUAL(uint8_t{ 64 }, written.Pattern->Lanes.front().Steps.front().Note);
}

void LivePreviewTests::AGeneratorThatReadsTheMovedKeyIsntMovedAgain()
{
    auto song = OneClip(KeyReadingGenerator(), Bar);
    song.Harmony.emplace();
    song.Harmony->Keys = { Key(0, ScaleKind::Major) };
    auto const placed = song.Tracks.front().Timeline.front();

    // Up 2 semitones, it makes its notes in D major and playback leaves them there.
    RenderOptions options{};
    options.HarmonyShift = 2;
    auto const heard = NotesOn(song, Bar, options);

    LivePlayContext live{};
    live.Harmony.Shift = 2;
    live.Transposes = true;
    auto const drawn = Drawn(song, placed, &live);
    VERIFY_IS_FALSE(drawn.empty());
    VERIFY_IS_TRUE(drawn == heard);
    VERIFY_IS_TRUE(drawn != Drawn(song, placed));
}

void LivePreviewTests::AKeyboardChordReplacesTheRowsChordInTheDrawing()
{
    auto clip = KeyReadingGenerator();
    clip.Generator->ChordTones = true;
    auto song = OneClip(clip, Bar);
    song.Harmony.emplace();
    song.Harmony->Keys = { Key(0, ScaleKind::Major) };
    ChordEvent row{};
    row.Length = Bar;
    row.Type = ChordType::Major;
    song.Harmony->Chords = { row };
    auto const placed = song.Tracks.front().Timeline.front();

    // E major held from the start: the notes on the beat move to it, as they play.
    KeyboardChord held{};
    held.Root = 4;
    held.Type = ChordType::Major;

    RenderOptions options{};
    options.LiveChord = held;
    options.LiveChordStart = 0;
    auto const heard = NotesOn(song, Bar, options);

    LivePlayContext live{};
    live.Harmony.Chord = held;
    live.Harmony.ChordStart = 0;
    auto const drawn = Drawn(song, placed, &live);
    VERIFY_IS_FALSE(drawn.empty());
    VERIFY_IS_TRUE(drawn == heard);
    VERIFY_IS_TRUE(drawn != Drawn(song, placed));
}

void LivePreviewTests::FillShowsTheFillSteps()
{
    // C always, E only in a fill, G never in a fill.
    auto clip = FollowingPattern(3);
    auto& lane = clip.Pattern->Lanes.front();
    SetStepOn(lane, 0, true, 60);
    SetStepOn(lane, 1, true, 64)->Condition = StepCondition::Fill;
    SetStepOn(lane, 2, true, 67)->Condition = StepCondition::NotFill;

    auto song = OneClip(clip, clip.Length);
    auto const& written = song.Clips.front();
    auto const& placed = song.Tracks.front().Timeline.front();
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0) == Steps{ { 60 }, {}, { 67 } }));

    LivePlayContext live{};
    live.Fill = true;
    VERIFY_IS_TRUE((PlayedPatternSteps(song, written, placed, 0, &live) == Steps{ { 60 }, { 64 }, {} }));

    RenderOptions options{};
    options.Fill = true;
    VERIFY_IS_TRUE((NotesOn(song, clip.Length, options) == Heard{ { 0, uint8_t{ 60 } }, { Beat, uint8_t{ 64 } } }));
}

void LivePreviewTests::ALaunchedClipShowsThePassItsGotTo()
{
    auto song = OneClip(KeyReadingGenerator(), Bar * 4);
    song.Tracks.front().Timeline.front().Tick = Bar;
    song.Harmony.emplace();
    song.Harmony->Keys = { Key(0, ScaleKind::Major), Key(2, ScaleKind::Major, Bar * 2) };
    auto const& clip = song.Clips.front();
    auto const placed = song.Tracks.front().Timeline.front();

    // Launched a beat into bar 5 of playback's own count, heard now in bars 3 to 4 of the song
    // after going round the loop.
    HeardStretch stretch{};
    stretch.Play = HeardPlay::LaunchedClip;
    stretch.Clip = HeardClipHash(clip.Id);
    stretch.StartTick = Bar * 2;
    stretch.EndTick = Bar * 3;
    stretch.StartUnwrapped = Bar * 6;
    stretch.ClipStartUnwrapped = Bar * 4 + Beat;
    stretch.Harmony.Shift = 3;
    stretch.Transposes = true;
    stretch.Fill = true;

    // Two beats into the song's bar 3 is two bars and a beat into the clip: its third pass, which
    // started a beat into bar 3.
    auto const heard = HeardPassOf(stretch, clip, &placed, placed.Length, Bar * 2 + Beat * 2);
    VERIFY_IS_TRUE(heard.has_value());
    VERIFY_ARE_EQUAL(uint64_t{ 2 }, heard->Pass);
    VERIFY_IS_TRUE(heard->Launched);
    VERIFY_IS_TRUE(heard->Context.PassStart == std::optional<int64_t>{ Bar * 2 + Beat });
    VERIFY_ARE_EQUAL(int32_t{ 3 }, heard->Context.Harmony.Shift);
    VERIFY_IS_TRUE(heard->Context.Transposes);
    VERIFY_IS_TRUE(heard->Context.Fill);

    // Its drawing reads the key where that pass started, as a placement there would.
    LivePlayContext live{};
    live.PassStart = heard->Context.PassStart;
    VERIFY_IS_TRUE(GeneratorDrawingNotes(song, clip, std::nullopt, 0, 0, &live) ==
        GeneratorDrawingNotes(song, clip, Placement{ clip.Id, Bar * 2 + Beat, Bar }, 0, 0));
    VERIFY_IS_TRUE(GeneratorDrawingNotes(song, clip, std::nullopt, 0, 0, &live) != GeneratorDrawingNotes(song, clip, std::nullopt, 0, 0));

    // Before it was launched, or another clip launched: nothing heard of this one.
    auto later = stretch;
    later.ClipStartUnwrapped = Bar * 6 + Beat;
    VERIFY_IS_FALSE(HeardPassOf(later, clip, &placed, placed.Length, Bar * 2).has_value());
    auto other = stretch;
    other.Clip = HeardClipHash(L"another clip");
    VERIFY_IS_FALSE(HeardPassOf(other, clip, &placed, placed.Length, Bar * 2 + Beat * 2).has_value());

    // Playing the timeline: the placement's pass under the playhead, and nothing outside it.
    auto timeline = stretch;
    timeline.Play = HeardPlay::Timeline;
    auto const onTimeline = HeardPassOf(timeline, clip, &placed, placed.Length, Bar * 3 + 1);
    VERIFY_IS_TRUE(onTimeline.has_value());
    VERIFY_ARE_EQUAL(uint64_t{ 2 }, onTimeline->Pass);
    VERIFY_IS_FALSE(onTimeline->Launched);
    VERIFY_IS_FALSE(onTimeline->Context.PassStart.has_value());
    VERIFY_IS_FALSE(HeardPassOf(timeline, clip, &placed, placed.Length, Bar * 5).has_value());
    VERIFY_IS_FALSE(HeardPassOf(timeline, clip, nullptr, 0, Bar * 3).has_value());
}
