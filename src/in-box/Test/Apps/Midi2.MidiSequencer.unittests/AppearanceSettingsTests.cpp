// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppearanceSettingsTests.h"
#include "AppearanceSettings.h"

#include <map>
#include <stdexcept>
#include <utility>

using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    struct FakeAppearance
    {
        std::map<AppearanceSetting, std::wstring> Values{
            { AppearanceSetting::Style, L"night-drive" },
            { AppearanceSetting::Theme, L"0" },
            { AppearanceSetting::Backdrop, L"0" },
            { AppearanceSetting::UseCustomBackgroundColor, L"0" },
            { AppearanceSetting::BackgroundColorArgb, L"4280295456" },
        };
        size_t Writes{ 0 };
        size_t Refreshes{ 0 };
        bool FailRefresh{ false };
        bool IgnoreWrites{ false };
        std::function<void()> OnRead{};
        std::function<void()> OnRefresh{};
        std::shared_ptr<AppearanceEditGate> EditGate{ std::make_shared<AppearanceEditGate>() };

        AppearanceSettingsAccess Access()
        {
            return {
                [this](AppearanceSetting setting)
                {
                    if (OnRead)
                    {
                        OnRead();
                    }
                    return Values.at(setting);
                },
                [this](AppearanceSetting setting, std::wstring const& value)
                {
                    ++Writes;
                    if (!IgnoreWrites)
                    {
                        Values.at(setting) = value;
                    }
                },
                [this]()
                {
                    ++Refreshes;
                    if (std::exchange(FailRefresh, false))
                    {
                        throw std::runtime_error("Injected appearance refresh failure.");
                    }
                    if (OnRefresh)
                    {
                        OnRefresh();
                    }
                },
                [](std::wstring_view key) { return std::wstring{ key }; },
                EditGate,
            };
        }
    };
}

void AppearanceSettingsTests::ChangeUndoAndRedoUseOneApplyPath()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_IS_FALSE(undo.CanUndo());
    VERIFY_ARE_EQUAL(size_t{ 1 }, settings.Refreshes);

    auto const undone = journal.Undo(song, &adapter);
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_IS_FALSE(undone.ChangedSong());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.RedoEntryCount());

    auto const redone = journal.Redo(song, &adapter);
    VERIFY_IS_TRUE(redone.Result.IsDone());
    VERIFY_IS_FALSE(redone.ChangedSong());
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.RedoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 3 }, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 3 }, settings.Refreshes);
}

void AppearanceSettingsTests::StaleUndoDoesNotOverwriteAnotherChange()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    settings.Values.at(AppearanceSetting::Theme) = L"1";
    auto const result = journal.Undo(song, &adapter);
    VERIFY_IS_TRUE(result.Result.Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(result.Result.WhyStale == StaleReason::SettingChanged);
    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 1 }, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 1 }, settings.Refreshes);
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_FALSE(journal.CanRedo());
}

void AppearanceSettingsTests::InvalidValuesAndNoOpsLeaveRedoAlone()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"0").IsDone());
    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"3").Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(adapter.Change(L"settings.windowBackdrop", L"-1").Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(adapter.Change(L"settings.useCustomBackgroundColor", L"2").Status == CommandStatus::Failed);
    for (auto const invalid : { L"4294967296", L"00", L"+1", L" 1", L"1x", L"" })
    {
        VERIFY_IS_TRUE(adapter.Change(L"settings.backgroundColorArgb", invalid).Status == CommandStatus::Failed);
    }
    VERIFY_IS_TRUE(adapter.Change(L"settings.style", std::wstring(65, L'a')).Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(adapter.Change(L"settings.windowPlacement", L"0").Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(adapter.ApplyIfUnchanged(L"settings.windowPlacement", L"0", L"1") == SettingApplyResult::Gone);
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_ARE_EQUAL(size_t{ 2 }, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 2 }, settings.Refreshes);
}

void AppearanceSettingsTests::FailedRefreshRestoresOnlyItsSetting()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    settings.FailRefresh = true;
    bool failed{ false };
    try
    {
        (void)adapter.Change(L"settings.windowBackdrop", L"1");
    }
    catch (std::runtime_error const&)
    {
        failed = true;
    }
    VERIFY_IS_TRUE(failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Backdrop));
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
}

