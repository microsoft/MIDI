// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#define INLINE_TEST_METHOD_MARKUP
#include <WexTestClass.h>
#include <winrt/base.h>
#include "DeviceMasterVolume.h"

#include <algorithm>
#include <limits>

using namespace midisequencer;

namespace
{
    Track OutputTrack(_In_ std::wstring const& id, _In_ EndpointRef const& endpoint, _In_ uint8_t group)
    {
        Track track;
        track.Id = id;
        track.Name = id;
        track.Destination.Endpoint = endpoint;
        track.Destination.Group = group;
        return track;
    }
}

class DeviceMasterVolumeTests : public WEX::TestClass<DeviceMasterVolumeTests>
{
public:
    BEGIN_TEST_CLASS(DeviceMasterVolumeTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(UsedPortsDeduplicateAliasesButKeepGroupsSeparate)
    {
        EndpointRef first{ L"First name", L"saved" };
        EndpointRef alias{ L"Alias", L"old" };
        Sequence sequence;
        sequence.Tracks = {
            OutputTrack(L"first", first, 0), OutputTrack(L"alias", alias, 0),
            OutputTrack(L"other group", alias, 5), OutputTrack(L"off", first, 2),
            OutputTrack(L"absent", { L"Missing", L"absent" }, 0)
        };
        Track input;
        input.Source.Endpoint = first;
        input.Source.Group = 7;
        sequence.Tracks.push_back(input);
        auto folder = OutputTrack(L"folder", first, 8);
        folder.IsFolder = true;
        sequence.Tracks.push_back(folder);
        StudioInputs inputs;
        inputs.Ports.push_back({ first, 2, false, true });
        auto const targets = DeviceMasterTargets(sequence, inputs, {},
            [](EndpointRef const& endpoint) { return endpoint.Id == L"absent" ? L"" : L"resolved"; });
        VERIFY_ARE_EQUAL(size_t{ 2 }, targets.size());
        VERIFY_IS_TRUE(targets[0].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 0 } }));
        VERIFY_IS_TRUE(targets[1].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 5 } }));
        VERIFY_IS_TRUE(targets[0].Endpoint == first);
    }

    TEST_METHOD(InputAliasCannotReplaceThePreparedOutputInEitherTrackOrder)
    {
        EndpointRef input{ L"Input alias", L"input-only" };
        EndpointRef output{ L"Output alias", L"output-only" };
        EndpointRef elsewhere{ L"Other output", L"elsewhere" };
        auto first = OutputTrack(L"first", elsewhere, 0);
        first.Source.Endpoint = input;
        first.Source.Group = 0;
        Sequence sequence;
        sequence.Tracks = { first, OutputTrack(L"second", output, 0) };
        EndpointKey const resolve = [](EndpointRef const& endpoint)
        {
            return endpoint.Id == L"input-only" || endpoint.Id == L"output-only" ? std::wstring{ L"resolved" } : endpoint.Id;
        };
        std::map<std::pair<std::wstring, std::wstring>, std::wstring> const prepared{
            { { output.Name, output.Id }, L"resolved" }, { { elsewhere.Name, elsewhere.Id }, L"elsewhere" }
        };
        DeviceMasterKey const key{ L"resolved", uint8_t{ 0 } };
        for (int order = 0; order < 2; ++order)
        {
            auto const targets = DeviceMasterTargets(sequence, {}, {}, resolve);
            VERIFY_ARE_EQUAL(size_t{ 2 }, targets.size());
            VERIFY_ARE_EQUAL(size_t{ 1 }, static_cast<size_t>(std::count_if(targets.begin(), targets.end(),
                [&key](auto const& target) { return target.Key == key; })));
            DeviceMasterVolume volume;
            volume.Targets(targets);
            size_t sends{};
            VERIFY_IS_TRUE(volume.Request(key, 50, [&](DeviceMasterTarget const& target, uint16_t)
            {
                VERIFY_IS_TRUE(target.Endpoint == output);
                auto const connection = prepared.find({ target.Endpoint.Name, target.Endpoint.Id });
                VERIFY_IS_TRUE(connection != prepared.end());
                if (connection != prepared.end())
                {
                    VERIFY_ARE_EQUAL(target.Key.first, connection->second);
                    ++sends;
                }
            }));
            VERIFY_ARE_EQUAL(size_t{ 1 }, sends);
            std::reverse(sequence.Tracks.begin(), sequence.Tracks.end());
        }
    }

    TEST_METHOD(ChordOnlyOutputRequiresAnActiveEnabledResolvedDestination)
    {
        Sequence sequence;
        EndpointRef chords{ L"Default output", L"saved" };
        EndpointKey const resolve = [](EndpointRef const& endpoint)
            { return endpoint.Id == L"absent" ? L"" : L"resolved"; };
        auto const active = DeviceMasterTargets(sequence, {}, chords, resolve);
        VERIFY_ARE_EQUAL(size_t{ 1 }, active.size());
        VERIFY_IS_TRUE(active[0].Endpoint == chords);
        VERIFY_IS_TRUE(active[0].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 0 } }));
        VERIFY_IS_TRUE(DeviceMasterTargets(sequence, {}, {}, resolve).empty());
        VERIFY_IS_TRUE(DeviceMasterTargets(sequence, {}, { L"Missing", L"absent" }, resolve).empty());
        StudioInputs inputs;
        inputs.Ports.push_back({ { L"Port alias", L"old" }, 0, false, true });
        VERIFY_IS_TRUE(DeviceMasterTargets(sequence, inputs, chords, resolve).empty());
    }

    TEST_METHOD(ChordsKeepTheirOwnMasterBesideOtherDevicesOrGroups)
    {
        EndpointRef chords{ L"Default output", L"chords" };
        EndpointKey const resolve = [](EndpointRef const& endpoint) { return endpoint.Id; };
        for (auto const& endpoint : { chords, EndpointRef{ L"Other output", L"other" } })
        {
            Sequence sequence;
            sequence.Tracks = { OutputTrack(L"track", endpoint, 5) };
            auto const targets = DeviceMasterTargets(sequence, {}, chords, resolve);
            VERIFY_ARE_EQUAL(size_t{ 2 }, targets.size());
            VERIFY_IS_TRUE(targets[0].Key == (DeviceMasterKey{ endpoint.Id, uint8_t{ 5 } }));
            VERIFY_IS_TRUE(targets[1].Key == (DeviceMasterKey{ chords.Id, uint8_t{ 0 } }));
            auto const off = DeviceMasterTargets(sequence, {}, {}, resolve);
            VERIFY_ARE_EQUAL(size_t{ 1 }, off.size());
            VERIFY_IS_TRUE(off[0] == targets[0]);
        }
    }

    TEST_METHOD(ChordsDeduplicateTracksAndOtherRealOutputRoutes)
    {
        EndpointRef trackOutput{ L"Track output", L"track" };
        EndpointRef chords{ L"Default output", L"chords" };
        Sequence sequence;
        sequence.Tracks = { OutputTrack(L"track", trackOutput, 0) };
        StudioInputs inputs;
        inputs.Metronome = { L"Metronome output", L"metronome" };
        inputs.TimeCode = { L"Time code output", L"timecode" };
        inputs.TimeCodeGroup = 6;
        DeviceSyncSetting clock;
        clock.Endpoint = { L"Clock output", L"clock" };
        clock.Group = 5;
        clock.Sync.Clock = true;
        inputs.Sync.push_back(clock);
        auto inactiveClock = clock;
        inactiveClock.Group = 7;
        inactiveClock.Sync.Clock = false;
        inputs.Sync.push_back(inactiveClock);
        inputs.FollowedClock = { L"Clock input", L"input" };
        inputs.FollowedClockGroup = 8;
        inputs.TransposeSource = inputs.FollowedClock;
        inputs.TransposeSourceGroup = 9;
        auto const targets = DeviceMasterTargets(sequence, inputs, chords,
            [](EndpointRef const&) { return L"resolved"; });
        VERIFY_ARE_EQUAL(size_t{ 3 }, targets.size());
        VERIFY_IS_TRUE(targets[0].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 0 } }));
        VERIFY_IS_TRUE(targets[0].Endpoint == trackOutput);
        VERIFY_IS_TRUE(targets[1].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 5 } }));
        VERIFY_IS_TRUE(targets[1].Endpoint == clock.Endpoint);
        VERIFY_IS_TRUE(targets[2].Key == (DeviceMasterKey{ L"resolved", uint8_t{ 6 } }));
        VERIFY_IS_TRUE(targets[2].Endpoint == inputs.TimeCode);
        DeviceMasterVolume volume;
        volume.Targets(targets);
        size_t sends{};
        VERIFY_IS_TRUE(volume.Request(targets[0].Key, 50, [&](DeviceMasterTarget const& target, uint16_t)
        {
            VERIFY_IS_TRUE(target == targets[0]);
            ++sends;
        }));
        VERIFY_ARE_EQUAL(size_t{ 1 }, sends);
    }

    TEST_METHOD(TargetChangesNeverReplayRequests)
    {
        DeviceMasterVolume volume;
        DeviceMasterTarget first{ { L"Device", L"saved" }, { L"resolved", uint8_t{ 0 } } };
        DeviceMasterTarget second{ first.Endpoint, { L"resolved", uint8_t{ 5 } } };
        std::vector<std::pair<DeviceMasterKey, uint16_t>> requests;
        auto const send = [&requests](DeviceMasterTarget const& target, uint16_t value)
            { requests.emplace_back(target.Key, value); };
        volume.Targets({ first, second });
        VERIFY_IS_FALSE(volume.Requested(first.Key).has_value());
        VERIFY_IS_TRUE(volume.Request(first.Key, 50, send));
        VERIFY_ARE_EQUAL(size_t{ 1 }, requests.size());
        VERIFY_ARE_EQUAL(uint16_t{ 8192 }, requests[0].second);
        VERIFY_IS_TRUE(requests[0].first == first.Key);
        VERIFY_IS_FALSE(volume.Requested(second.Key).has_value());
        volume.Targets({});
        VERIFY_IS_FALSE(volume.Request(first.Key, 0, send));
        volume.Targets({ first, second });
        VERIFY_ARE_EQUAL(size_t{ 1 }, requests.size());
        VERIFY_ARE_EQUAL(uint16_t{ 8192 }, volume.Requested(first.Key).value());
        VERIFY_IS_TRUE(volume.Request(second.Key, 100, send));
        VERIFY_ARE_EQUAL(size_t{ 2 }, requests.size());
        VERIFY_IS_TRUE(requests[1].first == second.Key);
        VERIFY_ARE_EQUAL(uint16_t{ 16383 }, requests[1].second);
        DeviceMasterVolume reopenedProcess;
        reopenedProcess.Targets({ first });
        VERIFY_IS_FALSE(reopenedProcess.Requested(first.Key).has_value());
    }

    TEST_METHOD(InvalidRequestsDoNotChangeStateOrCallTheSender)
    {
        DeviceMasterVolume volume;
        DeviceMasterTarget target{ { L"Device", L"saved" }, { L"resolved", uint8_t{ 0 } } };
        volume.Targets({ target });
        size_t calls{};
        auto const send = [&calls](auto const&, uint16_t) { ++calls; };
        for (auto value : { -1.0, 100.1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
        {
            VERIFY_IS_FALSE(volume.Request(target.Key, value, send));
        }
        VERIFY_IS_FALSE(volume.Request({ L"other device", uint8_t{ 0 } }, 50, send));
        VERIFY_IS_FALSE(volume.Request({ L"resolved", uint8_t{ 1 } }, 50, send));
        VERIFY_ARE_EQUAL(size_t{ 0 }, calls);
        VERIFY_IS_FALSE(volume.Requested(target.Key).has_value());
        VERIFY_IS_TRUE(volume.Request(target.Key, 0, send));
        VERIFY_ARE_EQUAL(size_t{ 1 }, calls);
        VERIFY_ARE_EQUAL(uint16_t{ 0 }, volume.Requested(target.Key).value());
    }

    TEST_METHOD(StandardMasterVolumeUsesOnlyTheAddressedGroup)
    {
        struct Apartment
        {
            Apartment() { winrt::init_apartment(winrt::apartment_type::multi_threaded); }
            ~Apartment() { winrt::uninit_apartment(); }
        } apartment;
        for (auto const group : { uint8_t{ 0 }, uint8_t{ 5 }, uint8_t{ 15 } })
        {
            auto const low = DeviceMasterMessage(group, 0);
            auto const middle = DeviceMasterMessage(group, 8192);
            auto const high = DeviceMasterMessage(group, 16383);
            VERIFY_ARE_EQUAL(0x30067F7Fu | (static_cast<uint32_t>(group) << 24), low[0]);
            VERIFY_ARE_EQUAL(low[0], middle[0]);
            VERIFY_ARE_EQUAL(low[0], high[0]);
            VERIFY_ARE_EQUAL(0x04010000u, low[1]);
            VERIFY_ARE_EQUAL(0x04010040u, middle[1]);
            VERIFY_ARE_EQUAL(0x04017F7Fu, high[1]);
        }
    }
};
