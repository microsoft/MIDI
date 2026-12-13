// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "AppCommand.h"
#include "ClipSelection.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"

namespace midisequencer
{
    enum class EditCommandTarget : uint8_t
    {
        None,
        Notes,
        Pattern,
        Chords,
        Arrangement,
    };

    enum class PasteFormat : uint8_t
    {
        Automatic,
        ClipFile,
        StandardMidiFile,
        Messages,
        Hooktheory,
        Chords,
    };

    enum class ArrangementDeleteTarget : uint8_t
    {
        None,
        Tempo,
        Automation,
        Harmony,
        Meter,
        Notes,
        Placements,
    };

    // Point indices are valid only in the captured document version.
    struct ArrangementCommandSelection
    {
        std::wstring TrackId{};
        std::wstring LaneOwnerId{};
        std::wstring LaneId{};
        size_t LanePoint{ SIZE_MAX };
        size_t TempoPoint{ SIZE_MAX };
        size_t Chord{ SIZE_MAX };
        size_t Key{ SIZE_MAX };
        size_t Meter{ SIZE_MAX };
    };

    struct ClipboardAvailability
    {
        uint32_t Sequence{ 0 };
        bool Ready{ false };
        bool Changed{ false };
        bool ClipOffered{ false };
        bool StandardMidiOffered{ false };
        bool TextOffered{ false };
        bool ClipNotes{ false };
        bool ClipChords{ false };
        bool ClipTooLarge{ false };
        bool ClipFailed{ false };
        bool StandardMidiNotes{ false };
        bool StandardMidiTooLarge{ false };
        bool StandardMidiFailed{ false };
        bool HasText{ false };
        bool TextNotes{ false };
        bool TextMessages{ false };
        bool TextChords{ false };
        bool Hooktheory{ false };
        bool HooktheoryNotes{ false };
        bool HooktheoryHarmony{ false };
        bool TextFailed{ false };
    };

    // Values already used by the editors, not new note or step identities. Only an invocation or
    // menu opening copies selections; an enablement query needs just the counts and capabilities.
    struct EditCommandContext
    {
        bool HasSelections{ false };
        std::function<bool()> EditorTargetIsCurrent{};
        std::wstring TrackId{};
        bool HasTrack{ false };
        int64_t SongTick{ 0 };
        int64_t ClipTick{ 0 };
        int64_t ClipSongTick{ 0 };
        int64_t GridTicks{ 0 };
        int64_t ChordTicks{ TicksPerQuarterNote * 4 };
        bool NotesEditable{ false };
        bool NoteLaneSelected{ false };
        bool TimelinePointSelected{ false };
        ArrangementCommandSelection Arrangement{};
        bool HasNotes{ false };
        size_t SelectedNoteCount{ 0 };
        std::vector<Note> Notes{};
        // The notes' owner survives focus moving away from their editor.
        std::optional<EditorContext> SelectedNotesEditor{};
        bool HarmonyActive{ false };
        bool HarmonyShown{ false };
        bool HasChords{ false };
        size_t SelectedChordCount{ 0 };
        std::vector<size_t> Chords{};
        // At most one of the two lane ids is set: a note lane's or an event lane's. The step
        // and whether it's on belong to whichever lane that is.
        std::wstring PatternLaneId{};
        std::wstring PatternEventLaneId{};
        uint16_t PatternStep{ 0 };
        bool PatternStepOn{ false };
        bool PatternCanAddLane{ false };
        bool PatternCanAddEventLane{ false };
        bool PatternIsMelodic{ false };
        // Each kind of lane has its own copy. Neither pastes into the other kind.
        bool HasPatternCopy{ false };
        std::optional<PatternLaneCopy> PatternCopy{};
        bool HasPatternEventCopy{ false };
        std::optional<PatternEventLaneCopy> PatternEventCopy{};
        bool HasClipCopy{ false };
        bool HasClips{ false };
        uint64_t ClipCopyRevision{ 0 };
        uint32_t ClipboardSequence{ 0 };
        std::vector<ClipRow> Rows{};
        std::shared_ptr<ClipboardAvailability const> Clipboard{};
    };

    inline constexpr wchar_t EditTargetMessageKey[]{ L"CommandNotAvailableEditTarget" };
    inline constexpr wchar_t EditSelectionMessageKey[]{ L"CommandNotAvailableSelection" };
    inline constexpr wchar_t PasteFormatMessageKey[]{ L"CommandNotAvailablePasteFormat" };
    inline constexpr wchar_t ClipboardReadingMessageKey[]{ L"CommandClipboardReading" };
    inline constexpr wchar_t ClipboardChangedMessageKey[]{ L"CommandNotAvailableClipboardChanged" };
    inline constexpr wchar_t ClipboardFailedMessageKey[]{ L"CommandFailedClipboard" };
    inline constexpr wchar_t ClipboardCopyFailedMessageKey[]{ L"CommandFailedClipboardCopy" };
    inline constexpr wchar_t ClipboardCutFailedMessageKey[]{ L"CommandFailedClipboardCut" };
    inline constexpr wchar_t FirstMapPointMessageKey[]{ L"CommandNotAvailableFirstMapPoint" };

    CommandResult ClipboardPublicationFailed(_In_ bool cut);
    CommandResult ClipboardCommandFailed(_In_ bool published, _In_ bool cut);
    CommandResult FinishClipboardCommand(
        _In_ bool published,
        _In_ bool cut,
        _In_ std::function<CommandResult()> const& validate,
        _In_ std::function<CommandResult()> const& apply);
    bool IsEditCommand(_In_ ApplicationCommand operation) noexcept;
    EditCommandTarget EditTargetOf(_In_ CommandContext const& context) noexcept;
    EditorContext const* SelectedNotesEditorOf(_In_ CommandContext const& context) noexcept;
    ArrangementDeleteTarget ArrangementDeleteTargetOf(_In_ CommandContext const& context) noexcept;
    PasteFormat PasteFormatOf(_In_ ApplicationCommand operation) noexcept;
    CommandEnablement EditCommandEnablement(_In_ ApplicationCommand operation, _In_ CommandContext const& context);
    StaleReason CheckEditCommandTarget(
        _In_ Sequence const& sequence,
        _In_ DocumentId document,
        _In_ uint64_t version,
        _In_ CommandContext const& context,
        _In_ bool needsEditor);
    StaleReason ResolveEditPlacements(
        _In_ Sequence const& sequence,
        _In_ DocumentId document,
        _In_ CommandContext const& context,
        _Out_ std::vector<ClipRef>& selected);
}
