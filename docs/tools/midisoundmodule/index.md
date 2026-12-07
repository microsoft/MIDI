---
layout: tools_page
title: Windows MIDI Sound Module
tool: midisoundmodule
description: Turn SoundFont 2 sound banks into synths that any MIDI app on your PC can play
icon: /assets/images/midisoundmodule.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Sound Module turns SoundFont 2 sound banks (`.sf2` files) into synths that every MIDI app on your PC can play. Each synth you add shows up as its own MIDI device, so a DAW, a notation app, a MIDI file player or the [MIDI Console]({{ site.baseurl }}/tools/console/) sees it like any other instrument.

A sound module is an instrument with no keys: MIDI goes in, and sound comes out. That's exactly what each synth in this app is. You can run several at once, each with a different bank, and they all play through one audio device.

## You supply the sound banks

**The app doesn't come with any sound banks.** You need to find and download the `.sf2` files you want to use.

**Getting sound banks is your responsibility.** Many are free, and many are sold. Each one has its own license, and some limit how you can use the sounds, for example in music you publish. Read the license before you use a bank, and only use banks you have the right to use.

**Microsoft doesn't endorse, recommend or support any source of sound banks, or any particular bank.** We don't check them for quality or safety. The app treats every file as untrusted, and a damaged file shows an error instead of crashing the app, but you should still only download files from places you trust.

## Quick start

![The Windows MIDI Sound Module window with three synths, and numbered callouts on the Add synth button, a synth card, a card's status, a card's volume and on and off switch, the audio line, the Silence all button, and the settings button]({{ site.baseurl }}/assets/images/midisoundmodule-quick-start.png)

1. **Add synth** makes a synth from a `.sf2` file anywhere on your PC. You can also drag one or more `.sf2` files onto the window, and the app makes a synth from each one.
2. **Each card is a synth.** Apps show the card's name in their list of MIDI devices.
3. **The status** says **Ready for apps to use** once the bank has loaded, and **In use by an app** while an app has the synth open. Big banks take a moment to load.
4. **The volume and the on and off switch** belong to that synth only.
5. **The audio line** shows which audio device the synths play through, or why they can't. If you don't hear anything, look here first.
6. **Silence all** stops every note on every synth.
7. **Settings** holds the audio output and app options.

Once a card says it's ready, open the app you want to play from, choose the synth from its list of MIDI devices, and play.

## Your synths

Each synth gets a card in the window. From top to bottom, a card shows:

- **The name.** Apps show this name in their list of MIDI devices. It starts as the name of the bank's file.
- **The bank file.** Point at it to see the full path.
- **How many programs and drum kits** the bank has, and the name the bank gives itself.
- **What the synth is doing.** It's loading, ready, in use by an app, or there's a problem with the bank. A warning icon means some of the bank couldn't be used, but the rest still plays.
- **The volume** for this synth, from -60 dB to +12 dB. Use it to even out banks that are louder or quieter than each other.
- **The on and off switch**, and how many notes are playing right now. Turning a synth off takes its MIDI device out of Windows until you turn it on again.

The **...** button on a card has three more choices:

- **Rename** changes the name apps see. Keep it short: some older apps cut names off at 31 characters.
- **Show in File Explorer** opens the folder the bank is in.
- **Remove** takes the synth out of the app and out of Windows. The bank file isn't deleted.

You can use the same bank for more than one synth, for example to play it from two apps at once with a different volume for each. Each synth needs its own name, so the app adds a number to the end. You can have up to 64 synths.

**Silence all**, at the bottom of the window, stops every note on every synth right away. Reach for it when a note gets stuck.

## What the synths understand

Every synth listens on group 1, on all 16 channels. Most apps never need more than that.

**MIDI 1.0 and MIDI 2.0.** The synths play both. With MIDI 2.0, an app can send higher-resolution velocity and controllers, choose a bank and program in one message, and bend or shape each note on its own. A MIDI 2.0 note can also carry an exact pitch, which plays even between the keys.

**General MIDI 2 drum channels.** Channel 10 plays drums, as it does on most General MIDI instruments. Any channel can switch between drums and melody with a bank select: MSB 120 picks a drum kit, and MSB 121 picks a melodic program. Drum channels ignore the things that don't make sense for drums, like pitch bend and modulation.

