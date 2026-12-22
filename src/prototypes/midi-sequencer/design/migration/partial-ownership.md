# MainWindow partial ownership

This file is made by `New-FeatureLedger.ps1` from `ledger-map.psd1`. Do not edit it by hand. To change an owner, change the map and run the script again.

The owner is the session that moves the behavior in that file to the new design. The pane is where the behavior shows up in the new layout.

| Owner | Role | Files | Handler rows |
| --- | --- | ---: | ---: |
| B | Shell and integration | 28 | 5 |
| C | Application and commands | 50 | 50 |
| D | Settings and shortcuts | 12 | 2 |
| E | Clip editors | 42 | 47 |
| F | Mixer, Event list and Stage view | 15 | 17 |

## Owner B: Shell and integration

| Partial | Family | Pane |
| --- | --- | --- |
| MainWindow.xaml.cpp | F27 Application behavior | Shell: toolbar and window |
| MainWindowArrangeStatusHints.cpp | F27 Application behavior | Shell: contextual status help |
| MainWindowDialogs.cpp | F27 Application behavior | Shell: window |
| MainWindowKeyRouting.cpp | F27 Application behavior | Shell: window |
| MainWindowMcp.cpp | F27 Application behavior | Settings: Assistance > MCP clients |
| MainWindowPlates.cpp | F27 Application behavior | Shell: window |
| MainWindowScript.cpp | F27 Application behavior | Main menu: Edit > Run script |
| MainWindowShellAppearance.cpp | F27 Application behavior | Shell: window |
| MainWindowShellClose.cpp | F27 Application behavior | Shell: window |
| MainWindowShellCommands.cpp | F27 Application behavior | Shell: window |
| MainWindowShellDialogs.cpp | F27 Application behavior | Shell: window |
| MainWindowShellEditorClose.cpp | F27 Application behavior | Shell: window |
| MainWindowShellEditors.cpp | F27 Application behavior | Shell: window |
| MainWindowShellKeys.cpp | F27 Application behavior | Shell: window |
| MainWindowShellLayoutApply.cpp | F27 Application behavior | Shell: window |
| MainWindowShellLayoutSlots.cpp | F27 Application behavior | Shell: window |
| MainWindowShellLayouts.cpp | F27 Application behavior | Shell: window |
| MainWindowShellMenu.cpp | F27 Application behavior | Shell: window |
| MainWindowShellPalette.cpp | F27 Application behavior | Shell: window |
| MainWindowShellPanes.cpp | F27 Application behavior | Shell: window |
| MainWindowShellSettings.cpp | F27 Application behavior | Shell: window |
| MainWindowShellSettingsWindow.cpp | F27 Application behavior | Shell: window |
| MainWindowShellShortcuts.cpp | F27 Application behavior | Shell: window |
| MainWindowShellShutdown.cpp | F27 Application behavior | Shell: window |
| MainWindowShellStartup.cpp | F27 Application behavior | Shell: window |
| MainWindowShellStatusHints.cpp | F27 Application behavior | Shell: window |
| MainWindowShellToolbar.cpp | F27 Application behavior | Shell: window |
| MainWindowShellTransitions.cpp | F27 Application behavior | Shell: window |

## Owner C: Application and commands

