// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// What every command has in common (design/migration/contracts.md, sections 3 and 4): the result
// it reports, the context it's given, how it names a placement, and the checks it makes before it
// changes the song. A command never takes a XAML object and never reads the selection itself: it's
// given a copy of the context when it's asked to run. Free of pch.h and XAML like the rest of the
// model, so the unit tests use the same code.

#include <sal.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "CommandRequests.h"
#include "KeyRouting.h"
#include "PlacementIdentity.h"
#include "SequenceModel.h"
#include "Shortcuts.h"

namespace midisequencer
{
    // Which song a window has open. Each song that replaces another gets a new number, so work
    // started for one song can tell when it finishes that another one is open now. 0 is none.
    using DocumentId = uint64_t;
    inline constexpr DocumentId NoDocument{ 0 };

    // Hands out document ids for one window. It never goes back.
    class DocumentIdSource
    {
    public:
        DocumentId Next() noexcept;

    private:
        DocumentId m_next{ 1 };
    };

    // ---------------------------------------------------------------- results

    enum class CommandStatus : uint8_t
    {
        Done,
        Canceled,
        Stale,
        NotAvailable,
        Failed,
    };

    enum class CanceledReason : uint8_t
    {
        None,

        // The person said no.
        Person,

        // A newer request of the same kind replaced it.
        Superseded,

        // The window is closing.
        Closing,
    };

    // Why work found the song different from what it started with, so changed nothing.
    enum class StaleReason : uint8_t
    {
        None,

        // A different song is open now.
        DocumentChanged,

        // The track, clip, placement or scene it was given is gone.
        ObjectGone,

        // The placement is on a different track from the one the work needs.
        TrackChanged,

        // The object is still there, but it was edited since the work started.
        VersionChanged,

        // A setting was changed somewhere else since.
        SettingChanged,
    };

    struct CommandResult
    {
        CommandStatus Status{ CommandStatus::Done };
        CanceledReason WhyCanceled{ CanceledReason::None };
        StaleReason WhyStale{ StaleReason::None };

        // Done: the name of the undo step it made, if it made one.
        std::wstring StepName{};

        // Done: the placements, and the tracks, clips or scenes, it made.
        std::vector<PlacementId> CreatedPlacements{};
        std::vector<std::wstring> CreatedIds{};

        // Every result but Done: the resource key of the message for a person.
        std::wstring MessageKey{};

        // Failed: what went wrong, for the log. Not shown, so not localized.
        std::wstring Detail{};

        // The operation already displayed its reason. Completion and logging still happen.
        bool MessageShown{ false };

        bool IsDone() const noexcept { return Status == CommandStatus::Done; }
    };

    CommandResult CommandDone(_In_ std::wstring stepName = {});
    CommandResult CommandCanceled(_In_ CanceledReason reason);
    CommandResult CommandStale(_In_ StaleReason reason);
    CommandResult CommandNotAvailable(_In_ std::wstring messageKey);
    CommandResult CommandFailed(_In_ std::wstring messageKey, _In_ std::wstring detail);

    // Capture just before a synchronous edit, after any async work and its precondition check.
    // This keeps IDs, not another copy of the song or its undo changes.
    struct CommandObjectIds
    {
        std::unordered_set<std::wstring> Tracks{};
        std::unordered_set<std::wstring> Clips{};
        std::unordered_set<std::wstring> Scenes{};
        std::unordered_set<PlacementId> Placements{};
    };

    CommandObjectIds CaptureCommandObjectIds(_In_ Sequence const& sequence);
    CommandResult CommandDoneWithAdditions(
        _In_ std::wstring stepName,
        _In_ CommandObjectIds const& before,
        _In_ Sequence const& sequence);

    // The resource keys of the messages (Strings\en-US\Resources.resw).
    wchar_t const* StaleMessageKey(_In_ StaleReason reason) noexcept;
    wchar_t const* CanceledMessageKey(_In_ CanceledReason reason) noexcept;

