// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Pasting what Hooktheory puts on the clipboard (design section 43).
//
// When you copy a melody, chords or both in Hooktheory, it puts JSON text on the clipboard. That
// text is Hooktheory's own, and it isn't documented. This app only reads it, and only the parts
// listed here; it doesn't define the format and never writes it.
//
// What's read: the key or keys (a tonic and a scale), the melody as scale degrees with an octave,
// and the chords as a root degree with a type, inversion, secondary (applied) degree, added,
// left out, altered and suspended notes, a borrowed scale and a pedal note. Rests are skipped.
// Tempo, meter, swing, sections and the rest are counted and left out.
//
// The text can hold the same song twice: an older layout at the top level, with times in
// quarter notes counted from 1, and a "modern" one with times in ticks. The modern one is read
// when its version is one this app knows, and the older one otherwise.
//
// !!! THE TEXT IS UNTRUSTED. !!! Its size and counts are capped, values of the wrong kind are
// skipped and counted, and nothing in it can make this throw. No XAML: the tests compile this
// unchanged.

#include <sal.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // Text longer than this, in characters, isn't read at all.
    inline constexpr size_t MaximumHooktheoryTextLength = 4 * 1024 * 1024;

    // Past these, the rest are left out and counted.
    inline constexpr size_t MaximumHooktheoryNotes = 100000;
    inline constexpr size_t MaximumHooktheoryChords = 10000;
    inline constexpr size_t MaximumHooktheoryKeys = 1000;

    // The modern layout's ticks per quarter note.
    inline constexpr int64_t HooktheoryTicksPerQuarterNote = 480;

    // The text has no velocity, so every note gets this (96 in MIDI 1.0 terms).
    inline constexpr uint16_t HooktheoryNoteVelocity = 0xC000;

    enum class HooktheoryStatus : uint8_t
    {
        Read,

        // Hooktheory's text, but no notes or chords in it.
        NothingToPaste,

        // Not Hooktheory's text.
        NotThisFormat,

        // Over MaximumHooktheoryTextLength.
        TooLarge,
    };

    enum class HooktheoryLayout : uint8_t
    {
        None,
        Modern,
        Older,
    };

    struct HooktheoryPaste
    {
        HooktheoryStatus Status{ HooktheoryStatus::NotThisFormat };
        HooktheoryLayout Layout{ HooktheoryLayout::None };

        // From time 0, in this app's ticks. Notes are on channel 0, sorted by time then note
        // number. Chords are sorted and don't overlap. The first key is at time 0.
        std::vector<Note> Notes{};
        std::vector<ChordEvent> Chords{};
        std::vector<KeyChange> Keys{};

        // Where the copy ends: the end of its last note, chord or rest.
        int64_t Length{ 0 };

        // Left out because they couldn't be read, were out of range, or were over the caps.
        size_t SkippedNotes{ 0 };
        size_t SkippedChords{ 0 };
        size_t SkippedKeys{ 0 };

        // Read as the nearest chord or key this app has: something the chord types or scales
        // here can't hold was dropped or changed.
        size_t ApproximatedChords{ 0 };
        size_t ApproximatedKeys{ 0 };

        // Tempo, meter, swing, section, break and audio entries, which aren't pasted.
        size_t IgnoredEvents{ 0 };

        bool HasSomething() const noexcept { return Status == HooktheoryStatus::Read && (!Notes.empty() || !Chords.empty()); }
    };

    // Reads clipboard text. NotThisFormat for anything that isn't Hooktheory's JSON.
    //
    // A melody note is a scale degree ("1" to "7", with "b" or "#" before it to lower or raise it
    // a semitone) and an octave, in the key at the note's time. Degree 1 at octave 0 is the
    // tonic nearest middle C: C to F♯ from middle C up (60 to 66), G to B below it (55 to 59).
    HooktheoryPaste ReadHooktheoryText(_In_ std::wstring_view text);

    // Puts pasted keys (from time 0) at a tick. Keys already in [tick, tick + length) are taken
    // out first, and the key that was in force at tick + length starts again there, so the song
    // after the paste keeps its key. Chords don't change.
    void PasteKeys(
        _Inout_ HarmonyTrack& harmony,
        _In_ std::vector<KeyChange> const& keys,
        _In_ int64_t length,
        _In_ int64_t tick);
}
