// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "EventListTests.h"

#include "SequenceEventList.h"
#include "SequenceTestData.h"
#include "SequenceUndo.h"

#include <algorithm>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;
using testdata::MakeEvent;
using testdata::MakeNote;

namespace
{
    constexpr int64_t Beat = TicksPerQuarterNote;
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    EventListWords Words()
    {
        EventListWords words{};
        words.TempoRow = L"Tempo";
        words.HarmonyRow = L"Key and chords";
        words.LyricsRow = L"Lyrics";
        words.TypeTempo = L"Tempo";
        words.TypeMeter = L"Meter";
        words.TypeKey = L"Key";
        words.TypeChord = L"Chord";
        words.TypeLyric = L"Lyric";
        words.TypeAutomation = L"Automation";
        words.TempoFormat = L"{0} BPM";
        words.TempoRampFormat = L"{0} BPM ramp";
        words.Startup = L"Start-up";
        words.AutomationFormat = L"{0}: {1}";
        return words;
    }

    // A one bar looping notes clip on a track sent to group 3, placed at bar 2 for two bars.
    Sequence LoopingNotes(std::vector<Note> notes, std::vector<ClipEvent> events = {})
    {
        Clip clip{};
        clip.Id = L"c1";
        clip.Kind = ClipKind::Notes;
        clip.Length = Bar;
        clip.Loop = true;
        clip.Notes = std::move(notes);
        clip.Events = std::move(events);

        Track track{};
        track.Id = L"t1";
        track.Name = L"Bass";
        track.Destination.Group = 2;
        track.Timeline.push_back(Placement{ L"c1", Bar, 2 * Bar });

        Sequence sequence{};
        sequence.Tracks.push_back(track);
        sequence.Clips.push_back(clip);
        return sequence;
    }

    std::vector<midiapp::EventListRow> RowsOfKind(SequenceEventList const& list, midiapp::EventListKind kind)
    {
        std::vector<midiapp::EventListRow> rows{};
        std::copy_if(list.Snapshot.Rows.begin(), list.Snapshot.Rows.end(), std::back_inserter(rows), [kind](auto const& row) { return row.Kind == kind; });
        return rows;
    }

    std::wstring TextOf(SequenceEventList const& list, uint32_t index)
    {
        return index < list.Snapshot.Texts.size() ? list.Snapshot.Texts[index] : std::wstring{};
    }

    void Apply(Sequence& sequence, UndoStack& undo, ChangeList changes)
    {
        undo.ApplyAndCommit(sequence, L"Edit", std::move(changes));
    }
}

void EventListTests::NotesAreListedForEachPassOfALoop()
{
    // The second note runs past the loop point, so each pass cuts it there, as playback does.
    auto const sequence = LoopingNotes({ MakeNote(0, Beat, 60), MakeNote(3 * Beat, 2 * Beat, 64) });
    auto const list = BuildEventList(sequence, {}, Words());
    auto const notes = RowsOfKind(list, midiapp::EventListKind::Note);

    VERIFY_ARE_EQUAL(size_t{ 4 }, notes.size());
    VERIFY_IS_TRUE((std::vector<int64_t>{ Bar, Bar + 3 * Beat, 2 * Bar, 2 * Bar + 3 * Beat }) ==
        (std::vector<int64_t>{ notes[0].Tick, notes[1].Tick, notes[2].Tick, notes[3].Tick }));

    for (auto const& note : notes)
    {
        VERIFY_ARE_EQUAL(Beat, note.Length);
        VERIFY_ARE_EQUAL(uint8_t{ 2 }, note.Group);
        VERIFY_ARE_EQUAL(uint8_t{ 0 }, note.Channel);
        VERIFY_ARE_EQUAL(uint8_t{ 2 }, note.WordCount);
        VERIFY_IS_TRUE((note.Flags & midiapp::EventListRowEditable) != 0);
        VERIFY_ARE_EQUAL(std::wstring{ L"Bass" }, list.Snapshot.TrackNames[note.Track]);
    }

    // Bar 2 at 120 BPM is two seconds in.
    VERIFY_ARE_EQUAL(uint64_t{ 2000000 }, notes[0].Microseconds);
    VERIFY_ARE_EQUAL(std::wstring{ L"2:1:000" }, list.Snapshot.BarsText(notes[0].Tick));

    // Each row knows which note and which pass it is.
    auto const& secondPass = list.Sources[notes[3].Source];
    VERIFY_IS_TRUE(secondPass.Kind == EventSourceKind::Note);
    VERIFY_ARE_EQUAL(uint32_t{ 1 }, secondPass.Item);
    VERIFY_ARE_EQUAL(2 * Bar, secondPass.Offset);
}

