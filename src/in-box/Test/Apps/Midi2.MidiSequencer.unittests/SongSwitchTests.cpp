// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SongSwitchTests.h"

#include "SongSwitch.h"

#include <stdexcept>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr DocumentId Open{ 7 };
    constexpr DocumentId Other{ 8 };

    SongReplaced Switched()
    {
        return SongReplaced{ Open, Other, SongSource::File };
    }
}

void SongSwitchTests::TheLatestOpenGoesAhead()
{
    SongSwitchRequests opens{};
    auto const ticket = opens.Start(Open);

    VERIFY_IS_TRUE(opens.Check(ticket, Open, true).IsDone());
}

void SongSwitchTests::AnEarlierOpenIsSupersededByALaterOne()
{
    SongSwitchRequests opens{};
    auto const first = opens.Start(Open);
    auto const second = opens.Start(Open);

    // The earlier one finishing first, or last, changes nothing either way.
    auto const earlier = opens.Check(first, Open, true);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Canceled), static_cast<int>(earlier.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(CanceledReason::Superseded), static_cast<int>(earlier.WhyCanceled));

    VERIFY_IS_TRUE(opens.Check(second, Open, true).IsDone());

    // Superseded comes before a song change: the later open says what happens.
    auto const afterSwitch = opens.Check(first, Other, true);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Canceled), static_cast<int>(afterSwitch.Status));
}

void SongSwitchTests::AnotherSongOpenedMeanwhileMakesItStale()
{
    SongSwitchRequests opens{};
    auto const ticket = opens.Start(Open);

    // New, the sample or the setlist replaced the song while the file was read.
    auto const result = opens.Check(ticket, Other, true);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(result.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::DocumentChanged), static_cast<int>(result.WhyStale));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandStaleDocumentChanged" }, result.MessageKey);
}

void SongSwitchTests::EditsMadeWhileTheFileWasReadAreKept()
{
    SongSwitchRequests opens{};
    auto const ticket = opens.Start(Open);

    // The same song, but it can't be replaced any more: it has changes, or a mixer change that
    // isn't kept yet.
    auto const result = opens.Check(ticket, Open, false);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(result.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(result.WhyStale));
}

void SongSwitchTests::UnfinishedEventListEditVetoesTransition()
{
    auto mixerCommitted{ false };
    auto const result = PrepareSongTransition(
        []() { return false; },
        [&]() { mixerCommitted = true; return true; });

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(result.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandNotAvailablePendingEventList" }, result.MessageKey);
    VERIFY_IS_FALSE(mixerCommitted);
}

void SongSwitchTests::UnfinishedMixerEditVetoesTransition()
{
    auto eventListFinished{ false };
    auto const result = PrepareSongTransition(
        [&]() { eventListFinished = true; return true; },
        []() { return false; });

    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::NotAvailable), static_cast<int>(result.Status));
    VERIFY_ARE_EQUAL(std::wstring{ L"CommandNotAvailablePendingMixerOffset" }, result.MessageKey);
    VERIFY_IS_TRUE(eventListFinished);
}

void SongSwitchTests::PendingEditsFinishBeforeTheReplacementDecision()
{
    SongSwitchRequests opens{};
    auto const ticket = opens.Start(Open);
    auto canReplace{ true };
    std::vector<int> calls{};

    VERIFY_IS_TRUE(opens.Check(ticket, Open, canReplace).IsDone());
    auto const prepared = PrepareSongTransition(
        [&]()
        {
            calls.push_back(1);
            canReplace = false;
            return true;
        },
        [&]() { calls.push_back(2); return true; });

    VERIFY_IS_TRUE(prepared.IsDone());
    VERIFY_ARE_EQUAL(size_t{ 2 }, calls.size());
    VERIFY_ARE_EQUAL(1, calls[0]);
    VERIFY_ARE_EQUAL(2, calls[1]);
    auto const check = opens.Check(ticket, Open, canReplace);
    VERIFY_ARE_EQUAL(static_cast<int>(CommandStatus::Stale), static_cast<int>(check.Status));
    VERIFY_ARE_EQUAL(static_cast<int>(StaleReason::VersionChanged), static_cast<int>(check.WhyStale));
}

void SongSwitchTests::CleanSongAndApprovedCloseStillRefuseUnresolvedDrafts()
{
    for (auto const& approval : { std::optional<SongCloseApproval>{},
        std::optional{ SongCloseApproval{ Open, 12, false } }, std::optional{ SongCloseApproval{ Open, 12, true } } })
    {
        for (auto refusal : { CommandNotAvailable(L"CommandNotAvailablePendingEventList"),
            CommandCanceled(CanceledReason::Closing), CommandFailed(UnexpectedFailureMessageKey, L"Finishing failed.") })
        {
            refusal.MessageShown = true;
            bool read{};
            auto const check = CheckSongClose(approval, [&]() { return refusal; }, [&]()
            {
                read = true;
                return SongCloseState{ Open, 12, false };
            });
            VERIFY_IS_FALSE(read);
            VERIFY_IS_TRUE(check.Result.Status == refusal.Status);
            VERIFY_IS_TRUE(check.Result.WhyCanceled == refusal.WhyCanceled);
            VERIFY_ARE_EQUAL(refusal.MessageKey, check.Result.MessageKey);
            VERIFY_IS_TRUE(check.Result.MessageShown);
        }
    }
}

