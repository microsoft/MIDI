// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "SequencerMidiScript.h"
#include "UmpMessageFacts.h"

#include <chrono>
#include <stdexcept>

namespace midisequencer
{
    namespace
    {
        class ScriptClock final : public midiscript::IClock
        {
        public:
            uint64_t NowMicroseconds() noexcept override
            {
                using namespace std::chrono;
                return static_cast<uint64_t>(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
            }
        };
        ScriptClock Clock;

        midiscript::StepSettings Settings(_In_ ScriptPlacement placement, _In_ midiscript::OnError onError)
        {
            midiscript::StepSettings settings;
            settings.Host = placement == ScriptPlacement::Input ? midiscript::HostKind::SequencerInput : midiscript::HostKind::SequencerTrack;
            settings.OnError = onError;
            for (size_t i = 1; i <= std::tuple_size_v<ScriptValues>; ++i)
            {
                settings.Names.Run.emplace_back("value" + std::to_string(i));
            }
            settings.Names.Shared = settings.Names.Run;
            return settings;
        }
    }

    _Use_decl_annotations_
    std::optional<ScriptCheckResult> CheckMidiScript(MidiScriptSource const& source, ScriptPlacement placement,
        bool allowedForCheck, midiscript::ITextProvider* text)
    {
        if (!allowedForCheck) { return {}; }
        if (!midiapp::UmpMessageFacts::Initialize()) { throw std::runtime_error("MIDI message facts unavailable"); }
        struct Discard final : midiscript::IStepOutput
        {
            void Deliver(_In_ midiscript::ForwardFrom, _In_ uint32_t, _In_reads_(count) uint32_t const*, _In_ [[maybe_unused]] uint8_t count,
                _In_ uint64_t, _In_reads_opt_(n) midiscript::VariableValue const*, _In_ [[maybe_unused]] size_t n) noexcept override {}
        } discard;
        auto settings = Settings(placement, midiscript::OnError::Drop);
        settings.Checking = true;
        SongScriptValues scratch;
        midiscript::Step step(std::move(settings), { &Clock, &discard, &scratch, nullptr, text });
        if (!step.Load(source.Bytes())) { return ScriptCheckResult{ false, step.LastError() }; }
        constexpr uint32_t samples[][2]{
            { 0x20903c60, 0 }, { 0x20803c40, 0 }, { 0x20b0407f, 0 },
            { 0x40903c00, 0xc0000000 }, { 0x40803c00, 0x80000000 }, { 0x40b04000, 0xffffffff },
            { 0x10f80000, 0 }
        };
        ScriptValues const run{};
        uint64_t time{};
        for (auto const& packet : samples)
        {
            auto const count = (packet[0] >> 28) == 4 ? 2 : 1;
            if (step.OnMessage(packet, static_cast<uint8_t>(count), ++time, run.data(), run.size()).Outcome != midiscript::MessageOutcome::Ran)
            {
                return ScriptCheckResult{ false, step.LastError() };
            }
        }
        return ScriptCheckResult{ true, {} };
    }

    _Use_decl_annotations_
    midiscript::VariableValue SongScriptValues::Get(size_t index) noexcept
    {
        std::scoped_lock lock{ m_lock };
        return m_values[index];
    }

    _Use_decl_annotations_
    void SongScriptValues::Set(size_t index, midiscript::VariableValue const& value) noexcept
    {
        std::scoped_lock lock{ m_lock };
        m_values[index] = value;
    }

    _Use_decl_annotations_
    SequencerMidiScript::SequencerMidiScript(ScriptPlacement placement, std::shared_ptr<SongScriptValues> shared,
        std::shared_ptr<midiscript::IStepOutput> output, midiscript::OnError onError, std::shared_ptr<midiscript::ITextProvider> text) :
        m_shared(std::move(shared)), m_output(std::move(output)), m_text(std::move(text)),
        m_step(Settings(placement, onError), { &Clock, m_output.get(), m_shared.get(), nullptr, m_text.get() })
    {
        if (!m_shared || !m_output) { throw std::invalid_argument("Missing Sequencer MIDI Script service"); }
        if (!midiapp::UmpMessageFacts::Initialize()) { throw std::runtime_error("MIDI message facts unavailable"); }
    }

    _Use_decl_annotations_
    ScriptStart SequencerMidiScript::Start(MidiScriptSource const& source, MidiScriptApprovals const& approvals)
    {
        if (!approvals.Allows(source)) { return ScriptStart::AwaitingApproval; }
        m_activeHash = source.Hash();
        if (m_step.Load(source.Bytes())) { return ScriptStart::Running; }
        m_activeHash.clear();
        return ScriptStart::LoadFailed;
    }

    _Use_decl_annotations_
    bool SequencerMidiScript::StopIfRevoked(std::set<std::string> const& approved) noexcept
    {
        if (m_activeHash.empty() || approved.contains(m_activeHash)) { return false; }
        Stop();
        return true;
    }

    _Use_decl_annotations_
    void SequencerMidiScript::Receive(uint32_t const* words, uint8_t count, uint64_t timestamp, ScriptValues const& run) noexcept
    {
        m_step.OnMessage(words, count, timestamp, run.data(), run.size());
    }

    std::vector<midiscript::ConsoleLine> const& SequencerMidiScript::RecentConsole()
    {
        auto lines = m_step.TakeConsole();
        auto const maximum = midiscript::Limits{}.ConsoleLines;
        auto const keep = maximum - std::min<size_t>(maximum, lines.size());
        if (m_console.size() > keep) { m_console.erase(m_console.begin(), m_console.end() - keep); }
        std::move(lines.begin(), lines.end(), std::back_inserter(m_console));
        return m_console;
    }
}
