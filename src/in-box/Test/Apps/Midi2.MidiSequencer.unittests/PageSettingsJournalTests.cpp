// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PageSettingsJournalTests.h"

#include "PageSettingsJournal.h"

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    // One page choice, kept as the app keeps it: read back, written and refreshed.
    struct FakeChoice
    {
        std::wstring Value{};
        size_t Writes{ 0 };
        size_t Refreshes{ 0 };

        // Keeps at most five characters, as the PC keeps a list held to its limit.
        bool Tidies{ false };

        size_t FailingRefreshes{ 0 };
        std::function<void()> DuringRefresh{};

        PageSettingAccess Access(wchar_t const* name)
        {
            PageSettingAccess access{};
            access.Name = name;
            access.Read = [this]() { return Value; };
            access.Write = [this](std::wstring_view text)
            {
                if (text == L"unreadable")
                {
                    return false;
                }

                ++Writes;
                Value = std::wstring{ Tidies ? text.substr(0, 5) : text };
                return true;
            };
            access.Refresh = [this]()
            {
                ++Refreshes;

                if (DuringRefresh)
                {
                    DuringRefresh();
                }

                if (FailingRefreshes > 0)
                {
                    --FailingRefreshes;
                    throw std::runtime_error("The refresh failed.");
                }
            };
            return access;
        }
    };

    // The Settings rows' target, which gets everything that isn't a page's choice.
    class NextSettings final : public SettingsJournalTarget
    {
    public:
        std::map<std::wstring, std::wstring, std::less<>> Values{};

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

            found->second = value;
            return SettingApplyResult::Done;
        }
    };

    int Status(CommandResult const& result)
    {
        return static_cast<int>(result.Status);
    }
}

void PageSettingsJournalTests::EachChangeIsOneStepUndoAndRedoKeepItAgain()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"a";

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(FollowClockSettingKey, choice.Access(L"Tempo source"));

    // Nothing changes, so nothing's written, refreshed or recorded.
    VERIFY_ARE_EQUAL(Status(CommandDone()), Status(pages.Change(FollowClockSettingKey, L"a")));
    VERIFY_ARE_EQUAL(size_t{ 0 }, choice.Writes);
    VERIFY_ARE_EQUAL(size_t{ 0 }, choice.Refreshes);
    VERIFY_IS_FALSE(journal.CanUndo());

    auto const changed = pages.Change(FollowClockSettingKey, L"b");
    VERIFY_IS_TRUE(changed.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"Tempo source" }, changed.StepName);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 1 }, choice.Refreshes);
    VERIFY_ARE_EQUAL(std::wstring{ L"Tempo source" }, journal.UndoName());

    // Undo and Redo keep it the way the page does, so everything that uses it is refreshed.
    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 2 }, choice.Refreshes);
    VERIFY_IS_FALSE(journal.CanUndo());

    VERIFY_IS_TRUE(journal.Redo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 3 }, choice.Refreshes);
    VERIFY_IS_FALSE(journal.CanRedo());

    // A second change is a second step.
    VERIFY_IS_TRUE(pages.Change(FollowClockSettingKey, L"c").IsDone());
    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, choice.Value);
    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"a" }, choice.Value);
}

void PageSettingsJournalTests::WhatsRecordedIsWhatsKept()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"short";
    choice.Tidies = true;

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(StudioDevicesSettingKey, choice.Access(L"Studio setup"));

    // Tidied to the same value: no step.
    VERIFY_IS_TRUE(pages.Change(StudioDevicesSettingKey, L"shortened").IsDone());
    VERIFY_IS_FALSE(journal.CanUndo());

    VERIFY_IS_TRUE(pages.Change(StudioDevicesSettingKey, L"longer text").IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"longe" }, choice.Value);

    // The step holds what was kept, so Undo finds it and Redo puts back the same.
    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"short" }, choice.Value);
    VERIFY_IS_TRUE(journal.Redo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"longe" }, choice.Value);
}