void EventListTests::SharedClipLaneNamesFollowEachPlayingTrack()
{
    auto sequence = LoopingNotes({});
    auto lane = MakeLane(LaneTarget::Controller, 74, 0);
    lane.Points.push_back(LanePoint{});
    sequence.Clips.front().Lanes.push_back(lane);
    auto other = sequence.Tracks.front();
    other.Id = L"t2";
    other.Destination.Group = 5;
    sequence.Tracks.push_back(other);
    auto words = Words();
    words.LaneName = [](AutomationLane const&, Track const& player)
    {
        return player.Destination.Group == 2 ? L"Cutoff" : L"Brightness";
    };
    auto const list = BuildEventList(sequence, {}, words);
    size_t points{};
    for (auto const& row : list.Snapshot.Rows)
    {
        if (list.Sources[row.Source].Kind != EventSourceKind::LanePoint) { continue; }
        VERIFY_IS_TRUE(TextOf(list, row.Text).starts_with(row.Group == 2 ? L"Cutoff:" : L"Brightness:"));
        ++points;
    }
    VERIFY_ARE_EQUAL(size_t{ 4 }, points);
}

void EventListTests::SongRowsOnlyForTheWholeSong()
{
    auto sequence = LoopingNotes({ MakeNote(0, Beat, 60) });
    sequence.Tempo = { TempoPoint{ 0, 120.0, false }, TempoPoint{ Bar, 90.5, false } };
    sequence.Harmony = HarmonyTrack{};
    sequence.Harmony->Keys.push_back(KeyChange{ 0, 0, ScaleKind::Major });
    sequence.Harmony->Chords.push_back(ChordEvent{ Bar, Bar, 9, ChordType::Minor });
    sequence.Lyrics = LyricsTrack{};
    sequence.Lyrics->TrackId = L"t1";
    sequence.Lyrics->Syllables.push_back(Lyric{ Bar, L"la", LyricEnd::Word });

    auto const song = BuildEventList(sequence, {}, Words());
    auto const meta = RowsOfKind(song, midiapp::EventListKind::Meta);

    // Two tempos, a meter, a key, a chord and a syllable.
    VERIFY_ARE_EQUAL(size_t{ 6 }, meta.size());

    auto const chord = std::find_if(meta.begin(), meta.end(), [&song](auto const& row) { return TextOf(song, row.TypeText) == L"Chord"; });
    VERIFY_IS_TRUE(chord != meta.end());
    VERIFY_ARE_EQUAL(std::wstring{ L"Am" }, TextOf(song, chord->Text));
    VERIFY_ARE_EQUAL(Bar, chord->Length);

    auto const tempo = std::find_if(meta.begin(), meta.end(), [&song](auto const& row) { return row.Tick == Bar && TextOf(song, row.TypeText) == L"Tempo"; });
    VERIFY_IS_TRUE(tempo != meta.end());
    VERIFY_ARE_EQUAL(std::wstring{ L"90.5 BPM" }, TextOf(song, tempo->Text));

    // The lyric is on the track that sings it.
    auto const lyric = std::find_if(meta.begin(), meta.end(), [&song](auto const& row) { return TextOf(song, row.TypeText) == L"Lyric"; });
    VERIFY_IS_TRUE(lyric != meta.end());
    VERIFY_ARE_EQUAL(std::wstring{ L"Bass" }, song.Snapshot.TrackNames[lyric->Track]);

    // Just the track: its notes and its lyrics, but not the song's tempo or chords.
    auto const track = BuildEventList(sequence, { L"t1" }, Words());
    auto const trackMeta = RowsOfKind(track, midiapp::EventListKind::Meta);

    VERIFY_ARE_EQUAL(size_t{ 1 }, trackMeta.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"Lyric" }, TextOf(track, trackMeta[0].TypeText));
    VERIFY_ARE_EQUAL(size_t{ 2 }, RowsOfKind(track, midiapp::EventListKind::Note).size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, track.Snapshot.TrackNames.size());

    // A track that isn't chosen isn't listed.
    VERIFY_ARE_EQUAL(size_t{ 0 }, BuildEventList(sequence, { L"nothing" }, Words()).Snapshot.Rows.size());
}