| Partial | Family | Pane |
| --- | --- | --- |
| MainWindowArrange.cpp | F05 Arrangement | Arrangement |
| MainWindowArrangeDrag.cpp | F05 Arrangement | Arrangement |
| MainWindowAutoSave.cpp | F01 Documents | Main menu: File |
| MainWindowAutomation.cpp | F12 Tempo, meter and automation | Arrangement: tempo, meter and automation rows |
| MainWindowChordAssistant.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowChordClipboard.cpp | F25 Clipboard | Arrangement: Key and chords row |
| MainWindowChordFollow.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowChordPlayback.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowChordSuggest.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowChords.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsBuilder.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsHearing.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsKey.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsMap.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsMidiInput.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowChordsProgressions.cpp | F11 Harmony | Floating window: Key and Chords |
| MainWindowClipEdits.cpp | F05 Arrangement | Arrangement |
| MainWindowClipLength.cpp | F05 Arrangement | Arrangement |
| MainWindowClipSelection.cpp | F05 Arrangement | Arrangement |
| MainWindowClipboardCommands.cpp | F25 Clipboard | Main menu: Edit |
| MainWindowCommands.cpp | F27 Application behavior | Application model |
| MainWindowControllerNames.cpp | F16 Devices and sounds | Arrangement: track setup |
| MainWindowCounts.cpp | F04 Track organization | Arrangement: track headers |
| MainWindowDevices.cpp | F16 Devices and sounds | Arrangement: track setup |
| MainWindowDocument.cpp | F01 Documents | Main menu: File |
| MainWindowEditCommands.cpp | F25 Clipboard | Main menu: Edit |
| MainWindowHarmony.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowHooktheory.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowImport.cpp | F02 Imports | Main menu: File |
| MainWindowKeepNotes.cpp | F14 Keep played notes in key or chord | Toolbar: transport |
| MainWindowKeyboard.cpp | F06 Timeline navigation and transport | Arrangement: timeline |
| MainWindowLaneShapes.cpp | F12 Tempo, meter and automation | Arrangement: tempo, meter and automation rows |
| MainWindowLaunchState.cpp | F05 Arrangement | Arrangement |
| MainWindowLiveChords.cpp | F11 Harmony | Arrangement: Key and chords row |
| MainWindowMeterRow.cpp | F12 Tempo, meter and automation | Arrangement: tempo, meter and automation rows |
| MainWindowMusicXml.cpp | F02 Imports | Main menu: File |
| MainWindowPerformance.cpp | F22 Performance recording | Toolbar: transport |
| MainWindowPlayback.cpp | F06 Timeline navigation and transport | Toolbar: transport |
| MainWindowPlaybackOffset.cpp | F04 Track organization | Arrangement: track headers |
| MainWindowPlayheadPosition.cpp | F06 Timeline navigation and transport | Arrangement: timeline |
| MainWindowProvenance.cpp | F26 Provenance | Dialog |
| MainWindowRecent.cpp | F01 Documents | Main menu: File |
| MainWindowRecordPlayed.cpp | F13 Recording and capture | Arrangement: track headers |
| MainWindowRemote.cpp | F19 Remote control | Main menu: File |
| MainWindowSound.cpp | F16 Devices and sounds | Arrangement: track setup |
| MainWindowTimelineBar.cpp | F06 Timeline navigation and transport | Arrangement: timeline |
| MainWindowTrack.cpp | F04 Track organization | Arrangement: track headers |
| MainWindowTrackColor.cpp | F04 Track organization | Arrangement: track headers |
| MainWindowTransportKeys.cpp | F06 Timeline navigation and transport | Arrangement: timeline |
| MainWindowTransportSpeed.cpp | F06 Timeline navigation and transport | Arrangement: timeline |

## Owner D: Settings and shortcuts

| Partial | Family | Pane |
| --- | --- | --- |
| MainWindowClock.cpp | F18 Clock and sync | Settings: MIDI and studio |
| MainWindowInputScripts.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowMidiScriptConsole.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowMidiScripts.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowNoteNames.cpp | F07 Piano roll | Settings: Editing and display |
| MainWindowPageSettings.cpp | F27 Application behavior | Settings |
| MainWindowPorts.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowSettingsStatePages.cpp | F27 Application behavior | Settings |
| MainWindowStudio.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowStyle.cpp | F27 Application behavior | Settings: Appearance |
| MainWindowTrackScripts.cpp | F17 Studio setup | Settings: MIDI and studio |
| MainWindowTransposeSource.cpp | F17 Studio setup | Settings: MIDI and studio |

## Owner E: Clip editors

