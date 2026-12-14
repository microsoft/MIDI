// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Keyboard shortcuts the person can change, as the shared ShortcutsView shows them in the Settings
// window (migration contract, sections 3.2 and 7):
//
// - The documented keys: every key in the "Key commands" table of the Sequencer's documentation,
//   with where it works and the command it runs. Only keys of kind Command, and the docking
//   library's window keys (kind Docking), reach the window's shortcuts, so only those can be
//   changed. The rest belong to a part of the window, and stay.
// - Parity: whether each mapped command's default key (AppCommand.h) is the documented one.
// - Notes: what a key would run into in the Sequencer, beyond the command registry's own
//   conflicts. F7 and F8 always step the setlist, the Stage view leaves most keys out, and a part
//   with the focus keeps some keys for itself.
// - The file the person's changes are saved in, and the Settings tab that shows them.
//
// Free of pch.h and XAML like the rest of the model, so the unit tests use the same code. Nothing
// here loads text: the functions named ...ResourceKey give the resource keys the app shows.

#pragma once

#include "FocusRouting.h"

#include "CommandRegistry.h"
#include "SettingsCatalog.h"
#include "Shortcuts.h"

#include <sal.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace midisequencer
{
    struct CommandInfo;

    namespace settingsids
    {
        // After the areas in SequencerSettingsCatalog.h.
        inline constexpr wchar_t KeyboardArea[]{ L"keyboard" };
        inline constexpr wchar_t ShortcutsTab[]{ L"keyboard.shortcuts" };

        // Tab::custom: the app shows a ShortcutsView here.
        inline constexpr wchar_t ShortcutsPage[]{ L"sequencer.shortcuts" };
    }

    // ---------------------------------------------------------------- the documented keys

    // Where a documented key works: the "Where it works" column, one place for each.
    enum class ShortcutPlace : uint8_t
    {
        // Everywhere.
        Window,
        TrackView,

        // The bar under the timeline.
        TimelineBar,
        ClipLauncher,
        StageView,

        // A track's M or S, in the track list and the MIDI Mixer.
        TrackFlag,

        // Intensity or Variation, in the Stage view and the MIDI Mixer.
        IntensityAndVariation,
        ClipEditor,
        PatternEditor,
        KeyAndChords,

        // Its row editing and Find keys stay local when the pane is hosted.
        EventList,
        StrumLane,
        StrumCurve,

        // The guitar neck in the Strum.
        StrumNeck,
        BlockChordsLane,
        Generators,

        // A note box, with its keyboard picker and its Find a drum box.
        NoteFields,

        // A knob or the fader on a MIDI Mixer strip.
        MidiMixer,

        // The track's name box in Track setup.
        TrackSetup,
    };

    enum class ShortcutKind : uint8_t
    {
        // The window runs it as a shortcut today (a root or menu keyboard accelerator), so it's a
        // command's default and the person can change it.
        Command,

        // The part with the focus handles it in its own key handler.
        PaneKey,

        // Moves around in a part, or opens its menu. The part handles it.
        Navigation,

        // F7 and F8. Rule 1: they step the setlist wherever the focus is.
        Footswitch,

        // Typing, or a key in a box being typed in. A key in a pop-up, such as a note box's
        // keyboard picker, is here too: the window's shortcuts never reach a pop-up.
        Typing,

        // One of the shared window commands (window.*) that the docking library registers with a
        // default key (DockCommands.cpp). The person can change it. It isn't one of
        // MappedCommands(), so CheckShortcutParity leaves it out; a unit test checks it against
        // the library's defaults instead.
        Docking,
    };

    // One key from the table. Keys is in CommandKit's saved form (commandkit::ToText), one chord
    // each, so "Left arrow or Right arrow" is two entries. Keys and Place together are unique: a
    // key with several jobs in one place, such as Left in the track view, is one entry, named
    // after its main job. CommandId is the ledger's id for that job, or empty when it has none.
    // Mouse moves, and the stroke letters typed on a Strum or Block chords lane, aren't keys a
    // shortcut could take, so they aren't here.
    struct DocumentedShortcut
    {
        std::wstring_view Keys{};
        ShortcutPlace Place{ ShortcutPlace::Window };
        ShortcutKind Kind{ ShortcutKind::Command };
        std::wstring_view CommandId{};
    };

    std::span<DocumentedShortcut const> DocumentedShortcuts() noexcept;

    // The resource key for the place's name, as the documentation's "Where it works" says it.
    wchar_t const* ShortcutPlaceResourceKey(_In_ ShortcutPlace place) noexcept;

    // The focus the key routing (FocusRouting.h) sees while a key in this place is pressed. A
    // Typing key is typed in a box, so it's FocusedPart::Text wherever it is. The pattern editor's
    // is the one after the arrow keys picked a step, when it keeps the most keys. Unknown places
    // return nullopt.
    std::optional<FocusState> ShortcutPlaceFocus(_In_ ShortcutPlace place, _In_ ShortcutKind kind) noexcept;

    // ---------------------------------------------------------------- parity with the defaults

    enum class ShortcutParity : uint8_t
    {
        // The default key is one of the documented keys for the command.
        Matches,

        // The command has a default key, but the documentation gives it another one.
        DifferentKey,

        // The command has a default key the documentation doesn't list for it.
        NotDocumented,

        // The documentation gives the window a key for a command that isn't mapped yet.
        Pending,

        // The command is mapped, and the window has a documented key for it, but no default.
        MissingDefault,
    };

    struct ShortcutParityFinding
    {
        ShortcutParity Kind{ ShortcutParity::Matches };
        std::wstring CommandId{};

        // The documented key being checked, or empty.
        std::wstring Documented{};

        // The default key, or empty.
        std::wstring Registered{};
    };

    // In the table's order: a finding for each documented command id that the window runs as a
    // shortcut (a key of kind Command), and for each other documented id that has a default key.
    // Then one for each mapped command with a default key whose id the table doesn't mention.
    // Alternate defaults follow, each checked against the command's documented Command keys.
    // Pending and MissingDefault are only for keys of kind Command: a part's own keys can stay
    // with the part. Keys of kind Docking are left out: they aren't in MappedCommands().
    std::vector<ShortcutParityFinding> CheckShortcutParity(_In_ std::span<CommandInfo const> mapped);

    // The same, for MappedCommands().
    std::vector<ShortcutParityFinding> CheckShortcutParity();

    // ---------------------------------------------------------------- notes on a key

    enum class ShortcutNoteKind : uint8_t
    {
        // F7 or F8 without Ctrl: the setlist takes it first (rule 1), so the command never runs.
        // A conflict.
        Footswitch,

        // While the Stage view has the focus, the key does nothing (rule 2). Information.
        LeftOutInStageView,

        // While this part has the focus, it keeps the key (rule 3). Information.
        PartKeepsKey,

        // The key would run the command instead of what the documentation says it does in a
        // part of the window, because the window's shortcuts come before that part's own keys.
        // A conflict.
        TakesDocumentedKey,
    };

    constexpr bool IsShortcutConflict(_In_ ShortcutNoteKind kind) noexcept
    {
        return kind == ShortcutNoteKind::Footswitch || kind == ShortcutNoteKind::TakesDocumentedKey;
    }

    struct ShortcutNote
    {
        ShortcutNoteKind Kind{ ShortcutNoteKind::Footswitch };

        // For PartKeepsKey.
        FocusedPart Part{ FocusedPart::Other };

        // For TakesDocumentedKey: where, the documented key, and its command id (may be empty).
        ShortcutPlace Place{ ShortcutPlace::Window };
        std::wstring Keys{};
        std::wstring OtherCommandId{};
    };

    // The resource key for a note's text. The text for PartKeepsKey takes the part's name
    // (FocusedPartResourceKey) as {0}, and the text for TakesDocumentedKey takes the place's name
    // (ShortcutPlaceResourceKey) as {0} and the key as {1}.
    wchar_t const* ShortcutNoteResourceKey(_In_ ShortcutNoteKind kind) noexcept;

    // The resource key for a part's name. Empty for Other and Text, which get no note: every key
    // is typing in a box.
    wchar_t const* FocusedPartResourceKey(_In_ FocusedPart part) noexcept;

    // What the key would run into if commandId had it. Like the registry's conflicts, only the
    // first chord counts, because it's the one the window has to take. A documented key whose
    // command is in the registry isn't a note: the registry's own conflicts cover it. The command's
    // scope isn't considered, so a command that only runs in one pane can get notes for others.
    std::vector<ShortcutNote> ShortcutNotes(
        _In_ commandkit::CommandRegistry const& registry,
        _In_ std::wstring_view commandId,
        _In_ commandkit::Shortcut const& shortcut);

    struct SequencerConflict
    {
        std::wstring CommandId{};
        commandkit::Shortcut Shortcut{};
        ShortcutNote Note{};
    };

    // The conflicts among the notes for every command's shortcuts in the registry (Effective), in
    // the registry's order. Add them to the registry's FindConflicts.
    std::vector<SequencerConflict> FindSequencerConflicts(_In_ commandkit::CommandRegistry const& registry);

    // ---------------------------------------------------------------- what the view may change

    // For ShortcutsHost::policy.canChange. False for the two commands F7 and F8 run (rule 1 in
    // FocusRouting.h): the window steps the setlist with those keys before it looks at any
    // shortcut, wherever the focus is, so a change in the view wouldn't change what they do.
    bool CanChangeSequencerShortcut(_In_ std::wstring_view commandId) noexcept;

    // For ShortcutsHost::policy.whyNotShortcut. The first conflict note (IsShortcutConflict) the
    // shortcut would get on commandId, or nothing when the command can have it: F7 or F8 without
    // Ctrl on another command, or a key a part of the window documents for itself. Notes that are
    // only information (LeftOutInStageView, PartKeepsKey) never refuse a shortcut. The view
    // shows the note's text (ShortcutNoteResourceKey).
    std::optional<ShortcutNote> ShortcutRefusalNote(
        _In_ commandkit::CommandRegistry const& registry,
        _In_ std::wstring_view commandId,
        _In_ commandkit::Shortcut const& shortcut);

    // ---------------------------------------------------------------- keys in the status bar

    // What a key pressed in the main window's status bar does. The status bar isn't in a pane, so
    // a docking command run from there would act on the last pane that had focus. The app's own
    // commands read where focus really is, so they run as usual (Registry). Four docking commands
    // do what they do from a pane, but for the main window: FirstStop and LastStop for
    // window.nextGroup and window.previousGroup (F6 and Shift+F6), and Switcher and SwitcherBack
    // for window.switcher and window.switcherBack (Ctrl+Tab and Ctrl+Shift+Tab). Any other docking
    // command is Blocked: the key does nothing, and the window cancels the wait for a second key.
    enum class StatusBarKeyUse : uint8_t
    {
        Registry,
        Blocked,
        FirstStop,
        LastStop,
        Switcher,
        SwitcherBack,
    };

    // A docking command is one the app doesn't map to an ApplicationCommand (FindCommand). The
    // key counts for a docking command only when it finishes one of the command's shortcuts
    // (Effective): on its own while the registry isn't waiting for a second key (PendingText is
    // empty), or right after first while it is. A key that only starts a docking shortcut runs
    // nothing yet, so it isn't Blocked. While the registry waits, first is the key it waits after;
    // when the window doesn't know it, first is nothing, and the key is Blocked if it ends any
    // docking shortcut. Two docking commands on the key are Blocked too. While the registry
    // captures keys (Capturing), it takes every key, and nothing runs, so the key is Registry.
    StatusBarKeyUse StatusBarKey(
        _In_ commandkit::CommandRegistry const& registry,
        _In_ std::optional<commandkit::KeyChord> const& first,
        _In_ commandkit::KeyChord chord);

    // ---------------------------------------------------------------- the pane menu keys in a box

    // Who gets a key pressed in the window: RouteKey (FocusRouting.h), except that a box being
    // typed in lets the keys of the pane menu and the group menu (window.paneMenu and
    // window.groupMenu) through, so a pane whose only focusable part is a box can still open its
    // menu. They type nothing, and the box has no other way to reach them. The key goes through
    // (Shortcut instead of FocusedPart) only when all of this is true:
    // - The focus is a box (FocusedPart::Text) and, with the box out of the way, RouteKey would
    //   run a shortcut. The Stage view and the Event list keep their own keys, and the setlist keys
    //   keep working, as they do today.
    // - The key has Alt and no Ctrl or Windows key, and isn't one a box uses itself with Alt:
    //   Backspace (undo and redo), the number pad's digits and plus, the digits 0 to 9 and A to F
    //   and X (typing a character by its code), and Up and Down (a combo box opens and closes its
    //   list). Ctrl and Alt together is AltGr on many keyboards, which types characters, and Ctrl
    //   and Windows keys edit text. A saved change that gives a menu command any of these keys
    //   leaves the key to the box. The saved change stays, and works outside a box.
    // - The key is the whole of one of the menu commands' effective shortcuts (Effective), so a
    //   saved change to a menu command moves the key with it. A menu command with a two-key
    //   shortcut works outside a box only.
    // - The menu commands are the only ones that use the key, in any scope or as the first key
    //   of a two-key shortcut, so the registry can't run an editing command from the box.
    // - The registry isn't capturing keys and isn't waiting for a second key.
    // Nothing else changes: Esc, holds and key-up are decided by the caller before and after.
    KeyRoute RouteShellKey(
        _In_ commandkit::CommandRegistry const& registry,
        _In_ FocusState const& focus,
        _In_ commandkit::KeyChord chord);

    // ---------------------------------------------------------------- the saved changes

    enum class ShortcutOverrideFindingKind : uint8_t
    {
        DefaultRemoved,
        UserConflict,
        PrefixConflict,
    };

    struct ShortcutOverrideFinding
    {
        ShortcutOverrideFindingKind Kind{};
        std::wstring CommandId;
        std::wstring OtherCommandId;
        commandkit::Shortcut Shortcut;
        commandkit::Shortcut OtherShortcut;
    };

    // User overrides take exact shortcuts from overlapping defaults, never from other user
    // overrides. Prefix conflicts stay. Call after every command has registered and overrides
    // have loaded; the returned findings must be logged by the host.
    std::vector<ShortcutOverrideFinding> NormalizeShortcutOverrides(_Inout_ commandkit::CommandRegistry& registry);

    // Under the person's local app data folder, next to the Sequencer's other per-PC files
    // (MainWindowPerformance.cpp).
    inline constexpr wchar_t ShortcutsFolder[]{ L"Microsoft\\Windows MIDI Sequencer" };
    inline constexpr wchar_t ShortcutsFileName[]{ L"Keyboard shortcuts.json" };

    // The file in localAppData (FOLDERID_LocalAppData).
    std::filesystem::path ShortcutsFileIn(_In_ std::filesystem::path const& localAppData);

    enum class ShortcutFileProblem : uint8_t
    {
        None,

        // The file couldn't be read, so the defaults are in use. It's kept until the next save,
        // which copies it aside first.
        Unreadable,

        // The unreadable file couldn't be copied aside, so it wasn't replaced.
        CopyFailed,

        // The changes couldn't be written.
        WriteFailed,
    };

    // The resource key for the problem's text, which takes CommandKit's detail as {0} and, for
    // Unreadable, the copy's file name as {1}. Empty for None.
    wchar_t const* ShortcutFileProblemResourceKey(_In_ ShortcutFileProblem problem) noexcept;

    // Reads and writes the person's changes to the registry's shortcuts with CommandKit's
    // overrides file. Save when the ShortcutsView says the shortcuts changed, not from the
    // registry's overrides listener: Load notifies it too.
    //
    // A file that can't be read is never lost. The registry keeps the shortcuts it had (the
    // defaults, at startup), and the first save copies the file to UnreadableCopy() before it
    // replaces it. If the copy fails, nothing is written. A file Windows can't say is there or not
    // is treated the same way, rather than as a missing file.
    //
    // The registry must outlive the store. Nothing here throws: a failure is the result, and
    // Problem() and Detail() say what it was, for the app to show and log.
    class SequencerShortcutStore
    {
    public:
        SequencerShortcutStore(_In_ commandkit::CommandRegistry& registry, _In_ std::filesystem::path file);

        // Reads the file, after the commands are registered. A missing file is no change.
        bool Load() noexcept;
        bool Save() noexcept;

        // Back to the default keys, for one command or all of them, and saves.
        bool Reset(_In_ std::wstring const& commandId) noexcept;
        bool ResetAll() noexcept;

        // The last Load failed, and the file hasn't been copied aside yet.
        bool Unreadable() const noexcept { return m_unreadable; }
        ShortcutFileProblem Problem() const noexcept { return m_problem; }
        std::vector<ShortcutOverrideFinding> const& OverrideFindings() const noexcept { return m_overrideFindings; }

        // CommandKit's text for the problem, or empty.
        std::wstring const& Detail() const noexcept { return m_detail; }

        // For CopyFailed, the file system's error, for the log.
        std::error_code const& Error() const noexcept { return m_error; }
        std::filesystem::path const& File() const noexcept { return m_file; }

        // "<name> (unreadable).json", in the same folder. A copy from an earlier unreadable file
        // is replaced.
        std::filesystem::path UnreadableCopy() const;

    private:
        void SetProblem(_In_ ShortcutFileProblem problem, _In_ std::wstring detail, _In_ std::error_code error) noexcept;

        commandkit::CommandRegistry& m_registry;
        std::filesystem::path m_file;
        ShortcutFileProblem m_problem{ ShortcutFileProblem::None };
        std::wstring m_detail{};
        std::error_code m_error{};
        std::vector<ShortcutOverrideFinding> m_overrideFindings{};
        bool m_unreadable{ false };
    };

    // ---------------------------------------------------------------- the Settings tab

    // Adds the Keyboard area and its Keyboard shortcuts tab, with custom ShortcutsPage, so the app
    // shows a ShortcutsView there. An area already in the catalog is reused. Returns false,
    // having added nothing, if localize is empty or gives no text for a title, or if the tab is
    // already there.
    bool AddSequencerShortcutsTab(
        _Inout_ settingskit::Catalog& catalog,
        _In_ std::function<std::wstring(std::wstring_view)> const& localize);
}
