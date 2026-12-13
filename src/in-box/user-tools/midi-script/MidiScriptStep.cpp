// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptStep.h"

#include "MidiScriptInstance.h"
#include "MidiScriptText.h"

#include <algorithm>
#include <limits>

namespace midiscript
{
    namespace
    {
        class ExclusiveLock
        {
        public:
            explicit ExclusiveLock(_Inout_ SRWLOCK& lock) noexcept :
                m_lock{ lock }
            {
                ::AcquireSRWLockExclusive(&m_lock);
            }

            ~ExclusiveLock()
            {
                ::ReleaseSRWLockExclusive(&m_lock);
            }

            ExclusiveLock(ExclusiveLock const&) = delete;
            ExclusiveLock& operator=(ExclusiveLock const&) = delete;

        private:
            SRWLOCK& m_lock;
        };

        // A shared lock, or none when this thread already holds the lock exclusively: a host
        // reading a count from inside a delivery mustn't hang (SRW locks aren't recursive).
        class ReadLock
        {
        public:
            ReadLock(_Inout_ SRWLOCK& lock, _In_ bool alreadyHeld) noexcept :
                m_lock{ alreadyHeld ? nullptr : &lock }
            {
                if (m_lock != nullptr)
                {
                    ::AcquireSRWLockShared(m_lock);
                }
            }

            ~ReadLock()
            {
                if (m_lock != nullptr)
                {
                    ::ReleaseSRWLockShared(m_lock);
                }
            }

            ReadLock(ReadLock const&) = delete;
            ReadLock& operator=(ReadLock const&) = delete;

        private:
            SRWLOCK* m_lock;
        };

        constexpr uint64_t NoFailure{ (std::numeric_limits<uint64_t>::max)() };
    }

    // Console lines from the script, from top-level code as well as calls.
    class Step::ConsoleWriter final : public IConsoleWriter
    {
    public:
        explicit ConsoleWriter(_In_ Step& step) noexcept :
            m_step{ step }
        {
        }

        void Write(_In_ ConsoleLevel level, _In_ std::wstring&& text) noexcept override
        {
            uint64_t const now = m_step.m_services.Clock != nullptr ? m_step.m_services.Clock->NowMicroseconds() : 0;
            ExclusiveLock lock{ m_step.m_consoleLock };

            try
            {
                m_step.m_console.Add(level, std::move(text), now);
            }
            catch (...)
            {
                // Out of memory: the line is lost, and nothing else is.
            }
        }

    private:
        Step& m_step;
    };

    _Use_decl_annotations_
    Step::Step(StepSettings settings, StepServices const& services) :
        m_settings{ std::move(settings) },
        m_services{ services },
        m_consoleWriter{ std::make_unique<ConsoleWriter>(*this) }
    {
        m_console.SetLimits(m_settings.Limits.ConsoleLines, m_settings.Limits.ConsoleLinesPerSecond);
        m_failureTimes.assign((std::max)(m_settings.Limits.BreakerCount, 1u), NoFailure);
    }

    Step::~Step()
    {
        Stop();
    }

    bool Step::InsideCall() const noexcept
    {
        return m_callThread.load(std::memory_order_relaxed) == ::GetCurrentThreadId();
    }

    // ------------------------------------------------------------------------ starting and stopping

    _Use_decl_annotations_
    bool Step::Load(std::string_view text) noexcept
    {
        if (InsideCall())
        {
            return false;
        }

        ExclusiveLock load{ m_loadLock };

        try
        {
            m_text.assign(text);
            m_hasScript = true;
        }
        catch (...)
        {
            FailStartLocked(TextId::InternalError);
            return false;
        }

        return StartLocked(true);
    }

    bool Step::Restart() noexcept
    {
        if (InsideCall())
        {
            return false;
        }

        ExclusiveLock load{ m_loadLock };

        return m_hasScript && StartLocked(true);
    }

    bool Step::Reload() noexcept
    {
        if (InsideCall())
        {
            return false;
        }

        ExclusiveLock load{ m_loadLock };

        {
            ReadLock lock{ m_lock, false };

            if (!m_reloadPending)
            {
                return false;
            }
        }

        return StartLocked(false);
    }

    _Use_decl_annotations_
    bool Step::ChangeNames(HostNames const& names) noexcept
    {
        if (InsideCall())
        {
            return false;
        }

        ExclusiveLock load{ m_loadLock };

        try
        {
            m_settings.Names = names;
        }
        catch (...)
        {
            FailStartLocked(TextId::InternalError);
            return false;
        }

        StepState state{ StepState::Stopped };

        {
            ReadLock lock{ m_lock, false };
            state = m_state;
        }

        if (!m_hasScript || state == StepState::Stopped || state == StepState::TurnedOff)
        {
            return false;
        }

        return StartLocked(false);
    }

