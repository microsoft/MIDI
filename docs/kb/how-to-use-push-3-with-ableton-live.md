---
layout: kb
title: How to use Push 3 with Ableton Live on Windows 11
description: Rename two of Push 3's MIDI 1.0 ports so Ableton Live can find it
audience: everyone
categories:
  - Troubleshooting
---

When you plug Ableton Push 3 into a Windows 11 PC with Windows MIDI Services, Ableton Live may not find it. Live is open, but the Push keeps showing "Connect Push to a computer and open Live to make music". You can fix this in a couple of minutes by renaming two of the Push's ports in the MIDI Settings app.

## Why this happens

Live finds Push 3 by looking at the names of the MIDI 1.0 ports on your PC. It doesn't just look for a name that contains "Ableton Push 3". The name has to match one of a few exact forms, or Live skips the port.

Windows MIDI Services gives MIDI 1.0 ports clearer names than older versions of Windows did. Windows apps can only show 31 characters of a port name. One of the Push's ports, `Ableton Push 3 MIDI External Port`, is too long. So Windows drops the word "MIDI" and names the ports `Ableton Push 3 Live Port`, `Ableton Push 3 User Port` and `Ableton Push 3 External Port`. Those names are easy to read, but `Ableton Push 3 Live Port` isn't one of the forms Live looks for.

The **Live Port** is the one that matters. Live uses it to talk to the Push. We rename the **User Port** too, so the two names stay consistent. The **External Port** keeps its name.

For more about how Windows picks these names, see [How MIDI 1.0 port names are generated]({{ site.baseurl }}/kb/how-midi1-port-names-are-generated/).

## Step 1: Open Ableton Push 3 in MIDI Settings

Plug in your Push 3 and open the MIDI Settings app. Find **Ableton Push 3** in the list of endpoints and click it. A panel opens with the device's details and its MIDI 1.0 ports.

![Ableton Push 3 details in MIDI Settings](push3-live-step-1-device-details.png)

Choose **Customize**.

## Step 2: Open the port names

In the **Customize endpoint** dialog, leave the name as it is. Under **MIDI 1.0 port names**, choose **Edit port names...**.

![The Customize endpoint dialog](push3-live-step-2-customize-endpoint.png)

## Step 3: Rename the Live and User ports

The port names dialog lists the inputs first, then the outputs. Type these names in the **Your own name** column, in both lists:

| Group | Port | Your own name |
| --- | --- | --- |
| 1 | Live Port | `Ableton Push 3 MIDI Live Port` |
| 2 | User Port | `Ableton Push 3 MIDI User Port` |
| 3 | External Port | Leave it empty |

Type each name exactly as shown, with the same capital letters and spaces. Don't add parentheses or anything else. Live won't recognize the port if even one character is different.

![The MIDI 1.0 port names dialog with the new names typed in](push3-live-step-3-port-names.png)

Choose **Save** in the port names dialog, then choose **Save** in the **Customize endpoint** dialog.

The port names dialog says "Renaming takes effect on the next service restart". You don't need to restart anything for the Push, though. The new names are used as soon as you save.

## Step 4: Check that Live connects

If Live is already open, it connects to the Push a few seconds after you save. The Push switches into its normal control mode, the same as it does on any other computer. If Live isn't open yet, start it and it'll find the Push.

If the Push still shows "Connect Push to a computer and open Live to make music", open the device in MIDI Settings again. Check that the input and the output for the Live port both show `Ableton Push 3 MIDI Live Port` as the current name. If they still show the old names, unplug the Push, plug it back in, and wait for Live to find it.

## Your names stay with the Push

Push 3 reports a serial number to Windows, so your new names stay with it when you plug it into a different USB port. You only need to do this once on each PC.
