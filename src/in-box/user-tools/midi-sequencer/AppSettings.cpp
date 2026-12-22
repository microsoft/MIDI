// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "AppearanceSettings.h"
#include "MiddleC.h"
// The shared High-resolution values setting, without losing the GetObject the Json code here needs.
#include "VelocityValues.h"
#include "InputScriptShelf.h"

#include "MidiTimeCode.h"

#include <winrt/Windows.Data.Json.h>

namespace json = winrt::Windows::Data::Json;

namespace midisequencer
{
    namespace
    {
        constexpr wchar_t ValueMetronomeEnabled[] = L"MetronomeEnabled";
        constexpr wchar_t ValueMetronomeOnlyWhileRecording[] = L"MetronomeOnlyWhileRecording";
        constexpr wchar_t ValueMetronomeEndpointId[] = L"MetronomeEndpointId";
        constexpr wchar_t ValueMetronomeEndpointName[] = L"MetronomeEndpointName";
        constexpr wchar_t ValueMetronomeGroup[] = L"MetronomeGroup";
        constexpr wchar_t ValueMetronomeChannel[] = L"MetronomeChannel";
        constexpr wchar_t ValueMetronomeNote[] = L"MetronomeNote";
        constexpr wchar_t ValueShowLauncher[] = L"ShowLauncher";
    constexpr wchar_t ValueShowRomanNumerals[] = L"ShowRomanNumerals";
    constexpr wchar_t ValuePlayChords[] = L"PlayChords";
    constexpr wchar_t ValueChordTheoryTerms[] = L"ChordTheoryTerms";
    constexpr wchar_t ValuePlayChordsOnHover[] = L"PlayChordsOnHover";
    constexpr wchar_t ValueKeyAndChordsInNewSequences[] = L"KeyAndChordsInNewSequences";
    constexpr wchar_t ValueShowAssistant[] = L"ShowAssistant";
    constexpr wchar_t ValueScaleHighlight[] = L"ScaleHighlight";
    constexpr wchar_t ValueScaleSnap[] = L"ScaleSnap";
    constexpr wchar_t ValueDefaultOutputName[] = L"DefaultOutputName";
    constexpr wchar_t ValueDefaultOutputId[] = L"DefaultOutputId";
        constexpr wchar_t ValueShowMixer[] = L"ShowMixer";
        constexpr wchar_t ValueTimelineScrollBar[] = L"TimelineScrollBar";
        constexpr wchar_t ValueTimelineScrollBarPlace[] = L"TimelineScrollBarPlace";
        constexpr wchar_t ValueAutoSave[] = L"AutoSave";
        constexpr wchar_t ValueGhostNotes[] = L"GhostNotes";
        constexpr wchar_t ValueRollFollowPlayhead[] = L"RollFollowPlayhead";
        constexpr wchar_t ValueBarWidth[] = L"BarWidthTenths";
        constexpr wchar_t ValueSnapTicks[] = L"SnapTicks";
        constexpr wchar_t ValueLaunchQuantizeTicks[] = L"LaunchQuantizeTicks";
        constexpr wchar_t ValueSlotRecordBars[] = L"SlotRecordBars";
        constexpr wchar_t ValueEditorHeight[] = L"EditorHeight";
        constexpr wchar_t ValueHeaderWidth[] = L"HeaderWidth";
        constexpr wchar_t ValueLauncherWidth[] = L"LauncherWidth";
        constexpr wchar_t ValueNoteNames[] = L"NoteNames";
    constexpr wchar_t ValueNoteNamesCustomFlats[] = L"NoteNamesCustomFlats";
        constexpr wchar_t ValueLastFolder[] = L"LastFolder";
        constexpr wchar_t ValueApplyDeviceOffsets[] = L"ApplyDeviceOffsets";
        constexpr wchar_t ValueHearPatternSteps[] = L"HearPatternSteps";
        constexpr wchar_t ValueHearRollNotes[] = L"HearRollNotes";
        constexpr wchar_t ValueShowAsPlayed[] = L"ShowAsPlayed";
        constexpr wchar_t ValueStopAtSongEnd[] = L"StopAtSongEnd";
        constexpr wchar_t ValueRecallStatesAtNextBar[] = L"RecallStatesAtNextBar";
        constexpr wchar_t ValuePerformanceFolder[] = L"PerformanceFolder";
        constexpr wchar_t ValuePerformanceFormat[] = L"PerformanceFormat";
        constexpr wchar_t ValueClockOutputs[] = L"ClockOutputs";
        constexpr wchar_t ValueTimeCode[] = L"TimeCode";
        constexpr wchar_t ValueFollowClock[] = L"FollowClock";
        constexpr wchar_t ValueTransposeSource[] = L"TransposeSource";
        constexpr wchar_t ValueClockSendsTempo[] = L"ClockSendsTempo";
        constexpr wchar_t ValueRemoteControlEnabled[] = L"RemoteControlEnabled";
        constexpr wchar_t ValuePortsOff[] = L"PortsOff";
        constexpr wchar_t ValueRecentSequences[] = L"RecentSequences";
        constexpr wchar_t ValueProgressions[] = L"SavedChordProgressions";
        constexpr wchar_t ValueRecentSetlists[] = L"RecentSetlists";
        constexpr wchar_t ValueStyle[] = L"Style";
        constexpr wchar_t ValueWindowingAppearance[] = L"WindowingAppearance";
        constexpr DWORD MaximumWindowingAppearanceBytes = 1024 * 1024;