    void Step::Stop() noexcept
    {
        if (InsideCall())
        {
            return;
        }

        ExclusiveLock load{ m_loadLock };
        std::unique_ptr<Instance> old{};
        std::unique_ptr<Instance> retired{};

        {
            ExclusiveLock lock{ m_lock };
            EndNotesLocked();
            old = std::move(m_instance);
            retired = std::move(m_retired);
            m_state = StepState::Stopped;
            m_reloadPending = false;
        }

        // The copies are freed here, outside the step's lock.
    }

    _Use_decl_annotations_
    bool Step::StartLocked(bool newBreaker) noexcept
    {
        // Section 15.1: throw the running copy away first, and end the notes it started.
        {
            std::unique_ptr<Instance> old{};
            std::unique_ptr<Instance> retired{};

            {
                ExclusiveLock lock{ m_lock };
                EndNotesLocked();
                old = std::move(m_instance);
                retired = std::move(m_retired);
                m_state = StepState::Loading;
                m_reloadPending = false;
            }
        }

        InstanceEnvironment environment{};
        environment.Host = m_settings.Host;
        environment.Names = &m_settings.Names;
        environment.Limits = m_settings.Limits;
        environment.Checking = m_settings.Checking;
        environment.Shared = m_services.Shared;
        environment.HostValues = m_services.HostValues;
        environment.Clock = m_services.Clock;
        environment.Text = m_services.Text;
        environment.Console = m_consoleWriter.get();

        std::wstring error{};
        std::unique_ptr<Instance> instance{};

        if (m_services.Output != nullptr)
        {
            // Compiling and top-level code happen here, without the step's lock, so messages
            // that arrive meanwhile are handled as for a start in progress.
            instance = Instance::Load(m_text, environment, error);
        }
        else
        {
            try
            {
                error = MakeText(m_services.Text, TextId::InternalError, {});
            }
            catch (...)
            {
            }
        }

        Counters const topLevel = instance ? instance->TakeCounters() : Counters{};

        ExclusiveLock lock{ m_lock };

        m_counters.Ignored += topLevel.Ignored;
        m_counters.Refused += topLevel.Refused;

        if (newBreaker)
        {
            std::fill(m_failureTimes.begin(), m_failureTimes.end(), NoFailure);
            m_failureNext = 0;
        }

        if (!instance)
        {
            // The host doesn't try again on its own (section 15.1).
            m_state = StepState::LoadFailed;
            m_lastError = std::move(error);
            return false;
        }

        m_instance = std::move(instance);
        m_state = StepState::Running;
        m_lastError.clear();

        return true;
    }

    _Use_decl_annotations_
    void Step::FailStartLocked(TextId id) noexcept
    {
        std::unique_ptr<Instance> old{};
        std::unique_ptr<Instance> retired{};

        ExclusiveLock lock{ m_lock };
        EndNotesLocked();
        old = std::move(m_instance);
        retired = std::move(m_retired);
        m_state = StepState::LoadFailed;
        m_reloadPending = false;

        try
        {
            m_lastError = MakeText(m_services.Text, id, {});
        }
        catch (...)
        {
            m_lastError.clear();
        }

        // The lock is released before the copies are freed: they're declared before it.
    }

    // ------------------------------------------------------------------------ messages

    _Use_decl_annotations_
    MessageResult Step::OnMessage(uint32_t const* words, uint8_t wordCount, uint64_t timestamp, VariableValue const* run, size_t runCount) noexcept
    {
        MessageResult result{};

        // A call from inside a call on this thread: never run a script inside itself.
        if (InsideCall())
        {
            return result;
        }

        if (words == nullptr || wordCount < 1 || wordCount > message::WordsPerMessage || (runCount != 0 && run == nullptr))
        {
            return result;
        }

        ExclusiveLock lock{ m_lock };
        m_callThread.store(::GetCurrentThreadId(), std::memory_order_relaxed);

        switch (m_state)
        {
        case StepState::Running:
            if (m_instance && runCount == m_instance->RunCount())
            {
                RunLocked(words, wordCount, timestamp, run, runCount, result);
            }
            else
            {
                DeliverPassThrough(words, wordCount, timestamp, run, runCount);
            }
            break;

        case StepState::Loading:
        case StepState::TurnedOff:
            // Handled as decision 4 says for an error, but not counted as one.
            DeliverPassThrough(words, wordCount, timestamp, run, runCount);
            break;

        default:
            break;
        }

        m_callThread.store(0, std::memory_order_relaxed);

        return result;
    }