**MIDI-CI.** The synths answer the same MIDI Capability Inquiry messages as the built-in General MIDI synthesizer. An app that asks can get the list of programs and drum kits in the bank, by name, and the controllers each channel responds to. [Windows MIDI Keyboard]({{ site.baseurl }}/tools/midikeyboard/) uses this to fill in its program list, and [How to read a device's patch list]({{ site.baseurl }}/kb/how-to-read-a-device-patch-list/) explains how it works.

**Drum note map.** Every channel that plays a drum kit also says it supports the MIDI-CI Default Drum Note Map profile. That's the standard General MIDI layout of drums on notes, such as the bass drum on note 36 and the snare on note 38. An app can ask a drum channel which of the notes from 27 to 88 have a sound in the loaded bank, and [Windows MIDI Explorer]({{ site.baseurl }}/tools/midiexplorer/) shows the answer by note number and drum name. The profile stays on for as long as the channel plays a drum kit. It can't be turned off, or turned on for a melody channel. The bank you load decides which drums are there, so a bank whose kits don't follow the General MIDI layout will still say they do.

## Settings

The gear button at the top right opens settings.

**Audio output** chooses where the sound goes:

- **Device** is the audio device the synths play through. **Windows default** follows whatever device Windows is using for sound.
- **Mode** is **Shared** or **Exclusive**. Shared mode lets other apps play sound through the same device at the same time. Exclusive mode has the lowest latency, which is the delay between a key press and the sound, but no other app can make sound through that device while a synth plays.
- **Exclusive mode buffer** is 3, 5, 10, 20 or 40 ms. Smaller is quicker to respond, but if you hear clicks or dropouts, choose a bigger one.

The app lets go of the audio device 5 seconds after the last note stops, so other apps can use it, and opens it again when the next note arrives.

**App** controls how the app runs:

- **Start with Windows** makes your synths ready for other apps as soon as you sign in.
- **Keep running in the notification area** keeps your synths available when you close or minimize the window. To exit, use the icon in the notification area.
- **Start minimized** starts the app without showing its window.

The rest of the settings choose the app's theme and window background, the same as in the other MIDI tools. The pin button next to the settings button keeps the window above your other windows.

## The notification area icon

When the app is running in the notification area, its icon lists your synths. From there you can turn synths on and off, silence them all, open the window, or exit. Point at the icon to see how many synths are on.

When you exit the app, its synths leave Windows. If an app is using one of them, the Sound Module asks before it closes, because that app loses its sound.

## Starting from the command line

```
midisoundmodule.exe [--minimized]

  --minimized   Optional. Start without showing the window.
```

## What it doesn't do yet

- **SoundFont 3 banks**, which have compressed samples, don't load yet. The card says so when you pick one.
- **DLS banks** don't load.
- **ASIO** output isn't available. The synths play through Windows audio, in shared or exclusive mode.

## When something goes wrong

**The app says Windows MIDI Services isn't available.** Each synth is a MIDI device made by Windows MIDI Services, so the MIDI service has to be running. If your PC is set to Legacy API mode, the service doesn't run and the app can't make synths. [How to change the API mode]({{ site.baseurl }}/kb/how-to-change-api-mode/) explains the choice. [MIDI Troubleshooting and Repair]({{ site.baseurl }}/tools/miditroubleshooter/) can help with other service problems.

**A card says the file isn't a SoundFont 2 bank, or it's damaged.** The file is the wrong kind, or it was cut short or changed. Try downloading it again.

**A card says it can't find the sound bank file.** The file was moved, renamed or deleted after you added it. Remove the synth and add it again from the new place.

**The line at the bottom says another app is using the audio device in exclusive mode.** Close the other app, choose a different audio device, or switch the Sound Module to shared mode.

## Learn more

- [Windows MIDI Keyboard]({{ site.baseurl }}/tools/midikeyboard/) to play a synth without plugging anything in
- [Windows MIDI Player]({{ site.baseurl }}/tools/midiplayer/) to hear a MIDI file through a synth
- [Windows MIDI Patchbay]({{ site.baseurl }}/tools/midipatchbay/) to play several synths from one controller
- [MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/) to see what an app is sending to a synth

## Trademarks

SoundFont is a registered trademark of Creative Technology Ltd. Windows MIDI Sound Module plays files in the SoundFont 2 format. It isn't made or endorsed by Creative Technology Ltd.

## App provenance

This app was coded by AI using GitHub Copilot, guided by Pete Brown.
