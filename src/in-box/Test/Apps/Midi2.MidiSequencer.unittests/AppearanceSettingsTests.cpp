// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "AppearanceSettingsTests.h"
#include "AppearanceSettings.h"
#include "FakeAppearanceSettings.h"
#include "ShellSettingsJournal.h"

#include <winrt/base.h>

#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    struct FakeShellAppearance
    {
        FakeShellAppearance() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
        ~FakeShellAppearance() noexcept
        {
            // Release cached factories before apartment teardown can unload their modules.
            winrt::clear_factory_cache();
            winrt::uninit_apartment();
        }
        FakeShellAppearance(FakeShellAppearance const&) = delete;
        FakeShellAppearance& operator=(FakeShellAppearance const&) = delete;

        docking::Appearance Value{};
        bool Available{ true };
        size_t Applies{};

        ShellAppearanceAccess Access()
        {
            return {
                [this]() -> std::optional<docking::Appearance>
                {
                    if (!Available) { return std::nullopt; }
                    return Value;
                },
                [this](docking::Appearance const& value)
                {
                    if (!Available) { throw std::runtime_error("No fake shell host."); }
                    Value = value;
                    ++Applies;
                }
            };
        }
    };
}

void AppearanceSettingsTests::WindowingAppearanceRoundTripsWithoutSongEdits()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    FakeShellAppearance host{};
    ShellSettingsJournal composite{ journal, adapter, host.Access() };
    auto const before = host.Value;
    auto after = before;
    after.paneSpacing = 8;

    composite.ApplyAppearance(after);
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(composite.RecordAppearance(L"Pane spacing") == SettingApplyResult::Done);
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_IS_FALSE(undo.CanUndo());
    auto const undone = journal.Undo(song, &composite);
    VERIFY_IS_TRUE(undone.Result.IsDone());
    VERIFY_IS_FALSE(undone.ChangedSong());
    VERIFY_IS_TRUE(host.Value.SameAs(before));
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.RedoEntryCount());
    auto const redone = journal.Redo(song, &composite);
    VERIFY_IS_TRUE(redone.Result.IsDone());
    VERIFY_IS_FALSE(redone.ChangedSong());
    VERIFY_IS_TRUE(host.Value.SameAs(after));
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 0 }, journal.RedoEntryCount());
    VERIFY_ARE_EQUAL(size_t{ 3 }, host.Applies);
}

void AppearanceSettingsTests::WindowingAppearanceRejectsStaleAndMissingHosts()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    FakeShellAppearance host{};
    ShellSettingsJournal composite{ journal, adapter, host.Access() };
    auto const before = docking::AppearanceToJson(host.Value);
    host.Value.paneSpacing = 8;
    auto const after = docking::AppearanceToJson(host.Value);
    VERIFY_IS_TRUE(composite.ApplyIfUnchanged(WindowingAppearanceKey, before, after) == SettingApplyResult::Changed);
    VERIFY_ARE_EQUAL(size_t{ 0 }, host.Applies);
    composite.ApplyAppearance(host.Value);
    host.Available = false;
    VERIFY_IS_TRUE(composite.ApplyIfUnchanged(WindowingAppearanceKey, after, before) == SettingApplyResult::Gone);
    VERIFY_IS_TRUE(composite.RecordAppearance(L"Pane spacing") == SettingApplyResult::Gone);
    VERIFY_ARE_EQUAL(size_t{ 1 }, host.Applies);
    VERIFY_IS_FALSE(journal.CanUndo());
}

void AppearanceSettingsTests::WindowingAppearanceRejectsBadHistoryAndDelegatesOtherKeys()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    FakeShellAppearance host{};
    ShellSettingsJournal composite{ journal, adapter, host.Access() };
    auto const current = docking::AppearanceToJson(host.Value);
    VERIFY_IS_TRUE(composite.ApplyIfUnchanged(WindowingAppearanceKey, L"{", current) == SettingApplyResult::Failed);
    VERIFY_IS_TRUE(composite.ApplyIfUnchanged(WindowingAppearanceKey, current, L"{") == SettingApplyResult::Failed);
    VERIFY_ARE_EQUAL(size_t{ 0 }, host.Applies);

    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &composite).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_IS_TRUE(journal.Redo(song, &composite).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, settings.Values.at(AppearanceSetting::Theme));
    VERIFY_ARE_EQUAL(size_t{ 0 }, host.Applies);
}

