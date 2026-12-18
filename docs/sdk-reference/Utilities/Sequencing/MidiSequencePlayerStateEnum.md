---
layout: sdk_reference_page
title: MidiSequencePlayerState
namespace: Windows.Devices.Midi2.Utilities.Sequencing
type: enum
description: What a sequence player is currently doing
---

`MidiSequencePlayerState` is the `State` of a [`MidiSequencePlayer`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequencePlayer/), and is also carried in [`MidiSequencePlayerPosition`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequencePlayerPosition/).

## Values

| Value | Numeric Value | Description |
| ----- | ------------- | ----------- |
| `NoSequence` | `0` | No sequence is loaded |
| `Stopped` | `1` | A sequence is loaded but isn't playing. Stopping returns to the start, but you can seek to a different position before playing |
| `Playing` | `2` | Messages are being scheduled and sent |
| `Paused` | `3` | Playback is paused, and the current position is kept |

## Remarks

Read `State` after `SetSequenceAsync`, since it doesn't raise `StateChanged`. `SilenceAllNotes` doesn't change the state. When playback reaches the end of a sequence, the player returns to `Stopped` and raises `PlaybackEnded`, then `StateChanged`.
