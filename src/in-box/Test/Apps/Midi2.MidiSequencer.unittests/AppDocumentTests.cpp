// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppDocumentTests.h"

#include "AppDocument.h"
#include "SequenceEdits.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr int64_t Bar = TicksPerQuarterNote * 4;

    // Tracks a and b, each with placements of the one clip k.
    Sequence Song()
    {
        Sequence sequence{};

        Clip clip{};
        clip.Id = L"k";
        clip.Name = L"k";
        clip.Length = Bar;
        sequence.Clips.push_back(clip);

        auto const track = [](std::wstring id, std::vector<int64_t> bars)
        {
            Track made{};
            made.Id = id;
            made.Name = id;

            for (auto const at : bars)
            {
                made.Timeline.push_back(Placement{ L"k", at * Bar, 0 });
            }

            return made;
        };

        sequence.Tracks.push_back(track(L"a", { 0, 2 }));
        sequence.Tracks.push_back(track(L"b", { 1 }));
        return sequence;
    }

    Track& TrackA(AppDocument& document)
    {
        return *FindTrack(document.Song, L"a");
    }

    // Adds a placement to track a the way the window does, records it, and returns its handle.
    // With assign false it skips the step that gives the new placement its id.
    UndoStepHandle AddPlacement(AppDocument& document, Placement placement, bool assign)
    {
        auto before = document.Song.Tracks;
        TrackA(document).Timeline.push_back(std::move(placement));

        if (assign)
        {
            document.AssignNewPlacementIds();
        }

        std::vector<std::unique_ptr<SequenceChange>> changes{};
        changes.push_back(MakeTracksChange(std::move(before), document.Song.Tracks));
        return document.Undo.Commit(L"Add", std::move(changes));
    }
}

void AppDocumentTests::AnEditThatLeavesAPlacementWithoutAnIdIsRefused()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);
    auto const before = document.Song.Tracks;

    auto const step = AddPlacement(document, Placement{ L"k", 6 * Bar, 0 }, false);

    VERIFY_ARE_EQUAL(NoUndoStep, step);

    // Put back as it was, ids and all.
    VERIFY_ARE_EQUAL(size_t{ 2 }, TrackA(document).Timeline.size());
    VERIFY_ARE_EQUAL(before[0].Timeline[1].RuntimeId, TrackA(document).Timeline[1].RuntimeId);
    VERIFY_IS_TRUE(CheckPlacementIds(document.Song.Tracks).Passed());
    VERIFY_IS_FALSE(document.Undo.CanUndo());
    VERIFY_IS_FALSE(document.Journal.CanUndo());

    // Reported once.
    auto const refusal = document.TakeRefusal();
    VERIFY_IS_TRUE(refusal.has_value());
    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Missing), static_cast<int>(refusal->Problem));
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, refusal->TrackId);
    VERIFY_IS_FALSE(document.TakeRefusal().has_value());
}

void AppDocumentTests::AnEditThatRepeatsAnIdIsRefused()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);

    // A copy that kept the id of the placement it came from. Ids are never renumbered to let it
    // through.
    auto copy = TrackA(document).Timeline[0];
    copy.Tick = 6 * Bar;
    auto const id = copy.RuntimeId;

    VERIFY_ARE_EQUAL(NoUndoStep, AddPlacement(document, copy, true));
    VERIFY_ARE_EQUAL(size_t{ 2 }, TrackA(document).Timeline.size());
    VERIFY_ARE_EQUAL(id, TrackA(document).Timeline[0].RuntimeId);

    auto const refusal = document.TakeRefusal();
    VERIFY_IS_TRUE(refusal.has_value());
    VERIFY_ARE_EQUAL(static_cast<int>(PlacementIdProblem::Duplicate), static_cast<int>(refusal->Problem));
    VERIFY_ARE_EQUAL(id, refusal->Id);
}

