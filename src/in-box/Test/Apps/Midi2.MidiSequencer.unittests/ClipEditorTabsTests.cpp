// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <WexTestClass.h>

#include "ClipEditorTabs.h"
#include "AppEditCommand.h"

using namespace midisequencer;

namespace
{
    Sequence Song()
    {
        Sequence song{};
        Clip notes{};
        notes.Id = L"notes";
        Clip pattern{};
        pattern.Id = L"pattern";
        song.Clips = { notes, pattern };
        Track a{};
        a.Id = L"a";
        a.Timeline = { { L"notes", 0, 0, 1 }, { L"notes", 240, 0, 2 } };
        Track b{};
        b.Id = L"b";
        song.Tracks = { a, b };
        return song;
    }
}

class ClipEditorTabsTests : public WEX::TestClass<ClipEditorTabsTests>
{
public:
    BEGIN_TEST_CLASS(ClipEditorTabsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(LinkedPlacementFollowsItsOwnMoveAndNeverFallsBackAfterDelete);
    TEST_METHOD(OpeningOrRetargetingAnotherTabDoesNotReplaceItsNeighborsState);
    TEST_METHOD(ReplacingTheSongInvalidatesTabsEvenWhenIdsRepeat);
    TEST_METHOD(OnlySurvivingSelectedNotesAreRestored);
    TEST_METHOD(PendingEditsCannotFollowFocusOrAReopenedTab);
    TEST_METHOD(QueuedControlEditsCanFollowEachOtherButNotAnOutsideEdit);
    TEST_METHOD(NotePickerFollowsOnlyItsOwnEditsToTheOriginalTab);
    TEST_METHOD(PhysicalTargetsStayIndependentUntilTheirOwnOccurrenceChanges);
    TEST_METHOD(FinishingOnePaneDrainsOnlyItsEditsAndRetirementDropsLateWork);
    TEST_METHOD(ClipboardWorkCannotResumeOnAReplacementRootForTheSameTab);
};

void ClipEditorTabsTests::LinkedPlacementFollowsItsOwnMoveAndNeverFallsBackAfterDelete()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    auto const tab = tabs.Find(10, L"notes");
    VERIFY_IS_NOT_NULL(tab);
    VERIFY_IS_NOT_NULL(tab->PlaybackPlacement(song));
    VERIFY_ARE_EQUAL(int64_t{ 240 }, tab->PlaybackPlacement(song)->Tick);

    song.Tracks[1].Timeline.push_back(song.Tracks[0].Timeline.back());
    song.Tracks[0].Timeline.pop_back();
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).LostPlacement.empty());
    VERIFY_IS_TRUE(tab->Context.TrackId == L"b");
    VERIFY_ARE_EQUAL(PlacementId{ 2 }, tab->PlaybackPlacement(song)->RuntimeId);

    song.Tracks[1].Timeline[0] = { L"notes", 240, 0, 3 };
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    auto const changed = tabs.Reconcile(10, song);
    VERIFY_IS_TRUE(changed.LostPlacement == std::vector<std::wstring>{ L"notes" });
    VERIFY_IS_TRUE(tab->PlaybackContextLost);
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).LostPlacement.empty());
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b" }) == StaleReason::None);
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b", 3 }) == StaleReason::None);
    VERIFY_IS_FALSE(tab->PlaybackContextLost);
    VERIFY_ARE_EQUAL(PlacementId{ 3 }, tab->PlaybackPlacement(song)->RuntimeId);
}

void ClipEditorTabsTests::OpeningOrRetargetingAnotherTabDoesNotReplaceItsNeighborsState()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a" }) == StaleReason::None);
    auto notes = tabs.Find(10, L"notes");
    VERIFY_IS_NOT_NULL(notes);
    VERIFY_ARE_EQUAL(PlacementId{ 1 }, notes->Context.Placement);
    notes->View.NotesTool = RollTool::Strum;
    notes->View.Span = RollSpan{ 120, 0.5 };
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"b" }) == StaleReason::None);
    VERIFY_IS_NULL(tabs.Find(10, L"pattern")->PlaybackPlacement(song));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"b", 2 }) == StaleReason::TrackChanged);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"a", 1 }) == StaleReason::ObjectGone);
    VERIFY_ARE_EQUAL(PlacementId{ 1 }, notes->Context.Placement);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(notes->View.NotesTool == RollTool::Strum);
    VERIFY_ARE_EQUAL(120.0, notes->View.Span->ScrollTick);
    song.Clips.pop_back();
    VERIFY_IS_TRUE(tabs.Reconcile(10, song).Closed == std::vector<std::wstring>{ L"pattern" });
    VERIFY_IS_NOT_NULL(tabs.Find(10, L"notes"));
    VERIFY_IS_NULL(tabs.Find(10, L"pattern"));
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_ARE_EQUAL(size_t{ 2 }, song.Tracks[0].Timeline.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, song.Clips.size());
}

void ClipEditorTabsTests::ReplacingTheSongInvalidatesTabsEvenWhenIdsRepeat()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    tabs.Find(10, L"notes")->View.Notes = { Note{} };
    tabs.Reset(11);
    VERIFY_IS_NULL(tabs.Find(10, L"notes"));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::DocumentChanged);
    VERIFY_IS_TRUE(tabs.Open(song, { 11, L"notes", L"b" }) == StaleReason::None);
    VERIFY_IS_FALSE(tabs.Close(10, L"notes"));
    VERIFY_IS_NULL(tabs.Find(10, L"notes"));
    auto tab = tabs.Find(11, L"notes");
    VERIFY_IS_NOT_NULL(tab);
    VERIFY_IS_TRUE(tab->View.Notes.empty());
    VERIFY_IS_NULL(tab->PlaybackPlacement(song));
}

