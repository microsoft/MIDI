// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "AppCommand.h"
#include "ClipEditorTools.h"
#include "RollView.h"

#include <map>
#include <deque>
#include <functional>

namespace midisequencer
{
    // The dispatcher normally drains these after the XAML event. A move or close must
    // drain the same edits before dropping the controls; retirement never applies them.
    class ClipEditorPendingEdits
    {
    public:
        bool Add(_In_ std::function<void()> edit)
        {
            if (m_retired) { return false; }
            m_edits.emplace_back(std::move(edit));
            return true;
        }

        void Finish()
        {
            while (!m_edits.empty())
            {
                auto edit = std::move(m_edits.front());
                m_edits.pop_front();
                edit();
            }
        }

        void Retire() noexcept
        {
            m_retired = true;
            m_edits.clear();
        }

    private:
        std::deque<std::function<void()>> m_edits;
        bool m_retired{};
    };

    struct StrokeEditorView
    {
        size_t Step{};
        wchar_t Paint{};
        bool AsText{};
    };

    struct GeneratorPassPick
    {
        uint64_t Pass{};
        PlacementId Placement{ NoPlacementId };
        int64_t Position{};
    };

    // Which kind of pattern lane a saved step belongs to. Note lanes and event lanes keep their
    // own ids, so a saved step only goes back to the kind of lane it came from.
    enum class PatternPick : uint8_t
    {
        None,
        NoteLane,
        EventLane,
    };

    struct ClipEditorView
    {
        RollTool NotesTool{ RollTool::Draw };
        PatternTool StepsTool{ PatternTool::Draw };
        std::vector<Note> Notes{};
        PatternPick PatternPicked{ PatternPick::None };
        // The picked lane's id, of the kind PatternPicked says, and its step.
        std::wstring PatternLaneId{};
        uint16_t Step{};
        uint8_t NextNote{ 48 };
        // The step was picked with the arrow keys, so it takes Space until a click.
        bool StepPickedByKeys{};
        std::wstring AutomationLaneId{};
        std::optional<LanePoint> Point{};
        bool LaneKeyboardFocus{};
        size_t Ring{ SIZE_MAX };
        std::optional<GeneratorPassPick> GeneratorPass{};
        StrokeEditorView Strum{};
        StrokeEditorView Block{};

        // In memory with the layout, never in the song. An unmeasured roll has no saved zoom.
        std::optional<RollSpan> Span{};
        RollRows Rows{};
        float PatternX{};
        float PatternY{};
    };

    struct ClipEditorTab
    {
        EditorContext Context{};
        ClipEditorView View{};
        bool PlaybackContextLost{};

        // The index is only a cache. Never return the placement that took another one's place.
        Placement const* PlaybackPlacement(_In_ Sequence const& song) const noexcept;

    private:
        friend class ClipEditorTabs;
        size_t m_placementIndex{ SIZE_MAX };
        uint64_t m_instance{};
    };

    struct ClipEditorTarget
    {
        EditorContext Context{};
        uint64_t Instance{};
    };

    struct ClipEditorPaneUpdate
    {
        bool Retire{};
        std::optional<ClipEditorTarget> Replacement{};
    };

    class ClipEditorInteraction
    {
    public:
        explicit ClipEditorInteraction(_In_ uint64_t version) noexcept : m_version(version) {}

        StaleReason Check(_In_ StaleReason target, _In_ uint64_t version) const noexcept
        {
            return target == StaleReason::None && version != m_version ? StaleReason::VersionChanged : target;
        }

        void AfterEdit(_In_ bool committed, _In_ uint64_t version) noexcept
        {
            // Only our single undo step may advance this picker. A refused or intervening edit cannot.
            if (committed && version > m_version && version - m_version == 1) { m_version = version; }
        }

    private:
        uint64_t m_version;
    };

    // Consecutive changes posted by the same control can run in order. An intervening song edit cannot.
    struct ClipEditorEditBatch
    {
        bool CanApply(_In_ uint64_t queued, _In_ uint64_t current) const noexcept
        {
            return queued == current || (queued == StartedAt && current == FinishedAt);
        }

        uint64_t StartedAt{};
        uint64_t FinishedAt{};
    };

    struct ClipEditorChanges
    {
        std::vector<std::wstring> Closed{};
        std::vector<std::wstring> LostPlacement{};
    };

    // One entry per clip in the open song, independent of how many hosts show the tab group.
    class ClipEditorTabs
    {
    public:
        void Reset(_In_ DocumentId document) noexcept;
        DocumentId Document() const noexcept { return m_document; }
        ClipEditorTab* Find(_In_ DocumentId document, _In_ std::wstring_view clipId) noexcept;
        ClipEditorTab const* Find(_In_ DocumentId document, _In_ std::wstring_view clipId) const noexcept;
        StaleReason Open(_In_ Sequence const& song, _In_ EditorContext requested);
        bool Close(_In_ DocumentId document, _In_ std::wstring_view clipId);
        ClipEditorChanges Reconcile(_In_ DocumentId document, _In_ Sequence const& song);
        ClipEditorTarget Capture(_In_ DocumentId document, _In_ std::wstring_view clipId) const;
        ClipEditorTab const* FindInstance(_In_ ClipEditorTarget const& target) const noexcept;
        ClipEditorTab const* FindTarget(_In_ ClipEditorTarget const& target) const noexcept;
        ClipEditorPaneUpdate ReconciledPane(_In_ ClipEditorTarget const& oldTarget) const;
        StaleReason Check(_In_ ClipEditorTarget const& target, _In_ DocumentId document, _In_ std::wstring_view activeClip) const noexcept;

    private:
        DocumentId m_document{ NoDocument };
        uint64_t m_lastInstance{};
        std::map<std::wstring, ClipEditorTab, std::less<>> m_tabs{};
    };

    // Notes are selected by value, including multiplicity. A changed or removed note drops out.
    void KeepExistingEditorNotes(_Inout_ std::vector<Note>& selection, _In_ std::vector<Note> const& notes);

    // A saved pattern step found again in the pattern as it is now: the kind of lane, its index
    // and the step.
    struct PatternViewPick
    {
        PatternPick Kind{ PatternPick::None };
        size_t Lane{ SIZE_MAX };
        uint16_t Step{};
        bool StepPickedByKeys{};
    };

    // Looks for the saved lane by its id among lanes of the saved kind only. A lane that's gone, or
    // a step past that lane's end now, gives PatternPick::None, so nothing is selected.
    PatternViewPick FindSavedPatternPick(_In_ PatternSettings const& pattern, _In_ ClipEditorView const& view) noexcept;

    // Clip-wide harmony and note tools use the earliest placement, not the editor's playback target.
    int64_t FirstClipPlacementTick(_In_ Sequence const& song, _In_ std::wstring_view clipId);
}
