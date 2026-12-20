// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "MiddleC.h"

namespace midimultitool
{
    namespace
    {
        constexpr wchar_t SettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midimultitool)";
        constexpr wchar_t CalculatorSettingsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools\midicalculator)";

        constexpr wchar_t ValueTempo[] = L"Tempo";
        constexpr wchar_t ValueMeterNumerator[] = L"MeterNumerator";
        constexpr wchar_t ValueMeterDenominator[] = L"MeterDenominator";
        constexpr wchar_t ValueSampleRate[] = L"SampleRate";
        constexpr wchar_t ValueReferenceHertz[] = L"ReferenceHertz";
        constexpr wchar_t ValueFrameRate[] = L"FrameRate";
        constexpr wchar_t ValueTemperament[] = L"Temperament";
        constexpr wchar_t ValueTemperamentRoot[] = L"TemperamentRoot";

        // Before the shared middle C setting, this app had its own, 1 to 7. Load moves a 3, 4 or 5
        // to OverrideMiddleCOctave and deletes it.
        constexpr wchar_t ValueLegacyMiddleCOctave[] = L"MiddleCOctave";

        constexpr wchar_t ValueTicksPerQuarterNote[] = L"TicksPerQuarterNote";
        constexpr wchar_t ValueLastPage[] = L"LastPage";
        constexpr wchar_t ValueMessageFormat[] = L"MessageFormat";
        constexpr wchar_t ValueOutputEndpoint[] = L"OutputEndpoint";
        constexpr wchar_t ValueOutputEndpointName[] = L"OutputEndpointName";
        constexpr wchar_t ValueInputEndpoint[] = L"InputEndpoint";
        constexpr wchar_t ValueInputEndpointName[] = L"InputEndpointName";
        constexpr wchar_t ValueOutputGroup[] = L"OutputGroup";
        constexpr wchar_t ValueOutputChannel[] = L"OutputChannel";
        constexpr wchar_t ValueVelocity[] = L"Velocity";
        constexpr wchar_t ValueStringTuning[] = L"StringTuning";
        constexpr wchar_t ValueCapo[] = L"Capo";
        constexpr wchar_t ValueScaleLength[] = L"ScaleLength";
        constexpr wchar_t ValueChordTheoryTerms[] = L"ChordTheoryTerms";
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

    void AppSettings::MoveFromCalculator() noexcept
    {
        try
        {
            wil::unique_hkey existing{};

            if (::RegOpenKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, KEY_READ, &existing) != ERROR_SUCCESS)
            {
                wil::unique_hkey calculator{};

                if (::RegOpenKeyExW(HKEY_CURRENT_USER, CalculatorSettingsKeyPath, 0, KEY_READ, &calculator) == ERROR_SUCCESS)
                {
                    wil::unique_hkey settings{};

                    if (::RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &settings, nullptr) == ERROR_SUCCESS &&
                        ::RegCopyTreeW(calculator.get(), nullptr, settings.get()) == ERROR_SUCCESS)
                    {
                        calculator.reset();
                        LOG_IF_WIN32_ERROR(::RegDeleteTreeW(HKEY_CURRENT_USER, CalculatorSettingsKeyPath));
                    }
                }
            }

            wil::unique_cotaskmem_string localAppData{};
            THROW_IF_FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData));

            auto const midiFolder = std::filesystem::path{ localAppData.get() } / L"Microsoft" / L"MIDI";
            auto const calculatorHistory = midiFolder / L"Calculator";
            auto const history = midiFolder / L"Multitool";
            std::error_code error{};

            if (!std::filesystem::exists(history, error) && std::filesystem::is_directory(calculatorHistory, error))
            {
                LOG_IF_WIN32_BOOL_FALSE(::MoveFileExW(calculatorHistory.c_str(), history.c_str(), 0));
            }
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::WriteDouble(std::wstring_view name, double value) const noexcept
    {
        try
        {
            // a string, because the registry has no floating point type; written with "." whatever
            // the customer's locale, so it reads back the same everywhere
            WriteString(name, std::format(L"{}", value));
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    double AppSettings::ReadDouble(std::wstring_view name, double defaultValue, double minimum, double maximum) const noexcept
    {
        try
        {
            auto const text = ReadString(name, L"");

            if (text.empty())
            {
                return defaultValue;
            }

            wchar_t* end{ nullptr };
            auto const value = std::wcstod(text.c_str(), &end);

            if (end == text.c_str() || !std::isfinite(value) || value < minimum || value > maximum)
            {
                return defaultValue;
            }

            return value;
        }
        catch (...)
        {
            return defaultValue;
        }
    }

    void AppSettings::Load() noexcept
    {
        LoadShared();

        m_tempo = ReadDouble(ValueTempo, DefaultTempo, midicalc::MinimumTempo, midicalc::MaximumTempo);

        midicalc::Meter const meter{
            static_cast<int32_t>(ReadDword(ValueMeterNumerator, 4)),
            static_cast<int32_t>(ReadDword(ValueMeterDenominator, 4)) };
        m_meter = midicalc::IsValidMeter(meter) ? meter : midicalc::Meter{};

        m_sampleRate = ReadDouble(ValueSampleRate, DefaultSampleRate, MinimumSampleRate, MaximumSampleRate);
        m_referenceHertz = ReadDouble(ValueReferenceHertz, midicalc::DefaultReferenceHertz, MinimumReferenceHertz, MaximumReferenceHertz);

        auto const frameRate = ReadDword(ValueFrameRate, static_cast<uint32_t>(midicalc::DefaultFrameRate));
        m_frameRate = frameRate < static_cast<uint32_t>(midicalc::FrameRateCount)
            ? static_cast<midicalc::FrameRate>(frameRate)
            : midicalc::DefaultFrameRate;

        auto const temperament = ReadDword(ValueTemperament, 0);
        m_temperament = temperament < static_cast<uint32_t>(midicalc::TemperamentCount)
            ? static_cast<midicalc::Temperament>(temperament)
            : midicalc::Temperament::Equal;

        m_temperamentRoot = static_cast<int32_t>(ReadDword(ValueTemperamentRoot, 0) % 12);

        MoveLegacyMiddleC();
        midiapp::middlec::Initialize(SettingsKeyPath);

        auto const ticks = ReadDword(ValueTicksPerQuarterNote, DefaultTicksPerQuarterNote);
        m_ticksPerQuarterNote = (ticks >= 1 && ticks <= 65535) ? ticks : DefaultTicksPerQuarterNote;

        auto const page = ReadDword(ValueLastPage, 0);
        m_lastPage = page <= static_cast<uint32_t>(LastMultitoolPage)
            ? static_cast<MultitoolPage>(page)
            : MultitoolPage::Tempo;

        auto const format = ReadDword(ValueMessageFormat, 0);
        m_messageFormat = format < static_cast<uint32_t>(midicalc::MessageFormatCount)
            ? static_cast<midicalc::MessageFormat>(format)
            : midicalc::MessageFormat::Midi2;

        m_outputEndpointId = ReadString(ValueOutputEndpoint, L"");
        m_outputEndpointName = ReadString(ValueOutputEndpointName, L"");
        m_inputEndpointId = ReadString(ValueInputEndpoint, L"");
        m_inputEndpointName = ReadString(ValueInputEndpointName, L"");
        m_outputAddress.Group = static_cast<uint8_t>(ReadDword(ValueOutputGroup, 0) & 0xF);
        m_outputAddress.Channel = static_cast<uint8_t>(ReadDword(ValueOutputChannel, 0) & 0xF);

        auto const velocity = ReadDword(ValueVelocity, 100);
        m_velocity = (velocity >= 1 && velocity <= 127) ? static_cast<uint8_t>(velocity) : uint8_t{ 100 };

        auto const tuning = ReadDword(ValueStringTuning, 0);
        m_stringTuning = tuning < static_cast<uint32_t>(::midiapp::StringTuningCount) ? static_cast<int32_t>(tuning) : 0;
        m_capo = static_cast<int32_t>((std::min)(ReadDword(ValueCapo, 0), 12u));
        m_scaleLength = ReadDouble(ValueScaleLength, DefaultScaleLength, 100.0, 2000.0);
        m_chordTheoryTerms = ReadDword(ValueChordTheoryTerms, 1) != 0;
    }

    _Use_decl_annotations_
    void AppSettings::MessageFormat(midicalc::MessageFormat value) noexcept
    {
        m_messageFormat = value;
        WriteDword(ValueMessageFormat, static_cast<uint32_t>(value));
    }

    _Use_decl_annotations_
    void AppSettings::OutputEndpointId(std::wstring const& value) noexcept
    {
        try
        {
            m_outputEndpointId = value;
            WriteString(ValueOutputEndpoint, value);
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::InputEndpointId(std::wstring const& value) noexcept
    {
        try
        {
            m_inputEndpointId = value;
            WriteString(ValueInputEndpoint, value);
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::InputEndpointName(std::wstring const& value) noexcept
    {
        try
        {
            m_inputEndpointName = value;
            WriteString(ValueInputEndpointName, value);
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::OutputEndpointName(std::wstring const& value) noexcept
    {
        try
        {
            m_outputEndpointName = value;
            WriteString(ValueOutputEndpointName, value);
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::OutputAddress(midicalc::MessageAddress value) noexcept
    {
        m_outputAddress = { static_cast<uint8_t>(value.Group & 0xF), static_cast<uint8_t>(value.Channel & 0xF) };
        WriteDword(ValueOutputGroup, m_outputAddress.Group);
        WriteDword(ValueOutputChannel, m_outputAddress.Channel);
    }

    _Use_decl_annotations_
    void AppSettings::StringTuning(int32_t value) noexcept
    {
        m_stringTuning = value >= 0 && value < ::midiapp::StringTuningCount ? value : 0;
        WriteDword(ValueStringTuning, static_cast<uint32_t>(m_stringTuning));
    }

    _Use_decl_annotations_
    void AppSettings::Capo(int32_t value) noexcept
    {
        m_capo = std::clamp(value, 0, 12);
        WriteDword(ValueCapo, static_cast<uint32_t>(m_capo));
    }

    _Use_decl_annotations_
    void AppSettings::ScaleLength(double value) noexcept
    {
        m_scaleLength = std::clamp(value, 100.0, 2000.0);
        WriteDouble(ValueScaleLength, m_scaleLength);
    }

    _Use_decl_annotations_
    void AppSettings::Velocity(uint8_t value) noexcept
    {
        m_velocity = std::clamp<uint8_t>(value, 1, 127);
        WriteDword(ValueVelocity, m_velocity);
    }

    _Use_decl_annotations_
    void AppSettings::ChordTheoryTerms(bool value) noexcept
    {
        m_chordTheoryTerms = value;
        WriteDword(ValueChordTheoryTerms, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::Tempo(double value) noexcept
    {
        m_tempo = std::clamp(value, midicalc::MinimumTempo, midicalc::MaximumTempo);
        WriteDouble(ValueTempo, m_tempo);
    }

    _Use_decl_annotations_
    void AppSettings::Meter(midicalc::Meter value) noexcept
    {
        if (!midicalc::IsValidMeter(value))
        {
            return;
        }

        m_meter = value;
        WriteDword(ValueMeterNumerator, static_cast<uint32_t>(value.Numerator));
        WriteDword(ValueMeterDenominator, static_cast<uint32_t>(value.Denominator));
    }

    _Use_decl_annotations_
    void AppSettings::SampleRate(double value) noexcept
    {
        m_sampleRate = std::clamp(value, MinimumSampleRate, MaximumSampleRate);
        WriteDouble(ValueSampleRate, m_sampleRate);
    }

    _Use_decl_annotations_
    void AppSettings::ReferenceHertz(double value) noexcept
    {
        m_referenceHertz = std::clamp(value, MinimumReferenceHertz, MaximumReferenceHertz);
        WriteDouble(ValueReferenceHertz, m_referenceHertz);
    }

    _Use_decl_annotations_
    void AppSettings::FrameRate(midicalc::FrameRate value) noexcept
    {
        m_frameRate = static_cast<int32_t>(value) >= 0 && static_cast<int32_t>(value) < midicalc::FrameRateCount
            ? value
            : midicalc::DefaultFrameRate;
        WriteDword(ValueFrameRate, static_cast<uint32_t>(m_frameRate));
    }

    void AppSettings::ResetSession() noexcept
    {
        Tempo(DefaultTempo);
        Meter(midicalc::Meter{});
        SampleRate(DefaultSampleRate);
        ReferenceHertz(midicalc::DefaultReferenceHertz);
        FrameRate(midicalc::DefaultFrameRate);
    }

    _Use_decl_annotations_
    void AppSettings::Temperament(midicalc::Temperament value) noexcept
    {
        m_temperament = value;
        WriteDword(ValueTemperament, static_cast<uint32_t>(value));
    }

    _Use_decl_annotations_
    void AppSettings::TemperamentRoot(int32_t value) noexcept
    {
        m_temperamentRoot = ((value % 12) + 12) % 12;
        WriteDword(ValueTemperamentRoot, static_cast<uint32_t>(m_temperamentRoot));
    }

    uint8_t AppSettings::MiddleCOctave() const noexcept
    {
        return midiapp::middlec::Octave();
    }

    void AppSettings::MoveLegacyMiddleC() noexcept
    {
        try
        {
            auto const exists = [](wchar_t const* name) noexcept
            {
                return ::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, name, RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
            };

            if (!exists(ValueLegacyMiddleCOctave))
            {
                return;
            }

            auto const legacy = ReadDword(ValueLegacyMiddleCOctave, 0);

            if (midiapp::middlec::IsValidChoice(legacy) && !exists(midiapp::middlec::OverrideValueName))
            {
                WriteDword(midiapp::middlec::OverrideValueName, legacy);
            }

            LOG_IF_WIN32_ERROR(::RegDeleteKeyValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueLegacyMiddleCOctave));
        }
        CATCH_LOG()
    }

    _Use_decl_annotations_
    void AppSettings::TicksPerQuarterNote(uint32_t value) noexcept
    {
        m_ticksPerQuarterNote = std::clamp(value, 1u, 65535u);
        WriteDword(ValueTicksPerQuarterNote, m_ticksPerQuarterNote);
    }

    _Use_decl_annotations_
    void AppSettings::LastPage(MultitoolPage value) noexcept
    {
        m_lastPage = value;
        WriteDword(ValueLastPage, static_cast<uint32_t>(value));
    }
}