void SongSwitchTests::CloseReadsDirtyAfterFinishingDrafts()
{
    SongCloseState state{ Open, 12, false };
    auto const check = CheckSongClose(SongCloseApproval{ Open, 12, false }, [&]()
    {
        state.Dirty = true;
        ++state.Version;
        return CommandDone();
    }, [&]() { return state; });
    VERIFY_IS_TRUE(check.Result.IsDone());
    VERIFY_IS_TRUE(check.NeedsSave);
}

void SongSwitchTests::PostedDiscardApprovalDoesNotCoverANewerEditOrSong()
{
    SongCloseApproval const approval{ Open, 12, true };
    SongCloseState state{ Open, 12, true };
    auto const check = [&]() { return CheckSongClose(approval, []() { return CommandDone(); }, [&]() { return state; }); };
    VERIFY_IS_TRUE(check().Result.IsDone());
    VERIFY_IS_FALSE(check().NeedsSave);
    ++state.Version;
    VERIFY_IS_TRUE(check().Result.WhyStale == StaleReason::VersionChanged);
    state.Dirty = false;
    VERIFY_IS_TRUE(check().Result.IsDone());
    state.Document = Other;
    VERIFY_IS_TRUE(check().Result.WhyStale == StaleReason::DocumentChanged);
}

void SongSwitchTests::EveryHandlerIsToldInOrder()
{
    SongReplacedNotifier notifier{};
    std::vector<int> calls{};
    SongReplaced seen{};

    notifier.Add([&](SongReplaced const& replaced) { calls.push_back(1); seen = replaced; });
    notifier.Add([&](SongReplaced const&) { calls.push_back(2); });

    VERIFY_ARE_EQUAL(size_t{ 0 }, notifier.Raise(Switched()));
    VERIFY_ARE_EQUAL(size_t{ 2 }, calls.size());
    VERIFY_ARE_EQUAL(1, calls[0]);
    VERIFY_ARE_EQUAL(2, calls[1]);
    VERIFY_ARE_EQUAL(Open, seen.Before);
    VERIFY_ARE_EQUAL(Other, seen.After);
    VERIFY_ARE_EQUAL(static_cast<int>(SongSource::File), static_cast<int>(seen.Source));
}

void SongSwitchTests::AHandlerThatThrowsDoesNotStopTheOthers()
{
    SongReplacedNotifier notifier{};
    auto told{ false };

    notifier.Add([](SongReplaced const&) { throw std::runtime_error("a pane failed"); });
    notifier.Add([&](SongReplaced const&) { told = true; });

    VERIFY_ARE_EQUAL(size_t{ 1 }, notifier.Raise(Switched()));
    VERIFY_IS_TRUE(told);
}

void SongSwitchTests::AHandlerRemovedMeanwhileIsNotCalled()
{
    SongReplacedNotifier notifier{};
    SongReplacedNotifier::Token second{ 0 };
    auto secondCalled{ false };

    notifier.Add([&](SongReplaced const&) { notifier.Remove(second); });
    second = notifier.Add([&](SongReplaced const&) { secondCalled = true; });

    VERIFY_ARE_EQUAL(size_t{ 0 }, notifier.Raise(Switched()));
    VERIFY_IS_FALSE(secondCalled);
}

void SongSwitchTests::AHandlerCanRemoveItself()
{
    SongReplacedNotifier notifier{};
    SongReplacedNotifier::Token self{ 0 };
    auto calls{ 0 };

    // It still reads what it captured after it's removed, so it has to be running from a copy.
    self = notifier.Add([&notifier, &self, &calls, marker = std::vector<int>(64, 5)](SongReplaced const&)
    {
        notifier.Remove(self);
        calls += marker.back();
    });

    VERIFY_ARE_EQUAL(size_t{ 0 }, notifier.Raise(Switched()));
    VERIFY_ARE_EQUAL(5, calls);

    VERIFY_ARE_EQUAL(size_t{ 0 }, notifier.Raise(Switched()));
    VERIFY_ARE_EQUAL(5, calls);
}

void SongSwitchTests::AHandlerAddedMeanwhileWaitsForTheNextSwitch()
{
    SongReplacedNotifier notifier{};
    auto added{ false };
    auto lateCalls{ 0 };

    notifier.Add([&](SongReplaced const&)
    {
        if (!added)
        {
            added = true;
            notifier.Add([&](SongReplaced const&) { ++lateCalls; });
        }
    });

    notifier.Raise(Switched());
    VERIFY_ARE_EQUAL(0, lateCalls);

    notifier.Raise(Switched());
    VERIFY_ARE_EQUAL(1, lateCalls);
}