void PageSettingsJournalTests::AChoiceChangedSinceIsStale()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"off";

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(TimeCodeSettingKey, choice.Access(L"MIDI Time Code"));

    VERIFY_IS_TRUE(pages.Change(TimeCodeSettingKey, L"on").IsDone());

    // Changed some other way since, such as by an older version of the app.
    choice.Value = L"elsewhere";
    auto const writes = choice.Writes;

    auto const step = journal.Undo(song, &pages);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), Status(step.Result));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::SettingChanged), static_cast<int>(step.Result.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"elsewhere" }, choice.Value);
    VERIFY_ARE_EQUAL(writes, choice.Writes);

    // The step is dropped, from both sides.
    VERIFY_IS_FALSE(journal.CanUndo());
    VERIFY_IS_FALSE(journal.CanRedo());
}

void PageSettingsJournalTests::OtherSettingsGoToTheNextTarget()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"0";
    NextSettings next{};
    next.Values[L"appearance.theme"] = L"dark";

    PageSettingsJournal pages{ journal, &next };
    pages.Add(StopAtSongEndSettingKey, choice.Access(L"Stop at the end of the song"));

    // A Theme step from the Settings rows, then a page step, in one order.
    journal.RecordSetting(SettingsEdit{ L"appearance.theme", L"Theme", L"light", L"dark" });
    VERIFY_IS_TRUE(pages.Change(StopAtSongEndSettingKey, L"1").IsDone());

    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, choice.Value);
    VERIFY_IS_TRUE(journal.Undo(song, &pages).Result.IsDone());
    VERIFY_ARE_EQUAL(std::wstring{ L"light" }, next.Values[L"appearance.theme"]);

    // With nothing after it, a setting it doesn't know is gone.
    PageSettingsJournal alone{ journal, nullptr };
    VERIFY_ARE_EQUAL(static_cast<int>(SettingApplyResult::Gone),
        static_cast<int>(alone.ApplyIfUnchanged(L"appearance.theme", L"light", L"dark")));
}

void PageSettingsJournalTests::AFailedChangePutsTheChoiceBack()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"before";
    choice.FailingRefreshes = 1;

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(ApplyDeviceOffsetsSettingKey, choice.Access(L"Apply device offsets"));

    auto threw = false;

    try
    {
        pages.Change(ApplyDeviceOffsetsSettingKey, L"after");
    }
    catch (std::runtime_error const&)
    {
        threw = true;
    }

    // The failure reaches the caller, the choice is put back and refreshed again, and there's
    // no step.
    VERIFY_IS_TRUE(threw);
    VERIFY_ARE_EQUAL(std::wstring{ L"before" }, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 2 }, choice.Refreshes);
    VERIFY_IS_FALSE(journal.CanUndo());

    // It isn't left thinking a change is still being made.
    VERIFY_IS_TRUE(pages.Change(ApplyDeviceOffsetsSettingKey, L"after").IsDone());
    VERIFY_IS_TRUE(journal.CanUndo());
}

void PageSettingsJournalTests::TextItCantReadChangesNothing()
{
    Sequence song{};
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = L"kept";

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(FollowClockSettingKey, choice.Access(L"Tempo source"));

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), Status(pages.Change(FollowClockSettingKey, L"unreadable")));
    VERIFY_ARE_EQUAL(std::wstring{ L"kept" }, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 0 }, choice.Refreshes);
    VERIFY_IS_FALSE(journal.CanUndo());

    VERIFY_ARE_EQUAL(static_cast<int>(SettingApplyResult::Failed),
        static_cast<int>(pages.ApplyIfUnchanged(FollowClockSettingKey, L"kept", L"unreadable")));

    // A step whose text can't be read stays, so it can be tried again.
    journal.RecordSetting(SettingsEdit{ FollowClockSettingKey, L"Tempo source", L"unreadable", L"kept" });
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), Status(journal.Undo(song, &pages).Result));
    VERIFY_IS_TRUE(journal.CanUndo());
    VERIFY_ARE_EQUAL(std::wstring{ L"kept" }, choice.Value);

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), Status(pages.Change(L"clock.unknown", L"x")));
}