void EventListTests::GeneratedClipsPlayAsRenderedAndAreReadOnly()
{
    Sequence sequence{};
    sequence.Clips.push_back(MakeGeneratorClip(L"Euclid", GeneratorType::Euclidean, Bar));

    Track track{};
    track.Id = L"t1";
    track.Name = L"Drums";
    track.Timeline.push_back(Placement{ sequence.Clips[0].Id, 0, Bar });
    sequence.Tracks.push_back(track);

    auto const list = BuildEventList(sequence, {}, Words());
    auto const notes = RowsOfKind(list, midiapp::EventListKind::Note);

    // The same fifteen notes the generator draws for its first pass.
    VERIFY_ARE_EQUAL(size_t{ 15 }, notes.size());

    std::vector<EventSource> sources{};

    for (auto const& note : notes)
    {
        VERIFY_IS_TRUE((note.Flags & midiapp::EventListRowGenerated) != 0);
        VERIFY_IS_TRUE((note.Flags & midiapp::EventListRowEditable) == 0);
        VERIFY_IS_TRUE(note.Length > 0);
        sources.push_back(list.Sources[note.Source]);
    }

    VERIFY_IS_TRUE(EditableEventFields(sequence, sources[0]).empty());
    VERIFY_IS_TRUE(EditEvent(sequence, sources[0], { { EventField::Note, L"60" } }).Problem == EventEditProblem::ReadOnly);

    auto const deleted = DeleteEvents(sequence, sources);
    VERIFY_ARE_EQUAL(size_t{ 0 }, deleted.Deleted);
    VERIFY_ARE_EQUAL(size_t{ 15 }, deleted.Skipped);
    VERIFY_IS_TRUE(deleted.Changes.empty());
}

void EventListTests::FiltersAndFollowFindTheRightRows()
{
    using midiapp::EventListKind;
    using midiapp::EventListRow;

    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0x40B00000) == EventListKind::Controller);
    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0x20C00000) == EventListKind::Program);
    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0x30000000) == EventListKind::SystemExclusive);
    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0xD0100000) == EventListKind::Meta);
    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0x40600000) == EventListKind::PitchBend);
    VERIFY_IS_TRUE(midiapp::ClassifyUmp(0x10F80000) == EventListKind::Other);
    VERIFY_ARE_EQUAL(uint8_t{ 5 }, midiapp::UmpChannel(0x20950000));
    VERIFY_ARE_EQUAL(midiapp::EventListNoChannel, midiapp::UmpChannel(0xD0100000));

    auto const row = [](int64_t tick, EventListKind kind, uint16_t track, uint8_t channel)
    {
        EventListRow made{};
        made.Tick = tick;
        made.Kind = kind;
        made.Track = track;
        made.Channel = channel;
        return made;
    };

    std::vector<EventListRow> rows{
        row(0, EventListKind::Note, 0, 0),
        row(100, EventListKind::Controller, 1, 1),
        row(200, EventListKind::Meta, 2, midiapp::EventListNoChannel),
        row(300, EventListKind::Note, 0, 1),
    };

    midiapp::EventListFilter notes{};
    notes.Kinds = midiapp::EventListKindBit(EventListKind::Note);
    VERIFY_IS_TRUE((std::vector<uint32_t>{ 0, 3 }) == midiapp::FilterEventRows(rows, notes));

    midiapp::EventListFilter track{};
    track.Track = 1;
    VERIFY_IS_TRUE((std::vector<uint32_t>{ 1 }) == midiapp::FilterEventRows(rows, track));

    // Tempo and text aren't on a channel, so a channel filter leaves them out.
    midiapp::EventListFilter channel{};
    channel.Channel = 1;
    VERIFY_IS_TRUE((std::vector<uint32_t>{ 1, 3 }) == midiapp::FilterEventRows(rows, channel));

    auto const everything = midiapp::FilterEventRows(rows, midiapp::EventListFilter{});
    VERIFY_ARE_EQUAL(size_t{ 4 }, everything.size());

    // Following: the last row at or before where playback is.
    VERIFY_ARE_EQUAL(size_t{ 2 }, midiapp::FilteredRowAtTick(rows, everything, 250));
    VERIFY_ARE_EQUAL(size_t{ 3 }, midiapp::FilteredRowAtTick(rows, everything, 300));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::FilteredRowAtTick(rows, everything, -1));
    VERIFY_ARE_EQUAL(size_t{ 0 }, midiapp::FilteredRowAtTick(rows, midiapp::FilterEventRows(rows, notes), 299));

    VERIFY_ARE_EQUAL(std::wstring{ L"1:02.500" }, midiapp::FormatEventClock(62500000));
    VERIFY_ARE_EQUAL(std::wstring{ L"1:00:00.000" }, midiapp::FormatEventClock(3600000000));
}