void AppearanceSettingsTests::WindowingAppearanceApplierDoesNotRecord()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    FakeShellAppearance host{};
    ShellSettingsJournal composite{ journal, adapter, host.Access() };
    auto appearance = host.Value;
    appearance.paneSpacing = 8;
    composite.ApplyAppearance(appearance);
    VERIFY_IS_FALSE(journal.CanUndo());
    host.Value.paneSpacing = 12;
    VERIFY_IS_TRUE(composite.RecordAppearance(L"Pane spacing") == SettingApplyResult::Changed);
    VERIFY_IS_FALSE(journal.CanUndo());

    composite.ApplyAppearance(host.Value);
    VERIFY_IS_TRUE(composite.RecordAppearance(L"Pane spacing") == SettingApplyResult::Done);
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_TRUE(composite.RecordAppearance(L"Pane spacing") == SettingApplyResult::Failed);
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

void AppearanceSettingsTests::CatalogCoversEveryGearSettingOnce()
{
    auto const catalog = AppearanceSettingsCatalog();
    VERIFY_ARE_EQUAL(static_cast<size_t>(AppearanceSetting::KeyAndChordsInNewSequences) + 1, catalog.size());
    for (size_t index = 0; index < catalog.size(); ++index)
    {
        auto const& definition = catalog[index];
        VERIFY_IS_TRUE(definition.Setting == static_cast<AppearanceSetting>(index));
        VERIFY_IS_TRUE(FindAppearanceSetting(definition.Key) == &definition);
        VERIFY_IS_FALSE(definition.NameResourceKey.empty());
        auto const journaled = definition.Setting != AppearanceSetting::AutoSave &&
            definition.Setting != AppearanceSetting::MiddleCDefault &&
            definition.Setting != AppearanceSetting::AlwaysOnTop;
        VERIFY_ARE_EQUAL(journaled, definition.Journaled);
        for (auto const& choice : definition.Choices)
        {
            VERIFY_IS_TRUE(IsValidAppearanceSettingValue(definition.Setting, choice.Value));
            VERIFY_IS_FALSE(choice.ModelValue.empty());
        }
    }
    VERIFY_IS_TRUE(FindAppearanceSetting(L"settings.windowPlacement") == nullptr);
    VERIFY_IS_TRUE(FindAppearanceSetting(L"Settings.AutoSave") == nullptr);
}

void AppearanceSettingsTests::GearSettingsValidateTheirStoredForms()
{
    struct Case
    {
        AppearanceSetting Setting;
        std::vector<std::wstring_view> Good;
        std::vector<std::wstring_view> Bad;
    };
    Case const cases[]{
        { AppearanceSetting::TimelineScrollBar, { L"0", L"1" }, { L"2", L"", L"01" } },
        { AppearanceSetting::TimelineScrollBarPlace, { L"0", L"1" }, { L"2", L"-1" } },
        { AppearanceSetting::AutoSave, { L"0", L"1" }, { L"2", L"" } },
        { AppearanceSetting::ShowRomanNumerals, { L"0", L"1" }, { L"2", L"yes" } },
        { AppearanceSetting::NoteNames, { L"0", L"3" }, { L"4", L"" } },
        { AppearanceSetting::NoteNamesCustomFlats, { L"0", L"26", L"31" }, { L"32", L"-1", L"", L"026" } },
        { AppearanceSetting::MiddleCOverride, { L"", L"3", L"4", L"5" }, { L"2", L"6", L"03", L" 4" } },
        { AppearanceSetting::MiddleCDefault, { L"", L"3", L"5" }, { L"0", L"6", L"c4" } },
        { AppearanceSetting::DefaultOutput, { L"0:", L"0:Synth ", L"3:a:bName", L"2:12" }, { L"", L"x", L":a", L"2:a", L"01:a", L"-1:" } },
        { AppearanceSetting::ShowAssistant, { L"0", L"1" }, { L"2" } },
        { AppearanceSetting::AlwaysOnTop, { L"0", L"1" }, { L"2", L"" } },
        // Every full path the old recorder could use: a drive or a share, with "/" or "\" between
        // folders, and the extended-length forms, which take only "\". A share needs its share name.
        { AppearanceSetting::PerformanceFolder,
            { L"", L"C:\\", L"d:\\Music\\Takes", L"C:\\a/b", L"C:/Music/Takes", L"\\\\studio\\share", L"\\\\studio\\share\\",
                L"\\\\studio\\share\\Takes", L"//studio/share/Takes", L"\\\\?\\C:\\", L"\\\\?\\d:\\Music\\Takes",
                L"\\\\?\\UNC\\studio\\share\\Takes", L"\\\\?\\unc\\studio\\share" },
            { L"Takes", L"C:", L"C:Takes", L"\\Takes", L"1:\\a", L"C:\\a:b", L"C:\\a|b", L"C:\\a\tb", L"C:\\a?b",
                L"\\\\", L"\\\\studio", L"\\\\studio\\", L"\\\\studio\\\\share", L"\\\\\\studio\\share", L"//studio",
                L"\\\\.\\C:\\Takes", L"\\\\.\\pipe\\Takes", L"//?/C:/Takes", L"\\\\?\\", L"\\\\?\\C:", L"\\\\?\\C:Takes",
                L"\\\\?\\C:/Takes", L"\\\\?\\C:\\a/b", L"\\\\?\\Takes", L"\\\\?\\UNC\\", L"\\\\?\\UNC\\studio",
                L"\\\\?\\UNC\\studio\\", L"\\\\?\\UNC/studio/share", L"\\\\?\\\\\\studio\\share" } },
        { AppearanceSetting::PerformanceFormat, { L"0", L"1" }, { L"2", L"" } },
        { AppearanceSetting::ChordTheoryTerms, { L"0", L"1" }, { L"2", L"" } },
        { AppearanceSetting::PlayChordsOnHover, { L"0", L"1" }, { L"2", L"" } },
        { AppearanceSetting::KeyAndChordsInNewSequences, { L"0", L"1" }, { L"2", L"" } },
    };
    for (auto const& test : cases)
    {
        for (auto const good : test.Good)
        {
            VERIFY_IS_TRUE(IsValidAppearanceSettingValue(test.Setting, good));
        }
        for (auto const bad : test.Bad)
        {
            VERIFY_IS_FALSE(IsValidAppearanceSettingValue(test.Setting, bad));
        }
    }
}

