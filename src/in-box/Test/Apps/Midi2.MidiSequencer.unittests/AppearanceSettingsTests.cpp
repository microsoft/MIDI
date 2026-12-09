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

        AppearanceSettingsAccess Access()
        {
            return {
                [this](AppearanceSetting setting) { return Values.at(setting); },
                [this](AppearanceSetting setting, std::wstring const& value)
                {
                    Values.at(setting) = value;
                    ++Writes;
                },
                [this]()
                {
                    ++Refreshes;
                    if (std::exchange(FailRefresh, false))
                    {
                        throw std::runtime_error("Injected appearance refresh failure.");
                    }
                },
                [](std::wstring_view key) { return std::wstring{ key }; },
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