void EventListTests::EditingANoteIsOneUndoStep()
{
    auto sequence = LoopingNotes({ MakeNote(0, Beat, 60, 0xC000), MakeNote(2 * Beat, Beat, 67) });
    auto const original = sequence.Clips[0].Notes;
    auto const list = BuildEventList(sequence, {}, Words());

    // The first note, in the clip's first pass, which starts at bar 2.
    auto const source = list.Sources[RowsOfKind(list, midiapp::EventListKind::Note)[0].Source];
    auto const fields = EditableEventFields(sequence, source);

    VERIFY_ARE_EQUAL(size_t{ 5 }, fields.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"2:1:000" }, fields[0].Text);
    VERIFY_ARE_EQUAL(std::wstring{ L"96" }, fields[3].Text);

    // The velocity typed is the one shown, so it keeps its 16 bits; the note and length change.
    auto edit = EditEvent(sequence, source, { { EventField::Note, L"62" }, { EventField::Velocity, L"96" }, { EventField::Length, L"480" } });
    VERIFY_IS_TRUE(edit.Problem == EventEditProblem::None);
    VERIFY_ARE_EQUAL(size_t{ 1 }, edit.Changes.size());
    VERIFY_ARE_EQUAL(Bar, edit.Tick);

    UndoStack undo{};
    Apply(sequence, undo, std::move(edit.Changes));

    auto const& changed = sequence.Clips[0].Notes[0];
    VERIFY_ARE_EQUAL(uint8_t{ 62 }, changed.Number);
    VERIFY_ARE_EQUAL(uint16_t{ 0xC000 }, changed.Velocity);
    VERIFY_ARE_EQUAL(int64_t{ 480 }, changed.Length);
    VERIFY_ARE_EQUAL(size_t{ 1 }, undo.UndoCount());

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_IS_TRUE(original == sequence.Clips[0].Notes);

    // Moving it: the time typed is on the timeline, and the note lands that far into the clip.
    auto const rebuilt = BuildEventList(sequence, {}, Words());
    auto const first = rebuilt.Sources[RowsOfKind(rebuilt, midiapp::EventListKind::Note)[0].Source];
    auto move = EditEvent(sequence, first, { { EventField::Time, L"2:2:000" }, { EventField::Velocity, L"127" } });
    VERIFY_IS_TRUE(move.Problem == EventEditProblem::None);
    VERIFY_ARE_EQUAL(Bar + Beat, move.Tick);

    Apply(sequence, undo, std::move(move.Changes));

    auto const moved = std::find_if(sequence.Clips[0].Notes.begin(), sequence.Clips[0].Notes.end(), [](Note const& note) { return note.Number == 60; });
    VERIFY_IS_TRUE(moved != sequence.Clips[0].Notes.end());
    VERIFY_ARE_EQUAL(Beat, moved->Tick);
    VERIFY_ARE_EQUAL(uint16_t{ 0xFFFF }, moved->Velocity);
}