void ClipEditorTabsTests::OnlySurvivingSelectedNotesAreRestored()
{
    Note a{};
    a.Velocity = 100;
    Note b = a;
    b.StrumOffset = 1;
    Note c = a;
    c.Channel = 1;
    std::vector<Note> selected{ a, b, a };
    KeepExistingEditorNotes(selected, { c, a });
    VERIFY_IS_TRUE(selected == std::vector<Note>{ a });
}

void ClipEditorTabsTests::PendingEditsCannotFollowFocusOrAReopenedTab()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const target = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"pattern") == StaleReason::ObjectGone);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    VERIFY_IS_TRUE(tabs.Check(target, 10, L"notes") == StaleReason::ObjectGone);
    tabs.Reset(11);
    VERIFY_IS_TRUE(tabs.Check(target, 11, L"notes") == StaleReason::DocumentChanged);
}

void ClipEditorTabsTests::QueuedControlEditsCanFollowEachOtherButNotAnOutsideEdit()
{
    ClipEditorEditBatch batch{};
    VERIFY_IS_TRUE(batch.CanApply(10, 10));
    batch = { 10, 11 };
    VERIFY_IS_TRUE(batch.CanApply(10, 11));
    VERIFY_IS_FALSE(batch.CanApply(10, 12));
    VERIFY_IS_TRUE(batch.CanApply(12, 12));
}

void ClipEditorTabsTests::PhysicalTargetsStayIndependentUntilTheirOwnOccurrenceChanges()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const first = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"pattern", L"b" }) == StaleReason::None);
    auto const other = tabs.Capture(10, L"pattern");
    VERIFY_IS_NOT_NULL(tabs.FindTarget(first));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));

    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_NOT_NULL(tabs.FindInstance(first));
    VERIFY_IS_NULL(tabs.FindTarget(first));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));

    auto const second = tabs.Capture(10, L"notes");
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_IS_TRUE(tabs.Open(song, second.Context) == StaleReason::None);
    VERIFY_IS_NULL(tabs.FindTarget(second));
    VERIFY_IS_NOT_NULL(tabs.FindTarget(other));
    tabs.Reset(11);
    VERIFY_IS_NULL(tabs.FindTarget(other));
}

void ClipEditorTabsTests::FinishingOnePaneDrainsOnlyItsEditsAndRetirementDropsLateWork()
{
    ClipEditorPendingEdits first, other;
    std::wstring seen;
    VERIFY_IS_TRUE(other.Add([&] { seen += L"x"; }));
    VERIFY_IS_TRUE(first.Add([&]
    {
        seen += L"a";
        first.Add([&] { seen += L"b"; });
    }));
    first.Finish();
    VERIFY_IS_TRUE(seen == L"ab");
    other.Retire();
    other.Retire();
    VERIFY_IS_FALSE(other.Add([&] { seen += L"y"; }));
    other.Finish();
    first.Finish();
    VERIFY_IS_TRUE(seen == L"ab");
}

void ClipEditorTabsTests::ClipboardWorkCannotResumeOnAReplacementRootForTheSameTab()
{
    auto song = Song();
    auto root = std::make_shared<int>(0);
    auto edit = std::make_shared<EditCommandContext>();
    edit->EditorTargetIsCurrent = [weak = std::weak_ptr{ root }] { return !weak.expired(); };
    CommandContext command{ .Document = 10, .DocumentVersion = 2,
        .Editor = EditorContext{ 10, L"notes", L"a", 1 }, .Editing = edit };
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, true) == StaleReason::None);
    root = std::make_shared<int>(0);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, true) == StaleReason::ObjectGone);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 3, command, true) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(CheckEditCommandTarget(song, 10, 2, command, false) == StaleReason::None);
}

void ClipEditorTabsTests::NotePickerFollowsOnlyItsOwnEditsToTheOriginalTab()
{
    auto song = Song();
    ClipEditorTabs tabs{};
    tabs.Reset(10);
    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 1 }) == StaleReason::None);
    auto const target = tabs.Capture(10, L"notes");
    ClipEditorInteraction picker{ 20 };
    auto const check = [&](uint64_t version) { return picker.Check(tabs.Check(target, 10, L"notes"), version); };

    VERIFY_IS_TRUE(check(20) == StaleReason::None);
    picker.AfterEdit(true, 21);
    VERIFY_IS_TRUE(check(21) == StaleReason::None);
    picker.AfterEdit(true, 22);
    VERIFY_IS_TRUE(check(22) == StaleReason::None);
    picker.AfterEdit(false, 23);
    VERIFY_IS_TRUE(check(23) == StaleReason::VersionChanged);
    picker.AfterEdit(true, 24);
    VERIFY_IS_TRUE(check(24) == StaleReason::VersionChanged);

    VERIFY_IS_TRUE(tabs.Open(song, { 10, L"notes", L"a", 2 }) == StaleReason::None);
    VERIFY_IS_TRUE(check(22) == StaleReason::VersionChanged);
    VERIFY_IS_TRUE(tabs.Close(10, L"notes"));
    VERIFY_IS_TRUE(check(22) == StaleReason::ObjectGone);
}
