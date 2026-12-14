# Scripts in Patchbay and Sequencer files

**Status:** decided (December 13, 2026). Patchbay has the first step of "Work, in order". Nothing else is built yet. It covers what the MIDI Script contract ([MIDI-Script-contract.md](MIDI-Script-contract.md)) leaves to each app: how a Windows MIDI Patchbay patch and a Windows MIDI Sequencer sequence store their scripts.

**Where it started.** The first proposal: patches and sequences become zip files with the extension they have today. The zip holds the app's JSON and one file for each script. The JSON names each script file and keeps a checksum for it. If a checksum no longer matches, the app tells the person and asks what to do. The app still opens plain JSON files, and offers to convert one after opening it.

**What this document adds.** Most of the proposal is already built, for Windows MIDI Glass, so the recommendation reuses that. It keeps the core of the proposal, changes some details, and adds what the proposal didn't cover. "Problems with the first proposal" explains each one.

## The short version

- **A file with scripts is a pack.** A pack is a zip that holds the app's JSON, one file for each script, and a `manifest.json` that lists every file with its size and SHA-256 hash. It keeps the extension it has today: `.midipatch` or `.midisequence`.
- **The pack format already exists.** Windows MIDI Glass uses it for `.midilayoutpack` files, and the code is shared by every app (`midi-app-shared/ContentPack.h` and `ZipArchive.h`). It even has a kind for Patchbay patches already, which nothing uses yet.
- **A file without scripts stays plain JSON,** exactly as today. The app writes a pack only when the file has a script to put in it. It doesn't ask to convert files.
- **The app reads both kinds** and tells them apart by their first bytes, not by the extension.
- **The hashes show that something changed. They don't make a script safe.** A changed script is treated like any script this person hasn't approved: it doesn't run until they say yes (contract decision 17).
- **Ship the reading side first.** Before any version writes a pack, ship one that recognizes a pack and says "This needs a newer version", instead of quietly leaving the file out.

## What the proposal gets right

- **One file per patch.** It's easy to share, copy, email and sync. Loose files beside the patch would be easy to lose. Patchbay already has this problem with MIDI-CI: a responder's `.midici` file sits beside the patch and is matched by name. Sharing the patch means sharing two files. And when a patch is imported into a folder that already has a `.midici` file by that name, the one already there is used, not the one that came with the patch (`PatchStore::Import`). Scripts kept as loose files would have the same problem, once for every script.
- **Same extension.** People, file associations and setlists keep working, and the library doesn't split into two kinds of files.
- **A hash for each script.** It's how the app notices a script was changed outside it.
- **Reading old files forever.** Every plain JSON patch and sequence still opens.

## The pack

### What's inside

A patch with two script steps:

```
manifest.json
patch.json
scripts/split.js
scripts/accent.js
```

- **`manifest.json`** is the pack's own list. The shared code writes and checks it. Every file in the pack has to be listed, with its size and SHA-256 hash, and a file that isn't listed makes the pack fail to open.

```json
{
  "format": "microsoft.windows.midi.pack",
  "formatVersion": 1,
  "kind": "midiPatchbayPatch",
  "primary": "patch.json",
  "files": [
    { "path": "patch.json", "size": 2140, "sha256": "9b0c…" },
    { "path": "scripts/split.js", "size": 412, "sha256": "3f1a…" },
    { "path": "scripts/accent.js", "size": 655, "sha256": "e27d…" }
  ]
}
```

- **`patch.json`** (or `sequence.json`) is the same JSON a plain file holds today. A script step names its file, and that's all it says about the script:

```json
{ "id": "split", "type": "script", "name": "Split at middle C", "x": 400, "y": 90,
  "settings": { "file": "scripts/split.js", "onError": "drop" } }
```

- **`scripts/…`** holds one file for each script, as UTF-8 text, exactly the bytes that run.

### Rules

