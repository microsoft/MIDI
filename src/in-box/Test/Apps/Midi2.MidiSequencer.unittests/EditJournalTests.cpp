// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "EditJournalTests.h"

#include "EditJournal.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    double Bpm(Sequence const& sequence)
    {
        return sequence.Tempo.empty() ? 0.0 : sequence.Tempo.front().BeatsPerMinute;
    }

    std::vector<std::unique_ptr<SequenceChange>> TempoTo(Sequence const& sequence, double bpm, size_t cost = 64)
    {
        std::vector<std::unique_ptr<SequenceChange>> changes{};
        changes.push_back(std::make_unique<SnapshotChange<std::vector<TempoPoint>>>(
            [](Sequence& target) { return &target.Tempo; },
            sequence.Tempo,
            std::vector<TempoPoint>{ TempoPoint{ 0, bpm, false } },
            cost));
        return changes;
    }

    UndoStepHandle SetTempo(UndoStack& undo, Sequence& sequence, double bpm, wchar_t const* name, size_t cost = 64)
    {
        return undo.ApplyAndCommit(sequence, name, TempoTo(sequence, bpm, cost));
    }

    Sequence Song()
    {
        Sequence sequence{};
        sequence.Tempo.push_back(TempoPoint{ 0, 120.0, false });
        return sequence;
    }

    // Settings as they would be kept by the app, changed only when they hold what's expected.
    class FakeSettings final : public SettingsJournalTarget
    {
    public:
        std::map<std::wstring, std::wstring, std::less<>> Values{};
        bool Fail{ false };
        size_t Calls{ 0 };

        SettingApplyResult ApplyIfUnchanged(std::wstring_view key, std::wstring_view expected, std::wstring_view value) override
        {
            ++Calls;

            if (Fail)
            {
                return SettingApplyResult::Failed;
            }

            auto found = Values.find(key);

            if (found == Values.end())
            {
                return SettingApplyResult::Gone;
            }

            if (found->second != expected)
            {
                return SettingApplyResult::Changed;
            }

            found->second = value;
            return SettingApplyResult::Done;
        }
    };

    SettingsEdit Theme(wchar_t const* before, wchar_t const* after)
    {
        return SettingsEdit{ L"theme", L"Theme", before, after };
    }

    // Settings whose apply can commit a song step, as turning off a group that's playing stops
    // playback and keeps a recording's take.
    class CommittingSettings final : public SettingsJournalTarget
    {
    public:
        CommittingSettings(UndoStack& undo, Sequence& song) : m_undo(undo), m_song(song)
        {
        }

        std::map<std::wstring, std::wstring, std::less<>> Values{};

        // The next apply commits a tempo change with this name, then forgets it.
        wchar_t const* CommitName{ nullptr };
        double CommitTempo{ 0.0 };

        SettingApplyResult ApplyIfUnchanged(std::wstring_view key, std::wstring_view expected, std::wstring_view value) override
        {
            auto found = Values.find(key);

            if (found == Values.end())
            {
                return SettingApplyResult::Gone;
            }

            if (found->second != expected)
            {
                return SettingApplyResult::Changed;
            }

            if (auto const name = std::exchange(CommitName, nullptr); name != nullptr)
            {
                SetTempo(m_undo, m_song, CommitTempo, name);
            }

            found->second = value;
            return SettingApplyResult::Done;
        }

    private:
        UndoStack& m_undo;
        Sequence& m_song;
    };
}

void EditJournalTests::StepHandlesGoUpAndAreNeverUsedAgain()
{
    auto song = Song();
    UndoStack undo{};

    auto const first = SetTempo(undo, song, 100.0, L"one");
    auto const second = SetTempo(undo, song, 110.0, L"two");

    VERIFY_ARE_NOT_EQUAL(NoUndoStep, first);
    VERIFY_IS_TRUE(second > first);
    VERIFY_ARE_EQUAL(second, undo.UndoHandle());

    VERIFY_IS_TRUE(undo.Undo(song));
    VERIFY_ARE_EQUAL(first, undo.UndoHandle());
    VERIFY_ARE_EQUAL(second, undo.RedoHandle());
    VERIFY_IS_TRUE(undo.Holds(first));
    VERIFY_IS_TRUE(undo.Holds(second));

    // After a clear, an old handle never names a new step.
    undo.Clear();
    VERIFY_IS_FALSE(undo.Holds(first));
    VERIFY_IS_FALSE(undo.Holds(second));

    auto const third = SetTempo(undo, song, 90.0, L"three");
    VERIFY_IS_TRUE(third > second);

    // Nothing to record gives no handle.
    VERIFY_ARE_EQUAL(NoUndoStep, undo.Commit(L"empty", {}));
}

