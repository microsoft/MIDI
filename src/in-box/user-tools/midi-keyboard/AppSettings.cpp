// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "MiddleC.h"
#include "KeyboardLayout.h"

namespace midikeyboard
{
    namespace
    {
        constexpr wchar_t SettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midikeyboard)";

        constexpr wchar_t ValueEndpointDeviceId[] = L"EndpointDeviceId";
        constexpr wchar_t ValueEndpointName[] = L"EndpointName";
        constexpr wchar_t ValueTransmitGroup[] = L"TransmitGroup";
        constexpr wchar_t ValueTransmitChannel[] = L"TransmitChannel";
        constexpr wchar_t ValueProgramNumber[] = L"ProgramNumber";
        constexpr wchar_t ValueBankMsb[] = L"BankMsb";
        constexpr wchar_t ValueBankLsb[] = L"BankLsb";
        constexpr wchar_t ValueSendPatchOnStartup[] = L"SendPatchOnStartup";
        constexpr wchar_t ValueProgramsByCategory[] = L"ProgramsByCategory";
        constexpr wchar_t ValueRetryProgramListQuery[] = L"RetryProgramListQuery";
        constexpr wchar_t ValueUseMidiCi[] = L"UseMidiCi";
        constexpr wchar_t ValueSingleWindow[] = L"SingleWindow";
        constexpr wchar_t ValueBaseOctave[] = L"BaseOctave";
        constexpr wchar_t ValueOctaveCount[] = L"OctaveCount";
        constexpr wchar_t ValueMinimumWhiteKeyWidth[] = L"MinimumWhiteKeyWidth";
        constexpr wchar_t ValueTranspose[] = L"Transpose";
        constexpr wchar_t ValueRibbons[] = L"Ribbons";
        constexpr wchar_t ValueKeyPressure[] = L"KeyPressure";
        constexpr wchar_t ValuePerNoteController[] = L"PerNoteController";
        constexpr wchar_t ValueVelocityMode[] = L"VelocityMode";
        constexpr wchar_t ValueVelocityMinimum[] = L"VelocityMinimum";
        constexpr wchar_t ValueVelocityMaximum[] = L"VelocityMaximum";
        constexpr wchar_t ValueFixedVelocity[] = L"FixedVelocity";
        constexpr wchar_t ValueShowComputerKeys[] = L"ShowComputerKeys";
        constexpr wchar_t ValueComputerKeyboardLayout[] = L"ComputerKeyboardLayout";
        constexpr wchar_t ValueShowNoteNames[] = L"ShowNoteNames";
        constexpr wchar_t ValueShowDrumNames[] = L"ShowDrumNames";
        constexpr wchar_t ValueArpeggiator[] = L"Arpeggiator";
        constexpr wchar_t ValueArpeggiatorBpm[] = L"ArpeggiatorBpm";
        constexpr wchar_t ValueArpeggiatorRate[] = L"ArpeggiatorRate";
        constexpr wchar_t ValueLatch[] = L"Latch";
        constexpr wchar_t ValueUseCustomWhiteKeyColor[] = L"UseCustomWhiteKeyColor";
        constexpr wchar_t ValueWhiteKeyColor[] = L"WhiteKeyColorArgb";
        constexpr wchar_t ValueUseCustomBlackKeyColor[] = L"UseCustomBlackKeyColor";
        constexpr wchar_t ValueBlackKeyColor[] = L"BlackKeyColorArgb";

