// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Which octave number the tools give middle C (note 60) when they show or read a note name.
//
// DefaultMiddleCOctave under HKCU\Software\Microsoft\Windows MIDI Services\Tools is the choice for
// every tool. OverrideMiddleCOctave under one tool's own key is that tool's choice. Either can be
// missing, which is not an error: a missing override means the default, and a missing default
// means the Windows MIDI Services API's own default (C3). Only 3, 4 and 5 are valid. Any other
// value is ignored and shown as invalid in the tool's settings.
//
// A tool calls Initialize once as it starts, with its own settings key. After that the octave is
// kept in memory, and the registry is only read again when the customer changes the setting.
// Octave numbers come from MidiMessageHelper::GetNoteOctaveFromNoteIndex in the API.

#include <sal.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace midiapp::middlec
{
    inline constexpr wchar_t ToolsKeyPath[] = LR"(Software\Microsoft\Windows MIDI Services\Tools)";
    inline constexpr wchar_t DefaultValueName[] = L"DefaultMiddleCOctave";
    inline constexpr wchar_t OverrideValueName[] = L"OverrideMiddleCOctave";

    inline constexpr uint8_t LowestChoice = 3;
    inline constexpr uint8_t HighestChoice = 5;

    // What the API uses when nobody says otherwise. Read from the API at startup; this is only
    // the fallback for when the API can't be reached.
    inline constexpr uint8_t FallbackApiDefault = 3;

    inline constexpr bool IsValidChoice(_In_ uint32_t octave) noexcept
    {
        return octave >= LowestChoice && octave <= HighestChoice;
    }

    enum class ValueState
    {
        Missing,
        Valid,
        Invalid
    };

    // One registry value as it was found.
    struct StoredValue
    {
        ValueState State{ ValueState::Missing };

        // the octave, when State is Valid
        uint8_t Octave{ 0 };

        // what was there, as text, when State is Invalid, so the settings can show it
        std::wstring Found{};
    };

    struct Settings
    {
        StoredValue Default{};
        StoredValue Override{};

        // the API's own default
        uint8_t ApiDefault{ FallbackApiDefault };

        // the default for every tool: the registry default when it's valid, or the API's
        uint8_t DefaultOctave() const noexcept
        {
            return Default.State == ValueState::Valid ? Default.Octave : ApiDefault;
        }

        // what this tool uses: its override when that's valid, or the default
        uint8_t EffectiveOctave() const noexcept
        {
            return Override.State == ValueState::Valid ? Override.Octave : DefaultOctave();
        }
    };

    // Reads both values once. toolKeyPath is the tool's own HKCU key, for example
    // Software\Microsoft\Windows MIDI Services\Tools\midiglass. Never throws.
    void Initialize(_In_ std::wstring_view toolKeyPath) noexcept;

    // What was read, for the settings panel.
    Settings Current() noexcept;

    // The octave this tool gives middle C. Safe to call from any thread.
    uint8_t Octave() noexcept;

    // Writes the value for every tool, or deletes it when octave is empty. Updates this tool
    // right away; other tools pick it up when they next start. False when the write failed.
    bool SetDefault(_In_ std::optional<uint8_t> octave) noexcept;

    // Writes this tool's own value, or deletes it when octave is empty so the tool follows the
    // default. Updates this tool right away. False when the write failed.
    bool SetOverride(_In_ std::optional<uint8_t> octave) noexcept;

    // The octave number of note 0 to 127, with middle C in this tool's octave.
    int32_t NoteOctave(_In_ int32_t note) noexcept;

    // The same, with middle C in the octave given.
    int32_t NoteOctave(_In_ int32_t note, _In_ uint8_t middleCOctave) noexcept;

    // The octave number of note 0: -2 when middle C is C3, -1 for C4, 0 for C5. Note names
    // are read with it: octave n starts at note (n - LowestOctave()) * 12.
    int32_t LowestOctave() noexcept;

    // The note number that starts octave n, which can be outside 0 to 127.
    int32_t FirstNoteOfOctave(_In_ int32_t octave) noexcept;
}