void EditJournalTests::ARefusedCommitRecordsNothing()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    SetTempo(undo, song, 100.0, L"one");
    VERIFY_IS_TRUE(journal.Undo(song, nullptr).Result.IsDone());
    VERIFY_IS_TRUE(undo.CanRedo());

    // The check puts the song back and says no.
    undo.SetCommitCheck([&song](std::vector<std::unique_ptr<SequenceChange>> const& changes)
    {
        for (auto change = changes.rbegin(); change != changes.rend(); ++change)
        {
            (*change)->Revert(song);
        }

        return false;
    });

    VERIFY_ARE_EQUAL(NoUndoStep, SetTempo(undo, song, 140.0, L"refused"));
    VERIFY_ARE_EQUAL(120.0, Bpm(song));

    // The previous history, redo included, is as it was.
    VERIFY_IS_FALSE(undo.CanUndo());
    VERIFY_IS_TRUE(undo.CanRedo());
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.UndoEntryCount());
}

void EditJournalTests::SongStepsAreUndoneThroughTheStack()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    SetTempo(undo, song, 100.0, L"one");
    SetTempo(undo, song, 110.0, L"two");

    VERIFY_ARE_EQUAL(size_t{ 2 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, journal.UndoName());

    auto const step = journal.Undo(song, nullptr);
    VERIFY_IS_TRUE(step.Result.IsDone());
    VERIFY_IS_TRUE(step.ChangedSong());
    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, step.Result.StepName);
    VERIFY_ARE_EQUAL(100.0, Bpm(song));
    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, journal.RedoName());

    VERIFY_IS_TRUE(journal.Redo(song, nullptr).ChangedSong());
    VERIFY_ARE_EQUAL(110.0, Bpm(song));
    VERIFY_IS_FALSE(journal.CanRedo());
}

void EditJournalTests::SongAndSettingsEntriesShareOneOrder()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeSettings settings{};
    settings.Values[L"theme"] = L"dark";

    SetTempo(undo, song, 100.0, L"one");
    journal.RecordSetting(Theme(L"light", L"dark"));
    SetTempo(undo, song, 110.0, L"two");

    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(100.0, Bpm(song));

    // The setting is next. It doesn't change the song, so the song isn't marked changed.
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.UndoName());
    auto const setting = journal.Undo(song, &settings);
    VERIFY_IS_TRUE(setting.Result.IsDone());
    VERIFY_IS_FALSE(setting.ChangedSong());
    VERIFY_ARE_EQUAL(static_cast<int>(JournalEntryKind::Settings), static_cast<int>(setting.Kind));
    VERIFY_ARE_EQUAL(std::wstring{ L"light" }, settings.Values[L"theme"]);
    VERIFY_ARE_EQUAL(100.0, Bpm(song));

    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(120.0, Bpm(song));

    // And forward again in the same order.
    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, journal.Redo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.Redo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"dark" }, settings.Values[L"theme"]);
    VERIFY_ARE_EQUAL(std::wstring{ L"two" }, journal.Redo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(110.0, Bpm(song));
}

void EditJournalTests::ANewSettingClearsSongRedo()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    SetTempo(undo, song, 100.0, L"one");
    journal.Undo(song, nullptr);
    VERIFY_IS_TRUE(undo.CanRedo());

    journal.RecordSetting(Theme(L"light", L"dark"));

    VERIFY_IS_FALSE(journal.CanRedo());
    VERIFY_IS_FALSE(undo.CanRedo());
}

void EditJournalTests::ANewSongStepClearsSettingsRedo()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeSettings settings{};
    settings.Values[L"theme"] = L"dark";

    journal.RecordSetting(Theme(L"light", L"dark"));
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_IS_TRUE(journal.CanRedo());

    SetTempo(undo, song, 100.0, L"one");

    VERIFY_IS_FALSE(journal.CanRedo());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
}