void AppDocumentTests::ARefusedEditKeepsTheHistoryItHad()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);

    auto const first = AddPlacement(document, Placement{ L"k", 4 * Bar, 0 }, true);
    VERIFY_ARE_NOT_EQUAL(NoUndoStep, first);
    auto const songAfterFirst = document.Song.Tracks;

    VERIFY_ARE_EQUAL(NoUndoStep, AddPlacement(document, Placement{ L"k", 6 * Bar, 0 }, false));
    VERIFY_IS_TRUE(document.TakeRefusal().has_value());

    VERIFY_ARE_EQUAL(songAfterFirst[0].Timeline.size(), TrackA(document).Timeline.size());

    for (size_t at = 0; at < songAfterFirst[0].Timeline.size(); ++at)
    {
        VERIFY_IS_TRUE(songAfterFirst[0].Timeline[at] == TrackA(document).Timeline[at]);
        VERIFY_ARE_EQUAL(songAfterFirst[0].Timeline[at].RuntimeId, TrackA(document).Timeline[at].RuntimeId);
    }

    VERIFY_ARE_EQUAL(first, document.Undo.UndoHandle());
    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.UndoEntryCount());

    // The step that was there before is still the one undone.
    auto const undone = document.Journal.Undo(document.Song, nullptr);
    VERIFY_IS_TRUE(undone.ChangedSong());
    VERIFY_ARE_EQUAL(size_t{ 2 }, TrackA(document).Timeline.size());
}

void AppDocumentTests::NewPlacementsKeepTheirIdsThroughUndoAndRedo()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);

    VERIFY_ARE_NOT_EQUAL(NoUndoStep, AddPlacement(document, Placement{ L"k", 6 * Bar, 0 }, true));
    VERIFY_IS_FALSE(document.TakeRefusal().has_value());

    auto const id = TrackA(document).Timeline[2].RuntimeId;
    VERIFY_ARE_NOT_EQUAL(NoPlacementId, id);

    VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).ChangedSong());
    VERIFY_IS_FALSE(FindPlacementById(document.Song.Tracks, id).has_value());

    VERIFY_IS_TRUE(document.Journal.Redo(document.Song, nullptr).ChangedSong());
    auto const found = FindPlacementById(document.Song.Tracks, id);
    VERIFY_IS_TRUE(found.has_value());
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, found->TrackId);
    VERIFY_ARE_EQUAL(size_t{ 2 }, found->Index);
}

void AppDocumentTests::ARefusedEditLeavesBothPendingHooksAndRedoUntouched()
{
    AppDocument document{};
    document.Replace(Song(), {}, false);
    document.Journal.RecordSetting(SettingsEdit{ L"theme", L"Theme", L"Dark", L"Light" });
    auto const step = AddPlacement(document, Placement{ L"k", 4 * Bar, 0 }, true);
    VERIFY_IS_TRUE(document.Journal.Undo(document.Song, nullptr).ChangedSong());
    auto const cost = document.Undo.TotalCost();

    size_t liveCalls{ 0 };
    size_t mixerCalls{ 0 };
    document.Undo.SetBeforeEdit([&]() { ++liveCalls; });
    auto const keepMixer = [&]() { ++mixerCalls; };
    auto before = document.Song.Tracks;
    TrackA(document).Timeline.push_back(TrackA(document).Timeline.front());
    ChangeList changes{};
    changes.push_back(MakeTracksChange(std::move(before), document.Song.Tracks));

    VERIFY_ARE_EQUAL(NoUndoStep, document.Undo.Commit(L"Refused", std::move(changes), keepMixer));
    VERIFY_IS_TRUE(document.TakeRefusal().has_value());
    VERIFY_ARE_EQUAL(size_t{ 0 }, liveCalls);
    VERIFY_ARE_EQUAL(size_t{ 0 }, mixerCalls);
    VERIFY_ARE_EQUAL(step, document.Undo.RedoHandle());
    VERIFY_ARE_EQUAL(cost, document.Undo.TotalCost());
    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.UndoEntryCount());
    VERIFY_IS_TRUE(document.Journal.CanRedo());

    // An unchanged, valid track snapshot still records normally and flushes both waiting hooks.
    ChangeList accepted{};
    accepted.push_back(MakeTracksChange(document.Song.Tracks, document.Song.Tracks));
    VERIFY_ARE_NOT_EQUAL(NoUndoStep, document.Undo.Commit(L"Accepted", std::move(accepted), keepMixer));
    VERIFY_ARE_EQUAL(size_t{ 1 }, liveCalls);
    VERIFY_ARE_EQUAL(size_t{ 1 }, mixerCalls);
    VERIFY_IS_FALSE(document.Journal.CanRedo());
}