        // Text read back from the registry is capped like anything else read from outside.
        constexpr size_t MaximumSettingText = 1024;

        std::wstring CappedString(_In_ json::JsonObject const& o, _In_ wchar_t const* key)
        {
            if (!o.HasKey(key) || o.Lookup(key).ValueType() != json::JsonValueType::String)
            {
                return {};
            }

            std::wstring text{ o.Lookup(key).GetString() };
            text.resize(std::min(text.size(), MaximumSettingText));
            return text;
        }

        double NumberOr(_In_ json::JsonObject const& o, _In_ wchar_t const* key, _In_ double fallback)
        {
            if (!o.HasKey(key) || o.Lookup(key).ValueType() != json::JsonValueType::Number)
            {
                return fallback;
            }

            auto const value = o.Lookup(key).GetNumber();
            return std::isfinite(value) ? value : fallback;
        }

        bool BoolOr(_In_ json::JsonObject const& o, _In_ wchar_t const* key, _In_ bool fallback)
        {
            return o.HasKey(key) && o.Lookup(key).ValueType() == json::JsonValueType::Boolean ? o.Lookup(key).GetBoolean() : fallback;
        }

        std::vector<ClockOutputSetting> ParseClockOutputs(_In_ std::wstring const& text, _In_ bool tempoByDefault) noexcept
        {
            std::vector<ClockOutputSetting> outputs{};

            try
            {
                json::JsonArray array{ nullptr };

                if (text.empty() || !json::JsonArray::TryParse(text, array))
                {
                    return outputs;
                }

                for (auto const& value : array)
                {
                    // An array holds values: check the type, then ask for the object.
                    if (value.ValueType() != json::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const o = value.GetObject();

                    ClockOutputSetting output{};
                    output.EndpointId = CappedString(o, L"id");
                    output.EndpointName = CappedString(o, L"name");
                    output.Group = static_cast<uint8_t>(std::clamp(NumberOr(o, L"group", 0), 0.0, 15.0));
                    output.Clock = BoolOr(o, L"clock", true);
                    output.StartStop = BoolOr(o, L"startStop", true);
                    output.SongPosition = BoolOr(o, L"songPosition", true);

                    // Saved before tempo was a choice for each device, the one choice for all.
                    output.Tempo = BoolOr(o, L"tempo", tempoByDefault);
                    output.OffsetMilliseconds = static_cast<int32_t>(std::clamp(NumberOr(o, L"offset", 0),
                        -static_cast<double>(AppSettings::MaximumClockOffsetMilliseconds), static_cast<double>(AppSettings::MaximumClockOffsetMilliseconds)));

                    if (!output.EndpointId.empty() || !output.EndpointName.empty())
                    {
                        outputs.push_back(std::move(output));
                    }

                    if (outputs.size() >= AppSettings::MaximumClockOutputs)
                    {
                        break;
                    }
                }
            }
            catch (...)
            {
                outputs.clear();
            }

            return outputs;
        }

        std::wstring WriteClockOutputs(_In_ std::vector<ClockOutputSetting> const& outputs)
        {
            json::JsonArray array{};

            for (auto const& output : outputs)
            {
                json::JsonObject o{};
                o.SetNamedValue(L"id", json::JsonValue::CreateStringValue(output.EndpointId));
                o.SetNamedValue(L"name", json::JsonValue::CreateStringValue(output.EndpointName));
                o.SetNamedValue(L"group", json::JsonValue::CreateNumberValue(output.Group));
                o.SetNamedValue(L"clock", json::JsonValue::CreateBooleanValue(output.Clock));
                o.SetNamedValue(L"startStop", json::JsonValue::CreateBooleanValue(output.StartStop));
                o.SetNamedValue(L"songPosition", json::JsonValue::CreateBooleanValue(output.SongPosition));
                o.SetNamedValue(L"tempo", json::JsonValue::CreateBooleanValue(output.Tempo));
                o.SetNamedValue(L"offset", json::JsonValue::CreateNumberValue(output.OffsetMilliseconds));
                array.Append(o);
            }

            return std::wstring{ array.Stringify() };
        }

        std::vector<PortSetting> ParsePortsOff(_In_ std::wstring const& text) noexcept
        {
            std::vector<PortSetting> ports{};

            try
            {
                json::JsonArray array{ nullptr };

                if (text.empty() || !json::JsonArray::TryParse(text, array))
                {
                    return ports;
                }

                for (auto const& value : array)
                {
                    // An array holds values: check the type, then ask for the object.
                    if (value.ValueType() != json::JsonValueType::Object)
                    {
                        continue;
                    }

                    auto const o = value.GetObject();

                    PortSetting port{};
                    port.EndpointId = CappedString(o, L"id");
                    port.EndpointName = CappedString(o, L"name");
                    port.Group = static_cast<uint8_t>(std::clamp(NumberOr(o, L"group", 0), 0.0, 15.0));
                    port.PlayTo = BoolOr(o, L"playTo", true);
                    port.RecordFrom = BoolOr(o, L"recordFrom", true);

                    // One with nothing turned off says nothing.
                    if ((!port.EndpointId.empty() || !port.EndpointName.empty()) && (!port.PlayTo || !port.RecordFrom))
                    {
                        ports.push_back(std::move(port));
                    }

                    if (ports.size() >= AppSettings::MaximumPortsOff)
                    {
                        break;
                    }
                }
            }
            catch (...)
            {
                ports.clear();
            }

            return ports;
        }

        std::wstring WritePortsOff(_In_ std::vector<PortSetting> const& ports)
        {
            json::JsonArray array{};

            for (auto const& port : ports)
            {
                json::JsonObject o{};
                o.SetNamedValue(L"id", json::JsonValue::CreateStringValue(port.EndpointId));
                o.SetNamedValue(L"name", json::JsonValue::CreateStringValue(port.EndpointName));
                o.SetNamedValue(L"group", json::JsonValue::CreateNumberValue(port.Group));
                o.SetNamedValue(L"playTo", json::JsonValue::CreateBooleanValue(port.PlayTo));
                o.SetNamedValue(L"recordFrom", json::JsonValue::CreateBooleanValue(port.RecordFrom));
                array.Append(o);
            }

            return std::wstring{ array.Stringify() };
        }

        TimeCodeSetting ParseTimeCode(_In_ std::wstring const& text) noexcept
        {
            TimeCodeSetting setting{};

            try
            {
                json::JsonObject o{ nullptr };

                if (text.empty() || !json::JsonObject::TryParse(text, o))
                {
                    return setting;
                }

                setting.EndpointId = CappedString(o, L"id");
                setting.EndpointName = CappedString(o, L"name");
                setting.Enabled = BoolOr(o, L"enabled", !setting.EndpointId.empty() || !setting.EndpointName.empty());
                setting.Group = static_cast<uint8_t>(std::clamp(NumberOr(o, L"group", 0), 0.0, 15.0));

                auto const rate = static_cast<int32_t>(std::clamp(NumberOr(o, L"rate", 3), 0.0, 3.0));
                setting.Rate = midiapp::IsValidFrameRate(rate) ? rate : 3;

                midiapp::MidiTimeCodePosition start{};
                auto const frameRate = midiapp::FrameRateFromValue(setting.Rate);

                if (midiapp::TryParsePosition(CappedString(o, L"start"), frameRate, start))
                {
                    setting.Start = midiapp::FormatPosition(midiapp::ClampPosition(start, frameRate), frameRate);
                }
            }
            catch (...)
            {
                setting = TimeCodeSetting{};
            }

            return setting;
        }

        std::wstring WriteTimeCode(_In_ TimeCodeSetting const& setting)
        {
            json::JsonObject o{};
            o.SetNamedValue(L"enabled", json::JsonValue::CreateBooleanValue(setting.Enabled));
            o.SetNamedValue(L"id", json::JsonValue::CreateStringValue(setting.EndpointId));
            o.SetNamedValue(L"name", json::JsonValue::CreateStringValue(setting.EndpointName));
            o.SetNamedValue(L"group", json::JsonValue::CreateNumberValue(setting.Group));
            o.SetNamedValue(L"rate", json::JsonValue::CreateNumberValue(setting.Rate));
            o.SetNamedValue(L"start", json::JsonValue::CreateStringValue(setting.Start));
            return std::wstring{ o.Stringify() };
        }

        FollowClockSetting ParseFollowClock(_In_ std::wstring const& text) noexcept
        {
            FollowClockSetting setting{};

            try
            {
                json::JsonObject o{ nullptr };

                if (text.empty() || !json::JsonObject::TryParse(text, o))
                {
                    return setting;
                }

                setting.EndpointId = CappedString(o, L"id");
                setting.EndpointName = CappedString(o, L"name");
                setting.Enabled = BoolOr(o, L"enabled", false);
                setting.Group = static_cast<uint8_t>(std::clamp(NumberOr(o, L"group", 0), 0.0, 15.0));
                setting.KeepPlayingWhenLost = BoolOr(o, L"keepPlayingWhenLost", false);
            }
            catch (...)
            {
                setting = FollowClockSetting{};
            }

            return setting;
        }

        std::wstring WriteFollowClock(_In_ FollowClockSetting const& setting)
        {
            json::JsonObject o{};
            o.SetNamedValue(L"enabled", json::JsonValue::CreateBooleanValue(setting.Enabled));
            o.SetNamedValue(L"id", json::JsonValue::CreateStringValue(setting.EndpointId));
            o.SetNamedValue(L"name", json::JsonValue::CreateStringValue(setting.EndpointName));
            o.SetNamedValue(L"group", json::JsonValue::CreateNumberValue(setting.Group));
            o.SetNamedValue(L"keepPlayingWhenLost", json::JsonValue::CreateBooleanValue(setting.KeepPlayingWhenLost));
            return std::wstring{ o.Stringify() };
        }

        TransposeSourceSettings ParseTransposeSource(_In_ std::wstring const& text) noexcept
        {
            TransposeSourceSettings setting{};

            try
            {
                json::JsonObject o{ nullptr };

                if (text.empty() || !json::JsonObject::TryParse(text, o))
                {
                    return setting;
                }

                setting.Endpoint.Id = CappedString(o, L"id");
                setting.Endpoint.Name = CappedString(o, L"name");
                setting.Group = static_cast<int8_t>(std::clamp(NumberOr(o, L"group", -1), -1.0, 15.0));
                setting.Channel = static_cast<int8_t>(std::clamp(NumberOr(o, L"channel", -1), -1.0, 15.0));
                setting.OnlyKeysInRange = BoolOr(o, L"onlyKeysInRange", false);
                setting.LowestKey = static_cast<uint8_t>(std::clamp(NumberOr(o, L"lowestKey", 36), 0.0, 127.0));
                setting.HighestKey = static_cast<uint8_t>(std::clamp(NumberOr(o, L"highestKey", 47), 0.0, 127.0));
                setting.Playing.NoTransposeKey = static_cast<uint8_t>(std::clamp(NumberOr(o, L"noTransposeKey", 60), 0.0, 127.0));
                setting.Playing.TakesEffect = static_cast<TransposeTakesEffect>(std::clamp(NumberOr(o, L"takesEffect", 0), 0.0, 2.0));
                setting.Playing.WhileHeld = BoolOr(o, L"whileHeld", false);
                setting.KeysDo = static_cast<TransposeKeysDo>(std::clamp(NumberOr(o, L"keysDo", 0), 0.0, 1.0));
                setting.Playing.Mode = static_cast<TransposeMode>(std::clamp(NumberOr(o, L"moveBy", 0), 0.0, 1.0));
            }
            catch (...)
            {
                setting = TransposeSourceSettings{};
            }

            return setting;
        }

        std::wstring WriteTransposeSource(_In_ TransposeSourceSettings const& setting)
        {
            json::JsonObject o{};
            o.SetNamedValue(L"id", json::JsonValue::CreateStringValue(setting.Endpoint.Id));
            o.SetNamedValue(L"name", json::JsonValue::CreateStringValue(setting.Endpoint.Name));
            o.SetNamedValue(L"group", json::JsonValue::CreateNumberValue(setting.Group));
            o.SetNamedValue(L"channel", json::JsonValue::CreateNumberValue(setting.Channel));
            o.SetNamedValue(L"onlyKeysInRange", json::JsonValue::CreateBooleanValue(setting.OnlyKeysInRange));
            o.SetNamedValue(L"lowestKey", json::JsonValue::CreateNumberValue(setting.LowestKey));
            o.SetNamedValue(L"highestKey", json::JsonValue::CreateNumberValue(setting.HighestKey));
            o.SetNamedValue(L"noTransposeKey", json::JsonValue::CreateNumberValue(setting.Playing.NoTransposeKey));
            o.SetNamedValue(L"takesEffect", json::JsonValue::CreateNumberValue(static_cast<double>(setting.Playing.TakesEffect)));
            o.SetNamedValue(L"whileHeld", json::JsonValue::CreateBooleanValue(setting.Playing.WhileHeld));
            o.SetNamedValue(L"keysDo", json::JsonValue::CreateNumberValue(static_cast<double>(setting.KeysDo)));
            o.SetNamedValue(L"moveBy", json::JsonValue::CreateNumberValue(static_cast<double>(setting.Playing.Mode)));
            return std::wstring{ o.Stringify() };
        }

        // Snap and launch values a person can pick. Anything else in the registry is ignored.
        bool IsKnownGrid(uint32_t ticks) noexcept
        {
            switch (ticks)
            {
            case 0: case 60: case 80: case 120: case 160: case 240: case 320: case 480: case 640:
            case 960: case 1280: case 1920: case 3840: case 7680: case 15360:
                return true;
            default:
                return false;
            }
        }

        bool IsKnownBarCount(uint32_t bars) noexcept
        {
            return bars == 1 || bars == 2 || bars == 4 || bars == 8 || bars == 16;
        }

        // The old Value format, read without a default so a missing one can be told apart. A
        // value of another type was never a choice, so it's passed on as a number that isn't one.
        std::optional<uint32_t> ReadOldValueFormat(_In_z_ wchar_t const* keyPath) noexcept
        {
            DWORD type{};
            DWORD value{};
            DWORD size{ sizeof(value) };
            auto const status = ::RegGetValueW(HKEY_CURRENT_USER, keyPath, OldValueFormatName,
                RRF_RT_ANY | RRF_NOEXPAND, &type, &value, &size);

            if (status == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(value))
            {
                return value;
            }

            if (status == ERROR_SUCCESS || status == ERROR_MORE_DATA)
            {
                return UINT32_MAX;
            }

            // Missing, or unreadable just now: it's left for the next start.
            return std::nullopt;
        }

        // Velocities are shown the way the High-resolution values setting says, which this app
        // shares with Glass, Patchbay and Monitor. The first time this build runs, the Value
        // format the app saved before moves into the app's own choice there.
        void StartValueDisplay(_In_z_ wchar_t const* keyPath) noexcept
        {
            try
            {
                // A choice that couldn't be read can't be compared with the old one.
                if (FAILED(LOG_IF_FAILED(midiapp::valuedisplay::Initialize(keyPath))))
                {
                    return;
                }

                OldValueFormatMove move{};
                move.SetOverride = [](midiapp::ValueDisplayScale scale) { return midiapp::valuedisplay::SetOverride(scale); };
                move.SetOverrideDecimalPlaces = [](int32_t places) { return midiapp::valuedisplay::SetOverrideDecimalPlaces(places); };
                move.DeleteOld = [keyPath]()
                {
                    auto const status = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, keyPath, OldValueFormatName);
                    return status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(status);
                };

                auto const hasOverride = midiapp::valuedisplay::Current().Override.State != midiapp::valuedisplay::ValueState::Missing;
                LOG_IF_FAILED(MoveOldValueFormat(ReadOldValueFormat(keyPath), hasOverride, move));
            }
            CATCH_LOG();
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

    std::shared_ptr<AppearanceEditGate> AppSettings::AppearanceEdits()
    {
        if (!m_appearanceEditGate)
        {
            m_appearanceEditGate = std::make_shared<AppearanceEditGate>();
        }
        return m_appearanceEditGate;
    }

    void AppSettings::Load() noexcept
    {
        LoadShared();
        midiapp::middlec::Initialize(SettingsKeyPath);
        StartValueDisplay(SettingsKeyPath);

        m_metronomeEnabled = ReadDword(ValueMetronomeEnabled, 0) != 0;
        m_metronomeOnlyWhileRecording = ReadDword(ValueMetronomeOnlyWhileRecording, 0) != 0;
        m_metronomeEndpointId = ReadString(ValueMetronomeEndpointId, L"");
        m_metronomeEndpointName = ReadString(ValueMetronomeEndpointName, L"");
        m_metronomeGroup = static_cast<uint8_t>(std::min<uint32_t>(ReadDword(ValueMetronomeGroup, 0), 15));
        m_metronomeChannel = static_cast<uint8_t>(std::min<uint32_t>(ReadDword(ValueMetronomeChannel, 9), 15));
        m_metronomeNote = static_cast<uint8_t>(std::min<uint32_t>(ReadDword(ValueMetronomeNote, 37), 127));
        m_showLauncher = ReadDword(ValueShowLauncher, 1) != 0;
        m_showRomanNumerals = ReadDword(ValueShowRomanNumerals, 1) != 0;
        m_playChords = ReadDword(ValuePlayChords, 0) != 0;
        m_chordTheoryTerms = ReadDword(ValueChordTheoryTerms, 1) != 0;
        m_playChordsOnHover = ReadDword(ValuePlayChordsOnHover, 1) != 0;
        m_keyAndChordsInNewSequences = ReadDword(ValueKeyAndChordsInNewSequences, 1) != 0;
        m_showAssistant = ReadDword(ValueShowAssistant, 1) != 0;
        m_scaleHighlight = ReadDword(ValueScaleHighlight, 1) != 0;
        m_scaleSnap = ReadDword(ValueScaleSnap, 0) != 0;
        m_defaultOutputName = ReadString(ValueDefaultOutputName, L"");
        m_defaultOutputId = ReadString(ValueDefaultOutputId, L"");
        m_showMixer = ReadDword(ValueShowMixer, 0) != 0;

        // 0 is the overview and 1 the plain bar; 0 is under the timeline and 1 above the ruler.
        m_timelineOverview = ReadDword(ValueTimelineScrollBar, 0) == 0;
        m_timelineBarAtTop = ReadDword(ValueTimelineScrollBarPlace, 0) == 1;
        m_autoSave = ReadDword(ValueAutoSave, 1) != 0;
        m_ghostNotes = ReadDword(ValueGhostNotes, 0) != 0;
        m_rollFollowPlayhead = ReadDword(ValueRollFollowPlayhead, 0) != 0;

        auto const tenths = ReadDword(ValueBarWidth, static_cast<uint32_t>(DefaultBarWidth * 10));
        m_barWidth = std::clamp(tenths / 10.0, MinimumBarWidth, MaximumBarWidth);

        auto const snap = ReadDword(ValueSnapTicks, 240);
        m_snapTicks = IsKnownGrid(snap) ? snap : 240;

        auto const launch = ReadDword(ValueLaunchQuantizeTicks, 3840);
        m_launchQuantizeTicks = IsKnownGrid(launch) ? launch : 3840;

        auto const bars = ReadDword(ValueSlotRecordBars, 4);
        m_slotRecordBars = IsKnownBarCount(bars) ? bars : 4;

        m_editorHeight = std::clamp(static_cast<double>(ReadDword(ValueEditorHeight, 300)), 120.0, 2000.0);
        m_headerWidth = std::clamp(static_cast<double>(ReadDword(ValueHeaderWidth, static_cast<uint32_t>(DefaultHeaderWidth))), MinimumHeaderWidth, MaximumHeaderWidth);
        m_launcherWidth = std::clamp(static_cast<double>(ReadDword(ValueLauncherWidth, static_cast<uint32_t>(DefaultLauncherWidth))), MinimumLauncherWidth, MaximumLauncherWidth);

        m_noteNames = NoteSpellingFromNumber(ReadDword(ValueNoteNames, 0));
        SetNoteSpelling(m_noteNames);
        m_customBlackKeys = static_cast<uint8_t>(ReadDword(ValueNoteNamesCustomFlats, CommonBlackKeys) & AllBlackKeysMask);
        SetCustomBlackKeys(m_customBlackKeys);

        m_lastFolder = ReadString(ValueLastFolder, L"");
        m_applyDeviceOffsets = ReadDword(ValueApplyDeviceOffsets, 1) != 0;
        m_hearPatternSteps = ReadDword(ValueHearPatternSteps, 1) != 0;
        m_hearRollNotes = ReadDword(ValueHearRollNotes, 0) != 0;
        m_showAsPlayed = ReadDword(ValueShowAsPlayed, 1) != 0;
        m_stopAtSongEnd = ReadDword(ValueStopAtSongEnd, 0) != 0;
        m_recallStatesAtNextBar = ReadDword(ValueRecallStatesAtNextBar, 1) != 0;
        m_performanceFolder = ReadString(ValuePerformanceFolder, L"");
        m_performanceAsClipFile = ReadDword(ValuePerformanceFormat, 0) == 1;

        // Devices saved before tempo became a choice for each one keep the setting they all had.
        auto const clockSendsTempo = ReadDword(ValueClockSendsTempo, 1) != 0;
        m_clockOutputs = ParseClockOutputs(ReadString(ValueClockOutputs, L""), clockSendsTempo);
        m_portsOff = ParsePortsOff(ReadString(ValuePortsOff, L""));
        m_timeCode = ParseTimeCode(ReadString(ValueTimeCode, L""));
        m_followClock = ParseFollowClock(ReadString(ValueFollowClock, L""));
        m_transposeSource = ParseTransposeSource(ReadString(ValueTransposeSource, L""));
        m_remoteControlEnabled = ReadDword(ValueRemoteControlEnabled, 0) != 0;

        auto style = ReadString(ValueStyle, DefaultStyleId);
        auto const validStyle = IsValidAppearanceStyleId(style);
        m_styleId = validStyle ? style : std::wstring{ DefaultStyleId };
    }

    std::wstring AppSettings::WindowingAppearance() const
    {
        DWORD bytes{};
        auto const status = ::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueWindowingAppearance,
            RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
        if (status == ERROR_FILE_NOT_FOUND) { return {}; }
        THROW_IF_WIN32_ERROR(status);
        THROW_HR_IF(E_INVALIDARG, bytes < sizeof(wchar_t) || bytes > MaximumWindowingAppearanceBytes ||
            bytes % sizeof(wchar_t) != 0);
        std::wstring value(bytes / sizeof(wchar_t), L'\0');
        THROW_IF_WIN32_ERROR(::RegGetValueW(HKEY_CURRENT_USER, SettingsKeyPath, ValueWindowingAppearance,
            RRF_RT_REG_SZ, nullptr, value.data(), &bytes));
        THROW_HR_IF(E_INVALIDARG, bytes < sizeof(wchar_t) || bytes % sizeof(wchar_t) != 0);
        value.resize(bytes / sizeof(wchar_t) - 1);
        THROW_HR_IF(E_INVALIDARG, value.find(L'\0') != std::wstring::npos);
        return value;
    }

    _Use_decl_annotations_
    void AppSettings::WindowingAppearance(std::wstring const& value) const
    {
        THROW_HR_IF(E_INVALIDARG, value.size() >= MaximumWindowingAppearanceBytes / sizeof(wchar_t) ||
            value.find(L'\0') != std::wstring::npos);
        wil::unique_hkey key{};
        THROW_IF_WIN32_ERROR(::RegCreateKeyExW(HKEY_CURRENT_USER, SettingsKeyPath, 0, nullptr,
            REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, key.put(), nullptr));
        THROW_IF_WIN32_ERROR(::RegSetValueExW(key.get(), ValueWindowingAppearance, 0, REG_SZ,
            reinterpret_cast<BYTE const*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))));
    }