void EventListTests::EditsAreCheckedBeforeAnythingChanges()
{
    auto sequence = LoopingNotes({ MakeNote(0, Beat, 60) });
    auto const list = BuildEventList(sequence, {}, Words());
    auto const source = list.Sources[RowsOfKind(list, midiapp::EventListKind::Note)[0].Source];

    auto const problem = [&](EventField field, std::wstring text)
    {
        auto const result = EditEvent(sequence, source, { { field, std::move(text) } });
        VERIFY_IS_TRUE(result.Changes.empty());
        return result.Problem;
    };

    VERIFY_IS_TRUE(problem(EventField::Channel, L"17") == EventEditProblem::OutOfRange);
    VERIFY_IS_TRUE(problem(EventField::Note, L"128") == EventEditProblem::OutOfRange);
    VERIFY_IS_TRUE(problem(EventField::Velocity, L"0") == EventEditProblem::OutOfRange);
    VERIFY_IS_TRUE(problem(EventField::Note, L"sixty") == EventEditProblem::NotANumber);
    VERIFY_IS_TRUE(problem(EventField::Time, L"2:5:000") == EventEditProblem::NotANumber);
    VERIFY_IS_TRUE(problem(EventField::Note, L" 60 ") == EventEditProblem::NothingChanged);

    // Bar 1 is before this placement starts, and bar 3 is past the clip's one bar.
    VERIFY_IS_TRUE(problem(EventField::Time, L"1:1:000") == EventEditProblem::OutsideClip);
    VERIFY_IS_TRUE(problem(EventField::Time, L"3:1:000") == EventEditProblem::OutsideClip);

    // A field the row doesn't have.
    VERIFY_IS_TRUE(problem(EventField::Tempo, L"100") == EventEditProblem::ReadOnly);

    // The note went away after the list was made.
    sequence.Clips[0].Notes.clear();
    VERIFY_IS_TRUE(EditEvent(sequence, source, { { EventField::Note, L"61" } }).Problem == EventEditProblem::Gone);
}

