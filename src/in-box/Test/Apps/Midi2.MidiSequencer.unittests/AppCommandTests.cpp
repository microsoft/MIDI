// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppCommandTests.h"

#include "AppCommand.h"
#include "PlacementIdentity.h"

#include <set>
#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;
    constexpr DocumentId Open{ 7 };

    // Tracks a and b, each with clip k placed twice. Every placement has an id.
    Sequence Song(PlacementIdSource& ids)
    {
        Sequence sequence{};

        Clip clip{};
        clip.Id = L"k";
        clip.Length = Bar;
        sequence.Clips.push_back(clip);

        for (auto const id : { L"a", L"b" })
        {
            Track track{};
            track.Id = id;
            track.Timeline.push_back(Placement{ L"k", 0, 0 });
            track.Timeline.push_back(Placement{ L"k", 2 * Bar, 0 });
            sequence.Tracks.push_back(track);
        }

        AssignAllPlacementIds(sequence, ids);
        return sequence;
    }

    CommandContext WithSong()
    {
        CommandContext context{};
        context.Document = Open;
        context.DocumentVersion = 3;
        return context;
    }

    CommandInfo const& Command(wchar_t const* id)
    {
        auto const found = FindCommand(id);
        VERIFY_IS_NOT_NULL(found);
        return *found;
    }
}

void AppCommandTests::EachResultSaysWhatHappened()
{
    auto const done = CommandDone(L"Move clip");
    VERIFY_IS_TRUE(done.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"Move clip" }, done.StepName);
    VERIFY_IS_TRUE(done.MessageKey.empty());

    auto const canceled = CommandCanceled(CanceledReason::Closing);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Canceled), static_cast<int>(canceled.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandCanceledClosing" }, canceled.MessageKey);

    auto const stale = CommandStale(StaleReason::TrackChanged);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(stale.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(stale.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandStaleTrackChanged" }, stale.MessageKey);

    auto const notAvailable = CommandNotAvailable(NoClipEditorMessageKey);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(notAvailable.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandNotAvailableNoClipEditor" }, notAvailable.MessageKey);

    // A failure always has a message for a person, and its detail is only for the log.
    auto const failed = CommandFailed({}, L"detail");
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(failed.Status));
    VERIFY_ARE_EQUAL(std::wstring{ UnexpectedFailureMessageKey }, failed.MessageKey);

    auto const line = DescribeForLog(L"edit.undo", stale);
    VERIFY_IS_TRUE(line.find(L"edit.undo") != std::wstring::npos);
    VERIFY_IS_TRUE(line.find(L"TrackChanged") != std::wstring::npos);
}

void AppCommandTests::MappedIdsAreUniqueAndFound()
{
    std::set<std::wstring_view> ids{};

    for (auto const& command : MappedCommands())
    {
        VERIFY_IS_FALSE(command.Id.empty());
        VERIFY_IS_TRUE(ids.insert(command.Id).second);
        VERIFY_IS_TRUE(&command == FindCommand(command.Id));
    }

    VERIFY_IS_NULL(FindCommand(L"no.such.command"));
}

void AppCommandTests::UndoAndRedoWaitForAGesture()
{
    auto context = WithSong();
    context.GestureActive = true;

    for (auto const id : { L"edit.undo", L"edit.redo" })
    {
        auto const enablement = CanRun(Command(id), context);
        VERIFY_IS_FALSE(enablement.Enabled);
        VERIFY_ARE_EQUAL(std::wstring{ GestureMessageKey }, enablement.ReasonKey);
    }

    context.GestureActive = false;
    VERIFY_IS_TRUE(CanRun(Command(L"edit.undo"), context).Enabled);
}

void AppCommandTests::OpeningASongDoesntWaitForAGesture()
{
    // Today New, Open, a recent file and the sample don't check for a drag, and that stays.
    CommandContext context{};
    context.GestureActive = true;

    for (auto const id : { L"file.new", L"file.open", L"file.openRecent", L"file.openSample" })
    {
        VERIFY_IS_TRUE(Command(id).ReplacesSong);
        VERIFY_IS_TRUE(CanRun(Command(id), context).Enabled);
    }
}

void AppCommandTests::SongCommandsNeedASong()
{
    CommandContext context{};

    auto const enablement = CanRun(Command(L"edit.undo"), context);
    VERIFY_IS_FALSE(enablement.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ NoSongMessageKey }, enablement.ReasonKey);
}

void AppCommandTests::PaneAndEditorCommandsNeedTheirPlace()
{
    CommandInfo const paneCommand{ .Id = L"test.pane", .Scope = CommandScope::Pane, .Pane = L"pane.arrangement" };
    CommandInfo const editorCommand{ .Id = L"test.editor", .Scope = CommandScope::Editor };

    auto context = WithSong();
    context.FocusedPane = L"pane.mixer";

    auto const otherPane = CanRun(paneCommand, context);
    VERIFY_IS_FALSE(otherPane.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ OtherPaneMessageKey }, otherPane.ReasonKey);

    context.FocusedPane = L"pane.arrangement";
    VERIFY_IS_TRUE(CanRun(paneCommand, context).Enabled);

    // Disabled with a reason, not hidden (contracts.md section 4.1).
    auto const noEditor = CanRun(editorCommand, context);
    VERIFY_IS_FALSE(noEditor.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ NoClipEditorMessageKey }, noEditor.ReasonKey);

    context.Editor = EditorContext{ Open, L"k", L"a", 1 };
    VERIFY_IS_TRUE(CanRun(editorCommand, context).Enabled);
}