    void AppSettings::MetronomeEnabled(bool value) noexcept
    {
        m_metronomeEnabled = value;
        WriteDword(ValueMetronomeEnabled, value ? 1 : 0);
    }

    void AppSettings::MetronomeOnlyWhileRecording(bool value) noexcept
    {
        m_metronomeOnlyWhileRecording = value;
        WriteDword(ValueMetronomeOnlyWhileRecording, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::MetronomeEndpoint(std::wstring const& id, std::wstring const& name) noexcept
    {
        m_metronomeEndpointId = id;
        m_metronomeEndpointName = name;
        WriteString(ValueMetronomeEndpointId, id);
        WriteString(ValueMetronomeEndpointName, name);
    }

    void AppSettings::MetronomeGroup(uint8_t value) noexcept
    {
        m_metronomeGroup = std::min<uint8_t>(value, 15);
        WriteDword(ValueMetronomeGroup, m_metronomeGroup);
    }

    void AppSettings::MetronomeChannel(uint8_t value) noexcept
    {
        m_metronomeChannel = std::min<uint8_t>(value, 15);
        WriteDword(ValueMetronomeChannel, m_metronomeChannel);
    }

    void AppSettings::MetronomeNote(uint8_t value) noexcept
    {
        m_metronomeNote = std::min<uint8_t>(value, 127);
        WriteDword(ValueMetronomeNote, m_metronomeNote);
    }

    void AppSettings::ShowLauncher(bool value) noexcept
    {
        m_showLauncher = value;
        WriteDword(ValueShowLauncher, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ShowRomanNumerals(bool value) noexcept
    {
        m_showRomanNumerals = value;
        WriteDword(ValueShowRomanNumerals, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::PlayChords(bool value) noexcept
    {
        m_playChords = value;
        WriteDword(ValuePlayChords, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ChordTheoryTerms(bool value) noexcept
    {
        m_chordTheoryTerms = value;
        WriteDword(ValueChordTheoryTerms, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::PlayChordsOnHover(bool value) noexcept
    {
        m_playChordsOnHover = value;
        WriteDword(ValuePlayChordsOnHover, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::KeyAndChordsInNewSequences(bool value) noexcept
    {
        m_keyAndChordsInNewSequences = value;
        WriteDword(ValueKeyAndChordsInNewSequences, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ShowAssistant(bool value) noexcept
    {
        m_showAssistant = value;
        WriteDword(ValueShowAssistant, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ScaleHighlight(bool value) noexcept
    {
        m_scaleHighlight = value;
        WriteDword(ValueScaleHighlight, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ScaleSnap(bool value) noexcept
    {
        m_scaleSnap = value;
        WriteDword(ValueScaleSnap, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::DefaultOutput(std::wstring const& name, std::wstring const& id) noexcept
    {
        m_defaultOutputName = name;
        m_defaultOutputId = id;
        WriteString(ValueDefaultOutputName, name);
        WriteString(ValueDefaultOutputId, id);
    }

    void AppSettings::ShowMixer(bool value) noexcept
    {
        m_showMixer = value;
        WriteDword(ValueShowMixer, value ? 1 : 0);
    }

    void AppSettings::TimelineOverview(bool value) noexcept
    {
        m_timelineOverview = value;
        WriteDword(ValueTimelineScrollBar, value ? 0 : 1);
    }

    void AppSettings::TimelineBarAtTop(bool value) noexcept
    {
        m_timelineBarAtTop = value;
        WriteDword(ValueTimelineScrollBarPlace, value ? 1 : 0);
    }

    void AppSettings::AutoSave(bool value) noexcept
    {
        m_autoSave = value;
        WriteDword(ValueAutoSave, value ? 1 : 0);
    }

    void AppSettings::GhostNotes(bool value) noexcept
    {
        m_ghostNotes = value;
        WriteDword(ValueGhostNotes, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::RollFollowPlayhead(bool value) noexcept
    {
        m_rollFollowPlayhead = value;
        WriteDword(ValueRollFollowPlayhead, value ? 1 : 0);
    }

    void AppSettings::BarWidth(double value) noexcept
    {
        m_barWidth = std::clamp(value, MinimumBarWidth, MaximumBarWidth);
        WriteDword(ValueBarWidth, static_cast<uint32_t>(std::lround(m_barWidth * 10)));
    }

    void AppSettings::SnapTicks(uint32_t value) noexcept
    {
        if (IsKnownGrid(value))
        {
            m_snapTicks = value;
            WriteDword(ValueSnapTicks, value);
        }
    }

    void AppSettings::LaunchQuantizeTicks(uint32_t value) noexcept
    {
        if (IsKnownGrid(value))
        {
            m_launchQuantizeTicks = value;
            WriteDword(ValueLaunchQuantizeTicks, value);
        }
    }

    void AppSettings::SlotRecordBars(uint32_t value) noexcept
    {
        if (IsKnownBarCount(value))
        {
            m_slotRecordBars = value;
            WriteDword(ValueSlotRecordBars, value);
        }
    }

    void AppSettings::EditorHeight(double value) noexcept
    {
        m_editorHeight = std::clamp(value, 120.0, 2000.0);
        WriteDword(ValueEditorHeight, static_cast<uint32_t>(std::lround(m_editorHeight)));
    }

    void AppSettings::HeaderWidth(double value) noexcept
    {
        m_headerWidth = std::clamp(value, MinimumHeaderWidth, MaximumHeaderWidth);
        WriteDword(ValueHeaderWidth, static_cast<uint32_t>(std::lround(m_headerWidth)));
    }

    void AppSettings::LauncherWidth(double value) noexcept
    {
        m_launcherWidth = std::clamp(value, MinimumLauncherWidth, MaximumLauncherWidth);
        WriteDword(ValueLauncherWidth, static_cast<uint32_t>(std::lround(m_launcherWidth)));
    }

    _Use_decl_annotations_
    void AppSettings::NoteNames(NoteSpelling value) noexcept
    {
        m_noteNames = NoteSpellingFromNumber(static_cast<uint32_t>(value));
        SetNoteSpelling(m_noteNames);
        WriteDword(ValueNoteNames, static_cast<uint32_t>(m_noteNames));
    }

    _Use_decl_annotations_
    void AppSettings::CustomBlackKeys(uint8_t flats) noexcept
    {
        m_customBlackKeys = static_cast<uint8_t>(flats & AllBlackKeysMask);
        SetCustomBlackKeys(m_customBlackKeys);
        WriteDword(ValueNoteNamesCustomFlats, m_customBlackKeys);
    }

    _Use_decl_annotations_
    void AppSettings::LastFolder(std::wstring const& value) noexcept
    {
        m_lastFolder = value;
        WriteString(ValueLastFolder, value);
    }

    void AppSettings::ApplyDeviceOffsets(bool value) noexcept
    {
        m_applyDeviceOffsets = value;
        WriteDword(ValueApplyDeviceOffsets, value ? 1 : 0);
    }

    void AppSettings::HearPatternSteps(bool value) noexcept
    {
        m_hearPatternSteps = value;
        WriteDword(ValueHearPatternSteps, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::HearRollNotes(bool value) noexcept
    {
        m_hearRollNotes = value;
        WriteDword(ValueHearRollNotes, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ShowAsPlayed(bool value) noexcept
    {
        m_showAsPlayed = value;
        WriteDword(ValueShowAsPlayed, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::StopAtSongEnd(bool value) noexcept
    {
        m_stopAtSongEnd = value;
        WriteDword(ValueStopAtSongEnd, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::RecallStatesAtNextBar(bool value) noexcept
    {
        m_recallStatesAtNextBar = value;
        WriteDword(ValueRecallStatesAtNextBar, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::PerformanceFolder(std::wstring const& value) noexcept
    {
        try
        {
            m_performanceFolder = value;
            WriteString(ValuePerformanceFolder, value);
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void AppSettings::PerformanceAsClipFile(bool value) noexcept
    {
        m_performanceAsClipFile = value;
        WriteDword(ValuePerformanceFormat, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::ClockOutputs(std::vector<ClockOutputSetting> const& value) noexcept
    {
        try
        {
            m_clockOutputs = value;
            m_clockOutputs.resize(std::min(m_clockOutputs.size(), MaximumClockOutputs));
            WriteString(ValueClockOutputs, WriteClockOutputs(m_clockOutputs));
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void AppSettings::PortsOff(std::vector<PortSetting> const& value) noexcept
    {
        try
        {
            m_portsOff.clear();

            for (auto const& port : value)
            {
                if (m_portsOff.size() >= MaximumPortsOff)
                {
                    break;
                }

                if ((!port.EndpointId.empty() || !port.EndpointName.empty()) && (!port.PlayTo || !port.RecordFrom))
                {
                    m_portsOff.push_back(port);
                }
            }

            WriteString(ValuePortsOff, WritePortsOff(m_portsOff));
        }
        catch (...)
        {
        }
    }

    std::wstring AppSettings::SavedProgressions() const noexcept
    {
        return ReadString(ValueProgressions, L"");
    }

    _Use_decl_annotations_
    bool AppSettings::SaveProgressions(std::wstring const& value) const noexcept
    {
        WriteString(ValueProgressions, value);
        return SavedProgressions() == value;
    }

    std::wstring AppSettings::RecentSequencesText() const noexcept
    {
        return ReadString(ValueRecentSequences, L"");
    }

    _Use_decl_annotations_
    InputScriptAssignment AppSettings::InputScript(std::wstring const& endpointId) const
    {
        auto value = ReadString(L"InputScript:" + endpointId, L"");
        // A colon can't occur in a shelf file name. Old file-only assignments still drop on error.
        constexpr std::wstring_view pass = L"pass:";
        if (value.starts_with(pass)) { return { value.substr(pass.size()), true }; }
        return { std::move(value), false };
    }

    _Use_decl_annotations_
    void AppSettings::SetInputScript(std::wstring const& endpointId, InputScriptAssignment const& assignment)
    {
        if (endpointId.empty() || (assignment.File.empty() ? assignment.PassThroughOnError : !IsInputScriptName(assignment.File)))
        {
            throw std::invalid_argument("Invalid input script assignment");
        }
        WriteString(L"InputScript:" + endpointId, assignment.PassThroughOnError ? L"pass:" + assignment.File : assignment.File);
        THROW_HR_IF(E_FAIL, InputScript(endpointId) != assignment);
    }

    _Use_decl_annotations_
    void AppSettings::RecentSequencesText(std::wstring const& value) const noexcept
    {
        WriteString(ValueRecentSequences, value);
    }

    std::wstring AppSettings::RecentSetlistsText() const noexcept
    {
        return ReadString(ValueRecentSetlists, L"");
    }

    _Use_decl_annotations_
    void AppSettings::RecentSetlistsText(std::wstring const& value) const noexcept
    {
        WriteString(ValueRecentSetlists, value);
    }

    _Use_decl_annotations_
    void AppSettings::TimeCode(TimeCodeSetting const& value) noexcept
    {
        try
        {
            m_timeCode = value;
            WriteString(ValueTimeCode, WriteTimeCode(m_timeCode));
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void AppSettings::FollowClock(FollowClockSetting const& value) noexcept
    {
        try
        {
            m_followClock = value;
            WriteString(ValueFollowClock, WriteFollowClock(m_followClock));
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void AppSettings::TransposeSource(TransposeSourceSettings const& value) noexcept
    {
        try
        {
            m_transposeSource = value;
            WriteString(ValueTransposeSource, WriteTransposeSource(m_transposeSource));
        }
        catch (...)
        {
        }
    }

    void AppSettings::RemoteControlEnabled(bool value) noexcept
    {
        m_remoteControlEnabled = value;
        WriteDword(ValueRemoteControlEnabled, value ? 1 : 0);
    }

    _Use_decl_annotations_
    void AppSettings::StyleId(std::wstring const& value) noexcept
    {
        try
        {
            m_styleId = value.empty() ? std::wstring{ DefaultStyleId } : value;
            WriteString(ValueStyle, m_styleId);
        }
        catch (...)
        {
        }
    }
}