void AppearanceSettingsTests::StoredStyleIdsAndAllColorBitsRoundTrip()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    settings.Values.at(AppearanceSetting::Style) = L"removed-style";
    settings.Values.at(AppearanceSetting::BackgroundColorArgb) = L"305419896";
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };

    VERIFY_IS_TRUE(adapter.Change(L"settings.style", L"tactile").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"removed-style" }, settings.Values.at(AppearanceSetting::Style));
    VERIFY_IS_TRUE(adapter.Change(L"settings.backgroundColorArgb", L"4294967295").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"305419896" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"4294967295" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
}

void AppearanceSettingsTests::ColorPreviewsCommitOneOriginalToFinalEntry()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    auto const original = settings.Values.at(AppearanceSetting::BackgroundColorArgb);
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    AppearanceEditToken token{};

    VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
    auto const callbackToken = token;
    VERIFY_ARE_EQUAL(size_t{ 0 }, settings.Writes);
    VERIFY_IS_TRUE(adapter.PreviewColor(callbackToken, 0x00112233u).IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"1122867" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(adapter.PreviewColor(token, 0xFFFFFFFFu).IsDone());
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_FALSE(undo.CanUndo());
    VERIFY_IS_TRUE(adapter.ColorEditActive());

    auto const committed = adapter.CommitColorEdit(callbackToken);
    VERIFY_IS_TRUE(committed.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"AppearanceColorPickerName" }, committed.StepName);
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 2 }, settings.Writes);
    VERIFY_ARE_EQUAL(size_t{ 2 }, settings.Refreshes);
    VERIFY_IS_FALSE(adapter.ColorEditActive());
    auto const undone = journal.Undo(song, &adapter);
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_IS_FALSE(undone.ChangedSong());
    VERIFY_ARE_EQUAL(original, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"4294967295" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
}

void AppearanceSettingsTests::ReturningToOriginalAndCancelPreserveRedo()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    auto const original = settings.Values.at(AppearanceSetting::BackgroundColorArgb);
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());

    AppearanceEditToken returned{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(returned).IsDone());
    VERIFY_IS_TRUE(adapter.PreviewColor(returned, 0u).IsDone());
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_IS_TRUE(adapter.PreviewColor(returned, *AppearanceSettingNumber(original)).IsDone());
    VERIFY_IS_TRUE(adapter.CommitColorEdit(returned).IsDone());
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(journal.CanRedo());

    AppearanceEditToken canceled{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(canceled).IsDone());
    VERIFY_IS_TRUE(adapter.PreviewColor(canceled, 123u).IsDone());
    VERIFY_IS_TRUE(adapter.CancelColorEdit(canceled).IsDone());
    VERIFY_ARE_EQUAL(original, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_IS_FALSE(adapter.ColorEditActive());
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(journal.CanRedo());

    auto const writes = settings.Writes;
    AppearanceEditToken empty{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(empty).IsDone());
    VERIFY_IS_TRUE(adapter.CommitColorEdit(empty).IsDone());
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
}

