// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"

#include "CalcMessages.h"
#include "CalcPitch.h"
#include "CalcTempo.h"
#include "CalcTimecode.h"
#include "StringInstruments.h"

namespace midimultitool
{
    // appearance and window placement live in the shared base, but stay reachable through the
    // app's own namespace so call sites read the same
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    // The pages. The value is saved, so only add; the navigation sets its own order.
    enum class MultitoolPage : int32_t
    {
        Tempo = 0,
        Pitch = 1,
        Midi2 = 2,
        WindowsTime = 3,
        History = 4,
        Timecode = 5,
        Chords = 6,
        Translate = 7,
        Fifths = 8,
        Strings = 9,
        ChordChart = 10,
        UmpFields = 11,
    };

    inline constexpr MultitoolPage LastMultitoolPage = MultitoolPage::UmpFields;

    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        // The app was Windows MIDI Calculator until December 2026. Moves that app's settings and
        // history to where this one keeps them, once, when this one has none yet.
        static void MoveFromCalculator() noexcept;

        void Load() noexcept;

        // ---- the session values every page reads ----

        double Tempo() const noexcept { return m_tempo; }
        void Tempo(double value) noexcept;

        midicalc::Meter Meter() const noexcept { return m_meter; }
        void Meter(midicalc::Meter value) noexcept;

        double SampleRate() const noexcept { return m_sampleRate; }
        void SampleRate(double value) noexcept;

        double ReferenceHertz() const noexcept { return m_referenceHertz; }
        void ReferenceHertz(double value) noexcept;

        midicalc::FrameRate FrameRate() const noexcept { return m_frameRate; }
        void FrameRate(midicalc::FrameRate value) noexcept;

        void ResetSession() noexcept;

        // ---- tuning and naming ----

        midicalc::Temperament Temperament() const noexcept { return m_temperament; }
        void Temperament(midicalc::Temperament value) noexcept;

        int32_t TemperamentRoot() const noexcept { return m_temperamentRoot; }
        void TemperamentRoot(int32_t value) noexcept;

        // The octave middle C is named in: the shared middle C setting (MiddleC.h), which
        // Settings changes.
        uint8_t MiddleCOctave() const noexcept;

        midicalc::Tuning Tuning() const noexcept { return { m_referenceHertz, m_temperament, m_temperamentRoot }; }

        // ---- everything else ----

        uint32_t TicksPerQuarterNote() const noexcept { return m_ticksPerQuarterNote; }
        void TicksPerQuarterNote(uint32_t value) noexcept;

        MultitoolPage LastPage() const noexcept { return m_lastPage; }
        void LastPage(MultitoolPage value) noexcept;

        // ---- MIDI messages ----

        // how every message panel shows messages
        midicalc::MessageFormat MessageFormat() const noexcept { return m_messageFormat; }
        void MessageFormat(midicalc::MessageFormat value) noexcept;

        // where Play sends: an endpoint device id (empty for none), and the group and channel,
        // counted from 0
        std::wstring const& OutputEndpointId() const noexcept { return m_outputEndpointId; }
        void OutputEndpointId(_In_ std::wstring const& value) noexcept;

        // the device's name when it was picked, to show before the device list has been read
        std::wstring const& OutputEndpointName() const noexcept { return m_outputEndpointName; }
        void OutputEndpointName(_In_ std::wstring const& value) noexcept;

        midicalc::MessageAddress OutputAddress() const noexcept { return m_outputAddress; }
        void OutputAddress(midicalc::MessageAddress value) noexcept;

        // what the Multitool listens to for notes and MIDI Clock, and its name when it was picked
        std::wstring const& InputEndpointId() const noexcept { return m_inputEndpointId; }
        void InputEndpointId(_In_ std::wstring const& value) noexcept;
        std::wstring const& InputEndpointName() const noexcept { return m_inputEndpointName; }
        void InputEndpointName(_In_ std::wstring const& value) noexcept;

        // ---- guitar and strings ----

        int32_t StringTuning() const noexcept { return m_stringTuning; }
        void StringTuning(_In_ int32_t value) noexcept;

        int32_t Capo() const noexcept { return m_capo; }
        void Capo(_In_ int32_t value) noexcept;

        // the nut to the bridge, in millimeters
        double ScaleLength() const noexcept { return m_scaleLength; }
        void ScaleLength(_In_ double value) noexcept;

        // MIDI 1.0's 1 to 127, for the notes Play sends and the messages show
        uint8_t Velocity() const noexcept { return m_velocity; }
        void Velocity(uint8_t value) noexcept;

        // ---- chords ----

        // What a chord does, in the words a music theory class uses (Tonic, Dominant, resolves),
        // or in plain words (Home, Tension, pulls home). The same setting as Windows MIDI
        // Sequencer's, kept for each app.
        bool ChordTheoryTerms() const noexcept { return m_chordTheoryTerms; }
        void ChordTheoryTerms(_In_ bool value) noexcept;

        static constexpr double DefaultTempo = 120.0;
        static constexpr double DefaultScaleLength = 648.0;
        static constexpr double DefaultSampleRate = 48000.0;
        static constexpr double MinimumSampleRate = 1000.0;
        static constexpr double MaximumSampleRate = 1536000.0;
        static constexpr double MinimumReferenceHertz = 300.0;
        static constexpr double MaximumReferenceHertz = 600.0;

        // the same as the Windows MIDI Sequencer
        static constexpr uint32_t DefaultTicksPerQuarterNote = 960;

    private:
        AppSettings() noexcept;

        void WriteDouble(_In_ std::wstring_view name, _In_ double value) const noexcept;
        double ReadDouble(_In_ std::wstring_view name, _In_ double defaultValue, _In_ double minimum, _In_ double maximum) const noexcept;

        void MoveLegacyMiddleC() noexcept;

        double m_tempo{ DefaultTempo };
        midicalc::Meter m_meter{};
        double m_sampleRate{ DefaultSampleRate };
        double m_referenceHertz{ midicalc::DefaultReferenceHertz };
        midicalc::FrameRate m_frameRate{ midicalc::DefaultFrameRate };

        midicalc::Temperament m_temperament{ midicalc::Temperament::Equal };
        int32_t m_temperamentRoot{ 0 };

        uint32_t m_ticksPerQuarterNote{ DefaultTicksPerQuarterNote };
        MultitoolPage m_lastPage{ MultitoolPage::Tempo };

        midicalc::MessageFormat m_messageFormat{ midicalc::MessageFormat::Midi2 };
        std::wstring m_outputEndpointId{};
        std::wstring m_outputEndpointName{};
        std::wstring m_inputEndpointId{};
        std::wstring m_inputEndpointName{};
        midicalc::MessageAddress m_outputAddress{};
        uint8_t m_velocity{ 100 };
        int32_t m_stringTuning{ 0 };
        int32_t m_capo{ 0 };
        double m_scaleLength{ DefaultScaleLength };
        bool m_chordTheoryTerms{ true };
    };
}
