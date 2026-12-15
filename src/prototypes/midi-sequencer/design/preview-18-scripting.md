# Preview 18: Sequencer scripting and MCP

## Connect an MCP client

These steps are for Preview 18. Preview 17 doesn't include MCP connections or `MidiAppMcpBridge.exe`.

Model Context Protocol (MCP) lets another app, such as an AI assistant, ask Sequencer to read the open song or make supported edits. **Access starts off.** Sequencer doesn't connect to an AI service itself. The client you choose controls where any data it reads goes.

Open **Edit** &rsaquo; **Settings**, then **Assistance** &rsaquo; **MCP clients**. Turn on **Allow MCP connections for this Windows user**. Only programs running as your Windows user can connect. This isn't a network listener.

Configure your MCP client to launch `MidiAppMcpBridge.exe`, from the folder that contains `midisequencer.exe`, with the two arguments `--app` and `midi-sequencer`. The Settings page shows the full command for your copy. Keep Sequencer open first. The bridge doesn't start the app or turn access on.

Only one copy of Sequencer for your Windows user controls MCP access and saved approvals, even when access is off. Use Settings in that copy to change them. Other copies show a read-only reason and can't load or change approvals. To use MCP in a different copy, close the others, then close and reopen that copy. It reloads the saved settings before accepting connections.

For a client that uses an `mcpServers` configuration, the entry looks like this. Replace the example path with the path shown in Settings:

```json
{
  "mcpServers": {
    "midi-sequencer": {
      "command": "C:\\path\\to\\MidiAppMcpBridge.exe",
      "args": ["--app", "midi-sequencer"]
    }
  }
}
```

The first request from a new client asks for approval in Sequencer. **Allow this client** saves approval for its reported name, version and bridge/host details. **Deny**, closing the prompt, or leaving it unanswered for 60 seconds refuses access. A changed client version or host asks again. Client names and host details can be imitated by another program running as you; approval isn't proof of identity.

Use **Revoke access** beside a client, or **Clear all saved approvals**, to remove permission. Revoking disconnects current clients; other saved approvals remain unless you clear them all. Turning the switch off closes connections but keeps saved approvals. Permissions aren't saved in a song and can't be changed with Undo. If saving fails, the page says what wasn't saved and how to recover.

### What a client can do

The tool list comes from Sequencer's command registry. This first version exposes only these commands:

| Tool | What it does |
| --- | --- |
| `sequence.inspect` | Read the song's name, identity and version, track/clip/scene counts, current selection, read-only state, and Undo/Redo availability. |
| `edit.undo`, `edit.redo` | Use the app's edit history. |
| `track.addTrack` | Add a track. |
| `edit.duplicate`, `edit.delete` | Duplicate or delete in the current editing context. |
| `arrange.deleteSelection` | Delete the arrangement's current selection. |
| `harmony.keyAndChords` | Show or hide the Key and chords row. |

Edits use the same Undo history as your own edits. Commands for opening dialogs, starting playback, managing devices, or replacing the song are unavailable, as are commands without checked Undo support. Edits and Undo can still affect playback if the song is playing. Other registry commands aren't promised by this first release. Editing requests are refused while you're typing in a text control or making a drag edit.

Selection-based edits use the app's current selection when the command starts, after approval. They don't lock the selection you had when the client connected. The target is a decimal document ID, not a document version or a selection ID. Clients should echo `com.microsoft.commandkit/target` from the tool list in each call's metadata. A song switch while approval is pending then rejects the old request instead of editing the new song. Without that metadata, the request uses the song open when it arrives.