void EditJournalTests::ASettingChangedElsewhereIsStaleAndRemoved()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeSettings settings{};

    SetTempo(undo, song, 100.0, L"one");
    journal.RecordSetting(Theme(L"light", L"dark"));

    // Another window chose a different theme since.
    settings.Values[L"theme"] = L"blue";

    auto const step = journal.Undo(song, &settings);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(step.Result.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::SettingChanged), static_cast<int>(step.Result.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"blue" }, settings.Values[L"theme"]);
    VERIFY_IS_FALSE(step.ChangedSong());

    // The entry is gone, from both sides; the song step before it is next.
    VERIFY_IS_FALSE(journal.CanRedo());
    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, journal.UndoName());

    // A setting that doesn't exist any more is treated the same way.
    journal.RecordSetting(SettingsEdit{ L"gone", L"Gone", L"a", L"b" });
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::SettingChanged), static_cast<int>(journal.Undo(song, &settings).Result.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, journal.UndoName());
}

void EditJournalTests::AFailedSettingKeepsItsEntry()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeSettings settings{};
    settings.Values[L"theme"] = L"dark";
    settings.Fail = true;

    journal.RecordSetting(Theme(L"light", L"dark"));

    auto const step = journal.Undo(song, &settings);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(step.Result.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.UndoName());

    // With no way to change settings, it fails the same way and keeps the entry.
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), static_cast<int>(journal.Undo(song, nullptr).Result.Status));
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());

    settings.Fail = false;
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"light" }, settings.Values[L"theme"]);
}

void EditJournalTests::StepsTheStackForgetsLeaveTheJournal()
{
    auto song = Song();

    // Room for about two steps.
    UndoStack undo{ 200 };
    EditJournal journal{ undo };

    auto const first = SetTempo(undo, song, 100.0, L"one", 100);
    journal.RecordSetting(Theme(L"light", L"dark"));
    SetTempo(undo, song, 110.0, L"two", 100);
    SetTempo(undo, song, 130.0, L"three", 100);

    VERIFY_IS_FALSE(undo.Holds(first));
    VERIFY_ARE_EQUAL(size_t{ 2 }, undo.UndoCount());

    // The forgotten step's entry is gone; the setting is kept.
    VERIFY_ARE_EQUAL(size_t{ 3 }, journal.UndoEntryCount());
    VERIFY_IS_TRUE(journal.Undo(song, nullptr).Result.IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, nullptr).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.UndoName());
}

void EditJournalTests::WaitingEditsAreUndoneFirst()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    SetTempo(undo, song, 100.0, L"one");

    // A controller moved the tempo while the music played, and isn't on the history yet.
    bool waiting{ true };
    song.Tempo.front().BeatsPerMinute = 105.0;

    undo.SetBeforeEdit([&]()
    {
        if (waiting)
        {
            waiting = false;

            std::vector<std::unique_ptr<SequenceChange>> changes{};
            changes.push_back(std::make_unique<SnapshotChange<std::vector<TempoPoint>>>(
                [](Sequence& target) { return &target.Tempo; },
                std::vector<TempoPoint>{ TempoPoint{ 0, 100.0, false } },
                song.Tempo,
                64));
            undo.Commit(L"Controller moves", std::move(changes));
        }
    });

    auto const step = journal.Undo(song, nullptr);
    VERIFY_ARE_EQUAL(std::wstring{ L"Controller moves" }, step.Result.StepName);
    VERIFY_ARE_EQUAL(100.0, Bpm(song));
    VERIFY_ARE_EQUAL(std::wstring{ L"one" }, journal.UndoName());
}

void EditJournalTests::ASongSwitchKeepsSettingsEntries()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    SetTempo(undo, song, 100.0, L"one");
    journal.RecordSetting(Theme(L"light", L"dark"));
    SetTempo(undo, song, 110.0, L"two");

    journal.ForgetSong();

    VERIFY_IS_FALSE(undo.CanUndo());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.UndoName());
}

void EditJournalTests::NothingToUndoIsNotAvailable()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };

    auto const undone = journal.Undo(song, nullptr);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(undone.Result.Status));
    VERIFY_IS_FALSE(undone.HadEntry);
    VERIFY_IS_FALSE(undone.ChangedSong());

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(journal.Redo(song, nullptr).Result.Status));
    VERIFY_IS_TRUE(journal.UndoName().empty());
}