        template <typename TEnum>
        TEnum ReadEnum(uint32_t stored, TEnum maximum, TEnum fallback) noexcept
        {
            return stored <= static_cast<uint32_t>(maximum)
                ? static_cast<TEnum>(stored)
                : fallback;
        }
    }

    AppSettings::AppSettings() noexcept :
        midiapp::MidiAppSettings(SettingsKeyPath)
    {
    }

    AppSettings& AppSettings::Current() noexcept
    {
        static AppSettings instance{};
        return instance;
    }

    void AppSettings::Load() noexcept
    {
        LoadShared();
        midiapp::middlec::Initialize(SettingsKeyPath);

        m_endpointDeviceId = ReadString(ValueEndpointDeviceId, L"");
        m_endpointName = ReadString(ValueEndpointName, L"");

        m_transmitGroupNumber = std::clamp(ReadDword(ValueTransmitGroup, 1u), 1u, 16u);
        m_transmitChannelNumber = std::clamp(ReadDword(ValueTransmitChannel, 1u), 1u, 16u);

        m_programNumber = std::clamp(
            ReadDword(ValueProgramNumber, 1u), MinimumProgramNumber, MaximumProgramNumber);
        m_bankMsb = std::clamp(ReadDword(ValueBankMsb, 0u), 0u, MaximumBankByte);
        m_bankLsb = std::clamp(ReadDword(ValueBankLsb, 0u), 0u, MaximumBankByte);
        m_sendPatchOnStartup = ReadDword(ValueSendPatchOnStartup, 0u) != 0;
        m_programsByCategory = ReadDword(ValueProgramsByCategory, 0u) != 0;
        m_retryProgramListQuery = ReadDword(ValueRetryProgramListQuery, 1u) != 0;
        m_useMidiCi = ReadDword(ValueUseMidiCi, 1u) != 0;
        m_singleWindow = ReadDword(ValueSingleWindow, 0u) != 0;

        m_baseOctave = std::clamp(
            static_cast<int32_t>(ReadDword(ValueBaseOctave, static_cast<uint32_t>(1))),
            MinimumBaseOctave, MaximumBaseOctave);

        m_octaveCount = std::clamp(ReadDword(ValueOctaveCount, 3u), MinimumOctaveCount, MaximumOctaveCount);

        m_minimumWhiteKeyWidth = std::clamp(
            ReadDword(ValueMinimumWhiteKeyWidth, DefaultWhiteKeyWidth),
            SmallestWhiteKeyWidth, LargestWhiteKeyWidth);

        m_transpose = std::clamp(
            static_cast<int32_t>(ReadDword(ValueTranspose, static_cast<uint32_t>(0))),
            MinimumTranspose, MaximumTranspose);

        m_ribbons = ReadEnum(
            ReadDword(ValueRibbons, static_cast<uint32_t>(RibbonPosition::Left)),
            RibbonPosition::Disabled, RibbonPosition::Left);

        m_keyPressure = ReadEnum(
            ReadDword(ValueKeyPressure, static_cast<uint32_t>(KeyPressureMode::PolyPressure)),
            KeyPressureMode::ModWheel, KeyPressureMode::PolyPressure);

        m_perNoteControllerIndex = std::clamp(ReadDword(ValuePerNoteController, 1u), 0u, 127u);

        m_velocity = ReadEnum(
            ReadDword(ValueVelocityMode, static_cast<uint32_t>(VelocityMode::KeyLocation)),
            VelocityMode::Off, VelocityMode::KeyLocation);

        m_velocityMinimum = std::clamp(ReadDword(ValueVelocityMinimum, 30u), MinimumVelocity, MaximumVelocity);
        m_velocityMaximum = std::clamp(ReadDword(ValueVelocityMaximum, 127u), MinimumVelocity, MaximumVelocity);
        m_fixedVelocity = std::clamp(ReadDword(ValueFixedVelocity, 100u), MinimumVelocity, MaximumVelocity);

        if (m_velocityMaximum < m_velocityMinimum)
        {
            std::swap(m_velocityMinimum, m_velocityMaximum);
        }

        m_showComputerKeys = ReadDword(ValueShowComputerKeys, 1u) != 0;
        m_showNoteNames = ReadDword(ValueShowNoteNames, 1u) != 0;
        m_showDrumNames = ReadDword(ValueShowDrumNames, 1u) != 0;

        // a layout that has since been uninstalled falls back to automatic in memory only, so
        // the choice comes back when the layout does
        m_computerKeyboardLayout = ReadDword(ValueComputerKeyboardLayout, 0u);

        if (m_computerKeyboardLayout != 0 && !IsKeyboardLayoutInstalled(m_computerKeyboardLayout))
        {
            m_computerKeyboardLayout = 0;
        }

        m_arpeggiator = ReadEnum(
            ReadDword(ValueArpeggiator, static_cast<uint32_t>(ArpeggiatorMode::Off)),
            ArpeggiatorMode::AsPlayed, ArpeggiatorMode::Off);

        m_arpeggiatorBpm = std::clamp(ReadDword(ValueArpeggiatorBpm, 120u), MinimumBpm, MaximumBpm);

        m_arpeggiatorRate = ReadEnum(
            ReadDword(ValueArpeggiatorRate, static_cast<uint32_t>(ArpeggiatorDivision::Sixteenth)),
            ArpeggiatorDivision::ThirtySecond, ArpeggiatorDivision::Sixteenth);

        m_latch = ReadDword(ValueLatch, 0u) != 0;

        m_useCustomWhiteKeyColor = ReadDword(ValueUseCustomWhiteKeyColor, 0u) != 0;
        m_whiteKeyColorArgb = ReadDword(ValueWhiteKeyColor, DefaultWhiteKeyColorArgb);
        m_useCustomBlackKeyColor = ReadDword(ValueUseCustomBlackKeyColor, 0u) != 0;
        m_blackKeyColorArgb = ReadDword(ValueBlackKeyColor, DefaultBlackKeyColorArgb);
    }

    void AppSettings::EndpointDeviceId(std::wstring const& value) noexcept
    {
        m_endpointDeviceId = value;
        WriteString(ValueEndpointDeviceId, value);
    }

    _Use_decl_annotations_
    void AppSettings::EndpointName(std::wstring const& value) noexcept
    {
        m_endpointName = value;
        WriteString(ValueEndpointName, value);
    }

    void AppSettings::TransmitGroupNumber(uint32_t value) noexcept
    {
        m_transmitGroupNumber = std::clamp(value, 1u, 16u);
        WriteDword(ValueTransmitGroup, m_transmitGroupNumber);
    }

    void AppSettings::TransmitChannelNumber(uint32_t value) noexcept
    {
        m_transmitChannelNumber = std::clamp(value, 1u, 16u);
        WriteDword(ValueTransmitChannel, m_transmitChannelNumber);
    }

    void AppSettings::ProgramNumber(uint32_t value) noexcept
    {
        m_programNumber = std::clamp(value, MinimumProgramNumber, MaximumProgramNumber);
        WriteDword(ValueProgramNumber, m_programNumber);
    }

    void AppSettings::BankMsb(uint32_t value) noexcept
    {
        m_bankMsb = std::clamp(value, 0u, MaximumBankByte);
        WriteDword(ValueBankMsb, m_bankMsb);
    }

    void AppSettings::BankLsb(uint32_t value) noexcept
    {
        m_bankLsb = std::clamp(value, 0u, MaximumBankByte);
        WriteDword(ValueBankLsb, m_bankLsb);
    }

    void AppSettings::SendPatchOnStartup(bool value) noexcept
    {
        m_sendPatchOnStartup = value;
        WriteDword(ValueSendPatchOnStartup, value ? 1u : 0u);
    }

    void AppSettings::ProgramsByCategory(bool value) noexcept
    {
        m_programsByCategory = value;
        WriteDword(ValueProgramsByCategory, value ? 1u : 0u);
    }

    void AppSettings::RetryProgramListQuery(bool value) noexcept
    {
        m_retryProgramListQuery = value;
        WriteDword(ValueRetryProgramListQuery, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::UseMidiCi(bool value) noexcept
    {
        m_useMidiCi = value;
        WriteDword(ValueUseMidiCi, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::SingleWindow(bool value) noexcept
    {
        m_singleWindow = value;
        WriteDword(ValueSingleWindow, value ? 1u : 0u);
    }

    void AppSettings::BaseOctave(int32_t value) noexcept    {
        m_baseOctave = std::clamp(value, MinimumBaseOctave, MaximumBaseOctave);
        WriteDword(ValueBaseOctave, static_cast<uint32_t>(m_baseOctave));
    }

    void AppSettings::OctaveCount(uint32_t value) noexcept
    {
        m_octaveCount = std::clamp(value, MinimumOctaveCount, MaximumOctaveCount);
        WriteDword(ValueOctaveCount, m_octaveCount);
    }

    void AppSettings::MinimumWhiteKeyWidth(uint32_t value) noexcept
    {
        m_minimumWhiteKeyWidth = std::clamp(value, SmallestWhiteKeyWidth, LargestWhiteKeyWidth);
        WriteDword(ValueMinimumWhiteKeyWidth, m_minimumWhiteKeyWidth);
    }

    void AppSettings::Transpose(int32_t value) noexcept
    {
        m_transpose = std::clamp(value, MinimumTranspose, MaximumTranspose);
        WriteDword(ValueTranspose, static_cast<uint32_t>(m_transpose));
    }

    void AppSettings::Ribbons(RibbonPosition value) noexcept
    {
        m_ribbons = value;
        WriteDword(ValueRibbons, static_cast<uint32_t>(value));
    }

    void AppSettings::KeyPressure(KeyPressureMode value) noexcept
    {
        m_keyPressure = value;
        WriteDword(ValueKeyPressure, static_cast<uint32_t>(value));
    }

    void AppSettings::PerNoteControllerIndex(uint32_t value) noexcept
    {
        m_perNoteControllerIndex = std::clamp(value, 0u, 127u);
        WriteDword(ValuePerNoteController, m_perNoteControllerIndex);
    }

    void AppSettings::Velocity(VelocityMode value) noexcept
    {
        m_velocity = value;
        WriteDword(ValueVelocityMode, static_cast<uint32_t>(value));
    }

    void AppSettings::VelocityMinimum(uint32_t value) noexcept
    {
        m_velocityMinimum = std::clamp(value, MinimumVelocity, MaximumVelocity);
        WriteDword(ValueVelocityMinimum, m_velocityMinimum);
    }

    void AppSettings::VelocityMaximum(uint32_t value) noexcept
    {
        m_velocityMaximum = std::clamp(value, MinimumVelocity, MaximumVelocity);
        WriteDword(ValueVelocityMaximum, m_velocityMaximum);
    }

    void AppSettings::FixedVelocity(uint32_t value) noexcept
    {
        m_fixedVelocity = std::clamp(value, MinimumVelocity, MaximumVelocity);
        WriteDword(ValueFixedVelocity, m_fixedVelocity);
    }

    void AppSettings::ShowComputerKeys(bool value) noexcept
    {
        m_showComputerKeys = value;
        WriteDword(ValueShowComputerKeys, value ? 1u : 0u);
    }

    void AppSettings::ComputerKeyboardLayout(uint32_t value) noexcept
    {
        m_computerKeyboardLayout = value;
        WriteDword(ValueComputerKeyboardLayout, value);
    }

    void AppSettings::ShowNoteNames(bool value) noexcept
    {
        m_showNoteNames = value;
        WriteDword(ValueShowNoteNames, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::ShowDrumNames(bool value) noexcept
    {
        m_showDrumNames = value;
        WriteDword(ValueShowDrumNames, value ? 1u : 0u);
    }

    void AppSettings::Arpeggiator(ArpeggiatorMode value) noexcept
    {
        m_arpeggiator = value;
        WriteDword(ValueArpeggiator, static_cast<uint32_t>(value));
    }

    void AppSettings::ArpeggiatorBpm(uint32_t value) noexcept
    {
        m_arpeggiatorBpm = std::clamp(value, MinimumBpm, MaximumBpm);
        WriteDword(ValueArpeggiatorBpm, m_arpeggiatorBpm);
    }

    void AppSettings::ArpeggiatorRate(ArpeggiatorDivision value) noexcept
    {
        m_arpeggiatorRate = value;
        WriteDword(ValueArpeggiatorRate, static_cast<uint32_t>(value));
    }

    void AppSettings::Latch(bool value) noexcept
    {
        m_latch = value;
        WriteDword(ValueLatch, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::UseCustomWhiteKeyColor(bool value) noexcept
    {
        m_useCustomWhiteKeyColor = value;
        WriteDword(ValueUseCustomWhiteKeyColor, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::WhiteKeyColorArgb(uint32_t value) noexcept
    {
        m_whiteKeyColorArgb = value;
        WriteDword(ValueWhiteKeyColor, value);
    }

    _Use_decl_annotations_
    void AppSettings::UseCustomBlackKeyColor(bool value) noexcept
    {
        m_useCustomBlackKeyColor = value;
        WriteDword(ValueUseCustomBlackKeyColor, value ? 1u : 0u);
    }

    _Use_decl_annotations_
    void AppSettings::BlackKeyColorArgb(uint32_t value) noexcept
    {
        m_blackKeyColorArgb = value;
        WriteDword(ValueBlackKeyColor, value);
    }
}