void AppCommandTests::ASongFromANewerVersionTurnsNothingOff()
{
    // The flag protects the file when it's saved (contracts.md section 6.8). It isn't a reason
    // to turn a command off.
    auto context = WithSong();
    context.ReadOnly = true;

    for (auto const& command : MappedCommands())
    {
        VERIFY_IS_TRUE(CanRun(command, context).Enabled);
    }
}

void AppCommandTests::AReferenceFromAnotherSongIsStale()
{
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const first = song.Tracks[0].Timeline[0].RuntimeId;

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open - 1, first });
    VERIFY_IS_FALSE(resolution.Resolved());
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(resolution.Problem));

    // With no song open, nothing resolves.
    VERIFY_ARE_EQUAL(
        static_cast<int>(StaleReason::DocumentChanged),
        static_cast<int>(ResolvePlacement(song, NoDocument, PlacementRef{ NoDocument, first }).Problem));
}

void AppCommandTests::AReferenceToADeletedPlacementIsGone()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const deleted = song.Tracks[0].Timeline[1].RuntimeId;

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin() + 1);

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, deleted });
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(resolution.Problem));

    // An empty reference never finds anything.
    VERIFY_ARE_EQUAL(
        static_cast<int>(StaleReason::ObjectGone),
        static_cast<int>(ResolvePlacement(song, Open, PlacementRef{ Open, NoPlacementId }).Problem));
}

void AppCommandTests::AReferenceFollowsAMoveToAnotherTrack()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const moving = song.Tracks[0].Timeline[0];

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    song.Tracks[1].Timeline.push_back(moving);

    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId });
    VERIFY_IS_TRUE(resolution.Resolved());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, resolution.Where.TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, resolution.Where.Index);
}

void AppCommandTests::AnExpectedTrackIsCheckedAfterResolving()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const moving = song.Tracks[0].Timeline[0];

    song.Tracks[0].Timeline.erase(song.Tracks[0].Timeline.begin());
    song.Tracks[1].Timeline.push_back(moving);

    // Track a now has a placement of the same clip at the same place in its list. It isn't used.
    auto const resolution = ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId }, L"a");
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(resolution.Problem));

    VERIFY_IS_TRUE(ResolvePlacement(song, Open, PlacementRef{ Open, moving.RuntimeId }, L"b").Resolved());
}

void AppCommandTests::PreconditionsCheckTheSongThenTheVersionThenThePlacements()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const kept = song.Tracks[0].Timeline[0].RuntimeId;
    auto const deleted = song.Tracks[1].Timeline[0].RuntimeId;

    song.Tracks[1].Timeline.erase(song.Tracks[1].Timeline.begin());

    EditPreconditions preconditions{};
    preconditions.Document = Open;
    preconditions.Version = 3;
    preconditions.Placements = { PlacementRef{ Open, kept } };

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 3, preconditions)));

    // Every problem at once: the song is reported first.
    preconditions.Placements.push_back(PlacementRef{ Open, deleted });
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 4, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 4, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(CheckPreconditions(song, Open, 3, preconditions)));

    // Without a version, edits since don't matter, only whether the placements are still there.
    preconditions.Version.reset();
    preconditions.Placements.pop_back();
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 99, preconditions)));

    preconditions.ExpectedTrackId = L"b";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::TrackChanged), static_cast<int>(CheckPreconditions(song, Open, 99, preconditions)));
}

