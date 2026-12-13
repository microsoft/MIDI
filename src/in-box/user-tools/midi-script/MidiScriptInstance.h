// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// One loaded copy of a script: its own QuickJS-ng runtime, its globals and host objects, and the
// forwards of the call that just ended (MIDI Script contract, sections 4 to 8, 14 and 15).
// Internal to the engine: hosts use midiscript::Step, which serializes calls, delivers forwards,
// ends notes and runs the breaker.
//
// Not thread safe. One call at a time, from any thread: each call resets QuickJS's stack top.

#include <sal.h>

#include <array>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <quickjs.h>

#include "MidiScriptMessage.h"
#include "MidiScriptNoteTracker.h"
#include "MidiScriptTypes.h"

namespace midiscript
{
    // Where console lines go. Called from top-level code, which runs off the message path, as
    // well as from calls, so it has its own lock.
    class IConsoleWriter
    {
    public:
        virtual void Write(_In_ ConsoleLevel level, _In_ std::wstring&& text) noexcept = 0;

    protected:
        ~IConsoleWriter() = default;
    };

    // What an instance borrows from its step. Everything must outlive the instance, except Names,
    // which is read only while the instance loads.
    struct InstanceEnvironment
    {
        HostKind Host{ HostKind::Patchbay };
        HostNames const* Names{ nullptr };
        ::midiscript::Limits Limits{};
        bool Checking{ false };
        ISharedValues* Shared{ nullptr };
        IHostValues* HostValues{ nullptr };
        IClock* Clock{ nullptr };
        ITextProvider* Text{ nullptr };
        IConsoleWriter* Console{ nullptr };
    };

    struct PendingForward
    {
        uint32_t Output{ 0 };
        uint8_t WordCount{ 0 };
        std::array<uint32_t, message::WordsPerMessage> Words{};
    };

    enum class CallStatus : uint8_t
    {
        Returned,
        Threw,
        TimedOut,
        OutOfMemory,
    };

    struct CallResult
    {
        CallStatus Status{ CallStatus::Returned };
        uint64_t ElapsedMicroseconds{ 0 };
    };

    class Instance
    {
    public:
        // Compiles the script and runs its top-level code (contract section 15.1, steps 1 to 3).
        // Returns null, with error set, when it doesn't load. Never throws.
        static std::unique_ptr<Instance> Load(_In_ std::string_view text, _In_ InstanceEnvironment const& environment, _Out_ std::wstring& error) noexcept;

        ~Instance();

        Instance(Instance const&) = delete;
        Instance& operator=(Instance const&) = delete;

        // Calls onMessage(m). wordCount is 1 to 4. run has one value for each of the host's run
        // names, in order. Afterward, the forwards it made are held here until the next call.
        CallResult OnMessage(
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount,
            _In_reads_opt_(runCount) VariableValue const* run,
            _In_ size_t runCount) noexcept;

        uint32_t ForwardCount() const noexcept { return m_forwardCount; }
        PendingForward const& Forward(_In_ uint32_t index) const noexcept { return m_forwards[index]; }

        // The run values captured by that forward: RunCount() of them. Null when there are none.
        VariableValue const* ForwardRun(_In_ uint32_t index) const noexcept;
        size_t RunCount() const noexcept { return m_run.size(); }

        // The text of the last call that ended with an error.
        std::wstring const& LastError() const noexcept { return m_lastError; }

        // The counts since the last time this was called, including those from top-level code.
        Counters TakeCounters() noexcept;

        // The notes this copy started and hasn't ended. The step updates it as forwards go out.
        NoteTracker& Notes() noexcept { return m_notes; }

        uint32_t OutputCount() const noexcept { return m_outputCount; }
        std::vector<std::string> const& OutputNames() const noexcept { return m_outputNames; }

        // How much memory the script's engine uses now, in bytes.
        size_t MemoryUsed() const noexcept { return m_allocator.Used; }

    private:
        friend struct Bindings;

        Instance() = default;

        enum class Phase : uint8_t
        {
            Setup,
            TopLevel,
            Ready,
            InCall,
        };

        // Every allocation QuickJS makes goes through this, so the engine knows when a script
        // reached its memory limit, even if the script catches the error QuickJS throws.
        // Limit 0 means no limit, while the engine sets itself up and tears itself down.
        struct Allocator
        {
            size_t Used{ 0 };
            size_t Limit{ 0 };
            bool Exceeded{ false };
        };

        // The opaque of a message object, and of its m.raw. Allocated in the script's own memory.
        // Words points into the 16-byte ArrayBuffer behind WordsArray, which can't move, shrink
        // or be detached (contract section 15.15). Raw is undefined in m.raw's own opaque.
        struct HostMessage
        {
            uint32_t* Words;
            JSValue WordsArray;
            JSValue Raw;
        };

        // tables and controls are reserved in version 1: host objects with no names.
        enum class NamesKind : uint8_t
        {
            Run,
            Shared,
            Host,
            Outputs,
            Reserved,
            Count
        };