void AppearanceSettingsTests::DefaultOutputCodecRoundTripsAnyIdAndName()
{
    VERIFY_ARE_EQUAL(std::wstring{ L"0:" }, EncodeDefaultOutputSetting(L"", L""));
    std::wstring const id{ L"\\\\?\\SWD#MIDISRV#MIDIU_KS_12:34#{e7cce071}" };
    std::wstring const name{ L"Synth \u00E9\u4E2D: 2 " };
    auto const encoded = EncodeDefaultOutputSetting(id, name);
    VERIFY_ARE_EQUAL(std::to_wstring(id.size()) + L":" + id + name, encoded);
    auto const parts = DecodeDefaultOutputSetting(encoded);
    VERIFY_IS_TRUE(parts.has_value());
    VERIFY_ARE_EQUAL(id, std::wstring{ parts->Id });
    VERIFY_ARE_EQUAL(name, std::wstring{ parts->Name });

    auto const nameOnly = DecodeDefaultOutputSetting(L"0:General MIDI");
    VERIFY_IS_TRUE(nameOnly.has_value());
    VERIFY_IS_TRUE(nameOnly->Id.empty());
    VERIFY_ARE_EQUAL(std::wstring{ L"General MIDI" }, std::wstring{ nameOnly->Name });

    for (auto const bad : { L"x", L"2:a", L"01:a", L":a", L"4294967296:", L"1a:b" })
    {
        VERIFY_IS_FALSE(DecodeDefaultOutputSetting(bad).has_value());
    }
}

