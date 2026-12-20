# Sequencer feature ledger: summary

This file is made by `New-FeatureLedger.ps1`. Do not edit it by hand.

## Rows by family and kind

| Family | Title | Total | xaml-handler | key | code-menu | resw-menu | resw-undo | setting | remote | generator | hand |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| F01 | Documents | 21 | 2 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 15 |
| F02 | Imports | 8 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 6 |
| F03 | Exports | 6 | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 0 | 5 |
| F04 | Track organization | 39 | 16 | 1 | 10 | 1 | 10 | 0 | 0 | 0 | 1 |
| F05 | Arrangement | 96 | 8 | 15 | 27 | 6 | 28 | 0 | 0 | 0 | 12 |
| F06 | Timeline navigation and transport | 41 | 13 | 7 | 4 | 0 | 0 | 11 | 0 | 0 | 6 |
| F07 | Piano roll | 41 | 11 | 13 | 0 | 0 | 0 | 10 | 0 | 0 | 7 |
| F08 | Note tools | 86 | 9 | 0 | 51 | 0 | 26 | 0 | 0 | 0 | 0 |
| F09 | Pattern editor | 92 | 12 | 13 | 31 | 2 | 32 | 0 | 0 | 0 | 2 |
| F10 | Generators | 44 | 8 | 0 | 5 | 2 | 3 | 0 | 0 | 13 | 13 |
| F11 | Harmony | 51 | 3 | 0 | 18 | 1 | 19 | 5 | 0 | 0 | 5 |
| F12 | Tempo, meter and automation | 56 | 6 | 2 | 19 | 5 | 14 | 7 | 0 | 0 | 3 |
| F13 | Recording and capture | 8 | 2 | 1 | 2 | 0 | 3 | 0 | 0 | 0 | 0 |
| F14 | Keep played notes in key or chord | 2 | 1 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 |
| F15 | MIDI Mixer | 6 | 2 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 4 |
| F16 | Devices and sounds | 5 | 3 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 1 |
| F17 | Studio setup | 10 | 1 | 0 | 0 | 0 | 0 | 5 | 0 | 0 | 4 |
| F18 | Clock and sync | 6 | 0 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 2 |
| F19 | Remote control | 30 | 0 | 0 | 0 | 0 | 0 | 1 | 26 | 0 | 3 |
| F20 | Live performance | 62 | 10 | 0 | 17 | 7 | 21 | 2 | 0 | 0 | 5 |
| F21 | Stage view and setlists | 21 | 4 | 7 | 5 | 0 | 0 | 0 | 0 | 0 | 5 |
| F22 | Performance recording | 10 | 4 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 4 |
| F23 | Lyrics | 11 | 0 | 0 | 5 | 0 | 2 | 0 | 0 | 0 | 4 |
| F24 | Event list | 5 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 3 |
| F25 | Clipboard | 36 | 1 | 3 | 8 | 3 | 9 | 0 | 0 | 0 | 12 |
| F26 | Provenance | 3 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 2 |
| F27 | Application behavior | 102 | 5 | 4 | 7 | 0 | 18 | 12 | 0 | 0 | 56 |
| Total | | 898 | 121 | 66 | 210 | 27 | 192 | 63 | 26 | 13 | 180 |

## Rows by owner

| Owner | Role | Rows |
| --- | --- | ---: |
| B | Shell and integration | 104 |
| C | Application and commands | 365 |
| D | Settings and shortcuts | 74 |
| E | Clip editors | 273 |
| F | Mixer, Event list and Stage view | 82 |

## Evidence status

| Status | Rows |
| --- | ---: |
| not yet checked | 893 |
| checked in old UI | 0 |
| checked in new UI | 5 |
| not applicable | 0 |

## Command IDs

Where each row's command ID comes from. `auto` and `curated` IDs are candidates. A `mapped` ID is in `MappedCommandList` in `AppCommand.cpp`, and every way of starting it calls the one operation named below. That was checked against the source only. Whether the behavior still works is the evidence status above.

| Source | Rows |
| --- | ---: |
| auto | 652 |
| curated | 98 |
| mapped | 148 |

