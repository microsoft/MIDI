---
layout: tools_page
title: Windows MIDI SysEx Utility
tool: midisysextool
description: Send System Exclusive files to a device, and capture dumps back to disk
icon: /assets/images/midisysextool.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

The Windows MIDI SysEx Utility sends System Exclusive files to an instrument and captures System Exclusive data coming back from one. Although not intended to be a fully-featured librarian, it covers most of what people mean by "patch librarian" jobs: loading a bank of sounds you downloaded, backing up the sounds you've made, applying a firmware update, or capturing a dump to send to a manufacturer's support desk.

System Exclusive, usually written SysEx, is the part of MIDI that manufacturers use for anything the standard messages don't cover. Because the contents are specific to each device, this tool doesn't try to interpret them. It moves the bytes accurately, shows you exactly what went past, and lets you save them.

## Quick start

![The Windows MIDI SysEx Utility window ready to send, with numbered callouts on the MIDI device and Group lists, the Task buttons, the file box and Browse button, the transfer settings, the Send button, and the status line]({{ site.baseurl }}/assets/images/midisysextool-quick-start.png)

1. **MIDI device** and **Group** choose the instrument to send to or receive from.
2. **Task** switches between **Send a file** and **Receive**. The rest of the window changes to match, so you only ever see the controls for the job you're doing.
3. **Browse** picks the `.syx` file to send.
4. **Packets per transfer** and **Delay between transfers** slow the transfer down for older instruments. The defaults suit most gear.
5. **Send** starts the transfer. It changes to **Cancel** while the transfer runs.
6. **The status area** in the middle of the window tells you what's still missing before you can send, then shows how far along the transfer is.

## Sending a SysEx file to a device

1. Pick the instrument from the **MIDI device** list, and a **Group**.
2. Select **Browse** and choose the `.syx` file you want to send. Only binary SysEx files are supported.
3. Select **Send**.

The status area in the middle of the window shows how far along the transfer is: a percentage, a progress bar, the bytes read from the file, and the UMP packets sent to the device. While a transfer is running, the Send button becomes **Cancel**.

When the transfer ends, the result stays on screen until you choose another file or send again. **Send complete** means every byte left your PC. MIDI has no way to confirm delivery, so check the instrument to make sure it took the data.

### What's in the file

As soon as you choose a file, the utility reads it and shows what's inside, under the file name. Nothing is sent until you select **Send**.

| Field | What it tells you |
|---|---|
| **SysEx ID** | Who the data is for. That's a manufacturer's name and ID, such as Yamaha (43), or a Universal SysEx type for messages every device understands. If the messages in the file use different IDs, it says **Multiple**. |
| **Device ID** | For Universal SysEx only. 7F means all devices. |
| **Message type** | For Universal SysEx only. The kind of message, such as General Information or MIDI Tuning Standard, with its sub-IDs. |
| **Bytes after the ID** | For a manufacturer's SysEx only. The bytes that follow the ID in every message. Manufacturers usually put a device ID and a model ID here, but each one lays them out differently, so the utility shows the bytes rather than guessing what they mean. Your instrument's manual will tell you. |
| **SysEx messages** | How many complete messages, each starting with F0 and ending with F7, the file holds. |
| **Data bytes** | The bytes between each F0 and F7, added up. |
| **File size** | The size of the whole file. |
| **Largest message** | The longest single message, F0 and F7 included. Some older instruments can only take messages up to a certain size. |

> The file must hold only complete SysEx messages, each starting with an F0 byte and ending with an F7 byte. If it doesn't, the utility tells you what's wrong and where, by byte number, and won't send it. Real-time bytes such as clock are allowed anywhere.

Sending is not instant, and it shouldn't be. Older instruments have small buffers and slow processors, and a dump that arrives faster than the device can store it is simply lost, usually without any complaint from the device. That's what the two boxes are for.

| Setting | What it does |
|---|---|
| **Packets per transfer** | How many UMP SysEx packets are handed to the device at once. Default 64, which results in up to 384 (64 x 6) data bytes. |
| **Delay between transfers (ms)** | How long to wait between one batch and the next. Default 5. This is in milliseconds, so 1000 = 1 second. |

If a transfer to an old synth fails, or the device ends up with garbage in it, lower **Packets per transfer** and raise **Delay between transfers**, then try again. Modern gear generally doesn't need either changed. Both settings are remembered.

> If a device asks you to put it into a "receive bulk dump" or "MIDI receive" mode before you
> send, do that first. Many instruments ignore incoming SysEx entirely until you do.

