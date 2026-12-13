// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A script step: what a host runs. It loads a script, calls it once per message, delivers what
// it forwards, ends the notes a copy left sounding, and turns itself off when a script keeps
// timing out (MIDI Script contract, sections 14 and 15).
//
// Thread safe. One call at a time: a message that arrives during a call waits for it to end, and
// a call never runs inside another (section 15.1). Load, Restart, Reload, ChangeNames and Stop run
// off the message path; they compile and run top-level code, and free the old copy, on the
// calling thread.

#include <sal.h>

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "MidiScriptConsole.h"
#include "MidiScriptTypes.h"

namespace midiscript
{
    class Instance;

    enum class ForwardFrom : uint8_t
    {
        // A forward the script made.
        Script,

        // The message that came in, passed on untouched after an error (OnError::PassThrough),
        // with the run values it came in with.
        PassThrough,

        // A note off the host sends itself, to end a note a copy of the script left sounding
        // (section 15.12). It carries no run values, and the time the host sends it.
        Host,
    };

    // Where a step's messages go. Called with the step's lock held, on the thread that called
    // the step, so it must be quick, must not throw, and must never call back into this step.
    //
    // timestamp is the incoming message's, for a forward or a pass-through (section 15.9). The
    // note offs the host sends itself carry 0, which Windows MIDI Services sends right away.
    class IStepOutput
    {
    public:
        virtual void Deliver(
            _In_ ForwardFrom from,
            _In_ uint32_t output,
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount,
            _In_ uint64_t timestamp,
            _In_reads_opt_(runCount) VariableValue const* run,
            _In_ size_t runCount) noexcept = 0;

        // The script ran out of memory, so its copy was thrown away. Call Step::Reload, off the
        // message path, to load it again. Called with the lock held, so just schedule it here.
        virtual void ReloadNeeded() noexcept {}

    protected:
        ~IStepOutput() = default;
    };

    struct StepSettings
    {
        HostKind Host{ HostKind::Patchbay };
        HostNames Names{};
        ::midiscript::Limits Limits{};

        // Checking mode (section 14): what's ignored and counted throws instead.
        bool Checking{ false };

        // What a failed call does with its message (decision 4).
        ::midiscript::OnError OnError{ ::midiscript::OnError::Drop };
    };

    // What a step borrows from the host. Everything must outlive the step.
    struct StepServices
    {
        IClock* Clock{ nullptr };               // required
        IStepOutput* Output{ nullptr };         // required
        ISharedValues* Shared{ nullptr };       // required when Names.Shared isn't empty
        IHostValues* HostValues{ nullptr };     // required when Names.Host isn't empty
        ITextProvider* Text{ nullptr };         // optional: the id names stand in for text
    };

    enum class StepState : uint8_t
    {
        // No script loaded, or routing stopped. Messages are dropped.
        Stopped,

        // A start is in progress. Messages are handled as for an error, but not counted.
        Loading,

        Running,

        // The script didn't load. Messages are dropped until it's edited or restarted.
        LoadFailed,

        // The breaker turned the step off. Messages are handled as for an error.
        TurnedOff,
    };

    enum class MessageOutcome : uint8_t
    {
        // The script ran and returned. Its forwards were delivered.
        Ran,

        // The call ended with an error: it threw, timed out or ran out of memory.
        Failed,

        // The script didn't run: the step isn't running, or the call came from inside a call.
        NotRunning,
    };

    struct MessageResult
    {
        MessageOutcome Outcome{ MessageOutcome::NotRunning };

        // How long the call took, from entry to return or abort (section 15.11).
        uint64_t ElapsedMicroseconds{ 0 };

        // Longer than Limits.SlowMicroseconds. Reported, never an error (section 14).
        bool Slow{ false };
    };

    class Step
    {
    public:
        // Can throw std::bad_alloc.
        Step(_In_ StepSettings settings, _In_ StepServices const& services);

        // Ends the notes the script started (the step is removed), then frees it.
        ~Step();

        Step(Step const&) = delete;
        Step& operator=(Step const&) = delete;