void AppearanceSettingsTests::StaleColorValuesAndTokensDoNotOverwrite()
{
    enum class Action { Preview, Commit, Cancel };
    for (auto const action : { Action::Preview, Action::Commit, Action::Cancel })
    {
        UndoStack undo{};
        EditJournal journal{ undo };
        FakeAppearance settings{};
        AppearanceSettingsAdapter adapter{ journal, settings.Access() };
        AppearanceEditToken old{};
        VERIFY_IS_TRUE(adapter.BeginColorEdit(old).IsDone());
        VERIFY_IS_TRUE(adapter.PreviewColor(old, 10u).IsDone());
        settings.Values.at(AppearanceSetting::BackgroundColorArgb) = L"77";
        auto const writes = settings.Writes;
        auto const result = action == Action::Preview ? adapter.PreviewColor(old, 20u) :
            action == Action::Commit ? adapter.CommitColorEdit(old) : adapter.CancelColorEdit(old);
        VERIFY_IS_TRUE(result.Status == CommandStatus::Stale);
        VERIFY_IS_TRUE(result.WhyStale == StaleReason::SettingChanged);
        VERIFY_ARE_EQUAL(std::wstring{ L"77" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
        VERIFY_ARE_EQUAL(writes, settings.Writes);
        VERIFY_IS_FALSE(adapter.ColorEditActive());

        AppearanceEditToken current{};
        VERIFY_IS_TRUE(adapter.BeginColorEdit(current).IsDone());
        VERIFY_IS_TRUE(adapter.PreviewColor(current, 88u).IsDone());
        VERIFY_IS_TRUE(adapter.PreviewColor(old, 99u).Status == CommandStatus::Stale);
        VERIFY_IS_TRUE(adapter.CommitColorEdit(old).Status == CommandStatus::Stale);
        VERIFY_IS_TRUE(adapter.CancelColorEdit(old).Status == CommandStatus::Stale);
        VERIFY_IS_TRUE(adapter.ColorEditActive());
        VERIFY_ARE_EQUAL(std::wstring{ L"88" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
        VERIFY_ARE_EQUAL(writes + 1, settings.Writes);
        VERIFY_IS_TRUE(adapter.CancelColorEdit(current).IsDone());
        VERIFY_ARE_EQUAL(std::wstring{ L"77" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
        VERIFY_IS_FALSE(journal.CanUndo());
    }
}

void AppearanceSettingsTests::SharedGateRejectsOverlappingEditsAndReplay()
{
    Sequence song{};
    UndoStack firstUndo{}, secondUndo{};
    EditJournal firstJournal{ firstUndo }, secondJournal{ secondUndo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter first{ firstJournal, settings.Access() };
    AppearanceSettingsAdapter second{ secondJournal, settings.Access() };
    VERIFY_IS_TRUE(second.Change(L"settings.theme", L"2").IsDone());
    AppearanceEditToken token{}, rejected{};
    VERIFY_IS_TRUE(first.BeginColorEdit(token).IsDone());
    VERIFY_IS_TRUE(first.PreviewColor(token, 10u).IsDone());
    auto const writes = settings.Writes;
    VERIFY_IS_TRUE(second.ColorEditActive());
    VERIFY_IS_TRUE(second.BeginColorEdit(rejected).Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(first.Change(L"settings.theme", L"1").Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(second.Change(L"settings.theme", L"1").Status == CommandStatus::NotAvailable);
    VERIFY_IS_TRUE(first.ApplyIfUnchanged(L"settings.theme", L"2", L"1") == SettingApplyResult::Failed);
    VERIFY_IS_TRUE(second.ApplyIfUnchanged(L"settings.theme", L"2", L"1") == SettingApplyResult::Failed);
    VERIFY_IS_TRUE(second.PreviewColor(token, 20u).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(second.CommitColorEdit(token).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(second.CancelColorEdit(token).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(first.ColorEditActive());
    VERIFY_IS_TRUE(secondJournal.Undo(song, &second).Result.Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(size_t{ 1 }, secondJournal.UndoEntryCount());
    VERIFY_IS_FALSE(secondJournal.CanRedo());
    VERIFY_ARE_EQUAL(writes, settings.Writes);

    VERIFY_IS_TRUE(first.CommitColorEdit(token).IsDone());
    VERIFY_IS_FALSE(second.ColorEditActive());
    VERIFY_IS_TRUE(secondJournal.Undo(song, &second).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Theme));
}

void AppearanceSettingsTests::ReentrantAccessCannotMutateThroughAnotherAdapter()
{
    for (bool const gesture : { false, true })
    {
        UndoStack firstUndo{}, secondUndo{};
        EditJournal firstJournal{ firstUndo }, secondJournal{ secondUndo };
        FakeAppearance settings{};
        AppearanceSettingsAdapter first{ firstJournal, settings.Access() };
        AppearanceSettingsAdapter second{ secondJournal, settings.Access() };
        AppearanceEditToken token{};
        if (gesture)
        {
            VERIFY_IS_TRUE(first.BeginColorEdit(token).IsDone());
        }
        CommandResult changed{}, begun{}, canceled{};
        SettingApplyResult replayed{ SettingApplyResult::Done };
        size_t calls{ 0 };
        settings.OnRefresh = [&]()
        {
            ++calls;
            AppearanceEditToken rejected{};
            changed = second.Change(L"settings.windowBackdrop", L"1");
            begun = second.BeginColorEdit(rejected);
            replayed = second.ApplyIfUnchanged(L"settings.windowBackdrop", L"0", L"1");
            if (gesture)
            {
                canceled = first.CancelColorEdit(token);
            }
        };
        VERIFY_IS_TRUE((gesture ? first.PreviewColor(token, 10u) : first.Change(L"settings.theme", L"2")).IsDone());
        VERIFY_ARE_EQUAL(size_t{ 1 }, calls);
        VERIFY_IS_TRUE(changed.Status == (gesture ? CommandStatus::NotAvailable : CommandStatus::Failed));
        VERIFY_IS_TRUE(begun.Status == CommandStatus::NotAvailable);
        VERIFY_IS_TRUE(replayed == SettingApplyResult::Failed);
        VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Backdrop));
        VERIFY_IS_FALSE(secondJournal.CanUndo());
        settings.OnRefresh = {};
        if (gesture)
        {
            VERIFY_IS_TRUE(canceled.Status == CommandStatus::NotAvailable);
            VERIFY_IS_TRUE(first.CancelColorEdit(token).IsDone());
        }
    }
}

void AppearanceSettingsTests::FailedPreviewRestoresOnlyOwnedValues()
{
    for (bool const changedElsewhere : { false, true })
    {
        UndoStack undo{};
        EditJournal journal{ undo };
        FakeAppearance settings{};
        auto const original = settings.Values.at(AppearanceSetting::BackgroundColorArgb);
        AppearanceSettingsAdapter adapter{ journal, settings.Access() };
        AppearanceEditToken token{};
        VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
        VERIFY_IS_TRUE(adapter.PreviewColor(token, 10u).IsDone());
        if (changedElsewhere)
        {
            settings.OnRefresh = [&]()
            {
                settings.Values.at(AppearanceSetting::BackgroundColorArgb) = L"77";
                throw std::runtime_error("Injected refresh failure after an external change.");
            };
        }
        else
        {
            settings.FailRefresh = true;
        }
        bool failed{ false };
        try
        {
            (void)adapter.PreviewColor(token, 20u);
        }
        catch (std::runtime_error const&)
        {
            failed = true;
        }
        VERIFY_IS_TRUE(failed);
        VERIFY_ARE_EQUAL(changedElsewhere ? std::wstring{ L"77" } : original,
            settings.Values.at(AppearanceSetting::BackgroundColorArgb));
        VERIFY_IS_FALSE(adapter.ColorEditActive());
        VERIFY_IS_FALSE(journal.CanUndo());
        settings.OnRefresh = {};
        AppearanceEditToken next{};
        VERIFY_IS_TRUE(adapter.BeginColorEdit(next).IsDone());
        VERIFY_IS_TRUE(adapter.CancelColorEdit(next).IsDone());
    }
}

void AppearanceSettingsTests::FailedReadDoesNotClaimUnwrittenPreview()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    AppearanceEditToken token{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
    VERIFY_IS_TRUE(adapter.PreviewColor(token, 10u).IsDone());
    bool failRead{ true };
    settings.OnRead = [&]()
    {
        if (std::exchange(failRead, false))
        {
            settings.Values.at(AppearanceSetting::BackgroundColorArgb) = L"20";
            throw std::runtime_error("Injected read failure before writing the preview.");
        }
    };
    bool failed{ false };
    try
    {
        (void)adapter.PreviewColor(token, 20u);
    }
    catch (std::runtime_error const&)
    {
        failed = true;
    }
    VERIFY_IS_TRUE(failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"20" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_ARE_EQUAL(size_t{ 1 }, settings.Writes);
    VERIFY_IS_FALSE(adapter.ColorEditActive());
    VERIFY_IS_FALSE(journal.CanUndo());
}

void AppearanceSettingsTests::FailedJournalCommitRestoresOriginal()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    auto const original = settings.Values.at(AppearanceSetting::BackgroundColorArgb);
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    AppearanceEditToken token{};
    VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
    VERIFY_IS_TRUE(adapter.PreviewColor(token, 10u).IsDone());
    undo.SetBeforeEdit([]() { throw std::runtime_error("Injected journal recording failure."); });
    bool failed{ false };
    try
    {
        (void)adapter.CommitColorEdit(token);
    }
    catch (std::runtime_error const&)
    {
        failed = true;
    }
    VERIFY_IS_TRUE(failed);
    VERIFY_ARE_EQUAL(original, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_IS_FALSE(adapter.ColorEditActive());
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(journal.CanRedo());
    undo.SetBeforeEdit({});
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
}

void AppearanceSettingsTests::RestorationFailuresReleaseOwnership()
{
    enum class Failure { FirstPreview, LaterPreview, Cancel, Commit, IgnoredWrite };
    for (auto const failure : { Failure::FirstPreview, Failure::LaterPreview, Failure::Cancel, Failure::Commit, Failure::IgnoredWrite })
    {
        UndoStack undo{};
        EditJournal journal{ undo };
        FakeAppearance settings{};
        AppearanceSettingsAdapter adapter{ journal, settings.Access() };
        AppearanceEditToken token{};
        VERIFY_IS_TRUE(adapter.BeginColorEdit(token).IsDone());
        if (failure != Failure::FirstPreview)
        {
            VERIFY_IS_TRUE(adapter.PreviewColor(token, 10u).IsDone());
        }
        settings.IgnoreWrites = failure == Failure::IgnoredWrite;
        settings.OnRefresh = []() { throw std::runtime_error("Injected persistent refresh failure."); };
        if (failure == Failure::Commit)
        {
            undo.SetBeforeEdit([]() { throw std::runtime_error("Injected journal recording failure."); });
        }
        bool restorationFailed{ false };
        try
        {
            if (failure == Failure::Commit)
            {
                (void)adapter.CommitColorEdit(token);
            }
            else if (failure == Failure::Cancel || failure == Failure::IgnoredWrite)
            {
                (void)adapter.CancelColorEdit(token);
            }
            else
            {
                (void)adapter.PreviewColor(token, 20u);
            }
        }
        catch (std::runtime_error const& error)
        {
            restorationFailed = std::string_view{ error.what() }.find("restore") != std::string_view::npos;
        }
        VERIFY_IS_TRUE(restorationFailed);
        VERIFY_IS_FALSE(adapter.ColorEditActive());
        VERIFY_IS_FALSE(journal.CanUndo());
        settings.IgnoreWrites = false;
        settings.OnRefresh = {};
        undo.SetBeforeEdit({});
        AppearanceSettingsAdapter next{ journal, settings.Access() };
        AppearanceEditToken current{};
        VERIFY_IS_TRUE(next.BeginColorEdit(current).IsDone());
        VERIFY_IS_TRUE(next.CancelColorEdit(current).IsDone());
    }
}

void AppearanceSettingsTests::BeginFailuresLeaveOwnershipAvailable()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    auto missingGate = settings.Access();
    missingGate.EditGate.reset();
    bool rejected{ false };
    try
    {
        AppearanceSettingsAdapter invalid{ journal, std::move(missingGate) };
    }
    catch (std::invalid_argument const&)
    {
        rejected = true;
    }
    VERIFY_IS_TRUE(rejected);

    auto access = settings.Access();
    access.Localize = [](std::wstring_view) -> std::wstring { throw std::runtime_error("Injected name lookup failure."); };
    AppearanceSettingsAdapter failed{ journal, std::move(access) };
    AppearanceEditToken token{};
    bool threw{ false };
    try
    {
        (void)failed.BeginColorEdit(token);
    }
    catch (std::runtime_error const&)
    {
        threw = true;
    }
    VERIFY_IS_TRUE(threw);
    VERIFY_IS_FALSE(failed.ColorEditActive());
    VERIFY_ARE_EQUAL(size_t{ 0 }, settings.Writes);
    AppearanceSettingsAdapter next{ journal, settings.Access() };
    AppearanceEditToken current{};
    VERIFY_IS_TRUE(next.BeginColorEdit(current).IsDone());
    VERIFY_IS_TRUE(next.PreviewColor(token, 10u).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(next.CancelColorEdit(current).IsDone());
}

void AppearanceSettingsTests::TokensDoNotSurviveAdapterRecreation()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    std::optional<AppearanceSettingsAdapter> adapter{};
    adapter.emplace(journal, settings.Access());
    AppearanceEditToken old{};
    VERIFY_IS_TRUE(adapter->BeginColorEdit(old).IsDone());
    VERIFY_IS_TRUE(adapter->PreviewColor(old, 10u).IsDone());
    auto const writes = settings.Writes;
    auto const refreshes = settings.Refreshes;
    adapter.reset();
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_ARE_EQUAL(refreshes, settings.Refreshes);
    adapter.emplace(journal, settings.Access());
    VERIFY_IS_FALSE(adapter->ColorEditActive());
    AppearanceEditToken current{};
    VERIFY_IS_TRUE(adapter->BeginColorEdit(current).IsDone());
    VERIFY_IS_TRUE(adapter->PreviewColor(old, 20u).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(adapter->CommitColorEdit(old).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(adapter->CancelColorEdit(old).Status == CommandStatus::Stale);
    VERIFY_IS_TRUE(adapter->ColorEditActive());
    VERIFY_ARE_EQUAL(std::wstring{ L"10" }, settings.Values.at(AppearanceSetting::BackgroundColorArgb));
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_IS_TRUE(adapter->CancelColorEdit(current).IsDone());
    VERIFY_IS_FALSE(journal.CanUndo());
}