| Partial | Family | Pane |
| --- | --- | --- |
| MainWindowArpeggiator.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowArpeggiatorCards.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowAsPlayed.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowBeatDetect.cpp | F08 Note tools | Clip editor tab: note tools |
| MainWindowBlockChords.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowBlockChordsPlays.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowClipEditorTabs.cpp | F07 Piano roll | Clip editor tabs |
| MainWindowClipLanes.cpp | F12 Tempo, meter and automation | Clip editor tab: lanes |
| MainWindowEditor.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowEvolve.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowGenerator.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowGeneratorKit.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowGeneratorParts.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowGeneratorPictures.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowGhostNotes.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowHumanize.cpp | F08 Note tools | Clip editor tab: note tools |
| MainWindowLearn.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowLife.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowListen.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowLivePreview.cpp | F07 Piano roll | Clip editor tabs: previews during playback |
| MainWindowLyrics.cpp | F23 Lyrics | Arrangement: lyrics row |
| MainWindowNoteClipboard.cpp | F25 Clipboard | Clip editor tab: piano roll |
| MainWindowNoteEdits.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowNoteField.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowNoteTools.cpp | F08 Note tools | Clip editor tab: note tools |
| MainWindowPattern.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternDynamics.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternEvents.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternLocks.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternSlide.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternTemplates.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternTiming.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPatternTools.cpp | F09 Pattern editor | Clip editor tab: pattern |
| MainWindowPreview.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowRollView.cpp | F07 Piano roll | Clip editor tab: piano roll |
| MainWindowStreams.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowStrokeLane.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowStrum.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowStrumCurve.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowStrumLane.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowStrumNeck.cpp | F10 Generators | Clip editor tab: generator |
| MainWindowVelocity.cpp | F07 Piano roll | Clip editor tab: piano roll |

## Owner F: Mixer, Event list and Stage view

| Partial | Family | Pane |
| --- | --- | --- |
| MainWindowEffects.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowEventList.cpp | F24 Event list | Event list pane |
| MainWindowIntensity.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowLiveControls.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowLiveTempo.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowMixer.cpp | F15 MIDI Mixer | MIDI Mixer tab |
| MainWindowMixerOffset.cpp | F15 MIDI Mixer | MIDI Mixer tab |
| MainWindowMixerStrip.cpp | F15 MIDI Mixer | MIDI Mixer tab |
| MainWindowMuteGroups.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowPerformanceStates.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowSceneThen.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |
| MainWindowSetlist.cpp | F21 Stage view and setlists | Stage view pane |
| MainWindowStage.cpp | F21 Stage view and setlists | Stage view pane |
| MainWindowStagePane.cpp | F21 Stage view and setlists | Stage view pane |
| MainWindowTranspose.cpp | F20 Live performance | MIDI Mixer tab and Stage view pane |

## Other source files

A model, engine or helper file belongs to the same owner as the feature it serves.

