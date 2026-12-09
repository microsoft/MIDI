# Sequencer feature ledger: summary

This file is made by `New-FeatureLedger.ps1`. Do not edit it by hand.

## Rows by family and kind

| Family | Title | Total | xaml-handler | xaml-accelerator | key | code-menu | resw-menu | resw-undo | setting | remote | generator | hand |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| F01 | Documents | 20 | 9 | 5 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 2 |
| F02 | Imports | 8 | 6 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 0 |
| F03 | Exports | 4 | 4 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| F04 | Track organization | 39 | 16 | 0 | 1 | 10 | 1 | 10 | 0 | 0 | 0 | 1 |
| F05 | Arrangement | 87 | 8 | 0 | 15 | 26 | 2 | 28 | 0 | 0 | 0 | 8 |
| F06 | Timeline navigation and transport | 31 | 9 | 0 | 6 | 2 | 0 | 0 | 11 | 0 | 0 | 3 |
| F07 | Piano roll | 39 | 12 | 0 | 13 | 0 | 0 | 0 | 11 | 0 | 0 | 3 |
| F08 | Note tools | 86 | 9 | 0 | 0 | 51 | 0 | 26 | 0 | 0 | 0 | 0 |
| F09 | Pattern editor | 74 | 12 | 0 | 12 | 20 | 2 | 27 | 0 | 0 | 0 | 1 |
| F10 | Generators | 44 | 8 | 0 | 0 | 5 | 2 | 4 | 0 | 0 | 13 | 12 |
| F11 | Harmony | 38 | 4 | 0 | 0 | 13 | 1 | 18 | 2 | 0 | 0 | 0 |
| F12 | Tempo, meter and automation | 49 | 6 | 0 | 2 | 18 | 3 | 12 | 7 | 0 | 0 | 1 |
| F13 | Recording and capture | 8 | 2 | 0 | 1 | 2 | 0 | 3 | 0 | 0 | 0 | 0 |
| F14 | Keep played notes in key or chord | 2 | 1 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 |
| F15 | MIDI Mixer | 5 | 2 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 1 |
| F16 | Devices and sounds | 4 | 3 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 |
| F17 | Studio setup | 9 | 3 | 0 | 0 | 0 | 0 | 0 | 5 | 0 | 0 | 1 |
| F18 | Clock and sync | 5 | 1 | 0 | 0 | 0 | 0 | 0 | 4 | 0 | 0 | 0 |
| F19 | Remote control | 29 | 1 | 0 | 0 | 0 | 0 | 0 | 1 | 26 | 0 | 1 |
| F20 | Live performance | 61 | 10 | 0 | 0 | 17 | 7 | 21 | 2 | 0 | 0 | 4 |
| F21 | Stage view and setlists | 19 | 6 | 0 | 7 | 5 | 0 | 0 | 0 | 0 | 0 | 1 |
| F22 | Performance recording | 8 | 6 | 0 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 |
| F23 | Lyrics | 8 | 1 | 0 | 0 | 4 | 0 | 2 | 0 | 0 | 0 | 1 |
| F24 | Event list | 4 | 1 | 1 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 0 |
| F25 | Clipboard | 16 | 1 | 0 | 3 | 6 | 0 | 6 | 0 | 0 | 0 | 0 |
| F26 | Provenance | 2 | 1 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 0 |
| F27 | Application behavior | 53 | 5 | 0 | 2 | 0 | 0 | 14 | 11 | 0 | 0 | 21 |
| Total | | 752 | 147 | 6 | 62 | 179 | 18 | 180 | 60 | 26 | 13 | 61 |

## Rows by owner

| Owner | Role | Rows |
| --- | --- | ---: |
| B | Shell and integration | 49 |
| C | Application and commands | 303 |
| D | Settings and shortcuts | 65 |
| E | Clip editors | 250 |
| F | Mixer, Event list and Stage view | 85 |

