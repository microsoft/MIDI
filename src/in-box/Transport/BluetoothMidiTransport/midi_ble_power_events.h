// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#ifndef MIDI_BLE_POWER_EVENTS_H
#define MIDI_BLE_POWER_EVENTS_H

// What the transport does when the system resumes from sleep or hibernate. Needs only the event
// type from WindowsMidiServices.h, with no Bluetooth or service dependency, so it is unit tested
// on its own.
namespace MidiBlePowerEvents
{
    struct ResumeWork
    {
        // The device's clock and this PC's were not compared while the PC slept, so the mapping
        // between them is rebuilt from the next packet.
        bool ResynchronizeIncomingClocks{ false };

        // The radio can stop the watchers and the peripheral's advertising across a sleep, and
        // nothing restarts them on their own.
        bool RestartStoppedDiscovery{ false };

        // Links Windows dropped for the sleep, and remembered devices still waiting to connect.
        bool ReconnectDroppedDevices{ false };

        bool Any() const noexcept
        {
            return ResynchronizeIncomingClocks || RestartStoppedDiscovery || ReconnectDroppedDevices;
        }

        void Merge(_In_ ResumeWork const& other) noexcept
        {
            ResynchronizeIncomingClocks = ResynchronizeIncomingClocks || other.ResynchronizeIncomingClocks;
            RestartStoppedDiscovery = RestartStoppedDiscovery || other.RestartStoppedDiscovery;
            ReconnectDroppedDevices = ReconnectDroppedDevices || other.ReconnectDroppedDevices;
        }
    };

    // Suspending needs nothing: Windows drops the links itself. ResumeSettled arrives after the
    // clocks have been tracking again for a while, so resetting them then would only throw away a
    // good mapping.
    inline ResumeWork WorkForPowerEvent(_In_ MidiSystemPowerEvent const powerEvent) noexcept
    {
        ResumeWork work{ };

        switch (powerEvent)
        {
        case MidiSystemPowerEvent_Resumed:
            work.ResynchronizeIncomingClocks = true;
            work.RestartStoppedDiscovery = true;
            work.ReconnectDroppedDevices = true;
            break;

        case MidiSystemPowerEvent_ResumeSettled:
            work.RestartStoppedDiscovery = true;
            work.ReconnectDroppedDevices = true;
            break;

        default:
            break;
        }

        return work;
    }

    // Work waiting for the worker. An event which is sent twice, or which arrives before the
    // worker has handled the one before it, merges into what is already waiting, so it is done
    // once. Not thread safe: the caller holds its queue lock.
    class PendingResumeWork
    {
    public:
        void Add(_In_ ResumeWork const& work) noexcept
        {
            m_work.Merge(work);
        }

        bool HasWork() const noexcept
        {
            return m_work.Any();
        }

        ResumeWork Take() noexcept
        {
            auto const work = m_work;

            m_work = { };

            return work;
        }

    private:
        ResumeWork m_work{ };
    };
}

#endif