## Receiving a dump from a device

1. Pick the instrument and group.
2. Select **Receive**.
3. Select **Start receiving**.
4. Tell the instrument to send its dump, using whatever its own front panel calls that.

Data appears as it arrives.

![Data arriving on the receive page]({{ site.baseurl }}/assets/images/midisysextool-receive.png)

Each row is one Universal MIDI Packet, which is how the data really travels on a modern Windows MIDI system.

| Column | What it tells you |
|---|---|
| **Message** | A running count of the messages received |
| **UMP words** | The two 32 bit words of the packet, exactly as they arrived |
| **System Exclusive bytes** | The MIDI 1.0 SysEx bytes those words carry, up to six per packet |

The coloring is there so you can find the shape of a dump at a glance:

- **Green** marks framing: the `F0` that opens a message, the `F7` that closes it, and the words of the packets that carry them. A dump of many patches shows a green row wherever one patch ends and the next begins.
- **Normal text** is the data in between.
- **Red** marks a message that arrived out of sequence, such as a packet claiming to start a message while one is already open. If you see red, something went wrong on the wire.

![The end of a dump, with the closing F7]({{ site.baseurl }}/assets/images/midisysextool-receive-end.png)

The status line at the bottom keeps a running count of bytes and complete messages. It also warns you when something isn't right:

- **The last message has no closing F7 byte yet** means the dump is still in progress, or the device stopped part way through. Wait a moment; if it stays that way, the transfer was interrupted.
- **This data may have errors** appears when bytes turned up that aren't allowed inside a System Exclusive message. Real time messages such as clock are ignored, because instruments are allowed to send those in the middle of a dump, but anything else means the dump was cut short by something.

Very large dumps are only shown up to the first 20,000 messages, to keep the window responsive. Saving still writes every byte, so nothing is lost.

Select **Stop receiving** when the instrument has finished.

## Saving what you received

**Save** writes the received bytes to a `.syx` file. This is the exact data that arrived, so a file saved here can be sent straight back to the instrument later.

**Clear** empties the list and starts a fresh capture.

Both the Save dialog and the Browse dialog open in your System Exclusive library folder, so your patches and backups collect in one place instead of scattering across your Downloads folder.

## Settings

The gear button in the title bar opens the settings.

![The settings panel]({{ site.baseurl }}/assets/images/midisysextool-settings.png)

**Theme** sets whether the app follows your Windows light or dark mode, or ignores it.

**Window background** picks between Solid, Mica, and Acrylic. Mica and Acrylic pick up colors from your desktop; Acrylic is the one that lets what's behind the window show through. Tick **Use a custom background color** to choose your own color, which is a quick way to tell two copies of the utility apart when you have one sending and one receiving.

**System Exclusive library folder** is where the file dialogs start. It defaults to a `SysEx Library` folder in your Documents, and is created for you if it isn't there.

**Receive buffer size (KB)** is how much room is set aside for an incoming dump before the buffer has to grow. The default of 256 KB is comfortably more than a typical patch bank. Raise it if you routinely capture something very large, such as a firmware image, and you'd rather it not have to resize part way through. Nothing is lost either way; this only affects how the capture is stored.

## Two copies at once

Nothing stops you running the utility twice. One copy receiving from a device and another sending to a different one is a normal way to move a bank between two instruments, and it's also the easiest way to check that a file survives a round trip intact.

The pin button next to the window's minimize button keeps the utility above your other windows.

## Starting from the command line

The utility can open with the device and the file already chosen, so another app or a shortcut can hand you a window that's ready to send:

```
midisysextool.exe [endpoint device id] [options]

  [endpoint device id]   Optional. The full endpoint device id of the device to
                         send to or receive from.

  --group, -g  number    Optional. The group number, 1 through 16, to use.
                         Only valid when an endpoint device id is supplied.

  --file, -f   path      Optional. A .syx file to load into the send page.
```

For example:

```
midisysextool.exe "\\?\swd#midisrv#midiu_bloop_basic_def#{e7cce071-3c03-423f-88d3-f1045d02552b}" --group 1 --file "C:\Users\Pete\Documents\SysEx Library\rom1a.syx"
```

You can find the endpoint device id for a device using the [MIDI Console]({{ site.baseurl }}/tools/console/) or the [MIDI Settings app]({{ site.baseurl }}/tools/settings/).

## App provenance

This app was ported to C++ by AI from the original C# MIDI Settings app coded by Pete Brown. It has been extensively modified using GitHub Copilot since that time. Underlying API originally coded by Pete Brown and modified in the same way.