void AppDocumentTests::AnEditThatAddsNoPlacementsChangesNoIds()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);
    auto const ids = document.Song.Tracks;

    VERIFY_ARE_EQUAL(size_t{ 0 }, document.AssignNewPlacementIds());

    for (size_t track = 0; track < ids.size(); ++track)
    {
        for (size_t at = 0; at < ids[track].Timeline.size(); ++at)
        {
            VERIFY_ARE_EQUAL(ids[track].Timeline[at].RuntimeId, document.Song.Tracks[track].Timeline[at].RuntimeId);
        }
    }
}

void AppDocumentTests::ARefusalReportsFailedWithItsReason()
{
    PlacementIdCheck missing{ PlacementIdProblem::Missing, L"a", NoPlacementId };
    auto const result = AppDocument::RefusalResult(missing);

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(result.Status));
    VERIFY_ARE_EQUAL(std::wstring{ PlacementIdsFailedMessageKey }, result.MessageKey);
    VERIFY_IS_TRUE(result.Detail.find(L"'a'") != std::wstring::npos);

    PlacementIdCheck repeated{ PlacementIdProblem::Duplicate, L"b", 7 };
    auto const twice = AppDocument::RefusalResult(repeated);

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(twice.Status));
    VERIFY_IS_TRUE(twice.Detail.find(L"7") != std::wstring::npos);
    VERIFY_IS_TRUE(twice.Detail.find(L"'b'") != std::wstring::npos);
}

void AppDocumentTests::ReplaceGivesANewDocumentWithIds()
{
    AppDocument document{};
    VERIFY_ARE_EQUAL(NoDocument, document.Id());

    document.Replace(Song(), L"first.midiseq", false);
    auto const first = document.Id();
    auto const version = document.Version;

    VERIFY_ARE_NOT_EQUAL(NoDocument, first);
    VERIFY_IS_TRUE(CheckPlacementIds(document.Song.Tracks).Passed());

    document.Dirty = true;
    document.SavedAt = std::chrono::system_clock::now();
    document.Autosaved = true;
    VERIFY_ARE_NOT_EQUAL(NoUndoStep, AddPlacement(document, Placement{ L"k", 6 * Bar, 0 }, true));

    document.Replace(Song(), L"second.midiseq", true);

    VERIFY_ARE_NOT_EQUAL(first, document.Id());
    VERIFY_IS_TRUE(document.Version > version);
    VERIFY_IS_TRUE(CheckPlacementIds(document.Song.Tracks).Passed());
    VERIFY_ARE_EQUAL(std::wstring{ L"second.midiseq" }, document.Path);
    VERIFY_IS_FALSE(document.Dirty);
    VERIFY_IS_TRUE(document.ReadOnly);
    VERIFY_IS_FALSE(document.SavedAt.has_value());
    VERIFY_IS_FALSE(document.Autosaved);
    VERIFY_IS_FALSE(document.Undo.CanUndo());
    VERIFY_IS_FALSE(document.TakeRefusal().has_value());
}

void AppDocumentTests::ReplaceKeepsSettingsEntriesOnly()
{
    AppDocument document{};
    document.Replace(Song(), {}, false);

    document.Journal.RecordSetting(SettingsEdit{ L"theme", L"Theme", L"Dark", L"Light" });
    VERIFY_ARE_NOT_EQUAL(NoUndoStep, AddPlacement(document, Placement{ L"k", 6 * Bar, 0 }, true));
    VERIFY_ARE_EQUAL(size_t{ 2 }, document.Journal.UndoEntryCount());

    document.Replace(Song(), {}, false);

    VERIFY_ARE_EQUAL(size_t{ 1 }, document.Journal.UndoEntryCount());
    VERIFY_IS_TRUE(document.Journal.CanUndo());
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, document.Journal.UndoName());
}