- **B**: App.xaml.cpp, AppMcpSettings.cpp, ClipEditorStatusHints.cpp, CommandLineOptions.cpp, NativeTextCommands.cpp, PaneContentHost.cpp, SequencerAutomation.cpp, SequencerLayout.cpp, ShellCommandTargets.cpp, ShellInformationCommands.cpp, ShellSettingsJournal.cpp, ThemePalette.cpp, WrapPanel.cpp, main.cpp, pch.cpp
- **C**: AppCommand.cpp, AppCommandBindings.cpp, AppDocument.cpp, AppEditCommand.cpp, AppSelection.cpp, AppSettingsCommand.cpp, ArrangeLayout.cpp, ArrangeRenderer.cpp, ArrangeRendererHarmony.cpp, ArrangeRendererMeter.cpp, ArrangeRendererParts.cpp, CaptureImport.cpp, ChordClipboard.cpp, ClipIcons.cpp, ClipSelection.cpp, ControllerNames.cpp, DawProject.cpp, DeviceChoice.cpp, DeviceProperties.cpp, EditJournal.cpp, EndpointDirectory.cpp, GlassLayoutWriter.cpp, Harmony.cpp, HarmonyFollow.cpp, HarmonySong.cpp, HarmonySuggest.cpp, HooktheoryPaste.cpp, InputQueue.cpp, KeepPlayedNotes.cpp, LaneShapes.cpp, LiveChords.cpp, MessageTranslation.cpp, Midi2ProtocolUpgrade.cpp, MidiClipFile.cpp, MusicXmlExport.cpp, MusicXmlImport.cpp, PerformanceRecorder.cpp, PlacementIdentity.cpp, PlaybackEngine.cpp, PlaybackEngineKeepNotes.cpp, PreviewVoices.cpp, RecentSequences.cpp, RecordingTake.cpp, RemoteControl.cpp, RemoteEndpoint.cpp, SampleSequence.cpp, SequenceCounts.cpp, SequenceMerge.cpp, SequenceModel.cpp, SequenceProvenance.cpp, SequenceRender.cpp, SequenceSerializer.cpp, SequenceUndo.cpp, SessionEngineOutput.cpp, SongSwitch.cpp, SourceMonitor.cpp, StandardMidiFileBridge.cpp, TimelineBar.cpp, TimelineBarHost.cpp, TimelineView.cpp, TrackSound.cpp, TransportSteps.cpp, UmpBatch.cpp
- **D**: AppAppearanceSettings.cpp, AppSettings.cpp, AppearanceSettings.cpp, PageSettingsJournal.cpp, SequencerHostAppearance.cpp, SequencerSettingsCatalog.cpp, SequencerSettingsPages.cpp, SequencerShortcuts.cpp, SettingsStatePage.cpp, StudioSetup.cpp, TransposeSource.cpp
- **E**: ArrangeRendererLyrics.cpp, BeatDetect.cpp, ClipEditorController.cpp, ClipEditorTabs.cpp, ClipEditorWidgets.cpp, ClipLaneStrip.cpp, GeneratorControls.cpp, GeneratorDrawings.cpp, GeneratorEvolve.cpp, GeneratorKinds.cpp, GeneratorLearn.cpp, GeneratorLife.cpp, GeneratorListen.cpp, GeneratorParts.cpp, GeneratorStreams.cpp, GeneratorView.cpp, LyricData.cpp, LyricStreams.cpp, LyricStreamsEditor.cpp, Lyrics.cpp, NoteClipboard.cpp, NoteExpression.cpp, NoteFieldText.cpp, NoteSpelling.cpp, NoteTools.cpp, PatternEditor.cpp, PatternEditorDynamics.cpp, PatternEditorEvents.cpp, PatternEditorTiming.cpp, PatternTemplates.cpp, PianoRoll.cpp, PianoRollPlayed.cpp, RollView.cpp, SequenceArpeggiator.cpp, SequenceBlockChords.cpp, SequenceEdits.cpp, SequenceGenerator.cpp, SequenceHumanize.cpp, SequencePattern.cpp, SequencePatternDynamics.cpp, SequencePatternEvents.cpp, SequencePatternLocks.cpp, SequencePatternSlide.cpp, SequencePatternTiming.cpp, SequenceStrum.cpp, StrumLane.cpp
- **F**: DeviceMasterVolume.cpp, Intensity.cpp, LiveControls.cpp, LiveTempo.cpp, LiveTranspose.cpp, MuteGroups.cpp, PerformanceEffects.cpp, PerformanceStates.cpp, PlaybackEngineEffects.cpp, PlaybackEngineFreeze.cpp, PlaybackEngineLiveChords.cpp, PlaybackEngineLiveTempo.cpp, PlaybackEngineSceneThen.cpp, SceneThen.cpp, SequenceEventList.cpp, Setlist.cpp, StageView.cpp, TransposeSteps.cpp