The bridge uses newline-delimited UTF-8 on standard input and output. It supports the [MCP 2026-07-28 specification](https://modelcontextprotocol.io/specification/2026-07-28) and the [2025-11-25 initialization flow](https://modelcontextprotocol.io/specification/2025-11-25/basic/lifecycle). A tool call returns the shared command result in both `structuredContent` and text. Canceling a request doesn't roll back an edit that already happened. A command already running can finish, but no late reply is sent.

## Run a script

### Change what a MIDI input sends (Preview 18)

Use an input script when a keyboard or controller sends something you want to change for every song. Put a UTF-8 `.js` file in **Documents > MIDI Sequences > Input scripts**. Open **Studio setup > Input scripts…**, choose the device and file, and select **Done**. Choosing **No script** gives you the device's original messages. The choice stays on this PC, not in the song.

For example, this script ignores a keyboard's clock and passes its other messages on. It runs before Sequencer follows clock, learns controls, or listens for transpose keys. Use `forward(m)` to keep a message. Returning without forwarding drops it.

```js
function onMessage(m) {
    if (m.kind !== Kind.TimingClock) { forward(m); }
}
```

Sequencer shows new script text before it runs. Only allow code you trust: a script can send MIDI messages to your devices. If you edit a running script outside the app, the approved copy keeps running until you allow the new text. If you remove the file, the input works without it. Use **Forget all approvals** in the input scripts dialog to review scripts again. The folder lists only `.js` files directly inside it, up to 256 KB each.

By default, if an input or track script throws an error while handling a message, the message stops there. Choose **Pass the original message if the script fails** to keep hearing the unchanged input instead. This doesn't bypass approval or a load failure. The input choice stays with that device on this PC. After you forget approvals, other open Sequencer windows stop their scripts the next time they check the list.

Scripts have eight named values for the message, `run.value1` through `run.value8`, and eight for the open song, `shared.value1` through `shared.value8`. They're unset at first. Each listening track gets its own copy of the message values. The shared values last until you change songs. Sequencer doesn't provide additional numbers in `host`. An input script doesn't process notes playing from a clip.

### Change what one track hears (Preview 18)

In **Studio setup**, choose a track under **Track scripts in this song**, then select **Edit track script…**. Type JavaScript, or choose **Import script…** to bring in a `.js` file. **Save script** attaches it to the track. Use **Export script…** to edit a copy in another program. Import that copy to bring the changes back. Importing a file doesn't approve it.

A track script runs when the track is armed or when its arpeggiator listens for held keys. The messages it forwards are the ones you hear, record, and get back from Capture. It doesn't change clip playback. Turn off **Use this script when the track listens to input** to hear the original input. A missing or unapproved script that's still turned on passes nothing. **Remove script** takes it out of the song. You can undo that edit.

Choose **Check script…** in the input script picker or track editor to try the text without changing your song. Read it, then choose **Allow this check**. Sequencer tries sample notes, sustain pedal messages, and a timing clock. It reports errors such as a misspelled field. Nothing goes to a device, and allowing a check doesn't approve the script for live use.

To find out why a script isn't passing notes, open **Studio setup > MIDI script console…** and choose its input or track. You'll see its last error, how many calls were slow, and the lines it wrote with `console.log`, `console.warn`, or `console.error`. Select **Refresh messages** after playing a note to see what happened.

A song with track scripts is still one `.midisequence` file. Inside, it's a ZIP containing `sequence.json`, a file for each script, and a list of their hashes. A matching hash isn't permission to run code. When Sequencer first saves scripts into an existing plain song, it first keeps the original in **Earlier versions** beside the song. This also happens on autosave. Older versions can open that copy. Removing the last track script makes the next save plain JSON again.

If another program compresses the ZIP, Sequencer asks before it tries to open the song. You can cancel and keep working on your current song. If you open it, you must review its scripts again, even ones you allowed before. Saving writes a new pack without a signature.

### Run Sequencer commands

These steps are for Preview 18. Preview 17 doesn't include the Script pane or the **Run script…** command.

Choose **Edit > Run script…** and paste JavaScript you trust. The Script pane starts floating and can be resized or docked. Opening it again returns to the same pane. A script can control playback and change the view. To let it change notes or other song data too, check **Let this script edit the song** for this run. Choose **Run**. You can stop it with the pane's **Stop script** button or **Edit > Stop script**. The output shows the commands it ran, the text it printed, and any errors. Moving or closing the pane keeps its text, output and running script for this app session. Switching songs or closing the app stops the script; changes already made stay in the song.

Use `midi.list()` to get the commands this run can use and their argument types. Put `yield` before `midi.run()` so the script waits for the command's result before continuing. For example, this turns on the clip launcher and prints whether the command finished:

```js
const reply = yield midi.run("arrange.launcher", { on: true });
midi.print(reply.status === "done" ? "Launcher on" : reply.error.message);
```

Scripts can't read files, open dialogs, use the network, or start programs. They aren't for playing notes on a timer. Each command keeps its usual Undo behavior: stopping a script doesn't undo earlier edits, stop playback, or take back a command that's already busy. The runner stops a script after 32 commands, 10 seconds in total, or 200 milliseconds without giving control back. Each run has its own 16 MiB JavaScript heap.
