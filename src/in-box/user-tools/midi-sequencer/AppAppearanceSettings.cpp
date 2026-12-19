// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppearanceSettings.h"
#include "AppSettings.h"
#include "MiddleC.h"
#include "NoteSpelling.h"

namespace midisequencer
{
    static_assert(LowestMiddleCOctave == midiapp::middlec::LowestChoice);
    static_assert(HighestMiddleCOctave == midiapp::middlec::HighestChoice);
    static_assert(CustomFlatsMask == AllBlackKeysMask);

    namespace
    {
        std::wstring MiddleCValue(_In_ midiapp::middlec::StoredValue const& stored)
        {
            // A missing or unreadable value shows as "use the default", as the panel shows it.
            return stored.State == midiapp::middlec::ValueState::Valid ? std::to_wstring(stored.Octave) : std::wstring{};
        }

        std::optional<uint8_t> MiddleCOctave(_In_ std::wstring const& value)
        {
            if (value.empty())
            {
                return std::nullopt;
            }
            auto const number = AppearanceSettingNumber(value);
            THROW_HR_IF(E_INVALIDARG, !number || !midiapp::middlec::IsValidChoice(*number));
            return static_cast<uint8_t>(*number);
        }

        // A stored folder that isn't a full path is never used, so it reads as the usual one. It's
        // left as it is: only a change the person makes writes it. Reported once for each value,
        // so drawing the page again doesn't repeat it, and without the path, which can hold a user name.
        std::wstring PerformanceFolderValue(_In_ std::wstring const& stored)
        {
            if (IsValidPerformanceFolder(stored))
            {
                return stored;
            }
            static std::atomic<size_t> reported{ 0 };
            auto const value = std::hash<std::wstring>{}(stored) | 1;
            if (reported.exchange(value) != value)
            {
                MIDIAPP_LOG_WARNING(L"The stored performance folder isn't a full path, so Settings shows the usual folder. The stored value is unchanged.");
            }
            return {};
        }
    }