        struct NamesTable
        {
            NamesKind Kind{ NamesKind::Run };
            bool IgnoreCase{ false };
            std::vector<std::string> Names{};
            std::vector<std::wstring> WideNames{};
            std::vector<JSAtom> Atoms{};

            // Other spellings found by ignoring case, so each is worked out only once, and
            // spellings that aren't there (NotThere). Never more than MaxAliases.
            std::vector<std::pair<JSAtom, uint32_t>> Aliases{};
        };

        static constexpr uint32_t NotThere{ 0xFFFFFFFF };
        static constexpr size_t MethodCount{ std::size(catalog::MethodNames) };
        static constexpr size_t MaxAliases{ 64 };

        bool Setup(_In_ std::string_view text, _Out_ std::wstring& error) noexcept;
        bool CreateRuntime() noexcept;
        bool MakeSandbox() noexcept;
        bool RegisterClasses() noexcept;
        bool MakeHostObjects() noexcept;
        bool MakeGlobals() noexcept;
        bool Compile(_In_ std::string_view text, _Out_ JSValue& function, _Out_ std::vector<std::string>& topLevelFunctions, _Out_ std::wstring& error) noexcept;
        bool RunTopLevel(_In_ JSValue function, _Out_ std::wstring& error) noexcept;
        void FreeAll() noexcept;

        JSValue NewMessage(_In_ JSContext* ctx) noexcept;
        JSValue NewNamesObject(_In_ NamesKind kind) noexcept;
        bool FillNamesTable(_In_ NamesKind kind, _In_ std::vector<std::string> const& names, _In_ bool ignoreCase) noexcept;

        // Where atom is in the table, or -1. May add an alias, which allocates once per spelling.
        int32_t FindName(_In_ JSContext* ctx, _Inout_ NamesTable& table, _In_ JSAtom atom) noexcept;

        // Formats the exception that's pending in ctx (and clears it), with its line number.
        std::wstring ExceptionText(_In_ JSContext* ctx) noexcept;

        // The text for an id, in UTF-8 for QuickJS. Empty if it couldn't be made.
        std::string Utf8Text(_In_ TextId id, _In_ std::initializer_list<std::wstring_view> arguments) noexcept;
        std::wstring WideText(_In_ TextId id, _In_ std::initializer_list<std::wstring_view> arguments) noexcept;

        // Ignored and counted (contract section 14). In checking mode it throws a TypeError
        // instead, and returns false: the caller returns JS_EXCEPTION. name is UTF-8.
        bool Ignored(_In_ JSContext* ctx, _In_ TextId id, _In_ std::string_view name) noexcept;
        bool IgnoredAtom(_In_ JSContext* ctx, _In_ TextId id, _In_ JSAtom atom) noexcept;
        bool IgnoredValue(_In_ JSContext* ctx, _In_ TextId id, _In_ JSValueConst value) noexcept;

        // Throws a TypeError with the text for id. Always returns JS_EXCEPTION.
        JSValue Throw(_In_ JSContext* ctx, _In_ TextId id, _In_ std::initializer_list<std::wstring_view> arguments) noexcept;

        // For names that aren't there: what Object.prototype has, or undefined (a TypeError in
        // checking mode).
        JSValue MissingName(_In_ JSContext* ctx, _In_ JSAtom atom, _In_ JSValueConst receiver) noexcept;

        // A host message's opaque, or null when value isn't a message from this copy.
        HostMessage* MessageOf(_In_ JSValueConst value) const noexcept;

        InstanceEnvironment m_env{};
        Allocator m_allocator{};
        JSRuntime* m_runtime{ nullptr };
        JSContext* m_context{ nullptr };

        JSClassID m_messageClass{ 0 };
        JSClassID m_rawClass{ 0 };
        JSClassID m_namesClass{ 0 };
        JSClassID m_catchAllClass{ 0 };
        JSClassID m_plainObjectClass{ 0 };

        JSValue m_objectPrototype{ JS_UNDEFINED };
        JSValue m_catchAll{ JS_UNDEFINED };
        JSValue m_messagePrototype{ JS_UNDEFINED };
        JSValue m_rawPrototype{ JS_UNDEFINED };
        JSValue m_message{ JS_UNDEFINED };
        HostMessage* m_incoming{ nullptr };
        JSValue m_onMessage{ JS_UNDEFINED };
        std::array<JSValue, MethodCount> m_methods{};
        std::array<NamesTable, static_cast<size_t>(NamesKind::Count)> m_names{};
        JSAtom m_protoAtom{ 0 };

        std::vector<VariableValue> m_run{};
        MessageOptions m_options{};
        Phase m_phase{ Phase::Setup };
        bool m_declared{ false };

        uint64_t m_deadline{ 0 };
        bool m_deadlineActive{ false };
        bool m_interrupted{ false };

        std::vector<PendingForward> m_forwards{};
        uint32_t m_forwardCount{ 0 };
        std::vector<VariableValue> m_forwardRun{};

        Counters m_counters{};
        std::wstring m_lastError{};
        std::vector<std::string> m_outputNames{};
        uint32_t m_outputCount{ 1 };
        NoteTracker m_notes{};
    };
}
