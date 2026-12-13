// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Types shared by the MIDI Script engine and the hosts that run it. Pure: no QuickJS, no WinRT.
// The rules these follow are in src/prototypes/midi-script/design/MIDI-Script-contract.md.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "MidiScriptCatalog.g.h"

namespace midiscript
{
    using Kind = catalog::Kind;
    using Field = catalog::Field;
    using Raw = catalog::Raw;
    using Protocol = catalog::Protocol;

    // ---- run and shared values (contract section 7)

    // What a stored value is. A plain number reads as itself. A scaled value remembers the scale
    // it was read at, so a script reads it the way the message held it.
    enum class ValueKind : uint8_t
    {
        Plain,
        Velocity,
        Value,
        Percent,
    };

    struct VariableValue
    {
        bool IsSet{ false };
        uint32_t Raw{ 0 };

        // The top of the stored scale: 127 for a 7-bit velocity, 10000 for a percent. 0 for a
        // plain number.
        uint32_t Range{ 0 };
        ValueKind Kind{ ValueKind::Plain };

        bool operator==(VariableValue const&) const = default;
    };

    // The shared values. The host owns them, and may share them with other steps and threads,
    // so it does its own locking. The engine calls these while a script runs, so they must be
    // quick, must not throw, and must never call back into the engine.
    class ISharedValues
    {
    public:
        virtual VariableValue Get(_In_ size_t index) noexcept = 0;
        virtual void Set(_In_ size_t index, _In_ VariableValue const& value) noexcept = 0;

    protected:
        ~ISharedValues() = default;
    };

    // Read-only numbers the host offers in the host object. Same rules as ISharedValues.
    class IHostValues
    {
    public:
        // False when the value isn't available right now; the script reads undefined.
        virtual bool Get(_In_ size_t index, _Out_ double& value) noexcept = 0;

    protected:
        ~IHostValues() = default;
    };

    // The names the host provides. They're fixed before the script's top-level code runs.
    struct HostNames
    {
        std::vector<std::string> Run{};
        std::vector<std::string> Shared{};
        std::vector<std::string> Host{};

        // Patchbay's names ignore case: shared.NoteOnCount and shared.noteOnCount are one value.
        bool IgnoreCase{ false };
    };

    // Which host the script runs in. It decides what midi.declare accepts.
    enum class HostKind : uint8_t
    {
        Patchbay,
        SequencerInput,
        SequencerTrack,
        SequencerOutput,
        Glass,
    };

    // The host's name in the API catalog and in test files (contract section 16).
    constexpr std::string_view HostKindId(_In_ HostKind host) noexcept
    {
        switch (host)
        {
        case HostKind::Patchbay: return "patchbay";
        case HostKind::SequencerInput: return "sequencer-input";
        case HostKind::SequencerTrack: return "sequencer-track";
        case HostKind::SequencerOutput: return "sequencer-output";
        case HostKind::Glass: return "glass";
        }

        return {};
    }

    // ---- time

    // A monotonic clock in microseconds. The test runner uses a fake one that moves only when a
    // test says so (contract section 16).
    class IClock
    {
    public:
        virtual uint64_t NowMicroseconds() noexcept = 0;

        // Called as each call into the script returns (and as top-level code ends), before the
        // engine reads the clock to see how long the call took. A fake clock moves on here.
        virtual void CallEnded() noexcept {}

        // Called every so often while a script runs. True stops the script, as the hard timeout.
        // A fake clock can't move during a call, so it can stop a runaway script some other way.
        virtual bool PastDeadline(_In_ uint64_t deadlineMicroseconds) noexcept
        {
            return NowMicroseconds() >= deadlineMicroseconds;
        }

    protected:
        ~IClock() = default;
    };

    // ---- counts (contract section 14)

    struct Counters
    {
        uint64_t Ignored{ 0 };
        uint64_t Refused{ 0 };
        uint64_t Slow{ 0 };
        uint64_t Errors{ 0 };
        uint64_t TurnedOff{ 0 };
        uint64_t ConsoleDropped{ 0 };
    };

    // ---- text the person reads

    // Every message the engine itself writes. The host turns each into text from its own
    // resource files, so they're translated with the rest of the app. Arguments go in {0}, {1}.
    enum class TextId : uint16_t
    {
        AtLine,                     // {0} (line {1})
        ScriptTooBig,               // the script is over the size limit
        ScriptNotUtf8,              // the script text isn't valid UTF-8
        RefusedSyntax,              // {0} isn't available in MIDI scripts
        MissingOnMessage,           // no function onMessage(m)
        TopLevelTooLong,            // top-level code ran past its time limit
        CallTooLong,                // a call reached the hard timeout
        OutOfMemory,                // the script ran out of memory
        DeclareTwice,               // midi.declare called a second time
        DeclareOutsideTopLevel,     // midi.declare called outside top-level code
        DeclareNotObject,           // midi.declare's argument isn't one plain object
        DeclareUnknownSetting,      // {0} isn't a setting
        DeclareNotInThisHost,       // {0} isn't available in this host
        DeclareNotBoolean,          // {0} has to be true or false
        DeclareOutputsNotList,      // outputs isn't a list of strings
        DeclareOutputsCount,        // outputs needs 1 to 64 names
        DeclareOutputName,          // {0} isn't a valid output name
        DeclareOutputDuplicate,     // {0} and {1} differ only in case
        NameNotThere,               // reading or writing {0}, which isn't there
        FieldNotOnMessage,          // writing {0}, which this message doesn't have
        ReadOnly,                   // {0} is read-only
        NotANumber,                 // {0} has to be a number
        NoSuchOutput,               // forward: output {0} doesn't exist
        NotAMessage,                // {0} needs a message
        BadArguments,               // {0}: arguments out of range
        VelocityOnNoteOff,          // writing velocity on a note off
        ResetFailed,                // reset can't make that kind
        InternalError,              // the engine failed in a way that isn't the script's fault
    };

    class ITextProvider
    {
    public:
        // The format text for an id, with {0} and {1} where the arguments go.
        virtual std::wstring Text(_In_ TextId id) noexcept = 0;

    protected:
        ~ITextProvider() = default;
    };

    // ---- the console (contract section 14)

    enum class ConsoleLevel : uint8_t
    {
        Log,
        Warning,
        Error,
    };

    struct ConsoleLine
    {
        uint64_t TimeMicroseconds{ 0 };
        ConsoleLevel Level{ ConsoleLevel::Log };
        std::wstring Text{};
    };

    // ---- limits (contract section 14). The host can change them per step.

    struct Limits
    {
        uint64_t SlowMicroseconds{ 100 };
        uint64_t TimeoutMicroseconds{ 10'000 };
        uint64_t LoadTimeoutMicroseconds{ 100'000 };
        uint32_t BreakerCount{ 3 };
        uint64_t BreakerWindowMicroseconds{ 1'000'000 };

        // On top of what the engine itself uses once it's set up.
        size_t MemoryBytes{ 1024 * 1024 };
        size_t StackBytes{ 64 * 1024 };
        size_t ScriptBytes{ 256 * 1024 };
        uint32_t ForwardsPerCall{ 64 };
        uint32_t MaxOutputs{ 64 };
        uint32_t ConsoleLines{ 1000 };
        uint32_t ConsoleLinesPerSecond{ 100 };
    };

    // What a step does with a message when a call fails (decision 4).
    enum class OnError : uint8_t
    {
        Drop,
        PassThrough,
    };
}