    _Use_decl_annotations_
    AppearanceSettingsAccess MakeAppAppearanceSettingsAccess(
        AppSettings& settings, std::function<void(AppearanceSetting)> refresh,
        std::function<std::wstring(std::wstring_view)> localize)
    {
        AppearanceSettingsAccess access{};
        access.Read = [&settings](AppearanceSetting setting) -> std::wstring
        {
            switch (setting)
            {
            case AppearanceSetting::Style: return settings.StyleId();
            case AppearanceSetting::Theme: return std::to_wstring(static_cast<uint32_t>(settings.Theme()));
            case AppearanceSetting::Backdrop: return std::to_wstring(static_cast<uint32_t>(settings.Backdrop()));
            case AppearanceSetting::UseCustomBackgroundColor: return settings.UseCustomBackgroundColor() ? L"1" : L"0";
            case AppearanceSetting::BackgroundColorArgb: return std::to_wstring(settings.BackgroundColorArgb());
            case AppearanceSetting::TimelineScrollBar: return settings.TimelineOverview() ? L"0" : L"1";
            case AppearanceSetting::TimelineScrollBarPlace: return settings.TimelineBarAtTop() ? L"1" : L"0";
            case AppearanceSetting::AutoSave: return settings.AutoSave() ? L"1" : L"0";
            case AppearanceSetting::ShowRomanNumerals: return settings.ShowRomanNumerals() ? L"1" : L"0";
            case AppearanceSetting::NoteNames: return std::to_wstring(static_cast<uint32_t>(settings.NoteNames()));
            case AppearanceSetting::NoteNamesCustomFlats: return std::to_wstring(static_cast<uint32_t>(settings.CustomBlackKeys()));
            case AppearanceSetting::MiddleCOverride: return MiddleCValue(midiapp::middlec::Current().Override);
            case AppearanceSetting::MiddleCDefault: return MiddleCValue(midiapp::middlec::Current().Default);
            case AppearanceSetting::DefaultOutput: return EncodeDefaultOutputSetting(settings.DefaultOutputId(), settings.DefaultOutputName());
            case AppearanceSetting::ShowAssistant: return settings.ShowAssistant() ? L"1" : L"0";
            case AppearanceSetting::AlwaysOnTop: return settings.AlwaysOnTop() ? L"1" : L"0";
            case AppearanceSetting::PerformanceFolder: return PerformanceFolderValue(settings.PerformanceFolder());
            case AppearanceSetting::PerformanceFormat: return settings.PerformanceAsClipFile() ? L"1" : L"0";
            case AppearanceSetting::ChordTheoryTerms: return settings.ChordTheoryTerms() ? L"1" : L"0";
            case AppearanceSetting::PlayChordsOnHover: return settings.PlayChordsOnHover() ? L"1" : L"0";
            case AppearanceSetting::KeyAndChordsInNewSequences: return settings.KeyAndChordsInNewSequences() ? L"1" : L"0";
            default: winrt::throw_hresult(E_INVALIDARG);
            }
        };
        access.Write = [&settings](AppearanceSetting setting, std::wstring const& value)
        {
            THROW_HR_IF(E_INVALIDARG, !IsValidAppearanceSettingValue(setting, value));
            switch (setting)
            {
            case AppearanceSetting::Style:
                settings.StyleId(value);
                return;
            case AppearanceSetting::DefaultOutput:
            {
                auto const parts = DecodeDefaultOutputSetting(value);
                THROW_HR_IF(E_INVALIDARG, !parts);
                settings.DefaultOutput(std::wstring{ parts->Name }, std::wstring{ parts->Id });
                return;
            }
            // Middle C keeps its own cached copy and changes it only when the registry write
            // works. A failed write leaves the value as it was, and the read back reports it.
            case AppearanceSetting::MiddleCOverride:
                static_cast<void>(midiapp::middlec::SetOverride(MiddleCOctave(value)));
                return;
            case AppearanceSetting::MiddleCDefault:
                static_cast<void>(midiapp::middlec::SetDefault(MiddleCOctave(value)));
                return;
            case AppearanceSetting::PerformanceFolder:
                settings.PerformanceFolder(value);
                return;
            default:
                break;
            }
            auto const number = AppearanceSettingNumber(value);
            THROW_HR_IF(E_INVALIDARG, !number);
            switch (setting)
            {
            case AppearanceSetting::Theme: settings.Theme(static_cast<AppTheme>(*number)); break;
            case AppearanceSetting::Backdrop: settings.Backdrop(static_cast<WindowBackdrop>(*number)); break;
            case AppearanceSetting::UseCustomBackgroundColor: settings.UseCustomBackgroundColor(*number != 0); break;
            case AppearanceSetting::BackgroundColorArgb: settings.BackgroundColorArgb(*number); break;
            case AppearanceSetting::TimelineScrollBar: settings.TimelineOverview(*number == 0); break;
            case AppearanceSetting::TimelineScrollBarPlace: settings.TimelineBarAtTop(*number != 0); break;
            case AppearanceSetting::AutoSave: settings.AutoSave(*number != 0); break;
            case AppearanceSetting::ShowRomanNumerals: settings.ShowRomanNumerals(*number != 0); break;
            case AppearanceSetting::NoteNames: settings.NoteNames(NoteSpellingFromNumber(*number)); break;
            case AppearanceSetting::NoteNamesCustomFlats: settings.CustomBlackKeys(static_cast<uint8_t>(*number)); break;
            case AppearanceSetting::ShowAssistant: settings.ShowAssistant(*number != 0); break;
            case AppearanceSetting::AlwaysOnTop: settings.AlwaysOnTop(*number != 0); break;
            case AppearanceSetting::PerformanceFormat: settings.PerformanceAsClipFile(*number != 0); break;
            case AppearanceSetting::ChordTheoryTerms: settings.ChordTheoryTerms(*number != 0); break;
            case AppearanceSetting::PlayChordsOnHover: settings.PlayChordsOnHover(*number != 0); break;
            case AppearanceSetting::KeyAndChordsInNewSequences: settings.KeyAndChordsInNewSequences(*number != 0); break;
            default: winrt::throw_hresult(E_INVALIDARG);
            }
        };
        access.Refresh = std::move(refresh);
        access.Localize = std::move(localize);
        access.EditGate = settings.AppearanceEdits();
        return access;
    }
}