| Mapped ID | Operation | Rows |
| --- | --- | ---: |
| `edit.undo` | MainWindow::Undo, which takes back the last entry in the edit journal (EditJournal::Undo) | 2 |
| `edit.redo` | MainWindow::Redo, which puts back the last entry taken back (EditJournal::Redo) | 3 |
| `file.new` | MainWindow::NewDocument, which replaces the song through MainWindow::SwitchSong | 2 |
| `file.open` | MainWindow::OpenFileAsync, which replaces the song through MainWindow::SwitchSong | 2 |
| `file.openRecent` | MainWindow::ShowRecentSequences, then MainWindow::OpenRecentSequence and MainWindow::OpenFileAsync | 2 |
| `file.openSample` | MainWindow::OpenSample, which replaces the song through MainWindow::SwitchSong | 1 |
| `file.save` | MainWindow::SaveAsync(false), which completes after the captured song is written | 3 |
| `file.saveAs` | MainWindow::SaveAsync(true), which chooses a path and completes after the captured song is written | 2 |
| `transport.playStop` | MainWindow::Play or MainWindow::Stop, selected from the requested state or the current playback state | 4 |
| `transport.stop` | MainWindow::Stop, which stops playback and completes any active take | 3 |
| `record.record` | MainWindow::StartRecording or MainWindow::StopRecording, selected from the requested state or the current recording state | 4 |
| `record.capture` | MainWindow::CapturePlayed, which adds the heard messages as clips in one undo step | 2 |
| `file.importStandardMidiFile` | MainWindow::RunFileCommand selects a path, then ImportStandardMidiFileAsync appends through the existing importer | 1 |
| `file.importClipFile` | MainWindow::RunFileCommand selects a path, then ImportClipFileAsync uses the existing MIDI 2.0 clip reader | 1 |
| `file.importDawProject` | MainWindow::RunFileCommand selects a path, then ImportDawProjectAsync uses the existing project importer | 1 |
| `file.importMusicXml` | MainWindow::RunFileCommand selects a path, then ImportMusicXmlAsync uses the existing score importer | 1 |
| `file.importCapture` | MainWindow::RunFileCommand selects a path, then ImportCaptureAsync uses the existing capture importer | 1 |
| `file.importPaste` | MainWindow::PasteMessagesAsync uses the captured track and position through its clipboard read and layout dialog | 1 |
| `file.exportStandardMidiFile` | MainWindow::ExportStandardMidiFile uses seq::ExportStandardMidiFile and reports the file write result | 1 |
| `file.exportClipFiles` | MainWindow::ExportClipFiles uses seq::ExportTrackToClipFile for each playing track and reports any failed writes | 1 |
| `file.exportDawProject` | MainWindow::ExportDawProject uses the existing project writer and reports its result | 1 |
| `file.exportMusicXml` | MainWindow::ExportMusicXmlAsync refuses a stale song, writes a snapshot with seq::ExportMusicXml on a background thread, and lists anything the score left out | 1 |
| `file.exportLyrics` | MainWindow::ExportLyrics uses seq::WriteLrc and reports the file write result | 1 |
| `file.closeWindow` | RequestWindowClose uses the provider may-close policy; CheckSongClose rechecks drafts and any posted Save/Discard approval; completion comes from the actual outcome | 2 |
| `edit.cut` | MainWindow::RunEditCommand selects CopySelectedNotesAsync, CopySelectedChordsAsync or CopySelectedClips with cut=true; FinishClipboardCommand requires publication and a current target before removal; native text uses the shell lease | 2 |
| `edit.copy` | MainWindow::RunEditCommand selects CopySelectedNotesAsync, CopySelectedChordsAsync, CopyPatternLaneSteps or CopySelectedClips; failed publication reports a localized error; native text uses the shell lease | 4 |
| `edit.paste` | MainWindow::RunEditCommand preserves the pattern, chord, internal clip, note and Hooktheory paste routes; native text uses the shell lease | 1 |
| `clipboard.pasteClipFile` | PasteNotesAsync or PasteChordsAsync with PasteFormat::ClipFile uses only the MIDI 2.0 clip reader | 1 |
| `clipboard.pasteStandardMidiFile` | MainWindow::PasteNotesAsync with PasteFormat::StandardMidiFile uses only the Standard MIDI reader | 1 |
| `clipboard.pasteMessages` | MainWindow::PasteNotesAsync with PasteFormat::Messages uses the existing note-text reader and PasteMessagesAsync fallback | 1 |
| `clipboard.pasteHooktheory` | MainWindow::PasteNotesAsync with PasteFormat::Hooktheory calls PasteHooktheoryText without another format fallback | 1 |
| `clipboard.pasteChords` | MainWindow::PasteChordsAsync with PasteFormat::Chords reads chord clip data or chord names, not Hooktheory data | 2 |
| `clipboard.pastePatternSteps` | MainWindow::PastePatternLaneSteps uses the captured lane and internal copy through EditPattern and seq::PasteLaneSteps | 2 |
| `clipboard.pasteAsNewPatternLane` | MainWindow::RunEditCommand uses PastePatternLaneSteps with the captured pattern: add a drum lane if there is room, or preserve the melodic single-lane paste fallback | 3 |
| `edit.duplicate` | MainWindow::DuplicateSelectedClips resolves the captured placement IDs and uses seq::DuplicateClips | 2 |
| `edit.delete` | MainWindow::RunEditCommand uses ApplyRollEdit, EditPattern, DeleteSelectedChords or DeleteSelectedClips for the captured supported target; native text uses the shell lease | 1 |
| `edit.selectAll` | MainWindow::RunEditCommand uses the open roll, SelectAllChords or SelectAllClips for the captured target; native text uses the shell lease | 2 |
| `harmony.keyAndChords` | MainWindow::ShowHarmonyRow shows or creates the Key and chords row, and MainWindow::HideHarmonyRow hides it without removing its keys and chords, in one undo step; On picks a side, otherwise it toggles | 3 |
| `remote.remoteControl` | ApplicationCommandShell::Run(ShowRemoteControl) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the remote.control Settings tab (SettingsTabForCommand); the wire map stays unchanged | 2 |
| `record.recordPerformance` | MainWindow::SetRecordPerformance applies the requested state using the existing performance recorder | 2 |
| `provenance.sequenceInfo` | MainWindow::ShowSequenceInfo(root, context, complete) checks the captured version before display, then the host and same song; Save keeps background edits as its undo before-state and reports Commit failure without a second UI message | 3 |
| `clock.clock` | ApplicationCommandShell::Run(ShowClock) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the midi.clock Settings tab (SettingsTabForCommand) | 1 |
| `studio.setup` | ApplicationCommandShell::Run(ShowStudioSetup) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the midi.studioSetup Settings tab (SettingsTabForCommand) without requiring a song | 2 |
| `app.onlineHelp` | ApplicationCommandShell::Run(OnlineHelp) opens the existing public Sequencer tool guide | 3 |
| `app.about` | ApplicationCommandShell::Run(About) opens application information, separate from sequence information | 3 |
| `settings.set` | RunSettingsCommand coerces the catalog value, calls ApplySequencerSetting and notifies the Settings store only on Done | 1 |
| `settings.reset` | RunSettingsCommand applies catalog defaults through ApplySequencerSetting; tab reset skips the shared middle C default and stops on a refused step | 1 |
| `settings.alwaysOnTop` | RunSettingsCommand(SetAlwaysOnTop) calls AppearanceSettingsAdapter::Change without a journal entry; the active shell applies the main pin through DockManager::SetPinned | 1 |
| `app.alwaysOnTop` | Alias of settings.alwaysOnTop through RunSettingsCommand(SetAlwaysOnTop) | 1 |
| `harmony.romanNumerals` | RunSettingsCommand(SetRomanNumerals) calls AppearanceSettingsAdapter::Change with settings.showRomanNumerals, creating a Settings entry rather than a song edit | 1 |
| `settings.open` | ApplicationCommandShell::Run(ShowSettings) opens or focuses the nonmodal Settings window | 2 |
| `transport.goToStart` | MainWindow::SetPosition(0) moves without scrolling; the Go-to-start button scrolls after success | 3 |
| `transport.goToSongEnd` | MainWindow::GoToSongEnd uses the existing song-end calculation and GoToTick visibility rule | 2 |
| `transport.stepBarBack` | MainWindow::StepBar(false) uses the current meter and previous bar calculation | 2 |
| `transport.stepBarForward` | MainWindow::StepBar(true) uses the current meter and next bar calculation | 2 |
| `transport.speedSlower` | MainWindow::StepPlaybackSpeed(-1) sets the live tempo scale one 5% step lower from the next beat; not saved, no undo step, unavailable while following another clock | 1 |
| `transport.speedFaster` | MainWindow::StepPlaybackSpeed(1) sets the live tempo scale one 5% step higher from the next beat; not saved, no undo step, unavailable while following another clock | 1 |
| `transport.speedNormal` | MainWindow::SetPlaybackSpeed(TempoScale::Normal) returns the live tempo scale to normal from the next beat; not saved, no undo step, unavailable while following another clock | 1 |
| `tempo.loop` | MainWindow::SetLoop applies the requested or toggled state through ApplyEngineSettings and refreshes the arrangement without song history | 2 |
| `tempo.tapTempo` | MainWindow::TapTempoNow reports timer acceptance; the existing FinishTapTempo commits the completed tempo change | 2 |
| `transport.positionDisplay` | MainWindow::ShowPositionEntry(root, context, complete) validates the captured host and song, parses the current meter and reports the actual dialog outcome | 2 |
| `track.addTrack` | MainWindow::AddTrack(false, context) uses the captured primary arrangement track for destination and insertion through the existing EditTracks operation | 3 |
| `arrange.deleteSelection` | MainWindow::RunEditCommand preserves captured tempo/automation, harmony, meter, notes and placement priority, with document/version checks before the existing deletion helpers | 1 |
| `eventlist.eventList` | MainWindow::OpenShellPane(pane.eventList) opens or focuses the retained Event list through the guarded shell transition | 3 |
| `harmony.chords` | MainWindow::OpenChordsPane calls OpenHarmonyPane(Chords): OpenShellPane(pane.chords), or OpenShellPanesTogether(pane.chords, pane.key) when neither is open; the row's selection and the song do not change | 1 |
| `harmony.key` | MainWindow::OpenKeyPane calls OpenHarmonyPane(Key): OpenShellPane(pane.key), or OpenShellPanesTogether(pane.chords, pane.key) when neither is open; the row's selection and the song do not change | 1 |
| `stage.stageView` | MainWindow::RunStageF11 uses the captured originating focus to open or focus Stage, or toggle its full-screen presentation | 3 |
| `layout.load` | MainWindow::RunShellLayoutCommand resolves Name through LayoutStore and calls ApplyShellLayout; the command keeps the captured host and exact transition result | 1 |
| `layout.reset` | MainWindow::RunShellLayoutCommand applies the startup default through ApplyShellLayout without replacing a failed last-layout read | 1 |
| `stage.editSetlist` | MainWindow::ShowSetlist(root, context, complete) captures the shell target and document, runs the existing ShowSetlistDialog and reports its actual outcome | 3 |
| `lyrics.editLyrics` | MainWindow::ShowLyricsEditor(root, context, complete) checks the captured document before and after the dialog, then applies through the existing ApplyLyrics | 6 |
| `perform.performanceSettings` | ApplicationCommandShell::Run(ShowPerformanceSettings) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the files.performanceRecording Settings tab (SettingsTabForCommand) without requiring a song | 2 |
| `studio.setTransposeSource` | MainWindow::ShowSetTransposeSource(root, context, false, complete), the existing dialog that the MIDI Mixer transpose menu also calls | 4 |
| `harmony.askAssistant` | MainWindow::ShowSongAssistant(root, context, complete) checks the captured host and song before and after the dialog, then applies through ApplySongPlan; refused with AssistantOffMessageKey while the AI assistant setting is off | 2 |
| `arrange.launcher` | MainWindow::SetLauncherVisible sets this window's Launcher toolbar button, scene header and columns and the ShowLauncher app setting; On picks a side, otherwise it toggles; refused during a drag | 2 |
| `app.commandPalette` | MainWindow::ShowCommandPalette keeps the context it was opened in, lists mapped commands through FindCommands with AppCommandBindings::Enablement in that context, and runs the choice with InvokeApplicationCommandInContext after the flyout closes; Ctrl+Shift+P by default | 1 |
| `script.run` | MainWindow::ShowScriptEditor opens or focuses pane.script; its Run action uses a bounded CommandScript and the existing typed request policy in the captured document | 1 |
| `script.stop` | MainWindow::RunApplicationCommand calls CommandScript::Cancel; completed edits remain, and a busy command may finish | 1 |
| `automation.drawLine` | MainWindow::RunLaneShapeCommand(false) finds the selected automation lane, then ShowLaneShapeDialog checks the captured song before and after the dialog and writes the points with seq::ApplyLaneLine in one undo step | 1 |
| `automation.fillWithShape` | MainWindow::RunLaneShapeCommand(true) finds the selected automation lane, then ShowLaneShapeDialog checks the captured song before and after the dialog and writes the points with seq::ApplyLaneFill in one undo step | 1 |