        // Loads text as this step's script and starts it (section 15.1): the script was loaded or
        // edited. Ends the notes the copy it replaces started, and starts the breaker over. False
        // when it didn't load; LastError says why.
        bool Load(_In_ std::string_view text) noexcept;

        // Starts the same script again: routing started again, or the person turned a step the
        // breaker turned off back on. Starts the breaker over.
        bool Restart() noexcept;

        // After IStepOutput::ReloadNeeded: loads the same script again. The breaker keeps its
        // count, so a script that keeps running out of memory is turned off, not reloaded forever.
        bool Reload() noexcept;

        // The host's names changed (section 7). A running script, or one that didn't load, starts
        // again with them. A stopped step, or one the breaker turned off, keeps them for its next
        // start.
        bool ChangeNames(_In_ HostNames const& names) noexcept;

        // Routing stopped: ends the notes the script started and throws its copy away.
        void Stop() noexcept;

        // Runs the script for one message. run has one value for each of the host's run names,
        // in order. Every message the call forwards carries timestamp (section 15.9). Deliveries
        // happen before this returns.
        MessageResult OnMessage(
            _In_reads_(wordCount) uint32_t const* words,
            _In_ uint8_t wordCount,
            _In_ uint64_t timestamp,
            _In_reads_opt_(runCount) VariableValue const* run,
            _In_ size_t runCount) noexcept;

        StepState State() const noexcept;

        // The script ran out of memory and is waiting for Restart.
        bool ReloadPending() const noexcept;

        Counters GetCounters() const noexcept;

        // Why it didn't load, or the text of the last call that ended with an error. Can throw
        // std::bad_alloc.
        std::wstring LastError() const;

        // The console's lines since the last time, oldest first. Can throw std::bad_alloc.
        std::vector<ConsoleLine> TakeConsole();

        // The outputs the running script declared. Empty when it declared none. Can throw
        // std::bad_alloc.
        std::vector<std::string> OutputNames() const;

        // At least 1 while a script is running.
        uint32_t OutputCount() const noexcept;

        // How much memory the running script's engine uses, in bytes. 0 when none is running.
        size_t MemoryUsed() const noexcept;

    private:
        class ConsoleWriter;

        bool InsideCall() const noexcept;
        bool StartLocked(_In_ bool newBreaker) noexcept;
        void FailStartLocked(_In_ TextId id) noexcept;
        void EndNotesLocked() noexcept;
        void RetireLocked() noexcept;
        void DeliverPassThrough(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_ uint64_t timestamp, _In_reads_opt_(runCount) VariableValue const* run, _In_ size_t runCount) noexcept;
        void RunLocked(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_ uint64_t timestamp, _In_reads_opt_(runCount) VariableValue const* run, _In_ size_t runCount, _Inout_ MessageResult& result) noexcept;
        bool BreakerTrips(_In_ uint64_t now) noexcept;
        void SetLastErrorLocked(_In_ std::wstring const& text) noexcept;

        StepSettings m_settings;
        StepServices m_services;

        // Lock order: m_loadLock, then m_lock, then m_consoleLock.
        SRWLOCK m_loadLock{ SRWLOCK_INIT };
        mutable SRWLOCK m_lock{ SRWLOCK_INIT };
        mutable SRWLOCK m_consoleLock{ SRWLOCK_INIT };

        // The thread inside a call, so a call from inside a call is refused instead of hanging.
        std::atomic<DWORD> m_callThread{ 0 };

        // Under m_loadLock.
        std::string m_text{};
        bool m_hasScript{ false };

        // Under m_lock.
        std::unique_ptr<Instance> m_instance;
        std::unique_ptr<Instance> m_retired;
        StepState m_state{ StepState::Stopped };
        bool m_reloadPending{ false };
        Counters m_counters{};
        std::wstring m_lastError{};
        std::vector<uint64_t> m_failureTimes{};
        size_t m_failureNext{ 0 };

        // Under m_consoleLock.
        Console m_console{};
        std::unique_ptr<ConsoleWriter> m_consoleWriter;
    };
}