void EventListTests::MessagesAndTempoEditAndDelete()
{
    // Controller 7 on channel 2 as MIDI 1.0, and a MIDI 2.0 program change, in a looping clip
    // placed for two passes.
    auto sequence = LoopingNotes({}, { MakeEvent(Beat, 0x20B10740), MakeEvent(2 * Beat, 0x40C20000, 0x05000000) });
    auto const list = BuildEventList(sequence, {}, Words());

    auto const controllers = RowsOfKind(list, midiapp::EventListKind::Controller);
    auto const programs = RowsOfKind(list, midiapp::EventListKind::Program);
    VERIFY_ARE_EQUAL(size_t{ 2 }, controllers.size());
    VERIFY_ARE_EQUAL(size_t{ 2 }, programs.size());
    VERIFY_ARE_EQUAL(uint8_t{ 1 }, controllers[0].Channel);

    auto const controller = list.Sources[controllers[0].Source];
    auto const fields = EditableEventFields(sequence, controller);
    VERIFY_ARE_EQUAL(size_t{ 4 }, fields.size());
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, fields[1].Text);
    VERIFY_ARE_EQUAL(std::wstring{ L"7" }, fields[2].Text);
    VERIFY_ARE_EQUAL(std::wstring{ L"64" }, fields[3].Text);

    UndoStack undo{};

    auto value = EditEvent(sequence, controller, { { EventField::Value, L"100" }, { EventField::Channel, L"3" } });
    VERIFY_IS_TRUE(value.Problem == EventEditProblem::None);
    Apply(sequence, undo, std::move(value.Changes));
    VERIFY_ARE_EQUAL(uint32_t{ 0x20B20764 }, sequence.Clips[0].Events[0].Words[0]);

    auto program = EditEvent(sequence, list.Sources[programs[0].Source], { { EventField::Program, L"10" } });
    VERIFY_IS_TRUE(program.Problem == EventEditProblem::None);
    Apply(sequence, undo, std::move(program.Changes));
    VERIFY_ARE_EQUAL(uint32_t{ 0x0A000000 }, sequence.Clips[0].Events[1].Words[1]);

    // Both passes of the controller are one message, deleted once, with the program, in one step.
    std::vector<EventSource> rows{ list.Sources[controllers[0].Source], list.Sources[controllers[1].Source], list.Sources[programs[1].Source] };
    auto deleted = DeleteEvents(sequence, rows);
    VERIFY_ARE_EQUAL(size_t{ 2 }, deleted.Deleted);
    VERIFY_ARE_EQUAL(size_t{ 1 }, deleted.Changes.size());
    Apply(sequence, undo, std::move(deleted.Changes));
    VERIFY_IS_TRUE(sequence.Clips[0].Events.empty());

    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_ARE_EQUAL(size_t{ 2 }, sequence.Clips[0].Events.size());

    // Tempo changes from the list too, but the first tempo can't be deleted.
    EventSource tempo{ EventSourceKind::Tempo, UINT32_MAX, 0, 0 };
    auto faster = EditEvent(sequence, tempo, { { EventField::Tempo, L"132,5" } });
    VERIFY_IS_TRUE(faster.Problem == EventEditProblem::None);
    Apply(sequence, undo, std::move(faster.Changes));
    VERIFY_ARE_EQUAL(132.5, sequence.Tempo[0].BeatsPerMinute);

    VERIFY_IS_TRUE(EditEvent(sequence, tempo, { { EventField::Tempo, L"5" } }).Problem == EventEditProblem::OutOfRange);
    VERIFY_ARE_EQUAL(size_t{ 1 }, DeleteEvents(sequence, { tempo }).Skipped);
}

void EventListTests::BarsBeatsAndTicksReadBack()
{
    std::vector<MeterChange> const meter{ MeterChange{ 0, 4, 4 }, MeterChange{ 2 * Bar, 3, 4 } };

    auto const tick = 2 * Bar + Beat + 10;
    VERIFY_ARE_EQUAL(std::wstring{ L"3:2:010" }, FormatBarsBeatsTicks(meter, tick));
    VERIFY_ARE_EQUAL(tick, ParseBarsBeatsTicks(meter, L"3:2:010").value_or(-1));
    VERIFY_ARE_EQUAL(tick, ParseBarsBeatsTicks(meter, L" 3.2.10 ").value_or(-1));
    VERIFY_ARE_EQUAL(2 * Bar, ParseBarsBeatsTicks(meter, L"3").value_or(-1));

    // Bar 3 is in 3/4, so it has no fourth beat.
    VERIFY_IS_FALSE(ParseBarsBeatsTicks(meter, L"3:4").has_value());
    VERIFY_IS_FALSE(ParseBarsBeatsTicks(meter, L"0:1:000").has_value());
    VERIFY_IS_FALSE(ParseBarsBeatsTicks(meter, L"1:1:960").has_value());
    VERIFY_IS_FALSE(ParseBarsBeatsTicks(meter, L"bar 2").has_value());
    VERIFY_IS_FALSE(ParseBarsBeatsTicks(meter, L"1:1:1:1").has_value());
}

