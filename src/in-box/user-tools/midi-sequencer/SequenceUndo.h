// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Undo by change. MIDI Patchbay keeps a whole copy of the patch for each step, which a sequence
// with a hundred thousand notes can't afford, so each edit here records only what it changed and
// how to put it back.

#include <sal.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "SequenceModel.h"

namespace midisequencer
{
    // One reversible edit. Apply is redo; Revert is undo. Both find what they change by id, so a
    // change still lands on the right clip after other edits moved things around.
    class SequenceChange
    {
    public:
        virtual ~SequenceChange() = default;

        virtual void Apply(_Inout_ Sequence& sequence) = 0;
        virtual void Revert(_Inout_ Sequence& sequence) = 0;

        // Roughly how much memory the change holds, so the history can stay under a ceiling.
        virtual size_t Cost() const noexcept = 0;
    };

    // Notes taken out of and put into one clip. Notes are matched by value, so two identical notes
    // are interchangeable, which is what they are.
    std::unique_ptr<SequenceChange> MakeNoteChange(
        _In_ std::wstring clipId,
        _In_ std::vector<Note> removed,
        _In_ std::vector<Note> added);

    // Anything small enough to keep a before and after copy of: a track's settings, a clip's
    // length, the tempo map, the tags. The locator finds the value in the sequence each time.
    template<typename TValue>
    class SnapshotChange final : public SequenceChange
    {
    public:
        using Locator = std::function<TValue*(Sequence&)>;

        SnapshotChange(_In_ Locator locate, _In_ TValue before, _In_ TValue after, _In_ size_t cost) :
            m_locate(std::move(locate)), m_before(std::move(before)), m_after(std::move(after)), m_cost(cost)
        {
        }

        void Apply(_Inout_ Sequence& sequence) override
        {
            if (auto value = m_locate(sequence); value != nullptr)
            {
                *value = m_after;
            }
        }

        void Revert(_Inout_ Sequence& sequence) override
        {
            if (auto value = m_locate(sequence); value != nullptr)
            {
                *value = m_before;
            }
        }

        size_t Cost() const noexcept override { return m_cost; }

    private:
        Locator m_locate;
        TValue m_before;
        TValue m_after;
        size_t m_cost{ 0 };
    };

    // Names one recorded step for as long as the stack keeps it. Numbers only go up, and aren't
    // used again, not even after Clear, so a name for a step that's gone never finds another one.
    using UndoStepHandle = uint64_t;
    inline constexpr UndoStepHandle NoUndoStep{ 0 };

    class UndoStack
    {
    public:
        // Keeps the history under about this many bytes by forgetting the oldest steps.
        explicit UndoStack(_In_ size_t maximumCost = 256u * 1024 * 1024) noexcept :
            m_maximumCost(maximumCost)
        {
        }

        // Records changes that were already applied, as one step with a name for the Edit menu.
        // Anything that could be redone is forgotten: a new edit starts a new future. Returns the
        // step's handle, or NoUndoStep when there was nothing to record or the check refused it.
        // beforeRecord keeps a caller's pending edit, after validation and before this step.
        UndoStepHandle Commit(
            _In_ std::wstring name,
            _In_ std::vector<std::unique_ptr<SequenceChange>> changes,
            _In_ std::function<void()> const& beforeRecord = {});

        // Applies the changes, then records them.
        UndoStepHandle ApplyAndCommit(
            _Inout_ Sequence& sequence,
            _In_ std::wstring name,
            _In_ std::vector<std::unique_ptr<SequenceChange>> changes);

        bool Undo(_Inout_ Sequence& sequence);
        bool Redo(_Inout_ Sequence& sequence);

        bool CanUndo() const noexcept { return !m_undo.empty(); }
        bool CanRedo() const noexcept { return !m_redo.empty(); }

        std::wstring const& UndoName() const noexcept;
        std::wstring const& RedoName() const noexcept;

        // The step Undo or Redo would take, or NoUndoStep.
        UndoStepHandle UndoHandle() const noexcept;
        UndoStepHandle RedoHandle() const noexcept;

        // Whether the step is still kept, on either side.
        bool Holds(_In_ UndoStepHandle handle) const noexcept;

        size_t UndoCount() const noexcept { return m_undo.size(); }
        size_t TotalCost() const noexcept { return m_cost; }

        void Clear() noexcept;

        // Forgets what could be redone, because something that isn't a step here was done since.
        void ClearRedo() noexcept;

        // Something that changed the sequence but isn't on the history yet, such as a controller
        // moving a setting while the music plays (design section 72). The hook commits it as a
        // step of its own before any new step, an Undo or a Redo, so it lands in the right order.
        void SetBeforeEdit(_In_ std::function<void()> hook) { m_beforeEdit = std::move(hook); }

        // Runs that hook now.
        void FlushPending() { BeforeEdit(); }

        // Decides whether changes already applied may be recorded. When it says no, it must also
        // put the sequence back as it was, because nothing is recorded and the changes are
        // dropped. It runs before the hook above, so a refused edit leaves that waiting too.
        void SetCommitCheck(_In_ std::function<bool(std::vector<std::unique_ptr<SequenceChange>> const&)> check)
        {
            m_commitCheck = std::move(check);
        }

        // Told each step's handle just before it's recorded. If it throws, nothing is recorded.
        void SetCommitObserver(_In_ std::function<void(UndoStepHandle)> observer) { m_commitObserver = std::move(observer); }

    private:
        struct Step
        {
            std::wstring Name{};
            std::vector<std::unique_ptr<SequenceChange>> Changes{};
            size_t Cost{ 0 };
            UndoStepHandle Handle{ NoUndoStep };
        };

        void Trim() noexcept;
        void BeforeEdit();

        // Oldest first, so handles go up. m_redo has the next step to redo last, so its handles
        // go down, and all of them are above m_undo's.
        std::vector<Step> m_undo{};
        std::vector<Step> m_redo{};
        size_t m_cost{ 0 };
        size_t m_maximumCost{ 0 };
        UndoStepHandle m_nextHandle{ 1 };
        std::function<void()> m_beforeEdit{};
        std::function<bool(std::vector<std::unique_ptr<SequenceChange>> const&)> m_commitCheck{};
        std::function<void(UndoStepHandle)> m_commitObserver{};
        bool m_inBeforeEdit{ false };
    };
}
