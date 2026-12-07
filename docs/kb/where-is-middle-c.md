---
layout: kb
title: Where is Middle C?
description: What the Windows MIDI tools call note 60, how that compares with other music apps, and how to change it.
audience: everyone
categories:
  - Getting Started
---

## Middle C is note 60

Every MIDI app agrees that middle C is note number 60. They don't agree on its name. Some call it C3, some C4, and a few C5. The note is the same in every case. Only the octave number in its name changes.

So if a manual says "C4" and a Windows MIDI tool says "C3", they may mean the same key. When in doubt, go by the note number.

## What the Windows MIDI tools use

The Windows MIDI tools call middle C **C3**, the same as the Windows MIDI Services API. That's the Yamaha convention, and many music apps use it too. With C3 as middle C, note 0 is C-2 and note 127 is G8.

If you're used to another name, you can change it. You can pick:

- **C3 (Yamaha)**, the default
- **C4 (Roland)**, where note 0 is C-1
- **C5**, where note 0 is C0

This only changes the names the tools show and the names you can type. It never changes the notes they send.

## Change it for every tool

1. Open **Settings** in any tool that shows note names, such as Windows MIDI Glass, MIDI Keyboard, MIDI Monitor, Windows MIDI Multitool, Windows MIDI Patchbay, the MIDI Player, Windows MIDI Explorer or the Windows MIDI Sequencer.
2. Under **Middle C**, pick a name in **Default for all Windows MIDI tools**.

The tool you're in changes right away. Other tools that are open now pick up the new default the next time you start them.

The `midi` console uses the same default.

## Change it for one tool

Under **Middle C** in a tool's **Settings**, pick a name in **In this app**. Pick **Use the default** to have the tool follow the default again.

This is handy if you use one tool next to an app that names notes another way. For example, you might set MIDI Monitor to C4 to match a DAW, and keep everything else at C3.

## Where the setting is kept

The settings are saved in the registry for your Windows account. You don't need to edit the registry: the **Middle C** settings in each tool do it for you. This is here for people who set up many PCs with a script.

| What | Registry key | Value |
| --- | --- | --- |
| The default for every tool | `HKEY_CURRENT_USER\Software\Microsoft\Windows MIDI Services\Tools` | `DefaultMiddleCOctave` |
| One tool's own choice | `HKEY_CURRENT_USER\Software\Microsoft\Windows MIDI Services\Tools\<tool>` | `OverrideMiddleCOctave` |

Both are `REG_DWORD` values, and the only valid numbers are `3`, `4` and `5`. Leaving a value out is fine: without `OverrideMiddleCOctave` a tool uses the default, and without `DefaultMiddleCOctave` the default is C3. Any other number is ignored, and the tool's **Settings** says the value isn't valid.

The `<tool>` keys are `midiglass`, `midikeyboard`, `midi2monitor`, `midimultitool`, `midipatchbay`, `midiplayer`, `midiexplorer`, `midisequencer` and `midiconsole`.

For example, this makes C4 the default for every tool:

```
reg add "HKCU\Software\Microsoft\Windows MIDI Services\Tools" /v DefaultMiddleCOctave /t REG_DWORD /d 4 /f
```

## What other apps call middle C

These are the names each app uses for note 60 when you first install it. Many of them let you change it, the same way the Windows MIDI tools do. The ones marked (Unverified) are from memory and haven't been checked against the app's current manual.

| App | Default name for note 60 |
| --- | --- |
| Windows MIDI Services (API and tools) | C3 |
| Logic Pro | C3 |
| Cubase and Nuendo | C3 |
| Ableton Live | C3 |
| Studio One | C3 |
| FL Studio | C5 |
| Cakewalk and Sonar | C5 |
| Pro Tools | C3 (Unverified) |
| Bitwig Studio | C3 (Unverified) |
| REAPER | C4 (Unverified) |