void EditJournalTests::PendingEditsEnableUndoAndDisableRedo()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeSettings settings{};
    settings.Values[L"theme"] = L"dark";

    // Nothing kept and nothing waiting.
    auto enablement = journal.HistoryEnablement(true, false);
    VERIFY_IS_FALSE(enablement.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"UndoNothing" }, enablement.ReasonKey);
    enablement = journal.HistoryEnablement(false, false);
    VERIFY_IS_FALSE(enablement.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"RedoNothing" }, enablement.ReasonKey);

    // A page change still waiting becomes a step of its own, so Undo has something to take back.
    VERIFY_IS_TRUE(journal.HistoryEnablement(true, true).Enabled);
    VERIFY_IS_FALSE(journal.HistoryEnablement(false, true).Enabled);

    // With a step to redo, Redo waits until nothing is pending, because keeping it starts a new
    // future.
    journal.RecordSetting(Theme(L"light", L"dark"));
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_IS_FALSE(journal.CanUndo());

    VERIFY_IS_TRUE(journal.HistoryEnablement(false, false).Enabled);
    enablement = journal.HistoryEnablement(false, true);
    VERIFY_IS_FALSE(enablement.Enabled);
    VERIFY_ARE_EQUAL(std::wstring{ L"RedoNothing" }, enablement.ReasonKey);
    VERIFY_IS_FALSE(journal.HistoryEnablement(true, false).Enabled);
    VERIFY_IS_TRUE(journal.HistoryEnablement(true, true).Enabled);

    // Asking changes nothing.
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.RedoEntryCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"light" }, settings.Values[L"theme"]);
}

void EditJournalTests::UndoingASettingThatCommitsASongStepKeepsTheirOrder()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    CommittingSettings settings{ undo, song };
    settings.Values[L"studio"] = L"b";

    SetTempo(undo, song, 100.0, L"base");
    journal.RecordSetting(SettingsEdit{ L"studio", L"Studio setup", L"a", L"b" });
    SetTempo(undo, song, 110.0, L"later");
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"later" }, journal.RedoName());

    // Undoing the setting stops playback, which keeps a take, while the setting goes back.
    settings.CommitName = L"take";
    settings.CommitTempo = 90.0;
    auto const undone = journal.Undo(song, &settings);
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_ARE_EQUAL(static_cast<int>(JournalEntryKind::Settings), static_cast<int>(undone.Kind));
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, settings.Values[L"studio"]);
    VERIFY_ARE_EQUAL(90.0, Bpm(song));

    // In the order it happened: done is [base, take] and redo is [Studio setup]. The take
    // started a new future, so "later" can't be redone any more.
    VERIFY_ARE_EQUAL(std::wstring{ L"take" }, journal.UndoName());
    VERIFY_ARE_EQUAL(size_t{ 2 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"Studio setup" }, journal.RedoName());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.RedoEntryCount());
    VERIFY_IS_FALSE(undo.CanRedo());

    // The setting can still be redone, and the take is undone after it.
    VERIFY_ARE_EQUAL(std::wstring{ L"Studio setup" }, journal.Redo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, settings.Values[L"studio"]);
    VERIFY_ARE_EQUAL(std::wstring{ L"Studio setup" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"take" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(100.0, Bpm(song));
}

void EditJournalTests::RedoingASettingThatCommitsASongStepKeepsTheirOrder()
{
    auto song = Song();
    UndoStack undo{};
    EditJournal journal{ undo };
    CommittingSettings settings{ undo, song };
    settings.Values[L"theme"] = L"dark";
    settings.Values[L"studio"] = L"b";

    journal.RecordSetting(Theme(L"light", L"dark"));
    journal.RecordSetting(SettingsEdit{ L"studio", L"Studio setup", L"a", L"b" });
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &settings).Result.IsDone());
    VERIFY_ARE_EQUAL(size_t{ 2 }, journal.RedoEntryCount());
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.RedoName());

    // Redoing the setting commits a take first, then the setting is applied.
    settings.CommitName = L"take";
    settings.CommitTempo = 90.0;
    auto const redone = journal.Redo(song, &settings);
    VERIFY_IS_TRUE(redone.Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"dark" }, settings.Values[L"theme"]);
    VERIFY_ARE_EQUAL(90.0, Bpm(song));

    // Done is [take, Theme]. The take cleared the rest of redo, so Studio setup stays undone.
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.UndoName());
    VERIFY_ARE_EQUAL(size_t{ 2 }, journal.UndoEntryCount());
    VERIFY_IS_FALSE(journal.CanRedo());
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, settings.Values[L"studio"]);

    // Undo goes back the same way: the setting, then the take.
    VERIFY_ARE_EQUAL(std::wstring{ L"Theme" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"light" }, settings.Values[L"theme"]);
    VERIFY_ARE_EQUAL(std::wstring{ L"take" }, journal.Undo(song, &settings).Result.StepName);
    VERIFY_ARE_EQUAL(120.0, Bpm(song));
}