void AppearanceSettingsTests::GearSettingsReplayThroughOneApplyPath()
{
    struct Case
    {
        AppearanceSetting Setting;
        wchar_t const* Key;
        std::wstring Value;
    };
    Case const cases[]{
        { AppearanceSetting::TimelineScrollBar, L"settings.timelineScrollBar", L"1" },
        { AppearanceSetting::TimelineScrollBarPlace, L"settings.timelineScrollBarPlace", L"1" },
        { AppearanceSetting::ShowRomanNumerals, L"settings.showRomanNumerals", L"0" },
        { AppearanceSetting::NoteNames, L"settings.noteNames", L"3" },
        { AppearanceSetting::NoteNamesCustomFlats, L"settings.noteNamesCustomFlats", L"31" },
        { AppearanceSetting::MiddleCOverride, L"settings.middleCOverride", L"4" },
        { AppearanceSetting::DefaultOutput, L"settings.defaultOutput", EncodeDefaultOutputSetting(L"out:1", L"Synth  ") },
        { AppearanceSetting::ShowAssistant, L"settings.showAssistant", L"0" },
        { AppearanceSetting::PerformanceFolder, L"settings.performanceFolder", L"D:\\Takes" },
        { AppearanceSetting::PerformanceFormat, L"settings.performanceFormat", L"1" },
        { AppearanceSetting::ChordTheoryTerms, L"settings.chordTheoryTerms", L"0" },
        { AppearanceSetting::PlayChordsOnHover, L"settings.playChordsOnHover", L"0" },
        { AppearanceSetting::KeyAndChordsInNewSequences, L"settings.keyAndChordsInNewSequences", L"0" },
    };
    for (auto const& test : cases)
    {
        Sequence song{};
        UndoStack undo{};
        EditJournal journal{ undo };
        FakeAppearance settings{};
        AppearanceSettingsAdapter adapter{ journal, settings.Access() };
        auto const original = settings.Values.at(test.Setting);

        auto const changed = adapter.Change(test.Key, test.Value);
        VERIFY_IS_TRUE(changed.IsDone());
        VERIFY_ARE_EQUAL(std::wstring{ FindAppearanceSetting(test.Key)->NameResourceKey }, changed.StepName);
        VERIFY_ARE_EQUAL(test.Value, adapter.Current(test.Setting));
        VERIFY_IS_TRUE(settings.LastRefreshed == test.Setting);
        VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
        VERIFY_IS_FALSE(undo.CanUndo());

        settings.LastRefreshed.reset();
        VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
        VERIFY_ARE_EQUAL(original, settings.Values.at(test.Setting));
        VERIFY_IS_TRUE(settings.LastRefreshed == test.Setting);
        VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
        VERIFY_ARE_EQUAL(test.Value, settings.Values.at(test.Setting));

        VERIFY_IS_TRUE(adapter.Change(test.Key, test.Value).IsDone());
        VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
        VERIFY_ARE_EQUAL(size_t{ 3 }, settings.Writes);

        // Another tool or window changed it since: the undo is stale and writes nothing.
        settings.Values.at(test.Setting) = original;
        auto const stale = journal.Undo(song, &adapter);
        VERIFY_IS_TRUE(stale.Result.Status == CommandStatus::Stale);
        VERIFY_IS_TRUE(stale.Result.WhyStale == StaleReason::SettingChanged);
        VERIFY_ARE_EQUAL(original, settings.Values.at(test.Setting));
        VERIFY_ARE_EQUAL(size_t{ 3 }, settings.Writes);
    }

    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    for (auto const& [key, value] : std::initializer_list<std::pair<wchar_t const*, wchar_t const*>>{
        { L"settings.noteNamesCustomFlats", L"32" },
        { L"settings.noteNames", L"4" },
        { L"settings.middleCOverride", L"6" },
        { L"settings.defaultOutput", L"2:a" },
        { L"settings.timelineScrollBarPlace", L"2" },
        { L"settings.alwaysOnTop", L"2" },
        { L"settings.performanceFolder", L"Takes" },
        { L"settings.performanceFormat", L"2" },
        { L"settings.autoSave", L"" } })
    {
        VERIFY_IS_TRUE(adapter.Change(key, value).Status == CommandStatus::Failed);
    }
    VERIFY_ARE_EQUAL(size_t{ 0 }, settings.Writes);

    // A middle C that couldn't be saved reads back unchanged, so the change fails and records nothing.
    settings.IgnoreWrites = true;
    VERIFY_IS_TRUE(adapter.Change(L"settings.middleCOverride", L"5").Status == CommandStatus::Failed);
    VERIFY_IS_TRUE(settings.Values.at(AppearanceSetting::MiddleCOverride).empty());
    VERIFY_IS_FALSE(journal.CanUndo());
}

