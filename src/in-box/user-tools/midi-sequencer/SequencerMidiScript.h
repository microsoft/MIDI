// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "MidiScriptReview.h"
#include "MidiScriptStep.h"

#include <algorithm>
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

    struct ScriptCheckResult
    {
        bool Passed{};
        std::wstring Error{};
    };

    // Permission for this check only; it never consults or changes the live approval list.
    std::optional<ScriptCheckResult> CheckMidiScript(_In_ MidiScriptSource const& source, _In_ ScriptPlacement placement,
        _In_ bool allowedForCheck, _In_opt_ midiscript::ITextProvider* text = nullptr);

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
        void Stop() noexcept { m_step.Stop(); m_activeHash.clear(); }
        // Maintenance and all lifecycle calls are on the owner thread, never the receive thread.
        std::string const& ActiveHash() const noexcept { return m_activeHash; }
        bool StopIfRevoked(_In_ std::set<std::string> const& approved) noexcept;
        void ReloadIfNeeded() noexcept { if (m_step.ReloadPending()) { m_step.Reload(); } }
        std::wstring LastError() const { return m_step.LastError(); }
        midiscript::StepState State() const noexcept { return m_step.State(); }
        midiscript::Counters Counters() const noexcept { return m_step.GetCounters(); }
        // Called only by the UI. Reopening the console doesn't clear its history.
        std::vector<midiscript::ConsoleLine> const& RecentConsole();

    private:
        std::shared_ptr<SongScriptValues> m_shared;
        std::shared_ptr<midiscript::IStepOutput> m_output;
        std::shared_ptr<midiscript::ITextProvider> m_text;
        std::vector<midiscript::ConsoleLine> m_console;
        std::string m_activeHash;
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
        bool Includes(_In_ std::wstring const& id, _In_ bool needsScript) const noexcept
        {
            return Only.empty() ? !needsScript && (!Except || !Except->contains(id)) : needsScript && Only == id;
        }
    };

    template<typename EchoRoutes, typename ArpeggiatorRoutes, typename SameEndpoint>
    bool ListensToScriptInput(_In_ std::wstring const& track, _In_ std::wstring const& endpoint,
        _In_ EchoRoutes const& echo, _In_ ArpeggiatorRoutes const& arp, _In_ SameEndpoint&& sameEndpoint)
    {
        auto matches = [&](auto const& route) { return route.NeedsScript && route.TrackId == track && sameEndpoint(route.SourceId, endpoint); };
        return std::ranges::any_of(echo, matches) || std::ranges::any_of(arp, matches);
    }

    // Visit each attachment once regardless of how many listeners a track has. Its synchronous
    // forwards take that track's path; everyone else takes the original path exactly once.
    template<typename Listening, typename Ordinary>
    void DispatchTrackScripts(_In_opt_ MidiScriptRoutes const* routes, _In_reads_(count) uint32_t const* words,
        _In_ uint8_t count, _In_ uint64_t timestamp, _In_ ScriptValues const& run, _In_ bool scripted,
        _In_ Listening&& listening, _In_ Ordinary&& ordinary)
    {
        if (routes)
        {
            for (auto const& [track, script] : routes->Tracks)
            {
                if (listening(track)) { script->Receive(words, count, timestamp, run); }
            }
        }
        ordinary(ScriptTrackSelection{ {}, routes ? &routes->Tracks : nullptr, scripted });
    }
}