    inline constexpr wchar_t NoSongMessageKey[]{ L"CommandNotAvailableNoSong" };
    inline constexpr wchar_t OtherPaneMessageKey[]{ L"CommandNotAvailableOtherPane" };
    inline constexpr wchar_t NoClipEditorMessageKey[]{ L"CommandNotAvailableNoClipEditor" };
    inline constexpr wchar_t GestureMessageKey[]{ L"CommandNotAvailableGesture" };
    inline constexpr wchar_t AssistantOffMessageKey[]{ L"CommandNotAvailableAssistantOff" };
    inline constexpr wchar_t PlacementIdsFailedMessageKey[]{ L"CommandFailedPlacementIds" };
    inline constexpr wchar_t PatternEventDuplicateMessageKey[]{ L"CommandFailedPatternEventDuplicate" };
    inline constexpr wchar_t UnexpectedFailureMessageKey[]{ L"CommandFailedUnexpected" };

    // One line for the log. Every result but Done is logged with its reason (section 3.3).
    std::wstring DescribeForLog(_In_ std::wstring_view commandId, _In_ CommandResult const& result);

    // ---------------------------------------------------------------- naming things

    // A placement's lasting name (section 4.2). Which track it's on is context, not identity:
    // resolve the reference to find its track now.
    struct PlacementRef
    {
        DocumentId Document{ NoDocument };
        PlacementId Placement{ NoPlacementId };

        bool IsEmpty() const noexcept { return Placement == NoPlacementId; }
        bool operator==(PlacementRef const&) const = default;
    };

    // Which clip an editor shows and where it plays (section 4.3). TrackId follows the placement
    // when it moves to another track. Placement can be empty.
    struct EditorContext
    {
        DocumentId Document{ NoDocument };
        std::wstring ClipId{};
        std::wstring TrackId{};
        PlacementId Placement{ NoPlacementId };

        bool operator==(EditorContext const&) const = default;
    };

    // The arrangement's selection, as a command reads it: once, when it's asked to run.
    struct SelectionSnapshot
    {
        std::vector<std::wstring> TrackIds{};
        std::wstring AnchorTrackId{};

        // The selected placements, the main one first.
        std::vector<PlacementRef> Placements{};

        bool operator==(SelectionSnapshot const&) const = default;
    };

    // The shell keeps the control and its captured text selection while this lease is alive.
    // A later menu opening gets a different lease; commands never receive the control itself.
    struct NativeTextCommandTarget
    {
        uint64_t Id{ 0 };
    };

    // The shell owns the weak host record. A pane name or current focus cannot replace it.
    struct ShellCommandTarget
    {
        uint64_t Id{ 0 };
    };

    struct EditCommandContext;

    // Everything a command is given (section 4). It's a copy: work that waits for something keeps
    // this, not the window's state, and checks it again before changing anything.
    struct CommandContext
    {
        DocumentId Document{ NoDocument };
        uint64_t DocumentVersion{ 0 };

        // Saved by a newer version of the app (contracts.md section 6.8). This protects the file,
        // not the song: Save goes to Save As, and saving by itself is off. Edits work as they do
        // today, so no command is turned off because it's set.
        bool ReadOnly{ false };

        // A drag or another gesture is in progress.
        bool GestureActive{ false };

        // The focused pane's id, such as "pane.arrangement", and what's focused in it.
        std::wstring FocusedPane{};
        FocusedPart Focus{ FocusedPart::Other };

        SelectionSnapshot Selection{};
        std::optional<EditorContext> Editor{};
        std::shared_ptr<NativeTextCommandTarget const> NativeTextTarget{};
        std::shared_ptr<EditCommandContext const> Editing{};
        std::shared_ptr<ShellCommandTarget const> ShellTarget{};
    };

    // ---------------------------------------------------------------- the operations

    enum class CommandScope : uint8_t
    {
        // Always available.
        Window,

        // Needs a song.
        Document,

        // Needs a particular pane.
        Pane,

        // Needs a focused clip editor.
        Editor,
    };

    struct CommandEnablement
    {
        bool Enabled{ true };

        // When it isn't enabled: the resource key of the reason, for the menu or tooltip.
        std::wstring ReasonKey{};
    };

