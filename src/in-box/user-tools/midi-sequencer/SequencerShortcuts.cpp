// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "SequencerShortcuts.h"

#include "AppCommand.h"

#include <algorithm>
#include <set>
#include <utility>

namespace midisequencer
{
    namespace
    {
        using P = ShortcutPlace;
        using K = ShortcutKind;

        // The "Key commands" table in docs/tools/midisequencer/index.md, in its order. Keep the
        // two in step: the unit tests check every key here parses and appears once in its place,
        // and that the mapped commands' default keys are these.
        constexpr DocumentedShortcut Documented[]{
            { L"Space", P::Window, K::Command, L"transport.playStop" },
            { L"Num 0", P::Window, K::Command, L"transport.stop" },
            { L"Home", P::Window, K::Command, L"transport.goToStart" },
            { L"Ctrl+Home", P::Window, K::Command, L"transport.goToStart" },
            { L"End", P::Window, K::Command, L"transport.goToSongEnd" },
            { L"Ctrl+End", P::Window, K::Command, L"transport.goToSongEnd" },
            { L"Num -", P::Window, K::Command, L"transport.stepBarBack" },
            { L"Num +", P::Window, K::Command, L"transport.stepBarForward" },
            { L"Num /", P::Window, K::Command, L"tempo.loop" },
            { L"Num *", P::Window, K::Command, L"record.record" },
            { L"T", P::Window, K::Command, L"tempo.tapTempo" },
            { L"Ctrl+G", P::Window, K::Command, L"transport.positionDisplay" },
            { L"F11", P::Window, K::Command, L"stage.stageView" },
            { L"F8", P::Window, K::Footswitch, L"stage.setlistNext" },
            { L"F7", P::Window, K::Footswitch, L"stage.setlistPrevious" },
            { L"Enter", P::Window, K::Typing, L"" },
            { L"Ctrl+Z", P::Window, K::Command, L"edit.undo" },
            { L"Ctrl+Y", P::Window, K::Command, L"edit.redo" },
            { L"Ctrl+Shift+Z", P::Window, K::Command, L"edit.redo" },
            { L"Ctrl+A", P::Window, K::Command, L"edit.selectAll" },
            { L"Ctrl+Comma", P::Window, K::Command, L"settings.open" },
            { L"Ctrl+Shift+P", P::Window, K::Command, L"app.commandPalette" },
            { L"F1", P::Window, K::Command, L"app.onlineHelp" },
            { L"Ctrl+T", P::Window, K::Command, L"track.addTrack" },
            { L"Ctrl+N", P::Window, K::Command, L"file.new" },
            { L"Ctrl+O", P::Window, K::Command, L"file.open" },
            { L"Ctrl+Shift+O", P::Window, K::Command, L"file.openRecent" },
            { L"Ctrl+S", P::Window, K::Command, L"file.save" },
            { L"Ctrl+Shift+S", P::Window, K::Command, L"file.saveAs" },
            { L"Ctrl+E", P::Window, K::Command, L"eventlist.eventList" },
            { L"Ctrl+V", P::Window, K::Command, L"edit.paste" },

            // The docking library's window keys (DockCommands.cpp). The Stage view leaves them out.
            { L"F6", P::Window, K::Docking, L"window.nextGroup" },
            { L"Shift+F6", P::Window, K::Docking, L"window.previousGroup" },
            { L"Ctrl+Tab", P::Window, K::Docking, L"window.switcher" },
            { L"Ctrl+Shift+Tab", P::Window, K::Docking, L"window.switcherBack" },
            { L"Ctrl+Page Down", P::Window, K::Docking, L"window.nextTab" },
            { L"Ctrl+Page Up", P::Window, K::Docking, L"window.previousTab" },
            { L"Ctrl+Shift+Page Down", P::Window, K::Docking, L"window.moveTabRight" },
            { L"Ctrl+Shift+Page Up", P::Window, K::Docking, L"window.moveTabLeft" },
            { L"Alt+Minus", P::Window, K::Docking, L"window.paneMenu" },
            { L"Shift+Alt+Minus", P::Window, K::Docking, L"window.groupMenu" },
            { L"Ctrl+F4", P::Window, K::Docking, L"window.closePane" },
            { L"Shift+Alt+Enter", P::Window, K::Docking, L"window.fill" },

            // Home and End in the track view move the playhead: the timeline doesn't keep them, so
            // the Everywhere rows above cover them. Page Up and Page Down do nothing there. Ctrl+Up
            // and Ctrl+Down work as Up and Down.
            { L"Up", P::TrackView, K::Navigation, L"arrange.moveKeyboardClipRow" },
            { L"Down", P::TrackView, K::Navigation, L"arrange.moveKeyboardClipRow" },
            { L"Left", P::TrackView, K::Navigation, L"arrange.announceKeyboardCursor" },
            { L"Right", P::TrackView, K::Navigation, L"arrange.announceKeyboardCursor" },
            { L"Enter", P::TrackView, K::Navigation, L"arrange.openClipInEditor" },
            { L"Delete", P::TrackView, K::Command, L"arrange.deleteSelection" },
            { L"Esc", P::TrackView, K::PaneKey, L"arrange.setRazor" },
            { L"Ctrl+A", P::TrackView, K::PaneKey, L"edit.selectAll" },
            { L"Ctrl+C", P::TrackView, K::Command, L"edit.copy" },
            { L"Ctrl+X", P::TrackView, K::Command, L"edit.cut" },
            { L"Ctrl+V", P::TrackView, K::Command, L"edit.paste" },
            { L"Ctrl+D", P::TrackView, K::Command, L"edit.duplicate" },
            { L"Alt+Left", P::TrackView, K::PaneKey, L"arrange.nudgeClips" },
            { L"Alt+Right", P::TrackView, K::PaneKey, L"arrange.nudgeClips" },
            { L"Ctrl+Left", P::TrackView, K::PaneKey, L"" },
            { L"Ctrl+Right", P::TrackView, K::PaneKey, L"" },
            { L"Ctrl+Plus", P::TrackView, K::PaneKey, L"" },
            { L"Ctrl+Minus", P::TrackView, K::PaneKey, L"" },
            { L"Ctrl+0", P::TrackView, K::PaneKey, L"" },
            { L"Ctrl+Shift+0", P::TrackView, K::PaneKey, L"" },
            { L"Shift+F10", P::TrackView, K::Navigation, L"arrange.openContextMenu" },
            { L"Apps", P::TrackView, K::Navigation, L"arrange.openContextMenu" },
            { L"Shift+Left", P::TrackView, K::PaneKey, L"" },
            { L"Shift+Right", P::TrackView, K::PaneKey, L"" },

            { L"Left", P::TimelineBar, K::PaneKey, L"" },
            { L"Right", P::TimelineBar, K::PaneKey, L"" },
            { L"Page Up", P::TimelineBar, K::PaneKey, L"" },
            { L"Page Down", P::TimelineBar, K::PaneKey, L"" },
            { L"Home", P::TimelineBar, K::PaneKey, L"" },
            { L"End", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Home", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+End", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Right", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Up", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Plus", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Left", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Down", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Minus", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+0", P::TimelineBar, K::PaneKey, L"" },
            { L"Ctrl+Shift+0", P::TimelineBar, K::PaneKey, L"" },

            { L"Up", P::ClipLauncher, K::Navigation, L"arrange.moveSlotCursor" },
            { L"Down", P::ClipLauncher, K::Navigation, L"arrange.moveSlotCursor" },
            { L"Left", P::ClipLauncher, K::Navigation, L"arrange.moveSlotCursor" },
            { L"Right", P::ClipLauncher, K::Navigation, L"arrange.moveSlotCursor" },
            { L"Enter", P::ClipLauncher, K::PaneKey, L"arrange.launchSlot" },
            { L"Delete", P::ClipLauncher, K::PaneKey, L"arrange.deleteSlotClip" },
            { L"Shift+F10", P::ClipLauncher, K::Navigation, L"arrange.openContextMenu" },
            { L"Apps", P::ClipLauncher, K::Navigation, L"arrange.openContextMenu" },

            // Space with no pad picked is the window's Play or stop, which the Stage view keeps.
            { L"Up", P::StageView, K::Navigation, L"stage.movePadCursor" },
            { L"Down", P::StageView, K::Navigation, L"stage.movePadCursor" },
            { L"Left", P::StageView, K::Navigation, L"stage.movePadCursor" },
            { L"Right", P::StageView, K::Navigation, L"stage.movePadCursor" },
            { L"Enter", P::StageView, K::PaneKey, L"" },
            { L"Space", P::StageView, K::Command, L"transport.playStop" },
            { L"Esc", P::StageView, K::PaneKey, L"stage.stageView" },
            { L"F11", P::StageView, K::Command, L"stage.stageView" },

            { L"Enter", P::TrackFlag, K::PaneKey, L"" },

            { L"Up", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Down", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Left", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Right", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Page Up", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Page Down", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Home", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"End", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Shift+F10", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Apps", P::IntensityAndVariation, K::PaneKey, L"" },
            { L"Esc", P::IntensityAndVariation, K::PaneKey, L"" },

            { L"V", P::ClipEditor, K::PaneKey, L"notes.useRollTool" },
            { L"B", P::ClipEditor, K::PaneKey, L"notes.useRollTool" },
            { L"E", P::ClipEditor, K::PaneKey, L"notes.useRollTool" },
            { L"P", P::ClipEditor, K::PaneKey, L"notes.useRollTool" },
            { L"Q", P::ClipEditor, K::PaneKey, L"notes.quantizeSelection" },
            { L"Ctrl+A", P::ClipEditor, K::PaneKey, L"edit.selectAll" },
            { L"Esc", P::ClipEditor, K::PaneKey, L"notes.clearSelection" },
            { L"Delete", P::ClipEditor, K::PaneKey, L"clipboard.deleteNotes" },
            { L"Backspace", P::ClipEditor, K::PaneKey, L"clipboard.deleteNotes" },
            { L"Left", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Right", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Up", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Down", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Shift+Up", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Shift+Down", P::ClipEditor, K::PaneKey, L"notes.moveSelection" },
            { L"Ctrl+C", P::ClipEditor, K::Command, L"edit.copy" },
            { L"Ctrl+X", P::ClipEditor, K::Command, L"edit.cut" },
            { L"Ctrl+V", P::ClipEditor, K::Command, L"edit.paste" },
            { L"Ctrl+Plus", P::ClipEditor, K::PaneKey, L"" },
            { L"Ctrl+Minus", P::ClipEditor, K::PaneKey, L"" },
            { L"Ctrl+0", P::ClipEditor, K::PaneKey, L"" },
            { L"Alt+Left", P::ClipEditor, K::PaneKey, L"" },
            { L"Alt+Right", P::ClipEditor, K::PaneKey, L"" },
            { L"Alt+Up", P::ClipEditor, K::PaneKey, L"" },
            { L"Alt+Down", P::ClipEditor, K::PaneKey, L"" },
            { L"Shift+F10", P::ClipEditor, K::Navigation, L"notes.noteToolsMenu" },
            { L"Apps", P::ClipEditor, K::Navigation, L"notes.noteToolsMenu" },

            { L"V", P::PatternEditor, K::PaneKey, L"pattern.usePatternTool" },
            { L"B", P::PatternEditor, K::PaneKey, L"pattern.usePatternTool" },
            { L"E", P::PatternEditor, K::PaneKey, L"pattern.usePatternTool" },
            { L"Left", P::PatternEditor, K::PaneKey, L"pattern.moveSelection" },
            { L"Right", P::PatternEditor, K::PaneKey, L"pattern.moveSelection" },
            { L"Up", P::PatternEditor, K::PaneKey, L"pattern.editSelectedStep" },
            { L"Down", P::PatternEditor, K::PaneKey, L"pattern.editSelectedStep" },
            { L"Shift+Up", P::PatternEditor, K::PaneKey, L"pattern.editSelectedStep" },
            { L"Shift+Down", P::PatternEditor, K::PaneKey, L"pattern.editSelectedStep" },
            { L"Enter", P::PatternEditor, K::PaneKey, L"pattern.nextNote" },
            { L"Space", P::PatternEditor, K::PaneKey, L"pattern.nextNote" },
            { L"Shift+Enter", P::PatternEditor, K::PaneKey, L"pattern.stepLevel" },
            { L"Shift+Space", P::PatternEditor, K::PaneKey, L"pattern.stepLevel" },
            { L"Delete", P::PatternEditor, K::PaneKey, L"pattern.editPattern" },
            { L"Backspace", P::PatternEditor, K::PaneKey, L"pattern.editPattern" },
            { L"Esc", P::PatternEditor, K::PaneKey, L"pattern.clearSelection" },
            { L"Ctrl+Up", P::PatternEditor, K::PaneKey, L"pattern.stepVelocity" },
            { L"Ctrl+Down", P::PatternEditor, K::PaneKey, L"pattern.stepVelocity" },
            { L"Ctrl+Left", P::PatternEditor, K::PaneKey, L"pattern.nudge" },
            { L"Ctrl+Right", P::PatternEditor, K::PaneKey, L"pattern.nudge" },
            { L"Alt+Left", P::PatternEditor, K::PaneKey, L"pattern.shiftLane" },
            { L"Alt+Right", P::PatternEditor, K::PaneKey, L"pattern.shiftLane" },
            { L"A", P::PatternEditor, K::PaneKey, L"pattern.accentRow" },
            { L"Ctrl+C", P::PatternEditor, K::Command, L"edit.copy" },
            { L"Ctrl+V", P::PatternEditor, K::Command, L"edit.paste" },
            { L"Ctrl+Shift+V", P::PatternEditor, K::PaneKey, L"clipboard.pasteAsNewPatternLane" },
            { L"Shift+F10", P::PatternEditor, K::Navigation, L"" },
            { L"Apps", P::PatternEditor, K::Navigation, L"" },

            { L"Left", P::KeyAndChords, K::PaneKey, L"" },
            { L"Right", P::KeyAndChords, K::PaneKey, L"" },
            { L"Shift+Left", P::KeyAndChords, K::PaneKey, L"" },
            { L"Shift+Right", P::KeyAndChords, K::PaneKey, L"" },
            { L"Esc", P::KeyAndChords, K::PaneKey, L"" },
            { L"Ctrl+A", P::KeyAndChords, K::PaneKey, L"edit.selectAll" },
            { L"Delete", P::KeyAndChords, K::Command, L"arrange.deleteSelection" },
            { L"Ctrl+C", P::KeyAndChords, K::Command, L"edit.copy" },
            { L"Ctrl+X", P::KeyAndChords, K::Command, L"edit.cut" },
            { L"Ctrl+V", P::KeyAndChords, K::Command, L"edit.paste" },

            { L"Ctrl+F", P::EventList, K::PaneKey, L"" },
            { L"Enter", P::EventList, K::PaneKey, L"eventlist.editEvent" },
            { L"F2", P::EventList, K::PaneKey, L"eventlist.editEvent" },
            { L"Ctrl+Enter", P::EventList, K::PaneKey, L"" },
            { L"Delete", P::EventList, K::PaneKey, L"eventlist.deleteEvents" },
            { L"Esc", P::EventList, K::Typing, L"" },
            { L"Tab", P::EventList, K::Typing, L"" },
            { L"Shift+Tab", P::EventList, K::Typing, L"" },
            { L"Up", P::EventList, K::Typing, L"" },
            { L"Down", P::EventList, K::Typing, L"" },

            { L"Left", P::StrumLane, K::PaneKey, L"" },
            { L"Right", P::StrumLane, K::PaneKey, L"" },
            { L"Home", P::StrumLane, K::PaneKey, L"" },
            { L"End", P::StrumLane, K::PaneKey, L"" },
            { L"Enter", P::StrumLane, K::PaneKey, L"" },
            { L"Space", P::StrumLane, K::PaneKey, L"" },
            { L"Delete", P::StrumLane, K::PaneKey, L"" },
            { L"Insert", P::StrumLane, K::PaneKey, L"" },
            { L"Backspace", P::StrumLane, K::PaneKey, L"" },
            { L"Page Up", P::StrumLane, K::PaneKey, L"" },
            { L"Page Down", P::StrumLane, K::PaneKey, L"" },
            { L"Shift+Page Up", P::StrumLane, K::PaneKey, L"" },
            { L"Shift+Page Down", P::StrumLane, K::PaneKey, L"" },
            { L"Shift+F10", P::StrumLane, K::Navigation, L"" },
            { L"Apps", P::StrumLane, K::Navigation, L"" },

            { L"Left", P::StrumCurve, K::PaneKey, L"" },
            { L"Right", P::StrumCurve, K::PaneKey, L"" },
            { L"Shift+Left", P::StrumCurve, K::PaneKey, L"" },
            { L"Shift+Right", P::StrumCurve, K::PaneKey, L"" },
            { L"Up", P::StrumCurve, K::PaneKey, L"" },
            { L"Down", P::StrumCurve, K::PaneKey, L"" },

            { L"Left", P::StrumNeck, K::PaneKey, L"" },
            { L"Right", P::StrumNeck, K::PaneKey, L"" },
            { L"Up", P::StrumNeck, K::PaneKey, L"" },
            { L"Down", P::StrumNeck, K::PaneKey, L"" },

            // Enter in the Edit as text box shares its entry with Enter on a step, in both lanes.
            { L"Left", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Right", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Home", P::BlockChordsLane, K::PaneKey, L"" },
            { L"End", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Enter", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Space", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Delete", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Insert", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Backspace", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Page Up", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Page Down", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Shift+Page Up", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Shift+Page Down", P::BlockChordsLane, K::PaneKey, L"" },
            { L"Shift+F10", P::BlockChordsLane, K::Navigation, L"" },
            { L"Apps", P::BlockChordsLane, K::Navigation, L"" },

            // Enter and Esc are for the Seed box and an L-system's rule boxes.
            { L"Up", P::Generators, K::Navigation, L"" },
            { L"Down", P::Generators, K::Navigation, L"" },
            { L"Left", P::Generators, K::Navigation, L"" },
            { L"Right", P::Generators, K::Navigation, L"" },
            { L"Enter", P::Generators, K::Typing, L"" },
            { L"Esc", P::Generators, K::Typing, L"" },
            { L"Shift+F10", P::Generators, K::PaneKey, L"" },
            { L"Apps", P::Generators, K::PaneKey, L"" },

            // A note box, its keyboard picker and its Find a drum box.
            { L"Up", P::NoteFields, K::Typing, L"" },
            { L"Down", P::NoteFields, K::Typing, L"" },
            { L"Page Up", P::NoteFields, K::Typing, L"" },
            { L"Page Down", P::NoteFields, K::Typing, L"" },
            { L"Enter", P::NoteFields, K::Typing, L"" },
            { L"Esc", P::NoteFields, K::Typing, L"" },
            { L"Left", P::NoteFields, K::Typing, L"" },
            { L"Right", P::NoteFields, K::Typing, L"" },
            { L"Space", P::NoteFields, K::Typing, L"" },

            { L"Up", P::MidiMixer, K::PaneKey, L"" },
            { L"Down", P::MidiMixer, K::PaneKey, L"" },
            { L"Left", P::MidiMixer, K::PaneKey, L"" },
            { L"Right", P::MidiMixer, K::PaneKey, L"" },

            { L"Enter", P::TrackSetup, K::Typing, L"" },
            { L"Esc", P::TrackSetup, K::Typing, L"" },
        };

        // The parts that keep keys of their own (KeyRouting.h), for PartKeepsKey. Text and Other
        // aren't here: in a box every key is typing, and Other keeps none.
        constexpr FocusedPart PartsWithKeys[]{
            FocusedPart::OwnKeys,
            FocusedPart::PageKeys,
            FocusedPart::Timeline,
            FocusedPart::Launcher,
            FocusedPart::ClipEditor,
            FocusedPart::PatternEditor,
            FocusedPart::StagePad,
            FocusedPart::TrackFlag,
        };

        constexpr std::wstring_view SetlistPreviousId{ L"stage.setlistPrevious" };
        constexpr std::wstring_view SetlistNextId{ L"stage.setlistNext" };
        constexpr std::wstring_view PaneMenuId{ L"window.paneMenu" };
        constexpr std::wstring_view GroupMenuId{ L"window.groupMenu" };

        // A chord as the key routing sees it, with all of its modifiers.
        midisequencer::KeyChord Routed(_In_ commandkit::KeyChord const& chord) noexcept
        {
            return midisequencer::KeyChord{ chord.key, (chord.modifiers & commandkit::Ctrl) != 0,
                (chord.modifiers & commandkit::Shift) != 0, (chord.modifiers & commandkit::Alt) != 0,
                (chord.modifiers & commandkit::Win) != 0 };
        }

        std::optional<commandkit::KeyChord> FirstChord(_In_ std::wstring_view keys)
        {
            auto const parsed = commandkit::ParseShortcut(keys);
            if (!parsed || parsed->chords.empty())
            {
                return std::nullopt;
            }
            return parsed->chords.front();
        }

        // The keys (Win32 virtual-key codes) that a text box, a rich text box or a combo box uses
        // itself with Alt held, so a menu command's saved shortcut never takes them from it
        // (RouteShellKey). Backspace undoes, and Shift+Alt+Backspace redoes. The number pad's
        // digits and plus start typing a character by its code, and the digits 0 to 9 and A to F
        // finish a hexadecimal one. X turns a code before the caret into its character. Up and
        // Down open and close a combo box's list.
        constexpr bool BoxUsesAltKey(_In_ uint16_t key) noexcept
        {
            return key == 0x08 ||
                (key >= 0x30 && key <= 0x39) ||
                (key >= 0x41 && key <= 0x46) ||
                key == 0x58 ||
                (key >= 0x60 && key <= 0x69) ||
                key == 0x6B ||
                key == 0x26 || key == 0x28;
        }

        // True when a key pressed in a box is a one-key shortcut of the pane menu or the group menu
        // and of nothing else (RouteShellKey). The cheap checks come first: this runs for every key
        // pressed with Alt in a box.
        bool OpensPaneMenuFromBox(
            _In_ commandkit::CommandRegistry const& registry,
            _In_ FocusState const& focus,
            _In_ commandkit::KeyChord chord)
        {
            if (focus.Part != FocusedPart::Text || (chord.modifiers & commandkit::Alt) == 0 ||
                (chord.modifiers & (commandkit::Ctrl | commandkit::Win)) != 0 || BoxUsesAltKey(chord.key))
            {
                return false;
            }
            if (registry.Capturing() || !registry.PendingText().empty())
            {
                return false;
            }
            // Without the box, the key must reach a shortcut. The Stage view and the Event list keep
            // the keys they use for themselves.
            if (RouteKey(FocusState{ focus.Area, FocusedPart::Other, false }, Routed(chord)) != KeyRoute::Shortcut)
            {
                return false;
            }

            bool opensMenu{ false };
            for (auto const command : registry.Commands())
            {
                if (!command) { continue; }
                bool const menu = command->scope.empty() && (command->id == PaneMenuId || command->id == GroupMenuId);
                for (auto const& shortcut : registry.Effective(command->id))
                {
                    if (shortcut.chords.empty() || shortcut.chords.front() != chord) { continue; }
                    // Any other command that starts with the key, in any scope, leaves it to the box.
                    if (!menu || shortcut.chords.size() != 1) { return false; }
                    opensMenu = true;
                }
            }
            return opensMenu;
        }

        std::wstring DefaultKeyText(_In_ CommandInfo const& command)
        {
            return command.DefaultKey.key == 0 ? std::wstring{} : commandkit::ToText(command.DefaultKey);
        }

        _Ret_maybenull_ CommandInfo const* FindIn(_In_ std::span<CommandInfo const> mapped, _In_ std::wstring_view id) noexcept
        {
            auto const found = std::find_if(mapped.begin(), mapped.end(), [id](CommandInfo const& command) { return command.Id == id; });
            return found == mapped.end() ? nullptr : &*found;
        }
    }

    std::span<DocumentedShortcut const> DocumentedShortcuts() noexcept
    {
        return Documented;
    }

    _Use_decl_annotations_
    wchar_t const* ShortcutPlaceResourceKey(ShortcutPlace place) noexcept
    {
        switch (place)
        {
        case ShortcutPlace::Window: return L"ShortcutPlaceWindow";
        case ShortcutPlace::TrackView: return L"ShortcutPlaceTrackView";
        case ShortcutPlace::TimelineBar: return L"ShortcutPlaceTimelineBar";
        case ShortcutPlace::ClipLauncher: return L"ShortcutPlaceClipLauncher";
        case ShortcutPlace::StageView: return L"ShortcutPlaceStageView";
        case ShortcutPlace::TrackFlag: return L"ShortcutPlaceTrackFlag";
        case ShortcutPlace::IntensityAndVariation: return L"ShortcutPlaceIntensityAndVariation";
        case ShortcutPlace::ClipEditor: return L"ShortcutPlaceClipEditor";
        case ShortcutPlace::PatternEditor: return L"ShortcutPlacePatternEditor";
        case ShortcutPlace::KeyAndChords: return L"ShortcutPlaceKeyAndChords";
        case ShortcutPlace::EventList: return L"ShortcutPlaceEventList";
        case ShortcutPlace::StrumLane: return L"ShortcutPlaceStrumLane";
        case ShortcutPlace::StrumCurve: return L"ShortcutPlaceStrumCurve";
        case ShortcutPlace::StrumNeck: return L"ShortcutPlaceStrumNeck";
        case ShortcutPlace::BlockChordsLane: return L"ShortcutPlaceBlockChordsLane";
        case ShortcutPlace::Generators: return L"ShortcutPlaceGenerators";
        case ShortcutPlace::NoteFields: return L"ShortcutPlaceNoteFields";
        case ShortcutPlace::MidiMixer: return L"ShortcutPlaceMidiMixer";
        case ShortcutPlace::TrackSetup: return L"ShortcutPlaceTrackSetup";
        }
        return L"";
    }

    _Use_decl_annotations_
    std::optional<FocusState> ShortcutPlaceFocus(ShortcutPlace place, ShortcutKind kind) noexcept
    {
        if (place == ShortcutPlace::EventList)
        {
            return FocusState{ FocusArea::EventList,
                kind == ShortcutKind::Typing ? FocusedPart::Text : FocusedPart::PageKeys, false };
        }

        auto const in = [](FocusedPart part) { return FocusState{ FocusArea::Main, part, false }; };

        if (kind == ShortcutKind::Typing)
        {
            return in(FocusedPart::Text);
        }

        switch (place)
        {
        case ShortcutPlace::Window: return in(FocusedPart::Other);
        case ShortcutPlace::TrackView: return in(FocusedPart::Timeline);
        case ShortcutPlace::KeyAndChords: return in(FocusedPart::Timeline);
        case ShortcutPlace::TimelineBar: return in(FocusedPart::PageKeys);
        case ShortcutPlace::IntensityAndVariation: return in(FocusedPart::PageKeys);
        case ShortcutPlace::ClipLauncher: return in(FocusedPart::Launcher);
        case ShortcutPlace::ClipEditor: return in(FocusedPart::ClipEditor);
        case ShortcutPlace::PatternEditor: return FocusState{ FocusArea::Main, FocusedPart::PatternEditor, true };
        case ShortcutPlace::StageView: return FocusState{ FocusArea::StagePane, FocusedPart::Other, false };
        case ShortcutPlace::TrackFlag: return in(FocusedPart::TrackFlag);
        case ShortcutPlace::StrumLane: return in(FocusedPart::OwnKeys);
        case ShortcutPlace::StrumCurve: return in(FocusedPart::OwnKeys);
        case ShortcutPlace::StrumNeck: return in(FocusedPart::OwnKeys);
        case ShortcutPlace::BlockChordsLane: return in(FocusedPart::OwnKeys);
        case ShortcutPlace::Generators: return in(FocusedPart::Other);
        case ShortcutPlace::MidiMixer: return in(FocusedPart::PageKeys);
        case ShortcutPlace::NoteFields: return in(FocusedPart::Text);
        case ShortcutPlace::TrackSetup: return in(FocusedPart::Text);
        case ShortcutPlace::EventList: break;
        }
        return std::nullopt;
    }

    _Use_decl_annotations_
    std::vector<ShortcutParityFinding> CheckShortcutParity(std::span<CommandInfo const> mapped)
    {
        std::vector<ShortcutParityFinding> findings{};
        std::vector<std::wstring_view> seen{};

        for (auto const& entry : Documented)
        {
            // The docking library's keys aren't Sequencer's to map; a unit test checks them.
            if (entry.Kind == ShortcutKind::Docking || entry.CommandId.empty() ||
                std::find(seen.begin(), seen.end(), entry.CommandId) != seen.end())
            {
                continue;
            }
            seen.push_back(entry.CommandId);

            bool windowShortcut{ false };
            for (auto const& other : Documented)
            {
                if (other.CommandId == entry.CommandId && other.Kind == ShortcutKind::Command)
                {
                    windowShortcut = true;
                    break;
                }
            }

            ShortcutParityFinding finding{};
            finding.CommandId = entry.CommandId;
            finding.Documented = entry.Keys;

            auto const command = FindIn(mapped, entry.CommandId);
            if (!command)
            {
                if (windowShortcut)
                {
                    finding.Kind = ShortcutParity::Pending;
                    findings.push_back(std::move(finding));
                }
                continue;
            }

            finding.Registered = DefaultKeyText(*command);
            if (finding.Registered.empty())
            {
                if (windowShortcut)
                {
                    finding.Kind = ShortcutParity::MissingDefault;
                    findings.push_back(std::move(finding));
                }
                continue;
            }

            finding.Kind = ShortcutParity::DifferentKey;
            for (auto const& other : Documented)
            {
                if (other.CommandId == entry.CommandId && other.Keys == finding.Registered)
                {
                    finding.Kind = ShortcutParity::Matches;
                    break;
                }
            }
            findings.push_back(std::move(finding));
        }

        for (auto const& command : mapped)
        {
            if (command.DefaultKey.key == 0 || std::find(seen.begin(), seen.end(), command.Id) != seen.end())
            {
                continue;
            }

            ShortcutParityFinding finding{};
            finding.Kind = ShortcutParity::NotDocumented;
            finding.CommandId = command.Id;
            finding.Registered = DefaultKeyText(command);
            findings.push_back(std::move(finding));
        }

        for (auto const& command : mapped)
        {
            if (command.AlternateDefaultKey.key == 0) { continue; }
            ShortcutParityFinding finding{};
            finding.CommandId = command.Id;
            finding.Registered = commandkit::ToText(command.AlternateDefaultKey);
            finding.Kind = ShortcutParity::NotDocumented;
            for (auto const& entry : Documented)
            {
                if (entry.Kind == ShortcutKind::Command && entry.CommandId == command.Id &&
                    entry.Keys == finding.Registered)
                {
                    finding.Documented = entry.Keys;
                    finding.Kind = ShortcutParity::Matches;
                    break;
                }
            }
            findings.push_back(std::move(finding));
        }
        return findings;
    }

    std::vector<ShortcutParityFinding> CheckShortcutParity()
    {
        return CheckShortcutParity(MappedCommands());
    }

    _Use_decl_annotations_
    wchar_t const* ShortcutNoteResourceKey(ShortcutNoteKind kind) noexcept
    {
        switch (kind)
        {
        case ShortcutNoteKind::Footswitch: return L"ShortcutNoteFootswitch";
        case ShortcutNoteKind::LeftOutInStageView: return L"ShortcutNoteLeftOutInStageView";
        case ShortcutNoteKind::PartKeepsKey: return L"ShortcutNotePartKeepsKey";
        case ShortcutNoteKind::TakesDocumentedKey: return L"ShortcutNoteTakesDocumentedKey";
        }
        return L"";
    }

    _Use_decl_annotations_
    wchar_t const* FocusedPartResourceKey(FocusedPart part) noexcept
    {
        switch (part)
        {
        case FocusedPart::OwnKeys: return L"ShortcutPartOwnKeys";
        case FocusedPart::PageKeys: return L"ShortcutPartPageKeys";
        case FocusedPart::Timeline: return L"ShortcutPartTimeline";
        case FocusedPart::Launcher: return L"ShortcutPartLauncher";
        case FocusedPart::ClipEditor: return L"ShortcutPartClipEditor";
        case FocusedPart::PatternEditor: return L"ShortcutPartPatternEditor";
        case FocusedPart::StagePad: return L"ShortcutPartStagePad";
        case FocusedPart::TrackFlag: return L"ShortcutPartTrackFlag";
        case FocusedPart::Other:
        case FocusedPart::Text:
            break;
        }
        return L"";
    }

    _Use_decl_annotations_
    std::vector<ShortcutNote> ShortcutNotes(commandkit::CommandRegistry const& registry, std::wstring_view commandId, commandkit::Shortcut const& shortcut)
    {
        std::vector<ShortcutNote> notes{};
        if (shortcut.chords.empty() || shortcut.chords.front().key == 0)
        {
            return notes;
        }

        auto const& first = shortcut.chords.front();
        auto const routed = Routed(first);

        // Rule 1 comes before everything, so nothing else applies.
        if (RouteKey(FocusState{}, routed) == KeyRoute::SetlistStep)
        {
            auto const own = routed.Key == RoutedKeys::F7 ? SetlistPreviousId : SetlistNextId;
            if (commandId != own)
            {
                ShortcutNote note{};
                note.Kind = ShortcutNoteKind::Footswitch;
                notes.push_back(std::move(note));
            }
            return notes;
        }

        if (RouteKey(FocusState{ FocusArea::StagePane, FocusedPart::Other, false }, routed) == KeyRoute::StageLeavesOut)
        {
            ShortcutNote note{};
            note.Kind = ShortcutNoteKind::LeftOutInStageView;
            notes.push_back(std::move(note));
        }

        for (auto const part : PartsWithKeys)
        {
            if (RouteKey(FocusState{ FocusArea::Main, part, true }, routed) == KeyRoute::FocusedPart)
            {
                ShortcutNote note{};
                note.Kind = ShortcutNoteKind::PartKeepsKey;
                note.Part = part;
                notes.push_back(std::move(note));
            }
        }

        for (auto const& entry : Documented)
        {
            if (entry.Kind == ShortcutKind::Footswitch || entry.Kind == ShortcutKind::Typing)
            {
                continue;
            }
            if (!entry.CommandId.empty() && entry.CommandId == commandId)
            {
                continue;
            }
            if ((entry.Kind == ShortcutKind::Command || entry.Kind == ShortcutKind::Docking) &&
                !entry.CommandId.empty() && registry.Find(std::wstring{ entry.CommandId }))
            {
                continue;
            }

            auto const focus = ShortcutPlaceFocus(entry.Place, entry.Kind);
            if (!focus)
            {
                continue;
            }

            auto const documented = FirstChord(entry.Keys);
            if (!documented || *documented != first || RouteKey(*focus, routed) != KeyRoute::Shortcut)
            {
                continue;
            }

            ShortcutNote note{};
            note.Kind = ShortcutNoteKind::TakesDocumentedKey;
            note.Place = entry.Place;
            note.Keys = entry.Keys;
            note.OtherCommandId = entry.CommandId;
            notes.push_back(std::move(note));
        }

        return notes;
    }

    _Use_decl_annotations_
    std::vector<SequencerConflict> FindSequencerConflicts(commandkit::CommandRegistry const& registry)
    {
        std::vector<SequencerConflict> conflicts{};
        for (auto const command : registry.Commands())
        {
            if (!command)
            {
                continue;
            }

            for (auto const& shortcut : registry.Effective(command->id))
            {
                for (auto& note : ShortcutNotes(registry, command->id, shortcut))
                {
                    if (IsShortcutConflict(note.Kind))
                    {
                        conflicts.push_back({ command->id, shortcut, std::move(note) });
                    }
                }
            }
        }
        return conflicts;
    }

    _Use_decl_annotations_
    bool CanChangeSequencerShortcut(std::wstring_view commandId) noexcept
    {
        return std::none_of(std::begin(Documented), std::end(Documented), [commandId](DocumentedShortcut const& entry)
            {
                return entry.Kind == ShortcutKind::Footswitch && entry.CommandId == commandId;
            });
    }

    _Use_decl_annotations_
    std::optional<ShortcutNote> ShortcutRefusalNote(commandkit::CommandRegistry const& registry, std::wstring_view commandId, commandkit::Shortcut const& shortcut)
    {
        for (auto& note : ShortcutNotes(registry, commandId, shortcut))
        {
            if (IsShortcutConflict(note.Kind))
            {
                return std::move(note);
            }
        }
        return std::nullopt;
    }

    _Use_decl_annotations_
    StatusBarKeyUse StatusBarKey(commandkit::CommandRegistry const& registry, std::optional<commandkit::KeyChord> const& first, commandkit::KeyChord chord)
    {
        if (registry.Capturing()) { return StatusBarKeyUse::Registry; }
        bool const waiting = !registry.PendingText().empty();
        std::wstring const* docking{ nullptr };
        bool several{ false };
        for (auto const command : registry.Commands())
        {
            if (!command) { continue; }
            auto const mapped = FindCommand(command->id);
            if (mapped && mapped->Operation != ApplicationCommand::None) { continue; }
            auto const shortcuts = registry.Effective(command->id);
            bool const finishes = std::any_of(shortcuts.begin(), shortcuts.end(), [&](commandkit::Shortcut const& shortcut)
            {
                auto const& keys = shortcut.chords;
                return waiting ? keys.size() == 2 && keys[1] == chord && (!first || keys[0] == *first) :
                    keys.size() == 1 && keys[0] == chord;
            });
            if (!finishes) { continue; }
            several = several || docking;
            docking = &command->id;
        }
        if (!docking) { return StatusBarKeyUse::Registry; }
        if (several || (waiting && !first)) { return StatusBarKeyUse::Blocked; }
        constexpr std::pair<std::wstring_view, StatusBarKeyUse> focusCommands[]{
            { L"window.nextGroup", StatusBarKeyUse::FirstStop },
            { L"window.previousGroup", StatusBarKeyUse::LastStop },
            { L"window.switcher", StatusBarKeyUse::Switcher },
            { L"window.switcherBack", StatusBarKeyUse::SwitcherBack },
        };
        for (auto const& [id, use] : focusCommands)
        {
            if (*docking == id) { return use; }
        }
        return StatusBarKeyUse::Blocked;
    }

    _Use_decl_annotations_
    KeyRoute RouteShellKey(commandkit::CommandRegistry const& registry, FocusState const& focus, commandkit::KeyChord chord)
    {
        auto const route = RouteKey(focus, Routed(chord));
        return route == KeyRoute::FocusedPart && OpensPaneMenuFromBox(registry, focus, chord) ? KeyRoute::Shortcut : route;
    }

    _Use_decl_annotations_
    std::vector<ShortcutOverrideFinding> NormalizeShortcutOverrides(commandkit::CommandRegistry& registry)
    {
        std::set<std::wstring> userOverrides{};
        std::vector<std::pair<std::wstring, std::wstring>> userCommands{};
        for (auto const command : registry.Commands())
        {
            if (registry.IsOverridden(command->id))
            {
                userOverrides.insert(command->id);
                userCommands.emplace_back(command->id, command->scope);
            }
        }

        std::vector<ShortcutOverrideFinding> findings{};
        for (auto const& [id, scope] : userCommands)
        {
            for (auto const& shortcut : registry.Effective(id))
            {
                std::set<std::wstring> checked{};
                for (auto const& conflict : registry.ConflictsFor(shortcut, scope, id))
                {
                    if (conflict.kind != commandkit::Conflict::Kind::App ||
                        !checked.insert(conflict.otherCommandId).second) { continue; }

                    auto keys = registry.Effective(conflict.otherCommandId);
                    bool removed{ false };
                    std::erase_if(keys, [&](commandkit::Shortcut const& other)
                    {
                        if (other == shortcut)
                        {
                            auto const user = userOverrides.contains(conflict.otherCommandId);
                            findings.push_back({ user ? ShortcutOverrideFindingKind::UserConflict :
                                ShortcutOverrideFindingKind::DefaultRemoved, id, conflict.otherCommandId, shortcut, other });
                            removed = removed || !user;
                            return !user;
                        }
                        if (!other.chords.empty() && other.chords.size() != shortcut.chords.size() &&
                            other.chords.front() == shortcut.chords.front())
                        {
                            findings.push_back({ ShortcutOverrideFindingKind::PrefixConflict,
                                id, conflict.otherCommandId, shortcut, other });
                        }
                        return false;
                    });
                    if (removed) { registry.SetOverride(conflict.otherCommandId, std::move(keys)); }
                }
            }
        }
        return findings;
    }

    _Use_decl_annotations_
    std::filesystem::path ShortcutsFileIn(std::filesystem::path const& localAppData)
    {
        return localAppData / ShortcutsFolder / ShortcutsFileName;
    }

    _Use_decl_annotations_
    wchar_t const* ShortcutFileProblemResourceKey(ShortcutFileProblem problem) noexcept
    {
        switch (problem)
        {
        case ShortcutFileProblem::Unreadable: return L"ShortcutFileUnreadable";
        case ShortcutFileProblem::CopyFailed: return L"ShortcutFileCopyFailed";
        case ShortcutFileProblem::WriteFailed: return L"ShortcutFileWriteFailed";
        case ShortcutFileProblem::None:
            break;
        }
        return L"";
    }

    _Use_decl_annotations_
    SequencerShortcutStore::SequencerShortcutStore(commandkit::CommandRegistry& registry, std::filesystem::path file) :
        m_registry(registry),
        m_file(std::move(file))
    {
    }

    _Use_decl_annotations_
    void SequencerShortcutStore::SetProblem(ShortcutFileProblem problem, std::wstring detail, std::error_code error) noexcept
    {
        m_problem = problem;
        m_detail = std::move(detail);
        m_error = error;
    }

    std::filesystem::path SequencerShortcutStore::UnreadableCopy() const
    {
        auto name = m_file.stem().wstring();
        name += L" (unreadable)";
        name += m_file.extension().wstring();
        return m_file.parent_path() / name;
    }

    bool SequencerShortcutStore::Load() noexcept
    {
        try
        {
            m_overrideFindings.clear();
            std::wstring error{};
            if (m_registry.LoadOverridesFile(m_file, &error))
            {
                m_overrideFindings = NormalizeShortcutOverrides(m_registry);
                m_unreadable = false;
                SetProblem(ShortcutFileProblem::None, {}, {});
                return true;
            }

            // The registry kept the shortcuts it had.
            m_unreadable = true;
            SetProblem(ShortcutFileProblem::Unreadable, std::move(error), {});
            return false;
        }
        catch (...)
        {
            // Treated as unreadable, so the next save keeps a copy rather than lose the file.
            m_unreadable = true;
            SetProblem(ShortcutFileProblem::Unreadable, {}, {});
            return false;
        }
    }

    bool SequencerShortcutStore::Save() noexcept
    {
        try
        {
            if (m_unreadable)
            {
                std::error_code error{};
                auto const there = std::filesystem::exists(m_file, error);
                if (!error && there)
                {
                    std::filesystem::copy_file(m_file, UnreadableCopy(), std::filesystem::copy_options::overwrite_existing, error);
                }
                if (error)
                {
                    SetProblem(ShortcutFileProblem::CopyFailed, {}, error);
                    return false;
                }
                m_unreadable = false;
            }

            std::wstring detail{};
            if (!m_registry.SaveOverridesFile(m_file, &detail))
            {
                SetProblem(ShortcutFileProblem::WriteFailed, std::move(detail), {});
                return false;
            }

            SetProblem(ShortcutFileProblem::None, {}, {});
            return true;
        }
        catch (...)
        {
            SetProblem(m_unreadable ? ShortcutFileProblem::CopyFailed : ShortcutFileProblem::WriteFailed, {}, {});
            return false;
        }
    }

    _Use_decl_annotations_
    bool SequencerShortcutStore::Reset(std::wstring const& commandId) noexcept
    {
        try
        {
            m_registry.ClearOverride(commandId);
        }
        catch (...)
        {
            SetProblem(ShortcutFileProblem::WriteFailed, {}, {});
            return false;
        }
        return Save();
    }

    bool SequencerShortcutStore::ResetAll() noexcept
    {
        try
        {
            m_registry.ClearAllOverrides();
        }
        catch (...)
        {
            SetProblem(ShortcutFileProblem::WriteFailed, {}, {});
            return false;
        }
        return Save();
    }

    namespace
    {
        constexpr wchar_t KeyboardAreaTitleKey[]{ L"SettingsAreaKeyboard" };
        constexpr wchar_t KeyboardAreaGlyph[]{ L"\uE765" };
        constexpr wchar_t ShortcutsTabTitleKey[]{ L"SettingsTabShortcuts" };
    }

    _Use_decl_annotations_
    bool AddSequencerShortcutsTab(settingskit::Catalog& catalog, std::function<std::wstring(std::wstring_view)> const& localize)
    {
        if (!localize || catalog.FindTab(settingsids::ShortcutsTab))
        {
            return false;
        }

        std::optional<settingskit::Area> area{};
        if (!catalog.FindArea(settingsids::KeyboardArea))
        {
            auto title = localize(KeyboardAreaTitleKey);
            if (title.empty())
            {
                return false;
            }
            area = settingskit::Area{ settingsids::KeyboardArea, std::move(title), L"", KeyboardAreaGlyph };
        }

        settingskit::Tab tab{};
        tab.id = settingsids::ShortcutsTab;
        tab.area = settingsids::KeyboardArea;
        tab.title = localize(ShortcutsTabTitleKey);
        tab.custom = settingsids::ShortcutsPage;
        if (tab.title.empty())
        {
            return false;
        }

        if (area && !catalog.AddArea(std::move(*area)))
        {
            return false;
        }
        return catalog.AddTab(std::move(tab));
    }
}
