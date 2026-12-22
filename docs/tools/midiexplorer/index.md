---
layout: tools_page
title: Windows MIDI Explorer
tool: midiexplorer
description: Send MIDI messages and MIDI-CI requests by hand, and see exactly what comes back
icon: /assets/images/midiexplorer.png
categories:
  - General Purpose MIDI Tools
---

> This page covers information about a Windows MIDI Services feature and application that will be released in 2027. It's currently available in preview at [https://aka.ms/midireleases](https://aka.ms/midireleases).

Windows MIDI Explorer lets you send MIDI messages to a device by hand and see exactly what comes back. It's the tool to reach for when you want to answer questions like "does this synth actually respond to that controller?", "what does this SysEx message from the manual do?", "what does this device say about itself over MIDI-CI?" or "can I reproduce that bug with one message?".

It has two pages. Pick one with **Page** at the top of the window.

- **Messages** is where you type MIDI messages as hexadecimal and send them. The app tells you as you type whether they make sense. Nothing is hidden behind a wizard, so it's also a good way to learn what MIDI messages really look like. This page used to be its own app, Windows MIDI Scratch Pad.
- **MIDI-CI** sends MIDI Capability Inquiry requests with a button and a short form, and shows each reply as labeled fields, as JSON, as raw SysEx, and as the UMP packets it arrived in. See [The MIDI-CI page](#the-midi-ci-page).

## The Messages page

### Quick start

![The Messages page with two messages typed in, and numbered callouts on the MIDI Device and Group lists, the Send as buttons, the message editor, the Insert panel, the Clear and Send buttons, and the Page choice]({{ site.baseurl }}/assets/images/midiexplorer-quick-start.png)

1. **MIDI Device** and **Group** choose where the messages go. Most MIDI 1.0 gear has only one group, so it's usually chosen for you.
2. **Send as** switches between **MIDI 1.0 bytes**, the form you'll find in instrument manuals, and **UMP words**, the newer MIDI 2.0 form.
3. **Type your messages** here as hexadecimal, one per line if you like. Anything after `#` is a comment. The line under the editor tells you as you type whether it all makes sense.
4. **Insert** builds common messages for you and adds them at the cursor, so you don't have to remember the hex.
5. **Send all** sends everything in the editor. **Send selection** sends only what you've highlighted, and **Clear** empties the editor.
6. **Page** switches between the **Messages** page and the **MIDI-CI** page.

The **Send** buttons stay unavailable while there's a mistake in what you've typed, so you can't send half a message to an instrument by accident.

### Two ways to write messages

The **Send as** buttons, in the bar along the bottom of the Messages page, decide what the editor contains.

**MIDI 1.0 bytes** is the familiar form used by every MIDI 1.0 manual, cable, and web page since 1983: `90 3C 40` for a note. Windows MIDI Services converts what you type into the modern Universal MIDI Packet form on its way to the device, so this works with MIDI 2.0 instruments too.

**UMP words** is the new Universal MIDI Packet form, introduced with MIDI 2.0, written as 32 bit words of eight hex digits each. Use this when you need something MIDI 1.0 cannot express, such as MIDI 2.0's 16 bit velocity or 32 bit controller values, or the stream messages an endpoint uses to describe itself.

The choice also changes what the **Group** list means:

- In **MIDI 1.0 bytes** mode, the bytes have no group in them, so you choose the group at the top and the app puts your bytes on it. For this purpose a "Group" is equivalent to a MIDI 1.0 "Port"
- In **UMP words** mode, the group is part of every message you type, so the picker moves into the Insert panel where the messages are built. The app doesn't second-guess what you typed.

The group list only offers groups that the endpoint says it has, named the way the device names them, so you're not guessing which of the sixteen is real.

#### Writing MIDI 1.0 bytes

Type the bytes in hex, separated by spaces or line breaks. One message per line is the friendly way to do it, but the app doesn't insist. Anything after `#` or `//` is a comment and is ignored, which makes it worth explaining your test to yourself before you come back to it next week.

```
# Middle C on, then off
90 3C 40
80 3C 00

# Ask the device to identify itself
F0 7E 7F 06 01 F7
```

The **Running status** switch at the bottom left tells the app that your bytes may be using running status, where a message repeats the previous status byte by leaving it out. Some device manuals print dumps that way. Leave it off unless what you've pasted needs it, and if a paste that looked fine suddenly parses as nonsense, this is the switch to try.

#### Writing UMP words

Each word is eight hex digits, with an optional `0x` in front. Words are grouped into packets by the message type in the first word, and the app checks that the words you've typed add up to whole packets, so a truncated paste is caught before it goes anywhere near your instrument.

![The Messages page in UMP words mode]({{ site.baseurl }}/assets/images/midiexplorer-ump.png)

> If you want to learn more about the UMP format, the specifications are available at [the MIDI Association web site](https://midi.org).

### Building messages with the Insert panel

You don't have to remember hex. The **Insert** panel on the right builds messages for you and adds them to the editor at the cursor, where you can then change them by hand.

In **MIDI 1.0 bytes** mode:

| Section | What it adds |
|---|---|
| **Notes** | Note On and Note Off, for the channel, note, and velocity you choose |
| **Control change** | A control change, with the well-known controllers listed by name |
| **More messages** | Program change, pitch bend at center, channel pressure, and all notes off |
| **System exclusive** | A universal identity request, or an empty SysEx block to fill in |
| **MIDI-CI** | Any MIDI-CI request the app knows, as SysEx bytes from F0 to F7 |

In **UMP words** mode:

| Section | What it adds |
|---|---|
| **MIDI 2.0 notes** | Note On and Note Off with 16 bit velocity |
| **MIDI 2.0 control change** | A control change with a 32 bit value |
| **MIDI 1.0 notes** | Note On and Note Off with the older 7 bit velocity, carried in a UMP |
| **MIDI 1.0 control change** | A control change with a 7 bit value, carried in a UMP |
| **Endpoint discovery** | A discovery request, with tick boxes for what to ask the endpoint for |
| **System exclusive 7** | A SysEx packet with zeroed data bytes, as Complete, Start, Continue, or End |
| **MIDI-CI** | Any MIDI-CI request the app knows, packed into SysEx 7 packets on the group you chose |

Notes are listed with their musical names next to the number, so middle C appears as `60 (C3)` rather than as a number you have to look up. To call middle C C4 or C5 instead, change it under **Middle C** in Settings ([Where is Middle C?]({{ site.baseurl }}/kb/where-is-middle-c/)). Well-known controllers are named too, so controller 10 appears as `10 (Pan)`.

A **MIDI-CI** message comes from this app to the device chosen on the MIDI-CI page, with default values in every field. It's a quick way to start a message and then change one byte to see what a device does with it. Its MUIDs are only right once you've chosen a device at the top of the window.

**Endpoint discovery** is worth knowing about if you have a MIDI 2.0 device. It's the message Windows itself sends to ask an endpoint what it is and what it can do, and sending it by hand is a good way to see how a device answers.

### Watching the status strip

The strip under the editor updates as you type. When everything is valid it tells you how much you're about to send, as bytes for MIDI 1.0 or as words and packets for UMP.

When something is wrong it tells you what and, importantly, which line it's on.

![A typing mistake, 3G, reported in the status strip under the editor with its line number]({{ site.baseurl }}/assets/images/midiexplorer-error.png)

The **Send** buttons stay unavailable while there's an error, so you can't accidentally send half a message to an instrument.

### Sending

**Send all** sends everything in the editor.

**Send selection** sends only the text you've highlighted. This is the one to use once you've built up a page of experiments: select the two lines you care about and try just those, without deleting anything or sending the whole file to your synth again.

A selection has to be a complete set of messages on its own. Half of a note, or a SysEx without its ending, is refused rather than sent.

After sending, the line along the bottom tells you what went out. In MIDI 1.0 mode it reports both the byte count you typed and the number of UMP words those turned into, which is a quiet way of showing you the translation the service performed.

**Clear** empties the editor.

### Seeing replies

**Show replies**, next to the **Send** buttons, opens a **Replies** list beside the editor. After you send, it lists what came back from the device on the same group, such as an Identity Reply, a MIDI-CI reply, or the stream messages that answer endpoint discovery. **Hide timing** leaves out clock, active sensing and jitter reduction timestamps, so they don't bury everything else. It's on to start with; turn it off to see them. Each reply shows how long after your message it arrived and its size. A MIDI-CI reply has **Open on the MIDI-CI page**, which shows every field in it. **Clear** empties the list.

![The Replies list beside the editor, showing the Identity Reply the General MIDI Synth sent back]({{ site.baseurl }}/assets/images/midiexplorer-replies.png)

The pin button next to the window's minimize button keeps MIDI Explorer above your other windows, so it stays visible while you work in your DAW.

## The MIDI-CI page

MIDI Capability Inquiry (MIDI-CI) is how MIDI devices ask each other what they can do. A device can say who made it, which profiles it supports, such as General MIDI 2 or MPE, and share information like its list of programs through Property Exchange. The MIDI-CI page lets you ask a device those questions yourself, one at a time, and see every part of each answer.

Choose the device and group at the top of the window, the same way you do on the Messages page. MIDI-CI messages travel on one group, so the page shows the devices it found on that group.

![The MIDI-CI page after Discover, with numbered callouts on the devices list, the requests, the conversation, and the selected reply's fields]({{ site.baseurl }}/assets/images/midiexplorer-ci.png)

1. **Devices on this group**: the devices that answered **Discover**, and this app.
2. **Send a request**: every request the app knows, grouped by what it's for.
3. **Conversation**: each request you sent and the replies to it.
4. The message you picked, as **Fields**, **JSON**, **SysEx** and **UMP**.

### Arranging the page

Drag the gap between two panes to make one wider. Double-click the gap to put it back the way it was. The app remembers the widths for next time.

### Finding devices

Select **Discover**. Every MIDI-CI device on the group answers with its MUID, the number it uses for this conversation, and the list on the left fills in. Each device shows its manufacturer, model, MIDI-CI version and which kinds of MIDI-CI it offers: **Profiles**, **Property Exchange** and **Process Inquiry**.

MIDI Explorer answers as a MIDI-CI device of its own, so other devices can see it too. It never turns on a profile or changes anything on a device unless you send a request that does.

### Sending a request

**Send a request** lists every request the app knows, grouped by what it's for. Select a group's name to fold it away or open it again. A group the device doesn't offer starts folded, but you can still open it and send its requests, to see what the device does. Pick a request and a short form opens on the right with the fields that request needs, already filled in with sensible values. Nothing can be sent until you've chosen a MIDI device at the top. You choose:

- **To**: which device gets the request. Some requests can go to **Everyone**.
- **Device ID**: a channel, the whole group, or the whole function block, when the request lets you choose.
- **Message format**: the MIDI-CI version of the message. It starts at the version the device used when it answered **Discover**. Change it to see how a device copes with a version it didn't expect.

![The form for Get a property, with the ProgramList resource chosen]({{ site.baseurl }}/assets/images/midiexplorer-ci-form.png)

**What will be sent** shows the exact bytes before you send them. Select **Send**, and the request and its reply appear in the **Conversation** list. A request marked **Changes the device**, such as turning a profile on, really does change the device.

Property Exchange requests have a bigger form. Choose a **Resource** from the device's own list, or type any name, and set **Start at (offset)** and **How many (limit)** for lists that come in pages. **Request ID** is how the reply is matched to the request. The next free one is filled in, and you can change it to see what a device does with an ID it has seen before. To write the header JSON yourself, switch the header to **Editing by hand**.

**Set a property** starts from what the device has now. If you've already asked the device for the same resource with **Get a property**, the **Body** is filled in from that reply, and a note says which row it came from. Change only what you need. You can edit the body two ways:

- **Fields** shows each value in its own box. A list, such as **Programs** or **Channels**, is a table with a line per item. **Add a row** adds an item and the delete button removes one. Boxes for values the device didn't send say **Not set**, and an empty box leaves the value out.
- **JSON** shows the body as text, for anything the fields can't show.

![Set a property for ProgramList, with the body filled in from the Get reply and shown as a table of programs]({{ site.baseurl }}/assets/images/midiexplorer-ci-set.png)

Both edit the same body, so you can switch back and forth. Names in the **Fields** view come from the [MIDI-CI catalog]({{ site.baseurl }}/kb/midi-ci-catalog-format/), and a value the catalog doesn't know about still gets a box, named by its key.

**Custom message** sends any MIDI-CI message byte by byte, including one the app doesn't know yet. **Edit on the Messages page** copies any request to the Messages page as hexadecimal, so you can change bytes the form doesn't let you change.

### Subscriptions

**Subscribe to a property** asks a device to tell you whenever a property changes. Once you're subscribed, the device sends a **Subscribe** message for each change, or when it ends the subscription, and it expects an answer to each. MIDI Explorer answers for you, so the device keeps sending. The answers show in the **Conversation** like anything else the app sends. To see what a device does when nobody answers, turn off **Answer subscription updates** in **Settings**.

### Asking about the Piano Profile

The Piano Profile (MIDI Association specification M2-126-UM) is for pianos and piano sounds. A device that has it can tell you which piano features it sends or plays, how big its piano is, which notes it plays, and how long it takes to turn a note into sound. Under **Profiles** in **Send a request**, two requests are filled in for it:

- **Piano profile details** asks for those details. The form already has the Piano Profile's ID, `7E 20 00 01 01`, and the **Inquiry target** the Piano Profile uses, `0x40`. The reply's **Fields** tab names every optional feature the device sends or receives, such as the sustain pedal or the note-off velocity, and shows the piano size in millimeters, the highest damper note, the lowest and highest notes it plays, and its rendering delay in milliseconds.
- **Piano velocity curve** asks for the curve the device uses to turn how hard a key was hit into how loud the note is. The reply lists every point in the curve, from the softest hit to the hardest, and draws the curve as a graph above the list, the way MIDI Patchbay draws a response curve. The value that goes in runs along the bottom, from `0x0000` to `0xFFFF`, and the value that comes out runs up the side. The dashed line is a curve that changes nothing, where what comes out is what went in. The graph is only for looking at. You can't change the curve from it. A device can answer with 9, 129 or 1025 points. The curve points are three bytes each, and MIDI Explorer reads them as 7 bits, 7 bits and 2 bits, lowest first. That's the way the specification's figure draws them, but its text is unclear about it, so check a real device's points before you rely on them.

To find out where a device has the Piano Profile, select **What's turned on** first, and send it to a channel. The reply lists the profiles on that channel, and MIDI Explorer remembers them. After that, the two Piano requests use the channel where the device has the profile turned on. If the device only listed the profile, they use that channel instead. If the device hasn't said, they start at **Channel 1**. You can pick another **Device ID** before you send.

The Piano Profile works on one channel, so send its requests to a channel. A device that doesn't have the profile, or can't answer a request, may reply with a **NAK** that says why, or may not reply at all.

### Reading a reply

The **Conversation** list shows each request with its replies under it. Each row says whether it was **Answered**, got a **NAK**, is still **Waiting**, or got **No reply** in time. A message the device sent on its own, such as a report that it turned a profile on, shows as **Report**. A message that doesn't answer anything you sent shows as **Not asked for**.

Pick any message to see it on the right, in four ways:

| Tab | What it shows |
|---|---|
| **Fields** | Every field in the message with a plain name, its value and what the value means. That includes the header every MIDI-CI message shares: Device ID, message format, and the source and destination MUIDs. |
| **JSON** | The Property Exchange header and body in color, either **Formatted** to be easy to read or **As sent**. The header and body are the device's own JSON, laid out the way the MIDI Association's Property Exchange specification says. **The whole message** is MIDI Explorer's description of the message: every field with its bytes and what they mean, in the format described in [The MIDI Explorer conversation file]({{ site.baseurl }}/kb/midi-explorer-conversation-format/). **Copy** and **Save** take the header, the body and the whole message together, as one JSON document. |
| **SysEx** | The raw SysEx bytes from F0 to F7, in hex or decimal, colored by what each part is. Point at a byte to see which field it belongs to. Pick a field on the **Fields** tab and its bytes are lit up here. **Save .syx** saves the message as a SysEx file. |
| **UMP** | The Universal MIDI Packets the message arrived in, and when each one came, counted from when the request went out. |

A Property Exchange body sent in Mcoded7, or compressed with zlib and then sent in Mcoded7, is decoded for you. If a zlib body is damaged, the app says so and shows it as it was sent.

The reply to **Profile details** holds data that each profile's specification lays out its own way. When the catalog knows the layout, the **Fields** tab reads it for you. For example, send **Profile details** with **Inquiry target** `0x01` and the Default Drum Note Map profile (`7E 20 03 01 01`) to a drum channel, and the reply lists the notes that have a drum sound, by number and name. For a profile the catalog doesn't know, the data shows as bytes.

![The JSON tab for a ProgramList reply, with the header and the body in color]({{ site.baseurl }}/assets/images/midiexplorer-ci-json.png)

![The SysEx tab for a reply, with its bytes colored by field]({{ site.baseurl }}/assets/images/midiexplorer-ci-sysex.png)

Property Exchange replies with a list, such as **Programs** or **Resources**, also show as a table. A long reply comes in many chunks. The **Fields** tab shows the first chunk's fields, and lists the rest in brief under **more chunks**.

![A ProgramList reply on the Fields tab, with its header and a table of the device's programs]({{ site.baseurl }}/assets/images/midiexplorer-ci-programlist.png)

If something in a message is wrong, the app says what and where, and still shows everything it could read. A message that's cut short, a field with a byte over 7F, a NAK, chunks that arrived out of order or never arrived: each one shows a note on the message instead of hiding it.

**Filter** above the conversation can hide **Discovery from other apps**. Other apps on the same device, MIDI Patchbay for one, send Discovery too, and their messages and the answers they get show up here. The count under the list says how many rows are hidden.

**Copy** copies the message you picked. **Save conversation** writes the whole conversation to a JSON file, with every field and its bytes, which is handy to attach to a bug report or send to a device maker. The file's format is in [The MIDI Explorer conversation file]({{ site.baseurl }}/kb/midi-explorer-conversation-format/). **Open in MIDI Monitor** opens [MIDI Monitor]({{ site.baseurl }}/tools/midi2monitor/) on the same device, to watch everything else that's going on.

### Opening a saved conversation

**Open**, above the conversation, shows a conversation you saved earlier, or one a customer sent you. Every message is read again with the catalog the app has now, so you get the same four tabs as for a live message. A bar above the list says which file is open.

![A saved conversation open, with the Saved conversation bar and its Back to the live conversation button above the rows]({{ site.baseurl }}/assets/images/midiexplorer-ci-saved.png)

While a saved conversation is open, nothing can be sent, because what's sent wouldn't be part of it. Anything the device sends meanwhile is kept, and it's added to the live conversation when you select **Back to the live conversation**. **Save for MIDI Patchbay** works on a saved conversation too, so you can make a MIDI Patchbay file from a device you don't have with you.

### Saving for MIDI Patchbay

[Windows MIDI Patchbay]({{ site.baseurl }}/tools/midipatchbay/) can answer MIDI-CI questions for a device that can't, using a MIDI-CI file. **Save for MIDI Patchbay** builds that file from what a device told you. For example, ask a synth for its **Programs**, then save them. The file opens in an editor first, so you can change it before you save it: fix a program name, remove programs you never use, or add some. The app checks the file as you type and tells you if MIDI Patchbay won't be able to read it.

![The Save for MIDI Patchbay editor, with the MIDI-CI file built from the device's programs]({{ site.baseurl }}/assets/images/midiexplorer-patchbay.png)

For each channel, group or function block, MIDI Explorer uses the last profile list the device sent. It includes later changes, channel counts and profile details the device reported. If you asked for a list in pages, MIDI Explorer puts the pages in order. If pages overlap or it can tell a page is missing, it asks you to get the whole list before saving.

MIDI Explorer checks the `.midici` file the same way MIDI Patchbay reads it. If a profile or property would be left out, **Save** stays off until you fix it. You can have up to 64 profiles and 64 resources. The whole file, including spaces and line breaks, can be up to 1 MB. MIDI Explorer tells you if the device gave it more than the file can hold instead of cutting the list short.

The file is saved in the **MIDI Patches** folder in Documents, next to your patches. The file format is in [Windows MIDI Patchbay patch files, a guide for AI agents]({{ site.baseurl }}/kb/midi-patchbay-patches-for-agents/).

### Building a profile for a synth

Many MIDI 1.0 synths use the standard controller numbers, such as CC 7 for volume and CC 64 for the sustain pedal, but can't tell an app so. The Default Control Change Mapping profile is how a synth says it uses those numbers. Select **Profile Builder** on the MIDI-CI page to check a synth against the profile, one control at a time.

The first time you open it, the Builder floats in its own window. To dock it, drag its title bar over Explorer and drop it on a guide. Choose a side to see both panes at once, or the center to switch between tabs. Drag the Builder's tab out to float it again. Explorer remembers where you put it.

Closing the Builder stops MIDI Learn. Select **Profile Builder** again to return to your draft. Save the file before you quit Explorer to keep your work.

The Builder follows the device and group you pick at the top of the main window. Pick the **Channel** the synth plays on. **MIDI Learn** and **Learn from output** listen to that device, and **Send once** sends one message to it, so you can hear whether a control does what it should. **Profile check** tells you whether the synth can claim the whole profile, part of it, or none of it, and why.

**Save…** writes a `.midici` file, in the **MIDI Patches** folder in Documents unless you pick another. In [Windows MIDI Patchbay]({{ site.baseurl }}/tools/midipatchbay/#the-profile-builder), a MIDI-CI responder can use that file to answer for the synth. MIDI Explorer doesn't change any patch. To add the steps that move controls to the right numbers, open the file in Windows MIDI Patchbay's Profile Builder and select **Apply to patch**.

Closing the Builder window hides it. Your changes stay until you close MIDI Explorer.

### Manufacturer names

MIDI-CI messages name the device's maker by its SysEx ID, a number the MIDI Association gives each manufacturer. MIDI Explorer comes with the list of names, but new IDs are given out every week. To get the newest list, open **Settings** and select **Refresh SysEx ID list**. The app downloads the list from the MIDI Association's web site only when you ask. The first time, Windows may ask whether the app can reach the internet.

### Adding messages the app doesn't know

Everything the MIDI-CI page knows about MIDI-CI messages, resources and profiles comes from a catalog file, not from the app's code. When the MIDI Association publishes a new message or profile, you can describe it in a catalog file of your own and the app reads it the next time it starts. Put the file in the **MIDI-CI Catalogs** folder in Documents and give it a name ending in `.midicatalog.json`. **Settings** has a button to open that folder and one to reload the catalogs, and lists any problems it found in your files, with the line number. The format is in [The MIDI-CI catalog format]({{ site.baseurl }}/kb/midi-ci-catalog-format/).

## Settings

The gear button in the title bar opens the settings.

![The settings panel]({{ site.baseurl }}/assets/images/midiexplorer-settings.png)

**App color mode** sets whether the app follows your Windows light or dark mode, or ignores it.

**Window background** picks between Solid, Mica, and Acrylic. Mica and Acrylic pick up colors from your desktop; Acrylic is the one that lets what's behind the window show through.

Tick **Use a custom background color** to choose your own color. It works with all three backgrounds, though each treats it a little differently: Solid uses exactly the color you choose, Mica blends it with your desktop wallpaper, and Acrylic gives the gentlest tint of the three because it is still letting what's behind the window through. If you keep more than one MIDI Explorer window open, one per instrument, giving each its own color makes it obvious which is which before you press Send.

The **MIDI-CI** section has:

- **Seconds to wait for a reply**: how long a request waits before it's marked **No reply**.
- **Answer subscription updates**: whether the app answers a device's subscription messages. See [Subscriptions](#subscriptions).
- **This app's MUID**, and **Get a new MUID**. A device may remember things about a MUID, such as a subscription. A new MUID tells every device the old one has gone, and then sends **Discover** again, so you can see how a device copes with an app that left and came back. Choosing another device gets a new MUID too.
- Which catalogs are loaded, the buttons for your own catalog files, and **Refresh SysEx ID list**.

![The MIDI-CI section of the settings]({{ site.baseurl }}/assets/images/midiexplorer-settings-midi-ci.png)

## Starting from the command line

MIDI Explorer can open with a device already chosen, so another app or a shortcut can hand you a ready-to-use window:

```
midiexplorer.exe [endpoint device id] [options]

  [endpoint device id]   Optional. The full endpoint device id of the device to
                         send to.

  --group, -g  number    Optional. The group number, 1 through 16, to send on.
                         Only valid when an endpoint device id is supplied, and
                         only in MIDI 1.0 bytes mode.

  --mode, -m   bytes     Optional. Open in MIDI 1.0 bytes mode.
  --mode, -m   ump       Optional. Open in UMP words mode.

  --messages, -t text    Optional. Put this text in the editor, ready to check
                         and send. Write \n for a line break. Nothing is sent
                         until you press Send. At most 16,384 characters.
```

For example:

```
midiexplorer.exe "\\?\swd#midisrv#midiu_bloop_basic_def#{e7cce071-3c03-423f-88d3-f1045d02552b}" --group 1
```

This opens UMP words mode with a MIDI 2.0 Note On and Note Off for middle C in the editor:

```
midiexplorer.exe --mode ump --messages "# Middle C\n40903C00 FFFF0000\n40803C00 00000000"
```

Windows MIDI Multitool opens MIDI Explorer this way when you select **Open in MIDI Explorer** under any MIDI messages it shows.

You can find the endpoint device id for a device using the [MIDI Console]({{ site.baseurl }}/tools/console/) or the [MIDI Settings app]({{ site.baseurl }}/tools/settings/).

A mode given on the command line is remembered, so the next time you open MIDI Explorer without any arguments it opens the same way.

If you used Windows MIDI Scratch Pad before, MIDI Explorer takes its settings the first time it starts.

## App provenance

This app was ported to C++ by AI from the original C# MIDI Settings app coded by Pete Brown. It has been extensively modified using GitHub Copilot since that time. Underlying API originally coded by Pete Brown.
