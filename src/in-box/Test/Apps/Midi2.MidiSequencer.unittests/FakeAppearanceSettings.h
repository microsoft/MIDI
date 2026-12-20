// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// In-memory settings for the appearance adapter's tests. The defaults match AppSettings' and
// middle C's: no stored shared default and no override.

#pragma once

#include "AppearanceSettings.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

struct FakeAppearance
{
    std::map<midisequencer::AppearanceSetting, std::wstring> Values{
        { midisequencer::AppearanceSetting::Style, L"night-drive" },
        { midisequencer::AppearanceSetting::Theme, L"0" },
        { midisequencer::AppearanceSetting::Backdrop, L"0" },
        { midisequencer::AppearanceSetting::UseCustomBackgroundColor, L"0" },
        { midisequencer::AppearanceSetting::BackgroundColorArgb, L"4280295456" },
        { midisequencer::AppearanceSetting::TimelineScrollBar, L"0" },
        { midisequencer::AppearanceSetting::TimelineScrollBarPlace, L"0" },
        { midisequencer::AppearanceSetting::AutoSave, L"1" },
        { midisequencer::AppearanceSetting::ShowRomanNumerals, L"1" },
        { midisequencer::AppearanceSetting::NoteNames, L"0" },
        { midisequencer::AppearanceSetting::NoteNamesCustomFlats, L"26" },
        { midisequencer::AppearanceSetting::MiddleCOverride, L"" },
        { midisequencer::AppearanceSetting::MiddleCDefault, L"" },
        { midisequencer::AppearanceSetting::DefaultOutput, L"0:" },
        { midisequencer::AppearanceSetting::ShowAssistant, L"1" },
        { midisequencer::AppearanceSetting::AlwaysOnTop, L"0" },
        { midisequencer::AppearanceSetting::PerformanceFolder, L"" },
        { midisequencer::AppearanceSetting::PerformanceFormat, L"0" },
        { midisequencer::AppearanceSetting::ChordTheoryTerms, L"1" },
        { midisequencer::AppearanceSetting::PlayChordsOnHover, L"1" },
        { midisequencer::AppearanceSetting::KeyAndChordsInNewSequences, L"1" },
    };
    size_t Writes{ 0 };
    size_t Refreshes{ 0 };
    std::optional<midisequencer::AppearanceSetting> LastRefreshed{};
    bool FailRefresh{ false };
    bool IgnoreWrites{ false };
    std::function<void()> OnRead{};
    std::function<void()> OnRefresh{};
    std::shared_ptr<midisequencer::AppearanceEditGate> EditGate{ std::make_shared<midisequencer::AppearanceEditGate>() };

    midisequencer::AppearanceSettingsAccess Access()
    {
        return {
            [this](midisequencer::AppearanceSetting setting)
            {
                if (OnRead)
                {
                    OnRead();
                }
                return Values.at(setting);
            },
            [this](midisequencer::AppearanceSetting setting, std::wstring const& value)
            {
                ++Writes;
                if (!IgnoreWrites)
                {
                    Values.at(setting) = value;
                }
            },
            [this](midisequencer::AppearanceSetting setting)
            {
                ++Refreshes;
                LastRefreshed = setting;
                if (std::exchange(FailRefresh, false))
                {
                    throw std::runtime_error("Injected appearance refresh failure.");
                }
                if (OnRefresh)
                {
                    OnRefresh();
                }
            },
            [](std::wstring_view key) { return std::wstring{ key }; },
            EditGate,
        };
    }
};