    enum class ApplicationCommand : uint8_t
    {
        None,
        Undo,
        Redo,
        New,
        Open,
        OpenRecent,
        OpenSample,
        Save,
        SaveAs,
        PlayStop,
        Stop,
        Record,
        Capture,
        ImportStandardMidiFile,
        ImportClipFile,
        ImportDawProject,
        ImportMusicXml,
        ImportCapture,
        ImportPaste,
        ExportStandardMidiFile,
        ExportClipFiles,
        ExportDawProject,
        ExportMusicXml,
        ExportLyrics,
        CloseWindow,
        Cut,
        Copy,
        Paste,
        PasteClipFile,
        PasteStandardMidiFile,
        PasteMessages,
        PasteHooktheory,
        PasteChords,
        PastePatternSteps,
        PasteAsNewPatternLane,
        Duplicate,
        Delete,
        SelectAll,
        // Shows or hides the Key and chords row. Hiding keeps its keys and chords.
        SetKeyAndChordsShown,
        ShowRemoteControl,
        RecordPerformance,
        ShowSequenceInfo,
        ShowClock,
        ShowStudioSetup,
        OnlineHelp,
        About,
        SetSetting,
        ResetSetting,
        SetAlwaysOnTop,
        SetRomanNumerals,
        ShowSettings,
        GoToStart,
        GoToSongEnd,
        StepBarBack,
        StepBarForward,
        SpeedSlower,
        SpeedFaster,
        SpeedNormal,
        SetLoop,
        TapTempo,
        ShowPositionEntry,
        AddTrack,
        DeleteArrangementSelection,
        ShowEventList,
        ShowStageView,
        LoadLayout,
        ResetLayout,
        ShowSetlist,
        ShowLyrics,
        ShowPerformanceSettings,
        ShowTransposeSource,
        AskAssistant,

        // Shows or hides the arrangement's clip launcher in this window.
        SetLauncherShown,
        ShowCommandPalette,
        RunCommandScript,
        StopCommandScript,

        // The selected automation lane's shape tools (MainWindowLaneShapes.cpp).
        DrawLaneLine,
        FillLaneWithShape,

        // Opens the Chords window (MainWindowChords.cpp).
        ShowChords,

        // Opens the Key window (MainWindowChordsKey.cpp), a tab beside the Chords window.
        ShowKey,
    };

    bool IsNativeTextCommand(_In_ ApplicationCommand operation) noexcept;
    bool IsSettingsCommand(_In_ ApplicationCommand operation) noexcept;
    bool UsesShellCommand(_In_ ApplicationCommand operation, _In_ CommandContext const& context) noexcept;

    // The shell's handler for each command UsesShellCommand sends it from outside a text box, and
    // None for every other command. The shell runs and enables commands by this, so a command sent
    // to the shell without a handler here is a defect the tests catch.
    enum class ShellCommandHandler
    {
        None,
        CloseWindow,
        EventList,
        Chords,
        StageView,
        Layout,
        Dialog,
        Information,
        Settings,

        // Opens Settings at one of the app's own pages (SettingsTabForCommand).
        SettingsTab,
    };

    ShellCommandHandler ShellHandlerFor(_In_ ApplicationCommand operation) noexcept;

    // A canonical operation (section 3.1): the one call that every way of asking for it uses, under
    // its permanent id.
    struct CommandInfo
    {
        std::wstring_view Id{};
        CommandScope Scope{ CommandScope::Window };

        // For CommandScope::Pane: the pane it needs, such as "pane.arrangement".
        std::wstring_view Pane{};

        // Changes what's in the song: an edit, or an undo or redo of one.
        bool EditsSong{ false };

        // Replaces the song with another one (section 5).
        bool ReplacesSong{ false };

        // Waits while a drag or another gesture is in progress, as Undo and Redo do today.
        bool WaitsForGesture{ false };

        // None leaves registration to the feature's owner.
        ApplicationCommand Operation{ ApplicationCommand::None };

        // The caption menus and buttons show. It can lean on the menu around it: "DAWproject..."
        // under File > Import.
        std::wstring_view NameKey{};

        // The name that stands on its own, for keyboard shortcut settings, the command palette and
        // messages: "Import DAWproject...". Empty when the caption already stands on its own.
        std::wstring_view FullNameKey{};
        std::wstring_view GroupKey{};
        bool AcceptsPath{ false };
        bool AcceptsOn{ false };
        bool HasDialog{ false };
        bool Standard{ false };
        commandkit::KeyChord DefaultKey{};
        commandkit::KeyChord AlternateDefaultKey{};
    };

    // The operations mapped to canonical ids so far. The rest of the ledger's ids are candidates.
    std::span<CommandInfo const> MappedCommands() noexcept;

    // The mapped operation with this id, or nullptr.
    CommandInfo const* FindCommand(_In_ std::wstring_view id) noexcept;