void PageSettingsJournalTests::AChangeDuringAChangeIsRefused()
{
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice first{};
    first.Value = L"a";
    FakeChoice second{};
    second.Value = L"x";

    PageSettingsJournal pages{ journal, nullptr };
    pages.Add(FollowClockSettingKey, first.Access(L"Tempo source"));
    pages.Add(TimeCodeSettingKey, second.Access(L"MIDI Time Code"));

    CommandResult nested{};
    auto nestedApply = SettingApplyResult::Done;
    first.DuringRefresh = [&]()
    {
        nested = pages.Change(TimeCodeSettingKey, L"y");
        nestedApply = pages.ApplyIfUnchanged(TimeCodeSettingKey, L"x", L"y");
    };

    VERIFY_IS_TRUE(pages.Change(FollowClockSettingKey, L"b").IsDone());
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Failed), Status(nested));
    VERIFY_ARE_EQUAL(static_cast<int>(SettingApplyResult::Failed), static_cast<int>(nestedApply));
    VERIFY_ARE_EQUAL(std::wstring{ L"x" }, second.Value);
    VERIFY_ARE_EQUAL(std::wstring{ L"b" }, first.Value);
}

void PageSettingsJournalTests::FieldsKeepAnyText()
{
    std::vector<std::wstring> const fields{ L"", L"12:34", L"3:abc", L"Caf\u00e9 \u266b", L"" };
    auto const text = EncodePageSettingFields(fields);
    auto const back = DecodePageSettingFields(text);
    VERIFY_IS_TRUE(back.has_value());
    VERIFY_IS_TRUE(fields == *back);

    VERIFY_IS_TRUE(DecodePageSettingFields(L"").has_value());
    VERIFY_IS_TRUE(DecodePageSettingFields(L"")->empty());

    // Text the encoder never writes.
    for (auto const bad : { L"3:ab", L"x:abc", L"2ab", L"-1:a", L"1:a2", L":a", L" 1:a", L"99999999999999999999:a" })
    {
        VERIFY_IS_FALSE(DecodePageSettingFields(bad).has_value(), bad);
    }

    VERIFY_ARE_EQUAL(std::wstring{ L"1" }, EncodePageSettingFlag(true));
    VERIFY_ARE_EQUAL(std::wstring{ L"0" }, EncodePageSettingFlag(false));
    VERIFY_IS_TRUE(*DecodePageSettingFlag(L"1"));
    VERIFY_IS_FALSE(*DecodePageSettingFlag(L"0"));
    VERIFY_IS_FALSE(DecodePageSettingFlag(L"true").has_value());
    VERIFY_IS_FALSE(DecodePageSettingFlag(L"").has_value());
}

