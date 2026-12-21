# PROTOTYPE. The rules that New-FeatureLedger.ps1 uses to sort what it finds into families, owners
# and panes. Change a rule here, run the script again, and look at the summary for anything left
# over. Nothing in this file is shipped.
#
# Rules are tried from the top. The first one that matches wins.
@{
    # The feature families from the migration plan. Domain is the first part of a proposed command ID.
    Families = @{
        F01 = @{ Title = 'Documents';                          Domain = 'file';       Persistence = 'Reads or writes the song file; not undoable; song switching rules apply' }
        F02 = @{ Title = 'Imports';                            Domain = 'file';       Persistence = 'Makes a new song or adds to the open one; one undo step' }
        F03 = @{ Title = 'Exports';                            Domain = 'file';       Persistence = 'Writes a new file; the song does not change' }
        F04 = @{ Title = 'Track organization';                 Domain = 'track';      Persistence = 'Edits the song; undoable' }
        F05 = @{ Title = 'Arrangement';                        Domain = 'arrange';    Persistence = 'Edits the song; undoable' }
        F06 = @{ Title = 'Timeline navigation and transport';  Domain = 'transport';  Persistence = 'View or playback state; not undoable; some values are remembered in app settings' }
        F07 = @{ Title = 'Piano roll';                         Domain = 'notes';      Persistence = 'Edits the open clip; undoable; display choices are remembered in app settings' }
        F08 = @{ Title = 'Note tools';                         Domain = 'notes';      Persistence = 'Edits the selected notes; undoable' }
        F09 = @{ Title = 'Pattern editor';                     Domain = 'pattern';    Persistence = 'Edits the open pattern; undoable' }
        F10 = @{ Title = 'Generators';                         Domain = 'generator';  Persistence = 'Edits the open generator; undoable; its output must not change when a control only moves' }
        F11 = @{ Title = 'Harmony';                            Domain = 'harmony';    Persistence = 'Edits the Key and chords row; undoable' }
        F12 = @{ Title = 'Tempo, meter and automation';        Domain = 'tempo';      Persistence = 'Edits the song; undoable' }
        F13 = @{ Title = 'Recording and capture';              Domain = 'record';     Persistence = 'Adds to the song; one undo step for each take' }
        F14 = @{ Title = 'Keep played notes in key or chord';  Domain = 'record';     Persistence = 'A playing and recording mode; not undoable' }
        F15 = @{ Title = 'MIDI Mixer';                         Domain = 'mixer';      Persistence = 'Sends MIDI right away and may edit the song; see the row' }
        F16 = @{ Title = 'Devices and sounds';                 Domain = 'device';     Persistence = 'Edits the song or app settings; see the row' }
        F17 = @{ Title = 'Studio setup';                       Domain = 'studio';     Persistence = 'Edits the song or app settings; see the row' }
        F18 = @{ Title = 'Clock and sync';                     Domain = 'clock';      Persistence = 'App settings; each change on the Clock and sync page is one undo step' }
        F19 = @{ Title = 'Remote control';                     Domain = 'remote';     Persistence = 'Same result as the matching on-screen command; the wire map does not change' }
        F20 = @{ Title = 'Live performance';                   Domain = 'perform';    Persistence = 'Live state, not saved with the song unless the row says so; not undoable' }
        F21 = @{ Title = 'Stage view and setlists';            Domain = 'stage';      Persistence = 'View state and setlist files; not undoable' }
        F22 = @{ Title = 'Performance recording';              Domain = 'perform';    Persistence = 'Writes performance files; the song does not change' }
        F23 = @{ Title = 'Lyrics';                             Domain = 'lyrics';     Persistence = 'Edits the song; undoable' }
        F24 = @{ Title = 'Event list';                         Domain = 'eventlist';  Persistence = 'Edits the song; undoable; stale edits are refused' }
        F25 = @{ Title = 'Clipboard';                          Domain = 'clipboard';  Persistence = 'Uses the system clipboard; paste is one undo step' }
        F26 = @{ Title = 'Provenance';                         Domain = 'provenance'; Persistence = 'Edits the song information; undoable; survives save and open' }
        F27 = @{ Title = 'Application behavior';              Domain = 'app';        Persistence = 'Window and app settings; not saved with the song' }
    }

    Owners = @{
        B = 'Shell and integration'
        C = 'Application and commands'
        D = 'Settings and shortcuts'
        E = 'Clip editors'
        F = 'Mixer, Event list and Stage view'
    }

    # Where each source file belongs. Stem is the file name without its last extension.
    # Names = true means the file holds more than one family, so the row's own name is tried against
    # NameRules before the file's family is used.
    FileMap = @(
        # B: shell and integration
        @{ Stem = '^MainWindow(\.xaml)?$';                                  Family = 'F27'; Owner = 'B'; Pane = 'Shell: toolbar and window'; Names = $true }
        @{ Stem = '^MainWindow(Dialogs|Plates|KeyRouting|ShellKeys|ShellClose|ShellCommands|ShellMenu|ShellSettings(Window)?|ShellDialogs|ShellPanes|ShellEditorClose|ShellShortcuts)$'; Family = 'F27'; Owner = 'B'; Pane = 'Shell: window' }
        @{ Stem = '^MainWindowShell(Appearance|Editors|LayoutApply|LayoutSlots|Layouts|Palette|Shutdown|StatusHints|Startup|Toolbar|Transitions)$'; Family = 'F27'; Owner = 'B'; Pane = 'Shell: window' }
        @{ Stem = '^(MainWindowArrangeStatusHints|ClipEditorStatusHints|StatusHints)$'; Family = 'F27'; Owner = 'B'; Pane = 'Shell: contextual status help' }
        @{ Stem = '^(App(\.xaml)?|main)$';                                  Family = 'F27'; Owner = 'B'; Pane = 'Shell: startup' }
        @{ Stem = '^CommandLineOptions$';                                   Family = 'F01'; Owner = 'B'; Pane = 'Shell: startup' }
        @{ Stem = '^NativeTextCommands$';                                  Family = 'F27'; Owner = 'B'; Pane = 'Shell: text command targets' }
        @{ Stem = '^ShellInformationCommands$';                            Family = 'F27'; Owner = 'B'; Pane = 'Main menu: Help' }
        @{ Stem = '^(ShellCommandTargets|ShellSettingsJournal)$';           Family = 'F27'; Owner = 'B'; Pane = 'Shell: captured command hosts' }
        @{ Stem = '^SequencerLayout$';                                     Family = 'F27'; Owner = 'B'; Pane = 'Main menu: View > Layouts' }
        @{ Stem = '^(MainWindowMcp|AppMcpSettings|SequencerAutomation)$';     Family = 'F27'; Owner = 'B'; Pane = 'Settings: Assistance > MCP clients' }
        @{ Stem = '^MainWindowScript$';                                   Family = 'F27'; Owner = 'B'; Pane = 'Main menu: Edit > Run script' }
        @{ Stem = '^(ThemePalette|PixelSnap|WrapPanel|DialogParts|StringResources|BackgroundWork|Telemetry|pch|resource|KeyRouting|PaneContentHost)$'; Family = 'F27'; Owner = 'B'; Pane = 'Shell: window' }

        # C: application and commands
        @{ Stem = '^(MainWindow(Document|Recent|AutoSave)|RecentSequences|DocumentFiles|SequenceSerializer|SampleSequence)$'; Family = 'F01'; Owner = 'C'; Pane = 'Main menu: File'; Names = $true }
        @{ Stem = '^(MainWindow(Import|MusicXml)|MusicXmlImport|DawProject|CaptureImport|StandardMidiFileBridge|MidiClipFile|Midi2ProtocolUpgrade|MessageTranslation)$'; Family = 'F02'; Owner = 'C'; Pane = 'Main menu: File' }
        @{ Stem = '^MusicXmlExport$';                                       Family = 'F03'; Owner = 'C'; Pane = 'Main menu: File' }
        @{ Stem = '^(MainWindowTrack(Color)?|MainWindowPlaybackOffset|MainWindowCounts|SequenceCounts)$'; Family = 'F04'; Owner = 'C'; Pane = 'Arrangement: track headers' }
        @{ Stem = '^MainWindowArrange$';                                    Family = 'F05'; Owner = 'C'; Pane = 'Arrangement'; Names = $true }
        @{ Stem = '^(MainWindow(ArrangeDrag|ClipSelection|ClipEdits|ClipLength|LaunchState)|ArrangeLayout|ArrangeRenderer(Parts)?|ClipSelection|ClipIcons|TimelineView|SequenceMerge)$'; Family = 'F05'; Owner = 'C'; Pane = 'Arrangement' }
        @{ Stem = '^(MainWindow(TimelineBar|PlayheadPosition|Keyboard|TransportKeys|TransportSpeed)|TimelineBar(Host)?|TransportSteps)$'; Family = 'F06'; Owner = 'C'; Pane = 'Arrangement: timeline' }
        @{ Stem = '^PlaybackEngine(Effects|Freeze|LiveChords|LiveTempo|SceneThen)$'; Family = 'F20'; Owner = 'F'; Pane = 'Engine' }
        @{ Stem = '^PlaybackEngineKeepNotes$';                              Family = 'F14'; Owner = 'C'; Pane = 'Engine' }
        @{ Stem = '^(MainWindowPlayback|PlaybackEngine)$';                  Family = 'F06'; Owner = 'C'; Pane = 'Toolbar: transport'; Names = $true }
        @{ Stem = '^(MainWindow(Automation|MeterRow)|ArrangeRendererMeter)$'; Family = 'F12'; Owner = 'C'; Pane = 'Arrangement: tempo, meter and automation rows' }
        @{ Stem = '^(MainWindowLaneShapes|LaneShapes)$';                    Family = 'F12'; Owner = 'C'; Pane = 'Arrangement: tempo, meter and automation rows' }
        @{ Stem = '^(MainWindow(Harmony|ChordAssistant|ChordFollow|ChordPlayback|ChordSuggest|Hooktheory|LiveChords)|Harmony(Follow|Song|Suggest)?|HooktheoryPaste|LiveChords|ArrangeRendererHarmony)$'; Family = 'F11'; Owner = 'C'; Pane = 'Arrangement: Key and chords row' }
        @{ Stem = '^MainWindowChords(Builder|Hearing|Key|Map|MidiInput|Parts|Progressions)?$'; Family = 'F11'; Owner = 'C'; Pane = 'Floating window: Key and Chords' }
        @{ Stem = '^(MainWindowChordClipboard|ChordClipboard)$';            Family = 'F25'; Owner = 'C'; Pane = 'Arrangement: Key and chords row' }
        @{ Stem = '^(MainWindow(Devices|Sound|ControllerNames)|ControllerNames|Device(Choice|ListChoices|Properties)|EndpointDirectory|TrackSound|PreviewVoices|SessionEngineOutput|SourceMonitor|UmpBatch|InputQueue)$'; Family = 'F16'; Owner = 'C'; Pane = 'Arrangement: track setup' }
        @{ Stem = '^(MainWindowRemote|Remote(Control|Endpoint)|GlassLayoutWriter)$'; Family = 'F19'; Owner = 'C'; Pane = 'Main menu: File' }
        @{ Stem = '^(MainWindowRecordPlayed|RecordingTake)$';               Family = 'F13'; Owner = 'C'; Pane = 'Arrangement: track headers' }
        @{ Stem = '^(MainWindowPerformance|PerformanceRecorder)$';          Family = 'F22'; Owner = 'C'; Pane = 'Toolbar: transport' }
        @{ Stem = '^(MainWindowProvenance|SequenceProvenance)$';            Family = 'F26'; Owner = 'C'; Pane = 'Dialog' }
        @{ Stem = '^(MainWindowKeepNotes|KeepPlayedNotes)$';                Family = 'F14'; Owner = 'C'; Pane = 'Toolbar: transport' }
        @{ Stem = '^Sequence(Model|Undo|Render)$';                          Family = 'F27'; Owner = 'C'; Pane = 'Song model' }
        @{ Stem = '^(MainWindowCommands|App(Command(Bindings)?|Document|Selection|SettingsCommand)|EditJournal|PlacementIdentity|SongSwitch|FocusRouting)$'; Family = 'F27'; Owner = 'C'; Pane = 'Application model' }
        @{ Stem = '^(MainWindow(EditCommands|ClipboardCommands)|AppEditCommand|ClipboardAccess)$'; Family = 'F25'; Owner = 'C'; Pane = 'Main menu: Edit' }

        # D: settings and shortcuts
        @{ Stem = '^(MainWindow(Studio|Ports)|StudioSetup)$';               Family = 'F17'; Owner = 'D'; Pane = 'Settings: MIDI and studio' }
        @{ Stem = '^MainWindowClock$';                                      Family = 'F18'; Owner = 'D'; Pane = 'Settings: MIDI and studio' }
        @{ Stem = '^(MainWindowTransposeSource|TransposeSource)$';          Family = 'F17'; Owner = 'D'; Pane = 'Settings: MIDI and studio' }
        @{ Stem = '^MainWindow(InputScripts|MidiScriptConsole|MidiScripts|TrackScripts)$'; Family = 'F17'; Owner = 'D'; Pane = 'Settings: MIDI and studio' }
        @{ Stem = '^MainWindowNoteNames$';                                  Family = 'F07'; Owner = 'D'; Pane = 'Settings: Editing and display' }
        @{ Stem = '^(MainWindowStyle|SequencerHostAppearance|AppearanceSettings|AppAppearanceSettings)$'; Family = 'F27'; Owner = 'D'; Pane = 'Settings: Appearance' }
        @{ Stem = '^(SequencerSettings(Catalog|Pages)|MainWindow(SettingsStatePages|PageSettings)|SettingsStatePage|PageSettingsJournal)$'; Family = 'F27'; Owner = 'D'; Pane = 'Settings' }
        @{ Stem = '^SequencerShortcuts$';                                   Family = 'F27'; Owner = 'D'; Pane = 'Settings: Keyboard shortcuts' }
        @{ Stem = '^AppSettings$';                                          Family = 'F27'; Owner = 'D'; Pane = 'Settings' }

        # E: clip editors
        @{ Stem = '^(MainWindowClipEditorTabs|ClipEditor(Tabs|Tools|Controller(Members)?|Widgets|Template))$'; Family = 'F07'; Owner = 'E'; Pane = 'Clip editor tabs'; Names = $true }
        @{ Stem = '^MainWindowLivePreview$';                               Family = 'F07'; Owner = 'E'; Pane = 'Clip editor tabs: previews during playback' }
        @{ Stem = '^(MainWindow(Editor|RollView|NoteField|NoteEdits|GhostNotes|AsPlayed|Preview|Velocity)|RollView|PianoRoll(Played)?|NoteField(Text)?|NoteExpression|NoteSpelling|SequenceEdits)$'; Family = 'F07'; Owner = 'E'; Pane = 'Clip editor tab: piano roll'; Names = $true }
        @{ Stem = '^(MainWindow(NoteTools|BeatDetect|Humanize)|NoteTools|BeatDetect|SequenceHumanize)$'; Family = 'F08'; Owner = 'E'; Pane = 'Clip editor tab: note tools' }
        # C's bounded menu-adapter exception covers captured targets/results in CopySelectedNotesAsync,
        # PasteNotesAsync/PasteNotesIntoRoll/PasteNotesAsNewClip (and clipboard-read helper reuse),
        # CopyPatternLaneSteps/PastePatternLaneSteps, and lyrics export behind OnExportLyricsClick.
        # It also covers ApplyRollEdit, ApplyPatternEdit and EditPattern plus exactly those three
        # header declarations; ApplyRollEdit may add ShowRefusedEdit. E keeps permanent ownership.
        @{ Stem = '^(MainWindowNoteClipboard|NoteClipboard)$';              Family = 'F25'; Owner = 'E'; Pane = 'Clip editor tab: piano roll' }
        @{ Stem = '^(MainWindowClipLanes|ClipLaneStrip)$';                  Family = 'F12'; Owner = 'E'; Pane = 'Clip editor tab: lanes' }
        @{ Stem = '^(MainWindowPattern\w*|PatternEditor\w*|PatternTemplates|SequencePattern\w*)$'; Family = 'F09'; Owner = 'E'; Pane = 'Clip editor tab: pattern' }
        @{ Stem = '^(MainWindow(Arpeggiator\w*|BlockChords\w*|Evolve|Generator\w*|Learn|Life|Listen|Streams|Strum\w*|StrokeLane)|Generator\w+|Sequence(Generator|Arpeggiator|BlockChords|Strum)|StrumLane)$'; Family = 'F10'; Owner = 'E'; Pane = 'Clip editor tab: generator' }
        @{ Stem = '^(MainWindowLyrics|Lyrics|LyricData|LyricStreams(Editor)?|ArrangeRendererLyrics)$'; Family = 'F23'; Owner = 'E'; Pane = 'Arrangement: lyrics row' }

        # F: mixer, event list and Stage view
        @{ Stem = '^(MainWindow(Mixer|MixerOffset|MixerStrip)|MixerSlots|DeviceMasterVolume)$'; Family = 'F15'; Owner = 'F'; Pane = 'MIDI Mixer tab' }
        @{ Stem = '^(MainWindowEventList|SequenceEventList)$';              Family = 'F24'; Owner = 'F'; Pane = 'Event list pane' }
        @{ Stem = '^(MainWindow(Stage(Pane)?|Setlist)|StageView|Setlist)$';  Family = 'F21'; Owner = 'F'; Pane = 'Stage view pane' }
        @{ Stem = '^(MainWindow(Transpose|Intensity|MuteGroups|LiveTempo|Effects|PerformanceStates|SceneThen|LiveControls)|LiveTranspose|TransposeSteps|Intensity|LiveTempo|MuteGroups|PerformanceEffects|PerformanceStates|SceneThen|LiveControls)$'; Family = 'F20'; Owner = 'F'; Pane = 'MIDI Mixer tab and Stage view pane' }
    )

    # Words in a row's own name that pick a family. Used only for files marked Names = true, apart
    # from StrongRules, which always apply. Case matters; names are PascalCase.
    StrongRules = @(
        @{ Match = 'Export'; Family = 'F03' }
    )

    NameRules = @(
        @{ Match = 'Setlist|StageView|MenuStage|StagePad';                                   Family = 'F21' }
        @{ Match = 'TransposeSource';                                                        Family = 'F17' }
        @{ Match = 'PerformanceState|LiveTempo|LiveTranspose|Transpose|Intensity|Variation|MuteGroup|Momentary|Effect|Freeze|Silence|NewSeed|Latch'; Family = 'F20' }
        @{ Match = 'RecordPerformance|PerformanceToggle|PerformanceSettings|PerformanceSaved|PerformanceFolder|OpenRecording'; Family = 'F22' }
        @{ Match = 'Remote';                                                                 Family = 'F19' }
        @{ Match = 'Clock|TimeCode';                                                         Family = 'F18' }
        @{ Match = 'Studio|PortsOff';                                                        Family = 'F17' }
        @{ Match = 'Lyric|Lrc';                                                              Family = 'F23' }
        @{ Match = 'EventList';                                                              Family = 'F24' }
        @{ Match = 'Provenance|SequenceInfo|Copyright|License|Creator';                      Family = 'F26' }
        @{ Match = 'Import|MusicXml|DawProject';                                             Family = 'F02' }
        @{ Match = 'Clipboard|Paste';                                                        Family = 'F25' }
        @{ Match = 'KeepPlayed|KeepNotes';                                                   Family = 'F14' }
        @{ Match = 'KeyAndChords|Chord|Harmony|Hooktheory|Assistant|RomanNumeral';           Family = 'F11' }
        @{ Match = 'Mixer';                                                                  Family = 'F15' }
        @{ Match = 'Generator|Euclid|Arpeggiat|Strum|BlockChord|Learn|Evolve|Infinity|LSystem|ChangeRinging|Listen'; Family = 'F10' }
        @{ Match = 'Pattern|Swing';                                                          Family = 'F09' }
        @{ Match = 'Quantize|Humanize|Legato|Ratchet|Trill|Velocity|BeatDetect';              Family = 'F08' }
        @{ Match = 'Roll|Ghost|Scale(Snap|Highlight)|FollowPlayhead|AsPlayed|NoteNames';      Family = 'F07' }
        @{ Match = 'Metronome|Tempo|Meter|Loop|Automation|Locator';                          Family = 'F12' }
        @{ Match = 'Sound|Device|Endpoint|DefaultOutput';                                    Family = 'F16' }
        @{ Match = 'Record|Capture|Arm[A-Z]|Echo|Monitor';                                   Family = 'F13' }
        @{ Match = 'Track|Folder|Swatch|Pin[A-Z]|Compact|Rename|Merge';                      Family = 'F04' }
        @{ Match = 'Razor|Launcher|Slot|Scene|Clip|Placement|Split|Join|Trim|Duplicate';     Family = 'F05' }
        @{ Match = 'Zoom|Scroll|Snap|Playhead|Position|Overview|Ruler|Timeline|GoToStart|GoToEnd|Play|Stop'; Family = 'F06' }
        @{ Match = 'Undo|Redo|Theme|Backdrop|AlwaysOnTop|Settings|Appearance|Style';          Family = 'F27' }
        @{ Match = 'New|Open|Save|Recent|Sample|Close|AutoSave|Folder';                      Family = 'F01' }
    )

    # Window keys come from MainWindow.xaml.cpp and MainWindowShellKeys.cpp. These are single-pane tables:
    # a switch on the key inside one handler. Keys handled with an if are not found here, so the
    # hand-written rows name them (see ledger-curated.csv).
    KeyTables = @(
        @{ Function = 'OnEditorKeyDown';       File = 'MainWindowEditor.cpp';     Prefix = 'roll';     Scope = 'the piano roll has focus';              Family = 'F07'; Pane = 'Clip editor tab: piano roll' }
        @{ Function = 'OnPatternKeyDown';      File = 'MainWindowPattern.cpp';    Prefix = 'pattern';  Scope = 'the pattern editor has focus';          Family = 'F09'; Pane = 'Clip editor tab: pattern' }
        @{ Function = 'OnPatternToolKey';      File = 'MainWindowPatternTools.cpp'; Prefix = 'patterntool'; Scope = 'the pattern editor has focus (tool keys)'; Family = 'F09'; Pane = 'Clip editor tab: pattern' }
        @{ Function = 'OnTimelineKeyDown';     File = 'MainWindowKeyboard.cpp';   Prefix = 'timeline'; Scope = 'the timeline has focus';                 Family = 'F05'; Pane = 'Arrangement: timeline' }
        @{ Function = 'OnLauncherKeyDown';     File = 'MainWindowKeyboard.cpp';   Prefix = 'launcher'; Scope = 'the clip launcher has focus';            Family = 'F05'; Pane = 'Arrangement: launcher' }
        @{ Function = 'OnStagePreviewKeyDown'; File = 'MainWindowStage.cpp';      Prefix = 'stage';    Scope = 'the Stage view has focus';              Family = 'F21'; Pane = 'Stage view pane' }
    )

    # The pane a control in MainWindow.xaml lives in: the name of its nearest named ancestor.
    XamlPanes = @(
        @{ Match = '^FileMenu$|^FileMenuButton$';                                 Pane = 'Main menu: File' }
        @{ Match = '^AppTitleBar$|^TitleHistoryButtons$';                         Pane = 'Title bar' }
        @{ Match = '^TransportBar$|^TransportLeft$|^TransportRight$|^SetlistBar$'; Pane = 'Toolbar' }
        @{ Match = '^TrackInspector$';                                            Pane = 'Arrangement: track setup' }
        @{ Match = '^ArrangeToolbar$|^ArrangeGrid$';                              Pane = 'Arrangement' }
        @{ Match = '^NoteToolbar$|^EditorHeader\w*$|^EditorBody$|^EditorInspector$|^EditorPanel$|^PatternToolbar$|^GeneratorPanel$'; Pane = 'Clip editor tab' }
        @{ Match = '^MixerPanel$';                                                Pane = 'MIDI Mixer tab' }
        @{ Match = '^StatusBar$';                                                 Pane = 'Status bar' }
        @{ Match = '^RootGrid$';                                                  Pane = 'Shell: window' }
    )

    # App settings. Match is tested against the stored value name. Page is the Settings page the
    # plan puts it on. Names that differ from the getter are listed in Getters.
    SettingRules = @(
        @{ Match = '^(Theme|WindowBackdrop|UseCustomBackgroundColor|BackgroundColorArgb|Style|StyleId|WindowingAppearance)$'; Page = 'Appearance'; Family = 'F27' }
        @{ Match = '^AlwaysOnTop$';                                                                      Page = 'Appearance';           Family = 'F27' }
        @{ Match = '^(WindowX|WindowY|WindowWidth|WindowHeight|WindowMaximized)$';                          Page = 'Window (not a page)';   Family = 'F27' }
        @{ Match = '^(NoteNames|NoteNamesCustomFlats|ValuesAs|ShowRomanNumerals)$';                         Page = 'Editing and display';   Family = 'F07' }
        @{ Match = '^(ScaleHighlight|ScaleSnap|GhostNotes|RollFollowPlayhead|ShowAsPlayed|HearPatternSteps|HearRollNotes)$'; Page = 'Editing and display'; Family = 'F07' }
        @{ Match = '^(TimelineScrollBar|TimelineScrollBarPlace|BarWidthTenths|SnapTicks|LaunchQuantizeTicks|SlotRecordBars|EditorHeight|HeaderWidth|LauncherWidth|ShowLauncher|ShowMixer)$'; Page = 'Editing and display'; Family = 'F06' }
        @{ Match = '^(AutoSave|LastFolder|RecentSequences|RecentSetlists)$';                               Page = 'Files and saving';      Family = 'F01' }
        @{ Match = '^(PerformanceFolder|PerformanceFormat)$';                                               Page = 'Files and saving';      Family = 'F22' }
        @{ Match = '^(ClockOutputs|TimeCode|FollowClock|ClockSendsTempo)$';                                 Page = 'MIDI and studio';       Family = 'F18' }
        @{ Match = '^(PortsOff|TransposeSource|DefaultOutputName|DefaultOutputId|ApplyDeviceOffsets)$';     Page = 'MIDI and studio';       Family = 'F17' }
        @{ Match = '^(RemoteControlEnabled)$';                                                              Page = 'MIDI and studio';       Family = 'F19' }
        @{ Match = '^Metronome\w*$';                                                                        Page = 'Playback and performance'; Family = 'F12' }
        @{ Match = '^(StopAtSongEnd|RecallStatesAtNextBar)$';                                               Page = 'Playback and performance'; Family = 'F20' }
        @{ Match = '^(PlayChords|ShowAssistant)$';                                                          Page = 'Assistance';            Family = 'F11' }
        @{ Match = '^(ChordTheoryTerms|PlayChordsOnHover|KeyAndChordsInNewSequences)$';                     Page = 'Editing and display';   Family = 'F11' }
        @{ Match = '^SavedChordProgressions$';                                                             Page = 'Chords (not a page)';  Family = 'F11' }
    )

    # A stored value whose name is not the name of the function that reads it.
    Getters = @{
        TimelineScrollBar     = 'TimelineOverview'
        TimelineScrollBarPlace = 'TimelineBarAtTop'
        BarWidthTenths        = 'BarWidth'
        PerformanceFormat     = 'PerformanceAsClipFile'
        NoteNamesCustomFlats  = 'CustomBlackKeys'
        RecentSequences       = 'RecentSequencesText'
        RecentSetlists        = 'RecentSetlistsText'
        SavedChordProgressions = 'SavedProgressions'
        Style                 = 'StyleId'
        Theme                 = 'Theme'
        WindowBackdrop        = 'Backdrop'
    }

    # The plan's names for the 13 generators, in the order of the plan.
    Generators = @{
        Euclidean      = 'Euclidean rhythm'
        ChanceMelody   = 'Chance melody'
        Arpeggiator    = 'Arpeggiator'
        Strum          = 'Strum'
        BlockChords    = 'Block chords'
        Life           = 'Life'
        LifeDrums      = 'Life drums'
        Learn          = 'Learn'
        Words          = 'Words'
        Evolve         = 'Evolve'
        Infinity       = 'Infinity series'
        LSystem        = 'L-system'
        ChangeRinging  = 'Change ringing'
    }

    # The command IDs that are mapped (contracts.md section 3.1), with the one operation that every
    # way of starting each one calls. The script reads the mapped IDs from MappedCommandList in
    # AppCommand.cpp and checks that this list names the same IDs. A mapped ID was checked against
    # the source only. Whether the behavior still works is the Evidence column, not this.
    MappedOperations = @{
        'edit.undo'       = 'MainWindow::Undo, which takes back the last entry in the edit journal (EditJournal::Undo)'
        'edit.redo'       = 'MainWindow::Redo, which puts back the last entry taken back (EditJournal::Redo)'
        'file.new'        = 'MainWindow::NewDocument, which replaces the song through MainWindow::SwitchSong'
        'file.open'       = 'MainWindow::OpenFileAsync, which replaces the song through MainWindow::SwitchSong'
        'file.openRecent' = 'MainWindow::ShowRecentSequences, then MainWindow::OpenRecentSequence and MainWindow::OpenFileAsync'
        'file.openSample' = 'MainWindow::OpenSample, which replaces the song through MainWindow::SwitchSong'
        'file.save'       = 'MainWindow::SaveAsync(false), which completes after the captured song is written'
        'file.saveAs'     = 'MainWindow::SaveAsync(true), which chooses a path and completes after the captured song is written'
        'transport.playStop' = 'MainWindow::Play or MainWindow::Stop, selected from the requested state or the current playback state'
        'transport.stop'  = 'MainWindow::Stop, which stops playback and completes any active take'
        'record.record'   = 'MainWindow::StartRecording or MainWindow::StopRecording, selected from the requested state or the current recording state'
        'record.capture'  = 'MainWindow::CapturePlayed, which adds the heard messages as clips in one undo step'
        'file.importStandardMidiFile' = 'MainWindow::RunFileCommand selects a path, then ImportStandardMidiFileAsync appends through the existing importer'
        'file.importClipFile' = 'MainWindow::RunFileCommand selects a path, then ImportClipFileAsync uses the existing MIDI 2.0 clip reader'
        'file.importDawProject' = 'MainWindow::RunFileCommand selects a path, then ImportDawProjectAsync uses the existing project importer'
        'file.importMusicXml' = 'MainWindow::RunFileCommand selects a path, then ImportMusicXmlAsync uses the existing score importer'
        'file.importCapture' = 'MainWindow::RunFileCommand selects a path, then ImportCaptureAsync uses the existing capture importer'
        'file.importPaste' = 'MainWindow::PasteMessagesAsync uses the captured track and position through its clipboard read and layout dialog'
        'file.exportStandardMidiFile' = 'MainWindow::ExportStandardMidiFile uses seq::ExportStandardMidiFile and reports the file write result'
        'file.exportClipFiles' = 'MainWindow::ExportClipFiles uses seq::ExportTrackToClipFile for each playing track and reports any failed writes'
        'file.exportDawProject' = 'MainWindow::ExportDawProject uses the existing project writer and reports its result'
        'file.exportMusicXml' = 'MainWindow::ExportMusicXmlAsync refuses a stale song, writes a snapshot with seq::ExportMusicXml on a background thread, and lists anything the score left out'
        'file.exportLyrics' = 'MainWindow::ExportLyrics uses seq::WriteLrc and reports the file write result'
        'file.closeWindow' = 'RequestWindowClose uses the provider may-close policy; CheckSongClose rechecks drafts and any posted Save/Discard approval; completion comes from the actual outcome'
        'edit.cut' = 'MainWindow::RunEditCommand selects CopySelectedNotesAsync, CopySelectedChordsAsync or CopySelectedClips with cut=true; FinishClipboardCommand requires publication and a current target before removal; native text uses the shell lease'
        'edit.copy' = 'MainWindow::RunEditCommand selects CopySelectedNotesAsync, CopySelectedChordsAsync, CopyPatternLaneSteps or CopySelectedClips; failed publication reports a localized error; native text uses the shell lease'
        'edit.paste' = 'MainWindow::RunEditCommand preserves the pattern, chord, internal clip, note and Hooktheory paste routes; native text uses the shell lease'
        'edit.duplicate' = 'MainWindow::DuplicateSelectedClips resolves the captured placement IDs and uses seq::DuplicateClips'
        'edit.delete' = 'MainWindow::RunEditCommand uses ApplyRollEdit, EditPattern, DeleteSelectedChords or DeleteSelectedClips for the captured supported target; native text uses the shell lease'
        'edit.selectAll' = 'MainWindow::RunEditCommand uses the open roll, SelectAllChords or SelectAllClips for the captured target; native text uses the shell lease'
        'clipboard.pasteClipFile' = 'PasteNotesAsync or PasteChordsAsync with PasteFormat::ClipFile uses only the MIDI 2.0 clip reader'
        'clipboard.pasteStandardMidiFile' = 'MainWindow::PasteNotesAsync with PasteFormat::StandardMidiFile uses only the Standard MIDI reader'
        'clipboard.pasteMessages' = 'MainWindow::PasteNotesAsync with PasteFormat::Messages uses the existing note-text reader and PasteMessagesAsync fallback'
        'clipboard.pasteHooktheory' = 'MainWindow::PasteNotesAsync with PasteFormat::Hooktheory calls PasteHooktheoryText without another format fallback'
        'clipboard.pasteChords' = 'MainWindow::PasteChordsAsync with PasteFormat::Chords reads chord clip data or chord names, not Hooktheory data'
        'clipboard.pastePatternSteps' = 'MainWindow::PastePatternLaneSteps uses the captured lane and internal copy through EditPattern and seq::PasteLaneSteps'
        'clipboard.pasteAsNewPatternLane' = 'MainWindow::RunEditCommand uses PastePatternLaneSteps with the captured pattern: add a drum lane if there is room, or preserve the melodic single-lane paste fallback'
        'harmony.keyAndChords' = 'MainWindow::ShowHarmonyRow shows or creates the Key and chords row, and MainWindow::HideHarmonyRow hides it without removing its keys and chords, in one undo step; On picks a side, otherwise it toggles'
        'remote.remoteControl' = 'ApplicationCommandShell::Run(ShowRemoteControl) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the remote.control Settings tab (SettingsTabForCommand); the wire map stays unchanged'
        'record.recordPerformance' = 'MainWindow::SetRecordPerformance applies the requested state using the existing performance recorder'
        'provenance.sequenceInfo' = 'MainWindow::ShowSequenceInfo(root, context, complete) checks the captured version before display, then the host and same song; Save keeps background edits as its undo before-state and reports Commit failure without a second UI message'
        'clock.clock' = 'ApplicationCommandShell::Run(ShowClock) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the midi.clock Settings tab (SettingsTabForCommand)'
        'studio.setup' = 'ApplicationCommandShell::Run(ShowStudioSetup) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the midi.studioSetup Settings tab (SettingsTabForCommand) without requiring a song'
        'app.onlineHelp' = 'ApplicationCommandShell::Run(OnlineHelp) opens the existing public Sequencer tool guide'
        'app.about' = 'ApplicationCommandShell::Run(About) opens application information, separate from sequence information'
        'settings.set' = 'RunSettingsCommand coerces the catalog value, calls ApplySequencerSetting and notifies the Settings store only on Done'
        'settings.reset' = 'RunSettingsCommand applies catalog defaults through ApplySequencerSetting; tab reset skips the shared middle C default and stops on a refused step'
        'settings.alwaysOnTop' = 'RunSettingsCommand(SetAlwaysOnTop) calls AppearanceSettingsAdapter::Change without a journal entry; the active shell applies the main pin through DockManager::SetPinned'
        'app.alwaysOnTop' = 'Alias of settings.alwaysOnTop through RunSettingsCommand(SetAlwaysOnTop)'
        'harmony.romanNumerals' = 'RunSettingsCommand(SetRomanNumerals) calls AppearanceSettingsAdapter::Change with settings.showRomanNumerals, creating a Settings entry rather than a song edit'
        'harmony.chords' = 'MainWindow::OpenChordsPane calls OpenHarmonyPane(Chords): OpenShellPane(pane.chords), or OpenShellPanesTogether(pane.chords, pane.key) when neither is open; the row''s selection and the song do not change'
        'harmony.key' = 'MainWindow::OpenKeyPane calls OpenHarmonyPane(Key): OpenShellPane(pane.key), or OpenShellPanesTogether(pane.chords, pane.key) when neither is open; the row''s selection and the song do not change'
        'settings.open' = 'ApplicationCommandShell::Run(ShowSettings) opens or focuses the nonmodal Settings window'
        'transport.goToStart' = 'MainWindow::SetPosition(0) moves without scrolling; the Go-to-start button scrolls after success'
        'transport.goToSongEnd' = 'MainWindow::GoToSongEnd uses the existing song-end calculation and GoToTick visibility rule'
        'transport.stepBarBack' = 'MainWindow::StepBar(false) uses the current meter and previous bar calculation'
        'transport.stepBarForward' = 'MainWindow::StepBar(true) uses the current meter and next bar calculation'
        'transport.speedSlower' = 'MainWindow::StepPlaybackSpeed(-1) sets the live tempo scale one 5% step lower from the next beat; not saved, no undo step, unavailable while following another clock'
        'transport.speedFaster' = 'MainWindow::StepPlaybackSpeed(1) sets the live tempo scale one 5% step higher from the next beat; not saved, no undo step, unavailable while following another clock'
        'transport.speedNormal' = 'MainWindow::SetPlaybackSpeed(TempoScale::Normal) returns the live tempo scale to normal from the next beat; not saved, no undo step, unavailable while following another clock'
        'tempo.loop' = 'MainWindow::SetLoop applies the requested or toggled state through ApplyEngineSettings and refreshes the arrangement without song history'
        'tempo.tapTempo' = 'MainWindow::TapTempoNow reports timer acceptance; the existing FinishTapTempo commits the completed tempo change'
        'transport.positionDisplay' = 'MainWindow::ShowPositionEntry(root, context, complete) validates the captured host and song, parses the current meter and reports the actual dialog outcome'
        'track.addTrack' = 'MainWindow::AddTrack(false, context) uses the captured primary arrangement track for destination and insertion through the existing EditTracks operation'
        'arrange.deleteSelection' = 'MainWindow::RunEditCommand preserves captured tempo/automation, harmony, meter, notes and placement priority, with document/version checks before the existing deletion helpers'
        'eventlist.eventList' = 'MainWindow::OpenShellPane(pane.eventList) opens or focuses the retained Event list through the guarded shell transition'
        'automation.drawLine' = 'MainWindow::RunLaneShapeCommand(false) finds the selected automation lane, then ShowLaneShapeDialog checks the captured song before and after the dialog and writes the points with seq::ApplyLaneLine in one undo step'
        'automation.fillWithShape' = 'MainWindow::RunLaneShapeCommand(true) finds the selected automation lane, then ShowLaneShapeDialog checks the captured song before and after the dialog and writes the points with seq::ApplyLaneFill in one undo step'
        'stage.stageView' = 'MainWindow::RunStageF11 uses the captured originating focus to open or focus Stage, or toggle its full-screen presentation'
        'layout.load' = 'MainWindow::RunShellLayoutCommand resolves Name through LayoutStore and calls ApplyShellLayout; the command keeps the captured host and exact transition result'
        'layout.reset' = 'MainWindow::RunShellLayoutCommand applies the startup default through ApplyShellLayout without replacing a failed last-layout read'
        'stage.editSetlist' = 'MainWindow::ShowSetlist(root, context, complete) captures the shell target and document, runs the existing ShowSetlistDialog and reports its actual outcome'
        'lyrics.editLyrics' = 'MainWindow::ShowLyricsEditor(root, context, complete) checks the captured document before and after the dialog, then applies through the existing ApplyLyrics'
        'perform.performanceSettings' = 'ApplicationCommandShell::Run(ShowPerformanceSettings) maps to ShellCommandHandler::SettingsTab, and OpenShellSettingsTab opens the files.performanceRecording Settings tab (SettingsTabForCommand) without requiring a song'
        'studio.setTransposeSource' = 'MainWindow::ShowSetTransposeSource(root, context, false, complete), the existing dialog that the MIDI Mixer transpose menu also calls'
        'harmony.askAssistant' = 'MainWindow::ShowSongAssistant(root, context, complete) checks the captured host and song before and after the dialog, then applies through ApplySongPlan; refused with AssistantOffMessageKey while the AI assistant setting is off'
        'arrange.launcher' = 'MainWindow::SetLauncherVisible sets this window''s Launcher toolbar button, scene header and columns and the ShowLauncher app setting; On picks a side, otherwise it toggles; refused during a drag'
        'app.commandPalette' = 'MainWindow::ShowCommandPalette keeps the context it was opened in, lists mapped commands through FindCommands with AppCommandBindings::Enablement in that context, and runs the choice with InvokeApplicationCommandInContext after the flyout closes; Ctrl+Shift+P by default'
        'script.run' = 'MainWindow::ShowScriptEditor opens or focuses pane.script; its Run action uses a bounded CommandScript and the existing typed request policy in the captured document'
        'script.stop' = 'MainWindow::RunApplicationCommand calls CommandScript::Cancel; completed edits remain, and a busy command may finish'
    }
}