    _Use_decl_annotations_
    void Step::RunLocked(uint32_t const* words, uint8_t wordCount, uint64_t timestamp, VariableValue const* run, size_t runCount, MessageResult& result) noexcept
    {
        auto& instance = *m_instance;
        CallResult const call = instance.OnMessage(words, wordCount, run, runCount);

        Counters const counters = instance.TakeCounters();
        m_counters.Ignored += counters.Ignored;
        m_counters.Refused += counters.Refused;

        result.ElapsedMicroseconds = call.ElapsedMicroseconds;
        result.Slow = call.ElapsedMicroseconds > m_settings.Limits.SlowMicroseconds;

        if (result.Slow)
        {
            m_counters.Slow++;
        }

        if (call.Status == CallStatus::Returned)
        {
            result.Outcome = MessageOutcome::Ran;

            for (uint32_t index = 0; index < instance.ForwardCount(); index++)
            {
                auto const& forward = instance.Forward(index);
                instance.Notes().Observe(forward.Output, forward.Words.data());
                m_services.Output->Deliver(ForwardFrom::Script, forward.Output, forward.Words.data(), forward.WordCount, timestamp, instance.ForwardRun(index), instance.RunCount());
            }

            return;
        }

        // The call's forwards are already gone. The original message, with the run values it
        // came in with, goes on if the person chose that (section 15.3).
        result.Outcome = MessageOutcome::Failed;
        m_counters.Errors++;
        SetLastErrorLocked(instance.LastError());
        DeliverPassThrough(words, wordCount, timestamp, run, runCount);

        if (call.Status != CallStatus::TimedOut && call.Status != CallStatus::OutOfMemory)
        {
            return;
        }

        // The breaker: hard timeouts and running out of memory only (section 14).
        if (BreakerTrips(m_services.Clock->NowMicroseconds()))
        {
            EndNotesLocked();
            RetireLocked();
            m_state = StepState::TurnedOff;
            m_counters.TurnedOff++;
            return;
        }

        // Out of memory: QuickJS may not be safe to use, so load again, off the message path.
        if (call.Status == CallStatus::OutOfMemory)
        {
            EndNotesLocked();
            RetireLocked();
            m_state = StepState::Loading;
            m_reloadPending = true;
            m_services.Output->ReloadNeeded();
        }
    }

    _Use_decl_annotations_
    void Step::DeliverPassThrough(uint32_t const* words, uint8_t wordCount, uint64_t timestamp, VariableValue const* run, size_t runCount) noexcept
    {
        if (m_settings.OnError == OnError::PassThrough && m_services.Output != nullptr)
        {
            m_services.Output->Deliver(ForwardFrom::PassThrough, 0, words, wordCount, timestamp, run, runCount);
        }
    }

    void Step::EndNotesLocked() noexcept
    {
        if (!m_instance || m_services.Output == nullptr)
        {
            return;
        }

        auto& output = *m_services.Output;

        // A delivery that calls back into the step is refused instead of hanging, as in a call.
        DWORD const previous = m_callThread.exchange(::GetCurrentThreadId(), std::memory_order_relaxed);

        // Section 15.12: one note off for each note still sounding, with no run values.
        m_instance->Notes().EndAll([&](uint32_t outputIndex, std::array<uint32_t, message::WordsPerMessage> const& words) noexcept
            {
                uint8_t const count = message::WordCount(words[0]);
                output.Deliver(ForwardFrom::Host, outputIndex, words.data(), count == 0 ? static_cast<uint8_t>(1) : count, 0, nullptr, 0);
            });

        m_callThread.store(previous, std::memory_order_relaxed);
    }

    void Step::RetireLocked() noexcept
    {
        // Freed later, by Load, Restart or Stop, so freeing it never costs the message path.
        m_retired = std::move(m_instance);
    }

    _Use_decl_annotations_
    bool Step::BreakerTrips(uint64_t now) noexcept
    {
        uint32_t const count = m_settings.Limits.BreakerCount;

        if (count == 0)
        {
            return false;
        }

        m_failureTimes[m_failureNext] = now;
        m_failureNext = (m_failureNext + 1) % m_failureTimes.size();

        uint32_t within{ 0 };

        for (auto const time : m_failureTimes)
        {
            if (time != NoFailure && now >= time && now - time < m_settings.Limits.BreakerWindowMicroseconds)
            {
                within++;
            }
        }

        return within >= count;
    }

    _Use_decl_annotations_
    void Step::SetLastErrorLocked(std::wstring const& text) noexcept
    {
        try
        {
            m_lastError = text;
        }
        catch (...)
        {
            m_lastError.clear();
        }
    }

    // ------------------------------------------------------------------------ what the host reads

    StepState Step::State() const noexcept
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_state;
    }

    bool Step::ReloadPending() const noexcept
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_reloadPending;
    }

    Counters Step::GetCounters() const noexcept
    {
        Counters counters{};

        {
            ReadLock lock{ m_lock, InsideCall() };
            counters = m_counters;
        }

        {
            ExclusiveLock lock{ m_consoleLock };
            counters.ConsoleDropped = m_console.Dropped();
        }

        return counters;
    }

    std::wstring Step::LastError() const
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_lastError;
    }

    std::vector<ConsoleLine> Step::TakeConsole()
    {
        ExclusiveLock lock{ m_consoleLock };
        return m_console.Take();
    }

    std::vector<std::string> Step::OutputNames() const
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_instance ? m_instance->OutputNames() : std::vector<std::string>{};
    }

    uint32_t Step::OutputCount() const noexcept
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_instance ? m_instance->OutputCount() : 0;
    }

    size_t Step::MemoryUsed() const noexcept
    {
        ReadLock lock{ m_lock, InsideCall() };
        return m_instance ? m_instance->MemoryUsed() : 0;
    }
}
