// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Listens to the endpoints that feed a response curve step and hands the notes, controller values
// and pressures it hears to the window. It is what draws the orange dot and the bars on the graph and
// what Learn uses. It never sends anything on.
//
// The messages arrive on the service's thread, so they are collected and handed over in batches on
// the window's thread: a busy controller can't flood the window with one call for each message.

#include "ResponseCurveStep.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace midipatchbay
{
    struct CurveMessage
    {
        CurveReshape Kind{ CurveReshape::Velocity };

        // The note or controller number. 0 for pressure.
        uint8_t Number{ 0 };

        // The count that was sent, and the largest count its message could carry: 127 for MIDI 1.0,
        // 65,535 for a MIDI 2.0 velocity and 4,294,967,295 for a MIDI 2.0 value.
        uint32_t Raw{ 0 };
        uint32_t Maximum{ 127 };

        double Fraction() const noexcept
        {
            return Maximum == 0 ? 0.0 : static_cast<double>(Raw) / static_cast<double>(Maximum);
        }

        bool SevenBit() const noexcept
        {
            return Maximum <= 127;
        }
    };

    // Reads one message the way the step does. Returns false for anything the step leaves alone: a
    // note off, a MIDI 1.0 note on at velocity 0, and every other kind of message.
    bool ReadCurveMessage(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _Out_ CurveMessage& message) noexcept;

    class CurveListener : public std::enable_shared_from_this<CurveListener>
    {
    public:
        // Called on the window's thread with every message heard since the last call.
        using Handler = std::function<void(std::vector<CurveMessage> const&)>;

        static std::shared_ptr<CurveListener> Create(
            _In_ winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
            _In_ Handler handler);

        ~CurveListener();

        // Opens each source, off the window's thread, and then tells the window how many it could
        // listen to. Nothing is heard until then.
        winrt::fire_and_forget StartAsync(
            _In_ std::vector<std::wstring> sources,
            _In_ std::function<void(uint32_t)> done);

        void Stop() noexcept;

    private:
        CurveListener() = default;

        struct Shared
        {
            std::mutex Lock{};
            std::vector<CurveMessage> Pending{};
            bool Scheduled{ false };
            bool Closed{ false };
        };

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_queue{ nullptr };
        Handler m_handler{};
        std::shared_ptr<Shared> m_shared{ std::make_shared<Shared>() };
        midi2::MidiSession m_session{ nullptr };
        uint64_t m_generation{ 0 };
    };
}
