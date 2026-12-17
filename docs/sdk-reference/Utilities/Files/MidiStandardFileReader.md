---
layout: sdk_reference_page
title: MidiStandardFileReader
namespace: Windows.Devices.Midi2.Utilities.Files
type: runtimeclass
description: Reads a Standard MIDI File into a sequence you can play or draw
---

`MidiStandardFileReader` reads all three Standard MIDI File formats, including files wrapped in RIFF. A successful read gives you a [`MidiSequence`]({{ site.baseurl }}/sdk-reference/Utilities/Sequencing/MidiSequence/) in the result's `Sequence` property.

This is a static class. There's nothing to create.

Reading is asynchronous because a file may come from anywhere, and because a large file takes a while to read. A file with hundreds of thousands of events isn't unusual.

## Static Methods

| Method | Description |
| ------ | ----------- |
| `ReadAsync(stream)` | Reads from an `IRandomAccessStream` with the default limits |
| `ReadAsync(stream, options)` | Reads from an `IRandomAccessStream` with these [`MidiFileReadOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadOptions/) |
| `ReadFromFileAsync(file)` | Reads from a `StorageFile` with the default limits |
| `ReadFromFileAsync(file, options)` | Reads from a `StorageFile` with these [`MidiFileReadOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadOptions/) |

All four return an `IAsyncOperation<MidiFileReadResult>`. Await the operation and check `Succeeded` on the [`MidiFileReadResult`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadResult/) before using `Sequence`.

## Remarks

`ReadAsync` reads the stream from byte zero, not from its current position. Null options select the defaults. A null file or stream gives `ReadError`.

By default, the reader can return playable events from a damaged file and set `Truncated` to true. Set `FailOnUnreadableData` to reject those reads. Some limits can leave out data without setting `Truncated`. See [`MidiFileReadOptions`]({{ site.baseurl }}/sdk-reference/Utilities/Files/MidiFileReadOptions/).

Many MIDI files don't say how their text is encoded. The reader gives you the title, copyright, track names and lyrics as WinRT strings, not encoded bytes. It tries UTF-8 first. Then it tries the encodings older files used for East Asian languages: Shift-JIS for Japanese, GBK for Simplified Chinese, Big5 for Traditional Chinese, and code page 949 for Korean. If none fits, it uses Latin-1, which many older Western files use. It picks one of the East Asian encodings only when every piece of text in the file reads cleanly that way and some of it clearly looks like real text in that language, so Western text with accented letters stays as it was. The same bytes can often be read in more than one of them, and then the reader picks the one that looks most like real text.

Some files do say how their text is encoded, using the tags from the MIDI Association's RP-026, and those tags win over the guess:

- A lyric that starts with `{@JP}` switches the lyrics that follow it to Shift-JIS, and `{@LATIN}` switches them to ANSI (Windows code page 1252), until the next tag. The tag is removed from the lyric, so it doesn't show up as a word to sing.
- The first of those tags in a file also decides the other text in the file, such as the title and track names, unless all of that text is UTF-8.
- After a tag RP-026 doesn't define, lyrics with characters outside ASCII are left out until a `{@JP}` or `{@LATIN}` tag appears, as RP-026 asks. Plain ASCII lyrics are kept.
- Any text that starts with a Unicode byte order mark is read as UTF-16 or UTF-8.
- Song information tags in lyrics, such as `{#Title=...}`, `{#Composer=...}`, `{#Lyrics=...}` and `{#Artist=...}`, are taken out of the lyrics. A title from these tags becomes the sequence's `Title`. The other items aren't available from `MidiSequence` yet.

## Example

```cpp
auto result{ co_await MidiStandardFileReader::ReadFromFileAsync(file) };

if (result.Succeeded())
{
    auto sequence = result.Sequence();

    if (result.Truncated())
    {
        // still playable, but the file ended before it said it would
    }
}
```

## Samples

These read a file, show its title, length, tempo, time signature, and tracks, and then play it. Pass the path of a MIDI file on the command line, or leave it off to play one that comes with Windows.

* [C++/WinRT midi-file-player](https://github.com/microsoft/MIDI/tree/main/samples/cpp-winrt/midi-file-player)
* [C# midi-file-player](https://github.com/microsoft/MIDI/tree/main/samples/csharp-net/midi-file-player)
