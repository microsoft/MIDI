// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MidiAppSettings.h"

namespace midikeyboard
{
    // appearance and window placement live in the shared base, but stay reachable through the
    // app's own namespace so call sites read the same
    using midiapp::AppTheme;
    using midiapp::WindowBackdrop;
    using midiapp::WindowPlacementInfo;

    enum class RibbonPosition : int32_t
    {
        Left = 0,
        Right = 1,
        Disabled = 2
    };

    enum class KeyPressureMode : int32_t
    {
        Off = 0,

        // MIDI 2.0 registered per-note controller, controller number below
        PerNoteController = 1,

        // one value for the whole channel
        ChannelPressure = 2,

        // one value per sounding note
        PolyPressure = 3,

        // CC 1, the same controller the mod ribbon uses
        ModWheel = 4
    };

    enum class VelocityMode : int32_t
    {
        // where on the key it was struck: the closer to the player, the harder
        KeyLocation = 0,

        // always the configured fixed velocity
        Fixed = 1,

        // no velocity sensitivity at all, every note at full scale
        Off = 2
    };

    enum class ArpeggiatorMode : int32_t
    {
        Off = 0,
        Up = 1,
        UpDown = 2,

        // up and down with the top and bottom notes played twice
        UpDownRepeat = 3,

        Down = 4,
        Random = 5,

        // the order the keys were pressed in
        AsPlayed = 6
    };

    enum class ArpeggiatorDivision : int32_t
    {
        Quarter = 0,
        Eighth = 1,
        EighthTriplet = 2,
        Sixteenth = 3,
        SixteenthTriplet = 4,
        ThirtySecond = 5
    };

    class AppSettings : public midiapp::MidiAppSettings
    {
    public:
        static AppSettings& Current() noexcept;

        void Load() noexcept;

        std::wstring const& EndpointDeviceId() const noexcept { return m_endpointDeviceId; }
        void EndpointDeviceId(std::wstring const& value) noexcept;

        // the endpoint's name when it was last seen, so it can still be shown while it is away
        std::wstring const& EndpointName() const noexcept { return m_endpointName; }
        void EndpointName(_In_ std::wstring const& value) noexcept;

        // user-facing numbers (1-16), not indexes
        uint32_t TransmitGroupNumber() const noexcept { return m_transmitGroupNumber; }
        void TransmitGroupNumber(uint32_t value) noexcept;

        uint32_t TransmitChannelNumber() const noexcept { return m_transmitChannelNumber; }
        void TransmitChannelNumber(uint32_t value) noexcept;

        // 1-128 as players count them; one less goes on the wire
        uint32_t ProgramNumber() const noexcept { return m_programNumber; }
        void ProgramNumber(uint32_t value) noexcept;

        uint32_t BankMsb() const noexcept { return m_bankMsb; }
        void BankMsb(uint32_t value) noexcept;

        uint32_t BankLsb() const noexcept { return m_bankLsb; }
        void BankLsb(uint32_t value) noexcept;

        // resend the bank and program the next time the app starts on this same endpoint
        bool SendPatchOnStartup() const noexcept { return m_sendPatchOnStartup; }
        void SendPatchOnStartup(bool value) noexcept;

        // show the device's programs grouped by category rather than as one list. Only offered
        // when the device publishes categories, so this can be true with nothing to group.
        bool ProgramsByCategory() const noexcept { return m_programsByCategory; }
        void ProgramsByCategory(bool value) noexcept;

        // Keep asking for programs over MIDI-CI while nothing has answered, so a device started
        // after this app is still found. Off means the question is asked once per connection.
        bool RetryProgramListQuery() const noexcept { return m_retryProgramListQuery; }
        void RetryProgramListQuery(bool value) noexcept;

        // Whether this app takes part in MIDI-CI at all: asking a device for its programs and
        // answering a Discovery. Off means it sends and answers no MIDI-CI SysEx.
        bool UseMidiCi() const noexcept { return m_useMidiCi; }
        void UseMidiCi(_In_ bool value) noexcept;