void AppDocumentTests::SaveAsksForANameWhenItHasTo()
{
    AppDocument document{};
    document.Replace(Song(), {}, false);

    // Never saved.
    VERIFY_IS_TRUE(document.SaveAsksForName(false));

    document.Replace(Song(), L"song.midiseq", false);
    VERIFY_IS_FALSE(document.SaveAsksForName(false));

    // Save As.
    VERIFY_IS_TRUE(document.SaveAsksForName(true));

    // From a newer version: Save still works, and asks where to write.
    document.Replace(Song(), L"song.midiseq", true);
    VERIFY_IS_TRUE(document.SaveAsksForName(false));
}

void AppDocumentTests::ASongFromANewerVersionNeverSavesByItself()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);

    // Nothing to save yet.
    VERIFY_IS_FALSE(document.SavesByItself(false, true));

    document.Dirty = true;
    VERIFY_IS_TRUE(document.SavesByItself(false, true));
    VERIFY_IS_TRUE(document.AutosaveWaits());

    // AutoSave off, or the window closing.
    VERIFY_IS_FALSE(document.SavesByItself(false, false));
    VERIFY_IS_FALSE(document.SavesByItself(true, true));

    document.Replace(Song(), L"song.midiseq", true);
    document.Dirty = true;
    VERIFY_IS_FALSE(document.SavesByItself(false, true));
    VERIFY_IS_FALSE(document.AutosaveWaits());

    // A song never saved waits for a name.
    document.Replace(Song(), {}, false);
    document.Dirty = true;
    VERIFY_IS_FALSE(document.SavesByItself(false, true));
    VERIFY_IS_FALSE(document.AutosaveWaits());
}

void AppDocumentTests::PendingSaveCompletesOnlyForTheWrittenCleanSong()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);
    auto const written = document.Id();

    document.Dirty = true;
    VERIFY_IS_FALSE(document.PendingSaveResult(written, written, true, false, false, false).has_value());
    document.Dirty = false;
    VERIFY_IS_FALSE(document.PendingSaveResult(written, written, false, false, false, false).has_value());
    auto done = document.PendingSaveResult(written, written, true, false, false, false);
    VERIFY_IS_TRUE(done.has_value());
    VERIFY_IS_TRUE(done->IsDone());

    document.Replace(Song(), L"another.midiseq", false);
    auto stale = document.PendingSaveResult(written, written, true, false, false, false);
    VERIFY_IS_TRUE(stale.has_value());
    VERIFY_IS_TRUE(stale->Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(stale->WhyStale == StaleReason::DocumentChanged);
    VERIFY_IS_FALSE(document.PendingSaveResult(document.Id(), written, true, false, false, false).has_value());
}

void AppDocumentTests::PendingSaveAsWaitsForItsOwnWrite()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);
    auto const written = document.Id();

    VERIFY_IS_FALSE(document.PendingSaveResult(written, written, true, true, false, false).has_value());
    document.Dirty = true;
    VERIFY_IS_FALSE(document.PendingSaveResult(written, written, true, true, false, false).has_value());
    VERIFY_IS_FALSE(document.PendingSaveResult(written, written, false, true, false, false).has_value());
}

void AppDocumentTests::ClosingResolvesEveryPendingSave()
{
    AppDocument document{};
    document.Replace(Song(), L"song.midiseq", false);
    auto const written = document.Id();

    auto saved = document.PendingSaveResult(written, written, true, false, false, true);
    VERIFY_IS_TRUE(saved.has_value());
    VERIFY_IS_TRUE(saved->IsDone());

    for (auto const chooseName : { false, true })
    {
        auto closing = document.PendingSaveResult(written, written, true, chooseName, true, false);
        VERIFY_IS_TRUE(closing.has_value());
        VERIFY_IS_TRUE(closing->WhyCanceled == CanceledReason::Closing);
    }

    auto saveAs = document.PendingSaveResult(written, written, true, true, false, true);
    VERIFY_IS_TRUE(saveAs.has_value());
    VERIFY_IS_TRUE(saveAs->WhyCanceled == CanceledReason::Closing);

    document.Dirty = true;
    auto notWritten = document.PendingSaveResult(written, written, true, false, false, true);
    VERIFY_IS_TRUE(notWritten.has_value());
    VERIFY_IS_TRUE(notWritten->WhyCanceled == CanceledReason::Closing);
}