void EventListTests::EditedEventIsFoundAgain()
{
    // A chord: two notes at one time, in a clip that plays twice.
    auto sequence = LoopingNotes({ MakeNote(0, Beat, 60), MakeNote(0, Beat, 64) });
    auto const list = BuildEventList(sequence, {}, Words());

    // The upper note, in the second pass.
    auto const& rows = list.Snapshot.Rows;
    auto const picked = std::find_if(rows.begin(), rows.end(), [&list](midiapp::EventListRow const& row)
    {
        auto const& source = list.Sources[row.Source];
        return source.Kind == EventSourceKind::Note && source.Item == 1 && source.Offset == 2 * Bar;
    });
    VERIFY_IS_TRUE(picked != rows.end());
    auto const source = list.Sources[picked->Source];

    auto const found = [&sequence](EventSource const& edited, EventEditResult const& result)
    {
        auto const rebuilt = BuildEventList(sequence, {}, Words());
        auto const row = FindEditedEventRow(sequence, rebuilt, edited, result);
        VERIFY_IS_TRUE(row.has_value());

        auto const& at = rebuilt.Sources[rebuilt.Snapshot.Rows[row.value()].Source];
        VERIFY_ARE_EQUAL(uint8_t{ 64 }, sequence.Clips[at.Clip].Notes[at.Item].Number);
        VERIFY_ARE_EQUAL(2 * Bar, at.Offset);
        return rebuilt.Snapshot.Rows[row.value()].Tick;
    };

    // Not the other note of the chord, which is at the same time in the same clip.
    UndoStack undo{};
    auto softer = EditEvent(sequence, source, { { EventField::Velocity, L"50" } });
    VERIFY_IS_TRUE(softer.Problem == EventEditProblem::None);
    Apply(sequence, undo, std::move(softer.Changes));
    VERIFY_ARE_EQUAL(2 * Bar, found(source, softer));

    // Moved later in the clip, it's found where it went.
    auto const again = BuildEventList(sequence, {}, Words());
    auto const moving = std::find_if(again.Snapshot.Rows.begin(), again.Snapshot.Rows.end(), [&again, &sequence](midiapp::EventListRow const& row)
    {
        auto const& candidate = again.Sources[row.Source];
        return candidate.Kind == EventSourceKind::Note && candidate.Offset == 2 * Bar && sequence.Clips[0].Notes[candidate.Item].Number == 64;
    });
    VERIFY_IS_TRUE(moving != again.Snapshot.Rows.end());

    auto const movingSource = again.Sources[moving->Source];
    auto later = EditEvent(sequence, movingSource, { { EventField::Time, L"3:2:000" } });
    VERIFY_IS_TRUE(later.Problem == EventEditProblem::None);
    Apply(sequence, undo, std::move(later.Changes));
    VERIFY_ARE_EQUAL(2 * Bar + Beat, found(movingSource, later));

    // Undone, it isn't in the list any more.
    VERIFY_IS_TRUE(undo.Undo(sequence));
    VERIFY_IS_FALSE(FindEditedEventRow(sequence, BuildEventList(sequence, {}, Words()), movingSource, later).has_value());
}

void EventListTests::TypingInRowsPicksTheRightCell()
{
    using midiapp::EventListCell;
    using midiapp::EventListColumn;

    // A note's values, in the order Tab goes: time, channel, note, velocity, length.
    std::vector<EventListCell> const note{
        { 1, EventListColumn::Time }, { 2, EventListColumn::Channel }, { 3, EventListColumn::Details },
        { 6, EventListColumn::Details }, { 8, EventListColumn::Length } };

    // A tempo has one value, in the details.
    std::vector<EventListCell> const tempo{ { 9, EventListColumn::Details } };

    // The same value, else the same column, else the first only when any will do.
    VERIFY_ARE_EQUAL(size_t{ 3 }, midiapp::PickEventListCell(note, 6, EventListColumn::Details, false));
    VERIFY_ARE_EQUAL(size_t{ 0 }, midiapp::PickEventListCell(tempo, 6, EventListColumn::Details, false));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::PickEventListCell(tempo, 8, EventListColumn::Length, false));
    VERIFY_ARE_EQUAL(size_t{ 0 }, midiapp::PickEventListCell(tempo, 8, EventListColumn::Length, true));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::PickEventListCell({}, 8, EventListColumn::Length, true));

    // Along the row, and off either end.
    VERIFY_ARE_EQUAL(size_t{ 4 }, midiapp::StepEventListCell(note, 6, true));
    VERIFY_ARE_EQUAL(size_t{ 2 }, midiapp::StepEventListCell(note, 6, false));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::StepEventListCell(note, 8, true));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::StepEventListCell(note, 1, false));
    VERIFY_ARE_EQUAL(SIZE_MAX, midiapp::StepEventListCell(tempo, 6, true));
}