void AppCommandTests::IndependentAppendChecksOnlyTheSong()
{
    // Work with no captured target or computed timing can opt into a document-only check.
    PlacementIdSource ids{};
    auto const song = Song(ids);
    auto const preconditions = EditPreconditions{ .Document = Open };

    // Edits made meanwhile, even many, don't refuse it.
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 0, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 500, preconditions)));

    // A different song, or none, does, and says why.
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 0, preconditions)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, NoDocument, 0, preconditions)));

    auto const stale = CommandStale(StaleReason::DocumentChanged);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(stale.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandStaleDocumentChanged" }, stale.MessageKey);
}

void AppCommandTests::CapturedTimingAllowsUnrelatedEditsButNotDifferentMaps()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    song.Tempo = { TempoPoint{ 0, 120.0 } };
    song.Meter = { MeterChange{ 0, 4, 4 } };
    EditPreconditions const timing{ .Document = Open, .Tempo = song.Tempo, .Meter = song.Meter };

    song.Tracks[0].Name = L"Renamed while reading";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 500, timing)));
    song.Tempo[0].BeatsPerMinute = 90;
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 501, timing)));
    song.Tempo = *timing.Tempo;
    song.Meter[0].Numerator = 3;
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 502, timing)));
}

void AppCommandTests::ACapturedTrackIsNotRedirectedAfterOtherTracksChange()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    EditPreconditions const destination{ .Document = Open, .Tracks = { L"a" } };

    std::swap(song.Tracks[0], song.Tracks[1]);
    FindTrack(song, L"a")->Name = L"New name";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 10, destination)));

    song.Tracks.erase(song.Tracks.begin() + 1);
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::ObjectGone), static_cast<int>(CheckPreconditions(song, Open, 11, destination)));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(CheckPreconditions(song, Open + 1, 11, destination)));
}

void AppCommandTests::ResizePreviewIsWithdrawnBeforeWaiting()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const original = song.Tracks[0].Timeline[0];
    PlacementRef const ref{ Open, original.RuntimeId };
    song.Tracks[0].Timeline[0].Length = 9600;
    song.Tracks[0].Timeline[1].Tick = original.Tick;
    song.Tracks[0].Timeline[1].Length = 9600;
    song.Tracks[1].Name = L"An unrelated edit";
    std::swap(song.Tracks[0].Timeline[0], song.Tracks[0].Timeline[1]);

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(RevertPlacementLengthPreview(song, Open, ref, original.Length, 9600)));
    auto const at = ResolvePlacement(song, Open, ref).Where;
    VERIFY_ARE_EQUAL(original.Length, FindTrack(song, at.TrackId)->Timeline[at.Index].Length);
    VERIFY_ARE_EQUAL(int64_t{ 9600 }, song.Tracks[0].Timeline[0].Length);
    VERIFY_ARE_EQUAL(std::wstring{ L"An unrelated edit" }, song.Tracks[1].Name);

    EditPreconditions const resize{ .Document = Open, .Version = 1, .Placements = { ref }, .ExpectedTrackId = at.TrackId };
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::None), static_cast<int>(CheckPreconditions(song, Open, 1, resize)));
    song.Tracks[1].Name = L"Another edit during the dialog";
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(CheckPreconditions(song, Open, 2, resize)));
    VERIFY_ARE_EQUAL(original.Length, FindTrack(song, at.TrackId)->Timeline[at.Index].Length);
    VERIFY_ARE_EQUAL(std::wstring{ L"Another edit during the dialog" }, song.Tracks[1].Name);
}

void AppCommandTests::ResizePreviewNeverOverwritesAnotherLengthOrSong()
{
    PlacementIdSource ids{};
    auto song = Song(ids);
    auto const original = song.Tracks[0].Timeline[0];
    PlacementRef const ref{ Open, original.RuntimeId };
    song.Tracks[0].Timeline[0].Length = 4800;

    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(RevertPlacementLengthPreview(song, Open, ref, original.Length, 9600)));
    VERIFY_ARE_EQUAL(int64_t{ 4800 }, song.Tracks[0].Timeline[0].Length);
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(RevertPlacementLengthPreview(song, Open + 1, ref, original.Length, 4800)));
    VERIFY_ARE_EQUAL(int64_t{ 4800 }, song.Tracks[0].Timeline[0].Length);
}