## Generators

13 kinds found in the source: Euclidean rhythm, Chance melody, Arpeggiator, Life, Life drums, Learn, Words, Evolve, Infinity series, L-system, Change ringing, Strum, Block chords.

## Things the script could not place

- The hand-written row menu:about-notices names the source file ThirdPartyNotices.cpp, which does not exist.
- The file MainWindowLivePreview.cpp has no owner in ledger-map.psd1.

## Resource keys not found by the scanner

The scanner didn't find 500 of 4403 keys in Resources.resw in any source file or x:Uid. That doesn't mean they're unused: code can build a key name at run time and look it up. Don't remove them because of this list. They're listed so they aren't lost, and they aren't part of the ledger.

`AppearanceScreenColor`, `AppearanceScreenColorFailed`, `AppearanceScreenColorHelp`, `BlockRhythmBarHelp`, `BlockRhythmBeatHelp`, `BlockRhythmChordChangeHelp`, `BlockRhythmPatternHelp`, `BlockRhythmStepHelp`, `BlockVoicingAsWrittenHelp`, `BlockVoicingCloseHelp`, `BlockVoicingDrop2Help`, `BlockVoicingOpenHelp`, `ChordBassRoot`, `ChordFunctionDominant`, `ChordFunctionDominantPlain`, `ChordFunctionPredominant`, `ChordFunctionPredominantPlain`, `ChordFunctionTonic`, `ChordFunctionTonicPlain`, `ChordPickerBass`, `ChordPickerMore`, `ChordPickerRoot`, `ChordPickerType`, `ChordReasonAugmented`, `ChordReasonBackToTonic`, `ChordReasonBackToTonicPlain`, `ChordReasonBrighterPlain`, `ChordReasonCadence`, `ChordReasonCadencePlain`, `ChordReasonChromaticMediant`, `ChordReasonChromaticMediantPlain`, `ChordReasonCommonTones`, `ChordReasonCommonTonesPlain`, `ChordReasonDarkerPlain`, `ChordReasonDiminished`, `ChordReasonExtension`, `ChordReasonExtensionPlain`, `ChordReasonFirstInversion`, `ChordReasonHalfDiminished`, `ChordReasonInTheBass`