void PageSettingsJournalTests::ClockChoicesReadBackAsWritten()
{
    FollowClockSetting follow{};
    follow.Enabled = true;
    follow.EndpointId = L"\\\\?\\swd#midisrv#id:1";
    follow.EndpointName = L"Clock: master";
    follow.Group = 15;

    auto const followBack = DecodeFollowClockSetting(EncodeFollowClockSetting(follow));
    VERIFY_IS_TRUE(followBack.has_value());
    VERIFY_ARE_EQUAL(follow.Enabled, followBack->Enabled);
    VERIFY_ARE_EQUAL(follow.EndpointId, followBack->EndpointId);
    VERIFY_ARE_EQUAL(follow.EndpointName, followBack->EndpointName);
    VERIFY_ARE_EQUAL(follow.Group, followBack->Group);
    VERIFY_IS_FALSE(followBack->KeepPlayingWhenLost);

    // Keep playing when the clock stops reads back too. Text written before that choice existed
    // has four fields, and reads as Stop.
    follow.KeepPlayingWhenLost = true;
    VERIFY_IS_TRUE(DecodeFollowClockSetting(EncodeFollowClockSetting(follow))->KeepPlayingWhenLost);

    auto const older = DecodeFollowClockSetting(EncodePageSettingFields({ L"1", L"id", L"name", L"2" }));
    VERIFY_IS_TRUE(older.has_value());
    VERIFY_IS_FALSE(older->KeepPlayingWhenLost);
    VERIFY_IS_FALSE(DecodeFollowClockSetting(EncodePageSettingFields({ L"1", L"id", L"name", L"2", L"yes" })).has_value());

    TimeCodeSetting timeCode{};
    timeCode.Enabled = false;
    timeCode.EndpointId = L"device";
    timeCode.EndpointName = L"";
    timeCode.Group = 3;
    timeCode.Rate = 2;
    timeCode.Start = L"00:59:58;00";

    auto const timeCodeBack = DecodeTimeCodeSetting(EncodeTimeCodeSetting(timeCode));
    VERIFY_IS_TRUE(timeCodeBack.has_value());
    VERIFY_ARE_EQUAL(timeCode.Enabled, timeCodeBack->Enabled);
    VERIFY_ARE_EQUAL(timeCode.EndpointId, timeCodeBack->EndpointId);
    VERIFY_ARE_EQUAL(timeCode.EndpointName, timeCodeBack->EndpointName);
    VERIFY_ARE_EQUAL(timeCode.Group, timeCodeBack->Group);
    VERIFY_ARE_EQUAL(timeCode.Rate, timeCodeBack->Rate);
    VERIFY_ARE_EQUAL(timeCode.Start, timeCodeBack->Start);

    // A group or rate the page can't choose, a missing field, or the other kind's text.
    VERIFY_IS_FALSE(DecodeFollowClockSetting(EncodePageSettingFields({ L"1", L"id", L"name", L"16" })).has_value());
    VERIFY_IS_FALSE(DecodeFollowClockSetting(EncodePageSettingFields({ L"1", L"id", L"name" })).has_value());
    VERIFY_IS_FALSE(DecodeFollowClockSetting(EncodeTimeCodeSetting(timeCode)).has_value());
    VERIFY_IS_FALSE(DecodeTimeCodeSetting(EncodePageSettingFields({ L"1", L"id", L"name", L"0", L"4", L"01:00:00:00" })).has_value());
    VERIFY_IS_FALSE(DecodeTimeCodeSetting(EncodePageSettingFields({ L"yes", L"id", L"name", L"0", L"3", L"01:00:00:00" })).has_value());
    VERIFY_IS_FALSE(DecodeTimeCodeSetting(EncodeFollowClockSetting(follow)).has_value());
}