- **The app names the files,** not the person: `patch.json`, `sequence.json`, and `scripts/` plus the step's id made safe for a file name. Nobody's typing ends up as a file name, so there are no clashes by case, no lookalike Unicode names, and no names Windows treats specially. The shared code already refuses a path that has more than one folder or that Windows would read as something else (`IsAllowedContentPackPath`).
- **One file for each script step.** Two steps never share a file, so editing one step's script can't quietly change another's. Two copies of the same text are fine: they're approved together, because approval goes by the text (below).
- **Stored, not compressed.** The pack format only accepts stored files, so no decompressor ever reads a stranger's data, and a file can't expand into something huge. Scripts and JSON are small, so compression wouldn't save much. A pack is still an ordinary zip that any zip tool can open.
- **The shared code already checks the zip itself.** It refuses encrypted zips, zip64, zips split across several files, entries listed twice, a central directory that doesn't match the files in front of it, files the manifest doesn't list, files it lists that aren't there, wrong sizes, wrong hashes, a newer format, and the wrong kind of pack.
- **Size limits.** The plain file's limit applies to the JSON in the pack: 4 MB for a patch, and 512 MB for a sequence. Each script is at most 256 KB (contract section 14). The shared code caps a pack at 512 MB and 256 entries, so a sequence pack needs a slightly higher cap, or a JSON limit lowered by what its scripts can add.
- **A new pack kind for sequences.** Add `MidiSequence` beside the `PatchbayPatch` kind that's already there.
- **Same bytes every time.** The shared zip writer puts no timestamps in the zip, so saving an unchanged patch gives the same bytes. Sync tools such as OneDrive don't see a change that isn't there.
- **File version.** Patchbay already writes a newer `fileVersion` only when a patch uses the feature that needs it (OSC connections give version 3). Do the same for scripts: a patch with a script step says version 4, and the Sequencer does the same with its own number. Any version that reads the JSON but doesn't know scripts then treats the file as one from a newer version, which both apps already handle: Patchbay opens it without routing it, the Sequencer asks for a new name when saving, and neither saves over it. Later script features, such as v2's tables and controls, get the same treatment.
- **Signatures, later.** A pack can carry a signature (Glass's **Export pack…** can sign one). A patch signed by someone the person trusts could say who made it in the window that asks about its scripts. It wouldn't replace asking. Saving a signed patch after changing it removes the signature, because the person changed it.

## Opening a file

### Plain JSON or pack

Look at the first bytes, never the extension:

| First bytes | What it is |
| --- | --- |
| `50 4B 03 04` (`PK`, then 3 and 4) | A pack. Open it as below. |
| A UTF-8 byte order mark if there is one, any spaces or line breaks, then `{` | Plain JSON, read exactly as today. |
| Anything else | Not a patch (or not a sequence). Say so. |

A pack of the wrong kind, such as a sequence renamed to `.midipatch`, fails with its own message ("This is a sequence, not a patch").

### When the hashes don't match

The shared reader refuses a whole pack when a hash is wrong. Glass wants that for packs it imports. A patch is different: one changed script shouldn't make the whole patch disappear. So the apps need the reader to report which files didn't match instead of giving up. That's a small change to `OpenContentPack`.

Then:

- **A script whose hash doesn't match** is marked "changed outside Patchbay since it was saved". It doesn't run until the person approves it. The rest of the patch opens.
- **The JSON itself changed** (`patch.json`'s hash doesn't match): open the patch anyway, and tell the person it was changed outside the app. It's the same routing a plain file can hold, so it needs no approval of its own. Its scripts still need theirs.
- **A script file the JSON names is missing:** that step shows "Script missing" and passes nothing. The rest of the patch works.
- **Anything else wrong with the pack** (damaged, a file listed twice, an unlisted file, the wrong kind, a newer format): the file doesn't open, and the app says why. Each of these already has its own `ContentPackProblem`.

### Asking before scripts run

This is contract decision 17, made concrete for files. Windows MIDI Glass already works this way for SysEx in a layout someone else made (`midi-glass/document/SysExReview.h`), so the scripts list should copy it, and can share its code:

- **The app keeps its own list of approved scripts,** in the person's own app data on this PC (`%LOCALAPPDATA%`), never in the file, and never under `ProgramData`, where any user can write. Each entry is the SHA-256 hash of a script's exact bytes. Nothing goes into the file, so a file can't approve itself, and a signed pack stays signed.
- **A missing or damaged list fails safe:** every script asks again.
- **A script runs only when its hash is on that list.** Where the file came from doesn't matter, and neither does whether the pack's hashes match. A pack from someone else matches its own hashes whenever they saved it with the app.
- **One window, not two.** When routing would first run scripts that aren't approved, the app shows one window with the full text of each of them, hidden characters shown as markers (contract section 2). Each one says why it's there: new to this PC, or changed outside the app since it was saved. The person can approve all of them, or leave them turned off. A hash mismatch never brings up a second window of its own.
- **A script the person types or pastes into the app's editor is theirs,** so the app adds it to the list when it saves. Opening a file and saving it again approves nothing.
- **A setting forgets every approval,** so a person can start over.
- **Patchbay starts routing some patches when it starts** (**Activate at startup**). A script in one of those that isn't approved passes nothing, and the patch shows why. Patchbay already turns that setting off for any patch it imports, because someone else wrote it.

## Saving

- **No scripts: plain JSON.** Saving a patch without script steps writes plain JSON, as today. A file only changes kind when it gains its first script or loses its last.
- **Before a plain file first becomes a pack,** keep a copy of it. Patchbay already does this for older patches, in its **Earlier versions** folder (`PatchStore::KeepEarlierVersion`). The Sequencer needs the same thing. Then tell the person once that older versions of the app can't open a patch with scripts.
- **The Sequencer saves by itself as you work.** Its first automatic save after a script is added converts the file. Keep the copy first, as above.
- **Write beside the file, then swap.** The shared zip writer and `WriteFileBytes` both do this already, so a failed save never leaves half a zip.
- **Never save over a newer version's file.** The rule both apps have today covers packs too.
- **Keep only what the file uses.** A save writes the JSON and the scripts its steps name, and nothing else.

## Problems with the first proposal

### 1. Older versions can't read a pack, and the same extension hides it

Every version of Patchbay and the Sequencer out today reads a `.midipatch` or `.midisequence` as JSON. A pack isn't JSON. Nothing is damaged, but:

- Patchbay's library quietly leaves out a file it can't read (`PatchStore::LoadAll` skips it), so the patch seems to vanish. Importing it says it isn't a patch.
- The Sequencer says the file "isn't a sequence this app can read".

This happens to real people: two PCs sharing **Documents** through OneDrive with different versions of the app, a patch sent to a friend with an older version, or going back to an earlier version.

A new extension would let older versions ignore the new files cleanly, and let people see which kind they have. But it would split file associations, setlists, the agent guides and the library into two kinds of file. Keeping one extension is still the better choice, as long as:

- **only files with scripts become packs** (problem 2), so most files never change, and
- **a release that recognizes packs ships first.** It shows a file that starts with `PK` as "Made with a newer version of Windows MIDI Patchbay. Update the app to open it", in the library and on import, and the Sequencer says the same. It's a few lines of code. The earlier it ships, the fewer people ever see a patch vanish.

### 2. Asking to convert every older file

Most patches will never have a script. Converting one gains nothing until it does, and it costs the file the ability to open in older versions and in tools that read JSON. A question on every older file is a question with no good reason to say yes.

Instead, the format follows what's in the file: plain JSON until there's a script, a pack from then on, with a copy kept and a one-time note when it changes. People never have to understand the difference.

### 3. A checksum isn't protection

Anyone who can change a script inside the zip can also change its hash in the manifest. So a matching hash means only "nobody changed this by hand without the app". It never means "safe". What protects people is the approved list on their own PC, which no file can change. The hashes are still worth keeping: they catch a careless edit, a damaged file, and a tool that rewrote the zip, and they let the app say "changed outside Patchbay" instead of just "new".

The proposal also asks the person "for direction" when a hash doesn't match. There's only one real question to ask. The pack holds only the changed text, so there's nothing to go back to. The person can run the new text or leave it turned off, and that's the approval window that's already there.

### 4. A second checksum in the main JSON

The proposal puts each script's checksum in the main JSON. The pack's `manifest.json` already holds a SHA-256 for every file, and the shared code checks it. A second copy in `patch.json` adds one more thing that can disagree with the first, and nothing to decide which one is right. Keep one: the manifest's.

### 5. The Sequencer's file is JSON on purpose

`SequenceSerializer.h` says the format is JSON "so a person or an assistant can read one, and a change between two versions reads as a change". A sequence with scripts loses that: Git shows a binary change, and an assistant can't read the file without unzipping it first. That's the cost of one file per sequence. It's smaller than it looks, because the JSON inside is the same format, and any zip tool opens the pack. It's still worth saying plainly in the Sequencer's guide.

### 6. Editing a script outside the app

The contract plans Visual Studio Code tools (section 17): a declaration file and a test runner in v1, and an extension that attaches to a running patch in v2. VS Code can't open a file inside a zip. So editing a script that lives in a pack always goes through the app. (The Sequencer's input scripts are loose files, so they're the exception. See problem 7.)

- **v1:** the app's own editor, and **Export script** and **Import script** buttons for a single `.js` file, to work on it in VS Code or run it with the test runner.
- **v2:** the extension talks to the running app and the app saves the pack. It never opens the pack itself.

That also means the "changed outside the app" case is rare. It needs someone to change a script with a zip tool (problem 9).

### 7. Where the Sequencer's input scripts belong (decided)

An input script fixes what a device sends, such as a keyboard whose sustain pedal works backward. That's about the device on this PC, not about one song. Kept in each sequence, every song would need its own copy, and fixing one wouldn't fix the others.

**Decided:** input scripts are plain `.js` files in a known folder inside the Sequencer's documents folder, such as **Documents › MIDI Sequences › Input scripts** (the folder name is proposed). Being in that folder doesn't make a script run. The folder is a shelf of input scripts. The person picks one for an input, and the app remembers that choice on this PC. Track scripts (and the v2 output scripts) stay in the sequence.

What follows from that, each recommended:

- **A sequence never carries an input script,** or a reference to one. A shared sequence plays the same on any PC, and each PC fixes its own devices.
- **Which input uses which script is a setting on this PC.** It names the script by its file name. If that file is gone, the input works as if no script were picked, and the app says the script is missing.
- **Only `.js` files directly in the folder count,** each 256 KB or less (contract section 14). Anything else there is ignored. The file name, without `.js`, is the name the app shows.
- **Moving scripts to another PC is copying files.** No **Export** or **Import** is needed. An assistant can hand someone a `.js` file to put in the folder.
- **VS Code edits them in place,** with the v1 declaration file and nothing else (problem 6 doesn't apply to them).
- **Approval still goes by the text.** Anything can put a file in Documents, and OneDrive can bring one from another PC, so where a script sits proves nothing. A script changed outside the app asks again before it runs. For someone working on a script in VS Code, that's once after every save that the app picks up. That's the cost of loose files, and it's worth it.
- **A change doesn't stop what's running.** The app notices a changed file. The copy that's running keeps running until the person approves the new text. Then the new copy replaces it, and the host ends the notes the old copy started (contract section 15.12). If the person says no, the old copy keeps running.

### 8. How an assistant hands someone a patch with a script

The agent guides (for example [midi-patchbay-patches-for-agents.md](../../../../docs/kb/midi-patchbay-patches-for-agents.md)) teach assistants to write plain JSON. A pack is hard to build by hand. PowerShell's `Compress-Archive` compresses its files, which the pack reader refuses, and the manifest needs a correct hash for each file. The Glass guide already tells assistants not to make packs.

So let a plain JSON patch name a script file that sits beside it, and read that only when the file is imported. Patchbay already brings a `.midici` file in from beside a patch on import. The app reads the script, asks before it runs, and saves the patch as a pack. It never writes loose script files itself. The assistant hands over the `.midipatch` and its `.js` files together. Unlike the `.midici` file, the script is read from beside the file being imported, never from the library folder, and goes straight into the pack, so a file already in the library with the same name can't take its place. Whoever changes what Patchbay reads has to update that guide in the same change (AGENTS.md).

### 9. A zip tool can make the pack unreadable

A pack is an ordinary zip, so people will open one with File Explorer's built-in zip folders or another zip tool, change a script, and save it. Those tools compress what they write, and they don't update the manifest. The pack reader refuses compressed files, so the whole patch stops opening, which is worse than the change the proposal planned for.

The shared code already reads compressed zips from other apps (`ZipReader`, which the Sequencer uses for DAWproject files). So when a pack fails only because it's compressed, or because its manifest doesn't match, the app can offer to open it anyway: "This patch was changed by another program. Open it? Its scripts stay off until you approve them." Every script in it counts as changed. Saving writes a proper pack again. A signed pack opened this way loses its signature, because nothing can show the signer's files are the ones inside.

## Decisions

These change what people, scripts or files see, so each needed a decision before that part is built. All of them are decided (December 13, 2026), each as recommended.

1. **Plain JSON until a file has a script, instead of asking to convert. Decided** (problem 2).
2. **Ship a release that recognizes packs before any release writes them. Decided** (problem 1).
3. **One checksum, in `manifest.json`, not a second one in the main JSON. Decided** (problem 4).
4. **A patch with a changed script opens, with that script turned off until approved,** and one approval window covers new and changed scripts. **Decided.** The other choice was to refuse the whole file, as Glass does for an imported pack.
5. **Approved scripts are remembered separately by each app. Decided.** A script approved for Patchbay was read as a Patchbay step. The same text on a Sequencer input does something else.
6. **Sequencer input scripts are `.js` files in a known folder inside the Sequencer's documents folder. Decided.** Being in the folder doesn't run them. The person picks one for each input, and that choice is a setting on this PC. A sequence never carries one (problem 7).
7. **Import reads a script file from beside a plain JSON patch, for assistants. Decided** (problem 8).
8. **The MIDI-CI responder's `.midici` file moves into the pack** when the patch is a pack, so a patch with one travels as one file. **Decided, as a follow-up.** It isn't needed for scripts.
9. **Offer to open a pack that a zip tool rewrote,** with every script in it off until approved. **Decided** (problem 9). The other choice was to say it's damaged and refuse it.

## Work, in order

1. In both apps: recognize a pack and say that it needs a newer version (decision 2). Ship it. Patchbay does this now. The Sequencer is next.
2. In `midi-app-shared`: add the `MidiSequence` pack kind, and a way for `OpenContentPack` to report which files' hashes didn't match instead of refusing the pack.
3. In `midi-app-shared`: the approved-scripts list (built from Glass's SysEx list), the approval window, and its strings in resource files, shared by both apps.
4. Patchbay: read and write patch packs, the script step, version 4, the **Earlier versions** copy, export and import of a single script, and the agent guide update.
5. The Sequencer: the same for sequences, plus its own **Earlier versions** copy, the **Input scripts** folder, and the choice of script for each input (decision 6).
6. Tests: telling the two kinds apart by their first bytes, plain and pack round trips, a renamed file of the other kind, every `ContentPackProblem`, a changed script, a changed `patch.json`, a missing script, a pack from a newer version, a pack opened by a version from before scripts, and the bytes staying the same across saves.