And 460 more.

## Notes

- No family or owner for the file ChordsWindow.cpp.
- No family or owner for the file ChordsWindow.h.
- No family or owner for the file ClipEditorControlLayout.cpp.
- No family or owner for the file ClockSync.cpp.
- No family or owner for the file ClockSync.h.
- No family or owner for the file HeardRecord.cpp.
- No family or owner for the file HeardRecord.h.
- No family or owner for the file InputScriptShelf.cpp.
- No family or owner for the file InputScriptShelf.h.
- No family or owner for the file LivePreview.cpp.
- No family or owner for the file LivePreview.h.
- No family or owner for the file MidiScriptReview.cpp.
- No family or owner for the file MidiScriptReview.h.
- No family or owner for the file MusicXmlLyricChoice.cpp.
- No family or owner for the file MusicXmlLyricChoice.h.
- No family or owner for the file PlaybackEngineHeard.cpp.
- No family or owner for the file PlaybackEngineLaunchHeard.cpp.
- No family or owner for the file ResourceCopyPath.h.
- No family or owner for the file SequencePack.cpp.
- No family or owner for the file SequencePack.h.
- No family or owner for the file SequencerControlRow.cpp.
- No family or owner for the file SequencerControlRow.h.
- No family or owner for the file SequencerMidiScript.cpp.
- No family or owner for the file SequencerMidiScript.h.
- No family or owner for the file SequencerResources.h.
- No family or owner for the file SequencerTypes.idl.
- No family or owner for the file SourcePackets.h.
- No family or owner for the file VelocityValues.cpp.
- No family or owner for the file VelocityValues.h.

