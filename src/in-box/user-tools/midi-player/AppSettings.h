// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"
#include "RollZoom.h"

namespace midiplayer
{
    // appearance and window placement live in the shared base, but stay reachable through the
    // app's own namespace so call sites read the same
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        void Load() noexcept;

        // The endpoint last played to. Empty on a first run, which is when the in-box synth is
        // chosen instead.
        std::wstring const& LastEndpointDeviceId() const noexcept { return m_lastEndpointDeviceId; }
        void LastEndpointDeviceId(_In_ std::wstring const& value) noexcept;

        uint8_t GroupIndex() const noexcept { return m_groupIndex; }
        void GroupIndex(uint8_t value) noexcept;

        bool RepeatQueue() const noexcept { return m_repeatQueue; }
        void RepeatQueue(bool value) noexcept;

        bool ShowQueue() const noexcept { return m_showQueue; }
        void ShowQueue(bool value) noexcept;

        // False for the track roll, true for the falling notes and keyboard.
        bool KeyboardView() const noexcept { return m_keyboardView; }
        void KeyboardView(bool value) noexcept;

        // Whether resuming or moving the position starts again the notes that should already be
        // sounding. Off until the customer turns it on, because restarting a note part way
        // through suits organ stops and pads but not piano or drums.
        bool ChaseHeldNotes() const noexcept { return m_chaseHeldNotes; }
        void ChaseHeldNotes(_In_ bool value) noexcept;

        // Whether General MIDI System On goes out before each file starts. Off until the customer
        // turns it on: it clears anything set up by hand on the instrument, and not every output
        // is a General MIDI synthesizer.
        bool GmResetBeforeEachFile() const noexcept { return m_gmResetBeforeEachFile; }
        void GmResetBeforeEachFile(_In_ bool value) noexcept;

        // Index into RollZoomScales: how much of the song the note views show.
        uint32_t RollZoomStep() const noexcept { return m_rollZoomStep; }
        void RollZoomStep(_In_ uint32_t value) noexcept;

    private:
        AppSettings() noexcept;

        std::wstring m_lastEndpointDeviceId{};
        uint8_t m_groupIndex{ 0 };
        bool m_repeatQueue{ false };
        bool m_showQueue{ true };
        bool m_keyboardView{ false };
        bool m_chaseHeldNotes{ false };
        bool m_gmResetBeforeEachFile{ false };
        uint32_t m_rollZoomStep{ DefaultRollZoomStep };
    };
}