void AppearanceSettingsTests::NonJournaledSettingsApplyWithoutUndoEntries()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter adapter{ journal, settings.Access() };
    VERIFY_IS_TRUE(adapter.Change(L"settings.theme", L"2").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &adapter).Result.IsDone());
    VERIFY_IS_TRUE(journal.CanRedo());

    for (auto const& [setting, key, value] : std::initializer_list<std::tuple<AppearanceSetting, wchar_t const*, wchar_t const*>>{
        { AppearanceSetting::AutoSave, L"settings.autoSave", L"0" },
        { AppearanceSetting::MiddleCDefault, L"settings.middleCDefault", L"4" },
        { AppearanceSetting::AlwaysOnTop, L"settings.alwaysOnTop", L"1" } })
    {
        auto const refreshes = settings.Refreshes;
        auto const changed = adapter.Change(key, value);
        VERIFY_IS_TRUE(changed.IsDone());
        VERIFY_IS_TRUE(changed.StepName.empty());
        VERIFY_ARE_EQUAL(std::wstring{ value }, settings.Values.at(setting));
        VERIFY_ARE_EQUAL(refreshes + 1, settings.Refreshes);
        VERIFY_IS_TRUE(settings.LastRefreshed == setting);
        VERIFY_IS_FALSE(journal.CanUndo());
        VERIFY_IS_TRUE(journal.CanRedo());

        // The journal never holds these, so a replay can't reach them.
        VERIFY_IS_TRUE(adapter.ApplyIfUnchanged(key, value, L"") == SettingApplyResult::Gone);
        VERIFY_ARE_EQUAL(std::wstring{ value }, settings.Values.at(setting));
    }

    // The shared middle C default is chosen, never removed.
    auto const writes = settings.Writes;
    VERIFY_IS_TRUE(adapter.Change(L"settings.middleCDefault", L"").Status == CommandStatus::Failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"4" }, settings.Values.at(AppearanceSetting::MiddleCDefault));
    VERIFY_ARE_EQUAL(writes, settings.Writes);

    // A refresh failure takes the write back, as it does for journaled settings.
    settings.FailRefresh = true;
    bool failed{ false };
    try
    {
        (void)adapter.Change(L"settings.autoSave", L"1");
    }
    catch (std::runtime_error const&)
    {
        failed = true;
    }
    VERIFY_IS_TRUE(failed);
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, settings.Values.at(AppearanceSetting::AutoSave));
    VERIFY_IS_TRUE(journal.CanRedo());
    VERIFY_IS_TRUE(journal.Redo(song, &adapter).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"2" }, settings.Values.at(AppearanceSetting::Theme));
}

void AppearanceSettingsTests::ColorGestureBlocksEveryGearSetting()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeAppearance settings{};
    AppearanceSettingsAdapter first{ journal, settings.Access() };
    AppearanceSettingsAdapter second{ journal, settings.Access() };
    AppearanceEditToken token{};
    VERIFY_IS_TRUE(first.BeginColorEdit(token).IsDone());
    auto const writes = settings.Writes;
    auto const values = settings.Values;
    auto const otherValue = [&settings](AppearanceSetting setting) -> std::wstring
    {
        switch (setting)
        {
        case AppearanceSetting::Style: return L"tactile";
        case AppearanceSetting::BackgroundColorArgb: return L"7";
        case AppearanceSetting::NoteNamesCustomFlats: return L"31";
        case AppearanceSetting::MiddleCOverride:
        case AppearanceSetting::MiddleCDefault: return L"5";
        case AppearanceSetting::DefaultOutput: return L"0:Other";
        case AppearanceSetting::PerformanceFolder: return L"D:\\Takes";
        default: return settings.Values.at(setting) == L"1" ? L"0" : L"1";
        }
    };
    for (auto const& definition : AppearanceSettingsCatalog())
    {
        auto const value = otherValue(definition.Setting);
        VERIFY_ARE_NOT_EQUAL(settings.Values.at(definition.Setting), value);
        VERIFY_IS_TRUE(IsValidAppearanceSettingValue(definition.Setting, value));
        VERIFY_IS_TRUE(first.Change(definition.Key, value).Status == CommandStatus::NotAvailable);
        VERIFY_IS_TRUE(second.Change(definition.Key, value).Status == CommandStatus::NotAvailable);
        VERIFY_IS_TRUE(second.ApplyIfUnchanged(definition.Key, settings.Values.at(definition.Setting), value) == SettingApplyResult::Failed);
    }
    VERIFY_ARE_EQUAL(writes, settings.Writes);
    VERIFY_IS_TRUE(values == settings.Values);

    VERIFY_IS_TRUE(first.CommitColorEdit(token).IsDone());
    VERIFY_IS_TRUE(second.Change(L"settings.autoSave", L"0").IsDone());
    VERIFY_IS_TRUE(second.Change(L"settings.noteNames", L"2").IsDone());
    VERIFY_ARE_EQUAL(size_t{ 1 }, journal.UndoEntryCount());
}
