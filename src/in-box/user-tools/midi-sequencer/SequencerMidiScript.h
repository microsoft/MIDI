// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "MidiScriptReview.h"
#include "MidiScriptStep.h"

#include <array>
#include <map>
#include <memory>
#include <mutex>

namespace midisequencer
{
    using ScriptValues = std::array<midiscript::VariableValue, 8>;

    // Shared by the input and track attachments for one open song, never across songs.
    class SongScriptValues final : public midiscript::ISharedValues
    {
    public:
        midiscript::VariableValue Get(_In_ size_t index) noexcept override;
        void Set(_In_ size_t index, _In_ midiscript::VariableValue const& value) noexcept override;
    private:
        std::mutex m_lock;
        ScriptValues m_values{};
    };

    enum class ScriptStart { AwaitingApproval, Running, LoadFailed };
    enum class ScriptPlacement { Input, Track };

    class SequencerMidiScript final
    {
    public:
        SequencerMidiScript(_In_ ScriptPlacement placement, _In_ std::shared_ptr<SongScriptValues> shared,
            _In_ std::shared_ptr<midiscript::IStepOutput> output, _In_ midiscript::OnError onError = midiscript::OnError::Drop,
            _In_ std::shared_ptr<midiscript::ITextProvider> text = {});

        // An unapproved edit leaves the previous copy alone. A new, unapproved attachment drops its input.
        ScriptStart Start(_In_ MidiScriptSource const& source, _In_ MidiScriptApprovals const& approvals);
        void Receive(_In_reads_(count) uint32_t const* words, _In_ uint8_t count, _In_ uint64_t timestamp,
            _In_ ScriptValues const& run = {}) noexcept;
        void Stop() noexcept { m_step.Stop(); }
        void ReloadIfNeeded() noexcept { if (m_step.ReloadPending()) { m_step.Reload(); } }
        std::wstring LastError() const { return m_step.LastError(); }

    private:
        std::shared_ptr<SongScriptValues> m_shared;
        std::shared_ptr<midiscript::IStepOutput> m_output;
        std::shared_ptr<midiscript::ITextProvider> m_text;
        // Destroy first: sends note-offs through m_output and uses the other borrowed services.
        midiscript::Step m_step;
    };

    using ScriptAttachments = std::map<std::wstring, std::shared_ptr<SequencerMidiScript>, std::less<>>;

    struct MidiScriptRoutes
    {
        ScriptAttachments Inputs;
        ScriptAttachments Tracks;
    };

    // Either one track's forwarded packet, or the original packet for all unscripted tracks.
    struct ScriptTrackSelection
    {
        std::wstring_view Only{};
        ScriptAttachments const* Except{};
        bool PreserveTimestamp{};
        bool Includes(_In_ std::wstring const& id) const noexcept
        {
            return Only.empty() ? !Except || !Except->contains(id) : Only == id;
        }
    };
}