        // Starting the app on its own brings an open keyboard window forward instead of opening
        // another. A launch that names a destination always opens a window.
        bool SingleWindow() const noexcept { return m_singleWindow; }
        void SingleWindow(_In_ bool value) noexcept;

        // octave of the leftmost C, in the numbering where note 60 is C3
        int32_t BaseOctave() const noexcept { return m_baseOctave; }
        void BaseOctave(int32_t value) noexcept;

        uint32_t OctaveCount() const noexcept { return m_octaveCount; }
        void OctaveCount(uint32_t value) noexcept;

        // The keys never get narrower than this. When the window cannot hold them all at this
        // width the keyboard scrolls instead of shrinking, because a key too narrow to hit with
        // a finger is worse than a keyboard you have to scroll.
        uint32_t MinimumWhiteKeyWidth() const noexcept { return m_minimumWhiteKeyWidth; }
        void MinimumWhiteKeyWidth(uint32_t value) noexcept;

        int32_t Transpose() const noexcept { return m_transpose; }
        void Transpose(int32_t value) noexcept;

        RibbonPosition Ribbons() const noexcept { return m_ribbons; }
        void Ribbons(RibbonPosition value) noexcept;

        KeyPressureMode KeyPressure() const noexcept { return m_keyPressure; }
        void KeyPressure(KeyPressureMode value) noexcept;

        uint32_t PerNoteControllerIndex() const noexcept { return m_perNoteControllerIndex; }
        void PerNoteControllerIndex(uint32_t value) noexcept;

        VelocityMode Velocity() const noexcept { return m_velocity; }
        void Velocity(VelocityMode value) noexcept;

        uint32_t VelocityMinimum() const noexcept { return m_velocityMinimum; }
        void VelocityMinimum(uint32_t value) noexcept;

        uint32_t VelocityMaximum() const noexcept { return m_velocityMaximum; }
        void VelocityMaximum(uint32_t value) noexcept;

        uint32_t FixedVelocity() const noexcept { return m_fixedVelocity; }
        void FixedVelocity(uint32_t value) noexcept;

        bool ShowComputerKeys() const noexcept { return m_showComputerKeys; }
        void ShowComputerKeys(bool value) noexcept;

        // Which keyboard layout's letters are drawn on the keys, as an HKL in 32 bits. Zero
        // means follow whatever layout Windows is using, which is the default. Only the
        // labels depend on it: the notes are mapped by physical key, so they land in the same
        // place on every layout.
        uint32_t ComputerKeyboardLayout() const noexcept { return m_computerKeyboardLayout; }
        void ComputerKeyboardLayout(uint32_t value) noexcept;

        bool ShowNoteNames() const noexcept { return m_showNoteNames; }
        void ShowNoteNames(bool value) noexcept;

        // Drum names on the keys, when the device says the channel uses the MIDI-CI Default Drum
        // Note Map. On unless turned off.
        bool ShowDrumNames() const noexcept { return m_showDrumNames; }
        void ShowDrumNames(_In_ bool value) noexcept;

        ArpeggiatorMode Arpeggiator() const noexcept { return m_arpeggiator; }
        void Arpeggiator(ArpeggiatorMode value) noexcept;

        uint32_t ArpeggiatorBpm() const noexcept { return m_arpeggiatorBpm; }
        void ArpeggiatorBpm(uint32_t value) noexcept;

        ArpeggiatorDivision ArpeggiatorRate() const noexcept { return m_arpeggiatorRate; }
        void ArpeggiatorRate(ArpeggiatorDivision value) noexcept;

        // Keys keep sounding after they are released. Pressing a latched key again lets it go,
        // and turning the latch off releases everything it is holding. It applies with or
        // without the arpeggiator running.
        bool Latch() const noexcept { return m_latch; }
        void Latch(bool value) noexcept;

        // Off means the keys' built-in look. Colors are 0xAARRGGBB.
        bool UseCustomWhiteKeyColor() const noexcept { return m_useCustomWhiteKeyColor; }
        void UseCustomWhiteKeyColor(_In_ bool value) noexcept;

        uint32_t WhiteKeyColorArgb() const noexcept { return m_whiteKeyColorArgb; }
        void WhiteKeyColorArgb(_In_ uint32_t value) noexcept;

