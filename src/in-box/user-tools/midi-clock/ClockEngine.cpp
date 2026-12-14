// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ClockEngine.h"
#include "StringResources.h"

namespace res = ::midiclock::resources;

namespace midiclock
{
    ClockEngine::~ClockEngine() noexcept
    {
        StopAll();

        try
        {
            midi2::MidiSession session{ nullptr };

            {
                std::lock_guard<std::mutex> const guard{ m_lock };
                session = std::move(m_session);
                m_session = nullptr;
            }

            if (session != nullptr)
            {
                session.Close();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the MIDI session.")
    }

    _Use_decl_annotations_
    std::map<std::wstring, ClockStartResult> ClockEngine::Start(
        std::vector<ClockStartRequest> const& requests) noexcept
    {
        std::map<std::wstring, ClockStartResult> results{};

        try
        {
            if (requests.empty())
            {
                return results;
            }

            std::lock_guard<std::mutex> const operationGuard{ m_operationLock };

            if (!midi2::MidiApi::EnsureServiceAvailable())
            {
                for (auto const& request : requests)
                {
                    results[request.Id] = ClockStartResult::ServiceUnavailable;
                }

                return results;
            }

            midi2::MidiSession session{ nullptr };

            {
                std::lock_guard<std::mutex> const guard{ m_lock };
                session = m_session;
            }

            if (session == nullptr)
            {
                session = midi2::MidiSession::Create(res::GetString(L"AppDisplayName"));

                std::lock_guard<std::mutex> const guard{ m_lock };
                m_session = session;
            }

            if (session == nullptr)
            {
                for (auto const& request : requests)
                {
                    results[request.Id] = ClockStartResult::SessionFailed;
                }

                return results;
            }

            // A clock that is started again is stopped first.
            {
                std::vector<RunningClock> replaced{};

                {
                    std::lock_guard<std::mutex> const guard{ m_lock };

                    for (auto const& request : requests)
                    {
                        auto const entry = m_running.find(request.Id);

                        if (entry != m_running.end())
                        {
                            replaced.push_back(std::move(entry->second));
                            m_running.erase(entry);
                        }
                    }
                }

                StopAndDisconnect(session, replaced);
            }

            // Everything that can fail or block happens here, before a single generator is
            // started, so the shared origin below is not spent waiting on the service.
            std::map<std::wstring, RunningClock> ready{};

            for (auto const& request : requests)
            {
                if (request.Id.empty())
                {
                    continue;
                }

                if (request.EndpointDeviceId.empty() || request.GroupIndexes.empty())
                {
                    results[request.Id] = ClockStartResult::NoEndpointChosen;
                    continue;
                }

                RunningClock clock{};

                clock.Connection = session.CreateEndpointConnection(
                    winrt::hstring{ request.EndpointDeviceId });

                if (clock.Connection == nullptr || !clock.Connection.Open())
                {
                    if (clock.Connection != nullptr)
                    {
                        session.DisconnectEndpointConnection(clock.Connection.ConnectionId());
                    }

                    results[request.Id] = ClockStartResult::ConnectionFailed;
                    continue;
                }

                midiapp::BeatClockGeneratorOptions options{};

                options.BeatsPerMinute = request.BeatsPerMinute;
                options.PulsesPerQuarterNote = request.PulsesPerQuarterNote;
                options.GroupIndexes = request.GroupIndexes;
                options.SendStartMessage = request.SendStartStop;
                options.SendStopMessage = request.SendStartStop;
                options.ClockRatioNumerator = request.ClockRatioNumerator;
                options.ClockRatioDenominator = request.ClockRatioDenominator;
                options.SwingPercent = request.SwingPercent;
                options.SwingSubdivision = request.SwingSubdivision;
                options.OffsetMilliseconds = request.OffsetMilliseconds;

                if (request.Kind == ClockKind::TimeCode)
                {
                    midiapp::TimeCodeGeneratorOptions timeCodeOptions{};

                    timeCodeOptions.FrameRate = request.FrameRate;
                    timeCodeOptions.StartPosition = request.StartTimeCode;
                    timeCodeOptions.GroupIndexes = request.GroupIndexes;
                    timeCodeOptions.SendFullFrameMessages = request.SendFullFrameMessages;
                    timeCodeOptions.OffsetMilliseconds = request.OffsetMilliseconds;

                    clock.TimeCode = std::make_unique<midiapp::TimeCodeGenerator>(
                        clock.Connection, timeCodeOptions);
                }
                else
                {
                    clock.Generator = std::make_unique<midiapp::BeatClockGenerator>(clock.Connection, options);
                }

                ready[request.Id] = std::move(clock);
            }

            if (ready.empty())
            {
                return results;
            }

            // A clock asked to play early takes its offset off the shared origin, so the origin
            // has to sit far enough ahead that the earliest of them is still in the future.
            double earliestOffset{ 0.0 };

            for (auto const& request : requests)
            {
                if (request.OffsetMilliseconds < earliestOffset)
                {
                    earliestOffset = request.OffsetMilliseconds;
                }
            }

            // One instant for the whole batch. Queuing a generator is only a thread creation,
            // so the lead only has to cover that, not the service calls above. That's also why
            // the generators can be started under the lock the UI thread takes to change them.
            auto const origin = midi2::MidiClock::Now()
                + midiapp::BeatClockGenerator::SuggestedStartLeadTicks()
                + midiapp::BeatClockGenerator::OffsetMillisecondsToTicks(earliestOffset);

            {
                std::lock_guard<std::mutex> const guard{ m_lock };

                for (auto& [id, clock] : ready)
                {
                    if (clock.Generator != nullptr)
                    {
                        clock.Generator->Start(origin);
                        results[id] = ClockStartResult::Success;
                    }
                    else if (clock.TimeCode != nullptr)
                    {
                        clock.TimeCode->Start(origin);
                        results[id] = ClockStartResult::Success;
                    }

                    m_running[id] = std::move(clock);
                }
            }

            MIDIAPP_LOG_INFO(L"Clocks started.");
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to start one or more clocks.")

        return results;
    }

    _Use_decl_annotations_
    void ClockEngine::StopAndDisconnect(
        midi2::MidiSession const& session,
        std::vector<RunningClock>& clocks) noexcept
    {
        uint64_t lastTimestamp{ 0 };

        for (auto& clock : clocks)
        {
            try
            {
                if (clock.Generator != nullptr)
                {
                    lastTimestamp = std::max(lastTimestamp, clock.Generator->Stop());
                    clock.Generator.reset();
                }
                else if (clock.TimeCode != nullptr)
                {
                    lastTimestamp = std::max(lastTimestamp, clock.TimeCode->Stop());
                    clock.TimeCode.reset();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to stop a clock cleanly.")
        }

        bool anyConnection{ false };

        for (auto const& clock : clocks)
        {
            anyConnection = anyConnection || clock.Connection != nullptr;
        }

        if (anyConnection)
        {
            // Pulses are already in the service queue, so closing the connection now would
            // cut them off along with the stop message that follows them.
            auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);

            while (midi2::MidiClock::Now() <= lastTimestamp &&
                std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }

            // the service still has to hand the last message on once its timestamp arrives
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        for (auto& clock : clocks)
        {
            try
            {
                if (clock.Connection != nullptr && session != nullptr)
                {
                    session.DisconnectEndpointConnection(clock.Connection.ConnectionId());
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to disconnect a clock's connection.")

            clock.Connection = nullptr;
        }

        clocks.clear();
    }

    _Use_decl_annotations_
    void ClockEngine::Stop(std::wstring const& id) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> const operationGuard{ m_operationLock };

            std::vector<RunningClock> stopping{};
            midi2::MidiSession session{ nullptr };

            {
                std::lock_guard<std::mutex> const guard{ m_lock };

                auto const entry = m_running.find(id);

                if (entry == m_running.end())
                {
                    return;
                }

                stopping.push_back(std::move(entry->second));
                m_running.erase(entry);
                session = m_session;
            }

            StopAndDisconnect(session, stopping);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop a clock cleanly.")
    }

    void ClockEngine::StopAll() noexcept
    {
        try
        {
            std::lock_guard<std::mutex> const operationGuard{ m_operationLock };

            std::vector<RunningClock> stopping{};
            midi2::MidiSession session{ nullptr };

            {
                std::lock_guard<std::mutex> const guard{ m_lock };

                stopping.reserve(m_running.size());

                for (auto& entry : m_running)
                {
                    stopping.push_back(std::move(entry.second));
                }

                m_running.clear();
                session = m_session;
            }

            StopAndDisconnect(session, stopping);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the clocks.")
    }

    _Use_decl_annotations_
    void ClockEngine::SetBeatsPerMinute(std::wstring const& id, double beatsPerMinute) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> const guard{ m_lock };

            auto const entry = m_running.find(id);

            if (entry != m_running.end() && entry->second.Generator != nullptr)
            {
                entry->second.Generator->BeatsPerMinute(beatsPerMinute);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the tempo of a running clock.")
    }

    _Use_decl_annotations_
    void ClockEngine::SetClockRatio(std::wstring const& id, int32_t numerator, int32_t denominator) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> const guard{ m_lock };

            auto const entry = m_running.find(id);

            if (entry != m_running.end() && entry->second.Generator != nullptr)
            {
                entry->second.Generator->ClockRatio(numerator, denominator);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the ratio of a running clock.")
    }

    _Use_decl_annotations_
    void ClockEngine::SetSwingPercent(std::wstring const& id, double swingPercent) noexcept
    {
        try
        {
            std::lock_guard<std::mutex> const guard{ m_lock };

            auto const entry = m_running.find(id);

            if (entry != m_running.end() && entry->second.Generator != nullptr)
            {
                entry->second.Generator->SwingPercent(swingPercent);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the swing of a running clock.")
    }

    _Use_decl_annotations_
    bool ClockEngine::IsRunning(std::wstring const& id) const noexcept
    {
        std::lock_guard<std::mutex> const guard{ m_lock };

        return m_running.find(id) != m_running.end();
    }

    _Use_decl_annotations_
    bool ClockEngine::TryGetTimeCodePosition(
        std::wstring const& id,
        midiapp::MidiTimeCodePosition& position) const noexcept
    {
        position = midiapp::MidiTimeCodePosition{};

        try
        {
            std::lock_guard<std::mutex> const guard{ m_lock };

            auto const entry = m_running.find(id);

            if (entry == m_running.end() || entry->second.TimeCode == nullptr)
            {
                return false;
            }

            position = entry->second.TimeCode->PositionAt(midi2::MidiClock::Now());

            return true;
        }
        catch (...)
        {
            return false;
        }
    }

    std::vector<std::wstring> ClockEngine::RunningIds() const noexcept
    {
        std::vector<std::wstring> ids{};

        try
        {
            std::lock_guard<std::mutex> const guard{ m_lock };

            for (auto const& entry : m_running)
            {
                ids.push_back(entry.first);
            }
        }
        catch (...)
        {
        }

        return ids;
    }
}
