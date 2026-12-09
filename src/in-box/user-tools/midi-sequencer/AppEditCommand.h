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
        bool HasNotes{ false };
        size_t SelectedNoteCount{ 0 };
        std::vector<Note> Notes{};
        bool HarmonyActive{ false };
        bool HarmonyShown{ false };
        bool HasChords{ false };
        size_t SelectedChordCount{ 0 };
        std::vector<size_t> Chords{};
        std::wstring PatternLaneId{};
        uint16_t PatternStep{ 0 };
        bool PatternStepOn{ false };
        bool PatternCanAddLane{ false };
        bool HasPatternCopy{ false };
        std::optional<PatternLaneCopy> PatternCopy{};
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

    CommandResult ClipboardPublicationFailed(_In_ bool cut);
    CommandResult ClipboardCommandFailed(_In_ bool published, _In_ bool cut);
    CommandResult FinishClipboardCommand(
        _In_ bool published,
        _In_ bool cut,
        _In_ std::function<CommandResult()> const& validate,
        _In_ std::function<CommandResult()> const& apply);
    bool IsEditCommand(_In_ ApplicationCommand operation) noexcept;
    EditCommandTarget EditTargetOf(_In_ CommandContext const& context) noexcept;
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