void PageSettingsJournalTests::StudioChoicesReadBackAsWritten()
{
    StudioDevicesSetting setting{};

    DeviceSync early{};
    early.Clock = true;
    early.StartStop = false;
    early.SongPosition = true;
    early.Tempo = false;
    early.OffsetMilliseconds = std::numeric_limits<int32_t>::min();
    setting.Sync.push_back(DeviceSyncSetting{ EndpointRef{ L"Synth: one", L"id-1" }, 0, early });

    DeviceSync late{};
    late.Tempo = true;
    late.OffsetMilliseconds = 250;
    setting.Sync.push_back(DeviceSyncSetting{ EndpointRef{ L"", L"id-2" }, 15, late });

    setting.Ports.push_back(PortSwitch{ EndpointRef{ L"Drums", L"" }, 9, false, true });

    auto const back = DecodeStudioDevicesSetting(EncodeStudioDevicesSetting(setting));
    VERIFY_IS_TRUE(back.has_value());
    VERIFY_ARE_EQUAL(size_t{ 2 }, back->Sync.size());
    VERIFY_ARE_EQUAL(size_t{ 1 }, back->Ports.size());

    for (size_t index = 0; index < setting.Sync.size(); ++index)
    {
        VERIFY_IS_TRUE(setting.Sync[index].Endpoint == back->Sync[index].Endpoint);
        VERIFY_ARE_EQUAL(setting.Sync[index].Group, back->Sync[index].Group);
        VERIFY_IS_TRUE(setting.Sync[index].Sync == back->Sync[index].Sync);
    }

    VERIFY_IS_TRUE(setting.Ports[0].Endpoint == back->Ports[0].Endpoint);
    VERIFY_ARE_EQUAL(setting.Ports[0].Group, back->Ports[0].Group);
    VERIFY_ARE_EQUAL(setting.Ports[0].PlayTo, back->Ports[0].PlayTo);
    VERIFY_ARE_EQUAL(setting.Ports[0].RecordFrom, back->Ports[0].RecordFrom);

    // Nothing chosen is a value too.
    auto const empty = DecodeStudioDevicesSetting(EncodeStudioDevicesSetting(StudioDevicesSetting{}));
    VERIFY_IS_TRUE(empty.has_value());
    VERIFY_IS_TRUE(empty->Sync.empty() && empty->Ports.empty());

    // Counts that don't match the fields, a field left over, an offset past what's kept, or no
    // text at all.
    auto fields = DecodePageSettingFields(EncodeStudioDevicesSetting(setting));
    VERIFY_IS_TRUE(fields.has_value());

    auto tooMany = *fields;
    tooMany[0] = L"3";
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(tooMany)).has_value());

    auto leftOver = *fields;
    leftOver.push_back(L"extra");
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(leftOver)).has_value());

    auto pastOffset = *fields;
    pastOffset[8] = L"-2147483649";
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(pastOffset)).has_value());

    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(L"").has_value());
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields({ L"0" })).has_value());

    // A device record one field short, with nothing after it: the count admits no record, so
    // nothing past the last field is read.
    std::vector<std::wstring> const shortRecord{ L"1", L"Synth", L"id-1", L"0", L"1", L"1", L"1", L"1" };
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(shortRecord)).has_value());

    // A whole device record with no port count after it, then with one.
    auto wholeRecord = shortRecord;
    wholeRecord.push_back(L"0");
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(wholeRecord)).has_value());
    wholeRecord.push_back(L"0");
    auto const oneDevice = DecodeStudioDevicesSetting(EncodePageSettingFields(wholeRecord));
    VERIFY_IS_TRUE(oneDevice.has_value());
    VERIFY_ARE_EQUAL(size_t{ 1 }, oneDevice->Sync.size());
    VERIFY_IS_TRUE(oneDevice->Ports.empty());

    // The same for a port: one field short, then whole.
    std::vector<std::wstring> shortPort{ L"0", L"1", L"Drums", L"id-2", L"9", L"0" };
    VERIFY_IS_FALSE(DecodeStudioDevicesSetting(EncodePageSettingFields(shortPort)).has_value());
    shortPort.push_back(L"1");
    VERIFY_IS_TRUE(DecodeStudioDevicesSetting(EncodePageSettingFields(shortPort)).has_value());

    // Undo with text like that changes nothing: the choice, its writes and its refreshes stay.
    UndoStack undo{};
    EditJournal journal{ undo };
    FakeChoice choice{};
    choice.Value = EncodeStudioDevicesSetting(setting);
    PageSettingsJournal pages{ journal, nullptr };
    auto access = choice.Access(L"Studio setup");
    access.Write = [&choice](std::wstring_view text)
    {
        if (!DecodeStudioDevicesSetting(text))
        {
            return false;
        }

        ++choice.Writes;
        choice.Value = std::wstring{ text };
        return true;
    };
    pages.Add(StudioDevicesSettingKey, std::move(access));

    auto const before = choice.Value;
    VERIFY_ARE_EQUAL(static_cast<int>(SettingApplyResult::Failed),
        static_cast<int>(pages.ApplyIfUnchanged(StudioDevicesSettingKey, before, EncodePageSettingFields(shortRecord))));
    VERIFY_ARE_EQUAL(before, choice.Value);
    VERIFY_ARE_EQUAL(size_t{ 0 }, choice.Writes);
    VERIFY_ARE_EQUAL(size_t{ 0 }, choice.Refreshes);
}