    // The resource key of the command's full name: FullNameKey, or NameKey when that's empty.
    std::wstring_view FullNameKeyOf(_In_ CommandInfo const& command) noexcept;

    // How much a request from a script or another program may do (CommandKit's
    // CommandRequests.h). Nothing listens for requests yet: whatever adds a way in chooses the
    // level for each sender, and List is the safe choice.
    enum class RequestLevel
    {
        List, // read the catalog and run nothing
        Play, // also play, move around, select and change the view
        Edit, // also change the song
    };

    // Why a request at this level can't run the command, as a resource key, or empty when it can.
    // No level runs a command that opens a dialog box, replaces the song, or reaches outside the
    // window: files, the clipboard, the web browser or saved settings.
    std::wstring_view RequestRefusalKey(_In_ CommandInfo const& command, _In_ RequestLevel level) noexcept;

    // The policy for a sender at this level. A request must name the target currentTarget gives
    // when it's checked, which can't be empty, and may run only what RequestRefusalKey allows. A
    // command that isn't in this catalog, such as a pane command, is refused, except for the
    // read-only sequence.inspect command at Play and Edit levels. currentTarget is
    // called before the first step and again before each later one, so a request stops if the
    // song changes while one of its steps waits. text turns a resource key into words.
    commandkit::RequestPolicy MakeRequestPolicy(
        _In_ RequestLevel level,
        _In_ std::function<std::wstring()> currentTarget,
        _In_ std::function<std::wstring(std::wstring_view)> text);

    // Whether the command can run in this context, and if not, why.
    CommandEnablement CanRun(_In_ CommandInfo const& command, _In_ CommandContext const& context);

    // Ask an AI assistant runs only while the AI assistant setting is on. Menus hide it while the
    // setting is off, and a shortcut or the command palette gets this refusal instead.
    CommandEnablement AskAssistantEnablement(_In_ bool assistantShown);

    // ---------------------------------------------------------------- checks before an edit

    // Where a placement reference points now, or why it doesn't. The index is good only inside the
    // edit that resolved it.
    struct PlacementResolution
    {
        StaleReason Problem{ StaleReason::None };
        PlacementLocation Where{};

        bool Resolved() const noexcept { return Problem == StaleReason::None; }
    };

    // Resolves the reference across the whole song, then compares its track with expectedTrackId
    // when that isn't empty. A different song is DocumentChanged, a placement that's gone is
    // ObjectGone and one on another track is TrackChanged. It never looks for a similar placement.
    PlacementResolution ResolvePlacement(
        _In_ Sequence const& sequence,
        _In_ DocumentId openDocument,
        _In_ PlacementRef const& reference,
        _In_ std::wstring_view expectedTrackId = {});

    // What has to still be true when work that started earlier is applied.
    struct EditPreconditions
    {
        DocumentId Document{ NoDocument };

        // When set, the song mustn't have changed at all since the work started.
        std::optional<uint64_t> Version{};

        // Every one must still resolve.
        std::vector<PlacementRef> Placements{};

        // When not empty, every placement must still be on this track.
        std::wstring ExpectedTrackId{};

        std::vector<std::wstring> Tracks{};

        // Only operations that computed their result from these maps capture them.
        std::optional<std::vector<TempoPoint>> Tempo{};
        std::optional<std::vector<MeterChange>> Meter{};
    };

    // StaleReason::None when the work can be applied. The song is checked first, then the version,
    // then each placement.
    StaleReason CheckPreconditions(
        _In_ Sequence const& sequence,
        _In_ DocumentId openDocument,
        _In_ uint64_t openVersion,
        _In_ EditPreconditions const& preconditions);

    enum class DialogContextScope : uint8_t
    {
        DocumentVersion,
        Document,
        Host,
    };

    StaleReason CheckDialogDocumentContext(
        _In_ Sequence const& sequence,
        _In_ DocumentId openDocument,
        _In_ uint64_t openVersion,
        _In_ CommandContext const& context,
        _In_ DialogContextScope scope);

    // Withdraws only this drag's provisional length before a dialog can suspend. Other edits
    // and track ordering are left alone. A length changed by someone else is not overwritten.
    StaleReason RevertPlacementLengthPreview(
        _Inout_ Sequence& sequence,
        _In_ DocumentId openDocument,
        _In_ PlacementRef const& reference,
        _In_ int64_t originalLength,
        _In_ int64_t previewLength);
}