        bool UseCustomBlackKeyColor() const noexcept { return m_useCustomBlackKeyColor; }
        void UseCustomBlackKeyColor(_In_ bool value) noexcept;

        uint32_t BlackKeyColorArgb() const noexcept { return m_blackKeyColorArgb; }
        void BlackKeyColorArgb(_In_ uint32_t value) noexcept;

        static constexpr int32_t MinimumBaseOctave = -2;
        static constexpr int32_t MaximumBaseOctave = 8;
        static constexpr uint32_t MinimumOctaveCount = 1;
        static constexpr uint32_t MaximumOctaveCount = 10;
        static constexpr uint32_t SmallestWhiteKeyWidth = 12;
        static constexpr uint32_t LargestWhiteKeyWidth = 400;
        static constexpr uint32_t DefaultWhiteKeyWidth = 90;
        static constexpr int32_t MinimumTranspose = -24;
        static constexpr int32_t MaximumTranspose = 24;
        static constexpr uint32_t MinimumBpm = 20;
        static constexpr uint32_t MaximumBpm = 400;

        // MIDI 1.0 style velocity numbers, which is how players think about them. They are
        // scaled up to the 16 bit MIDI 2.0 range on the way out.
        static constexpr uint32_t MinimumVelocity = 1;
        static constexpr uint32_t MaximumVelocity = 127;

        static constexpr uint32_t MinimumProgramNumber = 1;
        static constexpr uint32_t MaximumProgramNumber = 128;
        static constexpr uint32_t MaximumBankByte = 127;

        // where the pickers start: close enough to the built-in keys that turning a custom
        // color on changes nothing until a color is picked
        static constexpr uint32_t DefaultWhiteKeyColorArgb = 0xFFFCFCFC;
        static constexpr uint32_t DefaultBlackKeyColorArgb = 0xFF101012;

    private:
        AppSettings() noexcept;

        std::wstring m_endpointDeviceId{};
        std::wstring m_endpointName{};
        uint32_t m_transmitGroupNumber{ 1 };
        uint32_t m_transmitChannelNumber{ 1 };

        uint32_t m_programNumber{ 1 };
        uint32_t m_bankMsb{ 0 };
        uint32_t m_bankLsb{ 0 };
        bool m_sendPatchOnStartup{ false };
        bool m_programsByCategory{ false };
        bool m_retryProgramListQuery{ true };
        bool m_useMidiCi{ true };
        bool m_singleWindow{ true };

        int32_t m_baseOctave{ 1 };

        // three octaves is the most that still leaves the keys playable at the default window
        // size; a wider window is what earns more of them
        uint32_t m_octaveCount{ 3 };

        uint32_t m_minimumWhiteKeyWidth{ DefaultWhiteKeyWidth };

        int32_t m_transpose{ 0 };

        RibbonPosition m_ribbons{ RibbonPosition::Left };

        KeyPressureMode m_keyPressure{ KeyPressureMode::PolyPressure };
        uint32_t m_perNoteControllerIndex{ 1 };

        VelocityMode m_velocity{ VelocityMode::KeyLocation };
        uint32_t m_velocityMinimum{ 30 };
        uint32_t m_velocityMaximum{ 127 };
        uint32_t m_fixedVelocity{ 100 };

        bool m_showComputerKeys{ true };
        bool m_showNoteNames{ true };
        bool m_showDrumNames{ true };

        uint32_t m_computerKeyboardLayout{ 0 };

        ArpeggiatorMode m_arpeggiator{ ArpeggiatorMode::Off };
        uint32_t m_arpeggiatorBpm{ 120 };
        ArpeggiatorDivision m_arpeggiatorRate{ ArpeggiatorDivision::Sixteenth };

        bool m_latch{ false };

        bool m_useCustomWhiteKeyColor{ false };
        uint32_t m_whiteKeyColorArgb{ DefaultWhiteKeyColorArgb };
        bool m_useCustomBlackKeyColor{ false };
        uint32_t m_blackKeyColorArgb{ DefaultBlackKeyColorArgb };
    };
}