## Evidence status

| Status | Rows |
| --- | ---: |
| not yet checked | 752 |
| checked in old UI | 0 |
| checked in new UI | 0 |
| not applicable | 0 |

## Command IDs

Where each row's command ID comes from. `auto` and `curated` IDs are candidates. A `mapped` ID is in `MappedCommandList` in `AppCommand.cpp`, and every way of starting it calls the one operation named below. That was checked against the source only. Whether the behavior still works is the evidence status above.

| Source | Rows |
| --- | ---: |
| auto | 635 |
| curated | 89 |
| mapped | 28 |

| Mapped ID | Operation | Rows |
| --- | --- | ---: |
| `edit.undo` | MainWindow::Undo, which takes back the last entry in the edit journal (EditJournal::Undo) | 2 |
| `edit.redo` | MainWindow::Redo, which puts back the last entry taken back (EditJournal::Redo) | 2 |
| `file.new` | MainWindow::NewDocument, which replaces the song through MainWindow::SwitchSong | 2 |
| `file.open` | MainWindow::OpenFileAsync, which replaces the song through MainWindow::SwitchSong | 2 |
| `file.openRecent` | MainWindow::ShowRecentSequences, then MainWindow::OpenRecentSequence and MainWindow::OpenFileAsync | 2 |
| `file.openSample` | MainWindow::OpenSample, which replaces the song through MainWindow::SwitchSong | 1 |
| `file.save` | MainWindow::SaveAsync(false), which completes after the captured song is written | 3 |
| `file.saveAs` | MainWindow::SaveAsync(true), which chooses a path and completes after the captured song is written | 2 |
| `transport.playStop` | MainWindow::Play or MainWindow::Stop, selected from the requested state or the current playback state | 4 |
| `transport.stop` | MainWindow::Stop, which stops playback and completes any active take | 2 |
| `record.record` | MainWindow::StartRecording or MainWindow::StopRecording, selected from the requested state or the current recording state | 4 |
| `record.capture` | MainWindow::CapturePlayed, which adds the heard messages as clips in one undo step | 2 |

## Generators

13 kinds found in the source: Euclidean rhythm, Chance melody, Arpeggiator, Life, Life drums, Learn, Words, Evolve, Infinity series, L-system, Change ringing, Strum, Block chords.

## Things the script could not place

None.

## Resource keys not found by the scanner

The scanner didn't find 281 of 3354 keys in Resources.resw in any source file or x:Uid. That doesn't mean they're unused: code can build a key name at run time and look it up. Don't remove them because of this list. They're listed so they aren't lost, and they aren't part of the ledger.

`BlockRhythmBarHelp`, `BlockRhythmBeatHelp`, `BlockRhythmChordChangeHelp`, `BlockRhythmPatternHelp`, `BlockRhythmStepHelp`, `BlockVoicingAsWrittenHelp`, `BlockVoicingCloseHelp`, `BlockVoicingDrop2Help`, `BlockVoicingOpenHelp`, `ControllerName1`, `ControllerName10`, `ControllerName11`, `ControllerName2`, `ControllerName4`, `ControllerName5`, `ControllerName64`, `ControllerName65`, `ControllerName66`, `ControllerName67`, `ControllerName7`, `ControllerName71`, `ControllerName72`, `ControllerName73`, `ControllerName74`, `ControllerName8`, `ControllerName91`, `ControllerName93`, `ControllerName94`, `DecodeLabelAttribute`, `DecodeLabelBank`, `DecodeLabelBend`, `DecodeLabelBytes`, `DecodeLabelController`, `DecodeLabelForm`, `DecodeLabelFrame`, `DecodeLabelFunctionBlock`, `DecodeLabelIndex`, `DecodeLabelKeySignature`, `DecodeLabelName`, `DecodeLabelNote`

And 241 more.

## Notes

- No family or owner for the file SequencerTypes.idl.

