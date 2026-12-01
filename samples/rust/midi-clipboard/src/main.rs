// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

//! Windows MIDI Services sample code
//!
//! FOCUS OF THIS SAMPLE: copying and pasting MIDI notes on the Windows clipboard
//! in the formats Windows MIDI Sequencer writes and reads.
//!
//! - `"MIDI 2.0 Clip File"`: the bytes of a MIDI Clip File (.midi2): MIDI 2.0 notes, timed
//! - `"Standard MIDI File"`: the bytes of a format 0 Standard MIDI File (.mid): MIDI 1.0 notes, timed
//! - `CF_UNICODETEXT`: one Universal MIDI Packet a line, as hex words: no times
//!
//! The formats are described at <https://microsoft.github.io/MIDI/kb/midi-clipboard-formats/>
//!
//! This is plain Win32 through the `windows-sys` crate. It doesn't need the Windows
//! MIDI Services SDK, it never connects to the MIDI service, and it makes no sound.
//!
//! ```text
//! cargo run -- copy     puts two notes on the clipboard in all three formats
//! cargo run -- paste    reads the "MIDI 2.0 Clip File" on the clipboard
//! cargo run -- show     prints the bytes "copy" would write, and checks the reader
//!                       against them, without touching the clipboard
//! cargo run             copy, then paste
//! ```
//!
//! EVERYTHING ON THE CLIPBOARD CAME FROM SOME OTHER APP. The reader below treats it
//! as untrusted: it caps sizes and counts, checks every length, and keeps what it
//! read when the data ends early.

use std::collections::{BTreeMap, VecDeque};
use std::ptr::{copy_nonoverlapping, null, null_mut};

use windows_sys::Win32::Foundation::{GlobalFree, HWND};
use windows_sys::Win32::System::DataExchange::{
    CloseClipboard, EmptyClipboard, GetClipboardData, OpenClipboard, RegisterClipboardFormatW,
    SetClipboardData,
};
use windows_sys::Win32::System::LibraryLoader::GetModuleHandleW;
use windows_sys::Win32::System::Memory::{
    GlobalAlloc, GlobalLock, GlobalSize, GlobalUnlock, GMEM_MOVEABLE,
};
use windows_sys::Win32::System::Ole::CF_UNICODETEXT;
use windows_sys::Win32::System::Threading::Sleep;
use windows_sys::Win32::UI::WindowsAndMessaging::{CreateWindowExW, DestroyWindow, HWND_MESSAGE};

/// Registered clipboard format names. Register them with these exact names.
const CLIP_FILE_FORMAT_NAME: &str = "MIDI 2.0 Clip File";
const STANDARD_MIDI_FILE_FORMAT_NAME: &str = "Standard MIDI File";

// Limits for reading. Anything bigger isn't read at all.
const MAXIMUM_CLIPBOARD_BYTES: usize = 16 * 1024 * 1024;
const MAXIMUM_MESSAGES: usize = 4_000_000;
const MAXIMUM_NOTES: usize = 500_000;
const MAXIMUM_NAME_BYTES: usize = 4096;

const TICKS_PER_QUARTER_NOTE: u16 = 960;

#[derive(Clone, Debug, Default, PartialEq)]
struct Note {
    tick: u64, // from the start of the copy
    length: u64,
    group: u8,   // 0 to 15 (people count these from 1)
    channel: u8, // 0 to 15 (people count these from 1)
    number: u8,  // 60 is middle C
    velocity: u16,
    attribute_type: u8, // 0 = no attribute
    attribute_data: u16,
    release_velocity: u16,
}

// ---- writing ----------------------------------------------------------------

fn append_word(bytes: &mut Vec<u8>, word: u32) {
    // A clip file is big endian.
    bytes.extend_from_slice(&word.to_be_bytes());
}

/// A Delta Clockstamp holds 20 bits. A longer gap is a full one, then a NOOP,
/// then the rest (M2-116-U section 3.2.2).
fn append_delta(bytes: &mut Vec<u8>, mut ticks: u64) {
    while ticks > 0xFFFFF {
        append_word(bytes, 0x004F_FFFF);
        append_word(bytes, 0x0000_0000);
        ticks -= 0xFFFFF;
    }

    append_word(bytes, 0x0040_0000 | ticks as u32);
}

fn append_stream_message(bytes: &mut Vec<u8>, status: u32) {
    append_delta(bytes, 0);
    append_word(bytes, 0xF000_0000 | (status << 16));
    append_word(bytes, 0);
    append_word(bytes, 0);
    append_word(bytes, 0);
}

struct NoteMessage {
    tick: u64,
    on: bool,
    index: usize,
    words: [u32; 2],
}

/// Every note on and note off, in the order all three formats use: by time, and
/// at one time note offs first, so a note that ends where the same note starts
/// again pairs up right.
fn note_messages(notes: &[Note]) -> Vec<NoteMessage> {
    let mut messages = Vec::with_capacity(notes.len() * 2);

    for (index, note) in notes.iter().enumerate() {
        let address = (u32::from(note.group & 0x0F) << 24)
            | (u32::from(note.channel & 0x0F) << 16)
            | (u32::from(note.number & 0x7F) << 8);

        messages.push(NoteMessage {
            tick: note.tick,
            on: true,
            index,
            words: [
                0x4090_0000 | address | u32::from(note.attribute_type),
                (u32::from(note.velocity) << 16) | u32::from(note.attribute_data),
            ],
        });

        messages.push(NoteMessage {
            tick: note.tick + note.length.max(1),
            on: false,
            index,
            words: [
                0x4080_0000 | address,
                u32::from(note.release_velocity) << 16,
            ],
        });
    }

    messages.sort_by_key(|message| (message.tick, message.on, message.index));
    messages
}

/// Tempo and time signature go in the header for reference.
fn write_clip_file(
    notes: &[Note],
    name: &str,
    beats_per_minute: f64,
    numerator: u8,
    denominator_power_of_two: u8,
) -> Vec<u8> {
    let mut bytes = b"SMF2CLIP".to_vec();

    // DCS 0, then Delta Clockstamp Ticks Per Quarter Note.
    append_delta(&mut bytes, 0);
    append_word(&mut bytes, 0x0030_0000 | u32::from(TICKS_PER_QUARTER_NOTE));

    // Clip Configuration Header: Set Tempo (10 ns units per quarter note), then
    // Set Time Signature. Both are Flex Data sent to the whole group.
    append_delta(&mut bytes, 0);
    for word in [0xD010_0000, (6.0e9 / beats_per_minute).round() as u32, 0, 0] {
        append_word(&mut bytes, word);
    }

    append_delta(&mut bytes, 0);
    let signature =
        (u32::from(numerator) << 24) | (u32::from(denominator_power_of_two) << 16) | (8 << 8);
    for word in [0xD010_0001, signature, 0, 0] {
        append_word(&mut bytes, word);
    }

    // Start of Clip. Time 0 is the start of the first copied note.
    append_stream_message(&mut bytes, 0x20);

    // MIDI Clip Name: Flex Data text, status bank 1, status 3, 12 bytes a packet.
    let packets: Vec<&[u8]> = name.as_bytes().chunks(12).collect();

    for (index, text) in packets.iter().enumerate() {
        let form: u32 = match (packets.len(), index) {
            (1, _) => 0, // complete in one packet
            (_, 0) => 1,
            (count, i) if i + 1 == count => 3,
            _ => 2,
        };

        let mut words = [0xD010_0103 | (form << 22), 0, 0, 0];

        for (i, value) in text.iter().enumerate() {
            words[1 + i / 4] |= u32::from(*value) << (24 - 8 * (i % 4));
        }

        append_delta(&mut bytes, 0);
        for word in words {
            append_word(&mut bytes, word);
        }
    }

    let mut last = 0;

    for message in note_messages(notes) {
        append_delta(&mut bytes, message.tick - last);
        append_word(&mut bytes, message.words[0]);
        append_word(&mut bytes, message.words[1]);
        last = message.tick;
    }

    // End of Clip, at the end of the last note. Nothing follows it.
    append_stream_message(&mut bytes, 0x21);
    bytes
}

fn append_variable_length(bytes: &mut Vec<u8>, value: u32) {
    let mut groups = vec![(value & 0x7F) as u8];
    let mut rest = value >> 7;

    while rest != 0 {
        groups.push(((rest & 0x7F) as u8) | 0x80);
        rest >>= 7;
    }

    bytes.extend(groups.iter().rev());
}

/// A format 0 Standard MIDI File for apps that only know MIDI 1.0. Group and
/// note attributes don't fit, and 16-bit velocities become 7-bit (M2-115).
fn write_standard_midi_file(
    notes: &[Note],
    name: &str,
    beats_per_minute: f64,
    numerator: u8,
    denominator_power_of_two: u8,
) -> Vec<u8> {
    let mut track = Vec::new();

    if !name.is_empty() {
        track.extend_from_slice(&[0x00, 0xFF, 0x03]);
        append_variable_length(&mut track, name.len() as u32);
        track.extend_from_slice(name.as_bytes());
    }

    track.extend_from_slice(&[
        0x00,
        0xFF,
        0x58,
        0x04,
        numerator,
        denominator_power_of_two,
        0x18,
        0x08,
    ]);

    let microseconds = (60_000_000.0 / beats_per_minute).round() as u32;
    track.extend_from_slice(&[0x00, 0xFF, 0x51, 0x03]);
    track.extend_from_slice(&microseconds.to_be_bytes()[1..]);

    let mut last = 0;

    for message in note_messages(notes) {
        let channel = ((message.words[0] >> 16) & 0x0F) as u8;
        let number = ((message.words[0] >> 8) & 0x7F) as u8;
        let mut velocity = (message.words[1] >> 25) as u8;

        // A MIDI 1.0 note on at velocity 0 is a note off, so the quietest note on is 1.
        if message.on && velocity == 0 {
            velocity = 1;
        }

        append_variable_length(&mut track, (message.tick - last).min(0x0FFF_FFFF) as u32);
        track.extend_from_slice(&[
            if message.on { 0x90 } else { 0x80 } | channel,
            number,
            velocity,
        ]);
        last = message.tick;
    }

    track.extend_from_slice(&[0x00, 0xFF, 0x2F, 0x00]);

    let mut bytes = b"MThd".to_vec();
    bytes.extend_from_slice(&[0, 0, 0, 6, 0, 0, 0, 1]);
    bytes.extend_from_slice(&TICKS_PER_QUARTER_NOTE.to_be_bytes());
    bytes.extend_from_slice(b"MTrk");
    append_word(&mut bytes, track.len() as u32);
    bytes.extend_from_slice(&track);
    bytes
}

/// What Windows MIDI Monitor's "Copy as UMP words" writes: one message a line.
fn write_ump_word_text(notes: &[Note]) -> String {
    note_messages(notes)
        .iter()
        .map(|message| format!("{:08X} {:08X}\r\n", message.words[0], message.words[1]))
        .collect()
}

// ---- reading ----------------------------------------------------------------

/// Words in a Universal MIDI Packet, from its message type (M2-104-UM).
fn ump_word_count(first_word: u32) -> usize {
    const COUNTS: [usize; 16] = [1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4];
    COUNTS[(first_word >> 28) as usize]
}

/// M2-115 Min-Center-Max upscaling, for MIDI 1.0 notes in a clip file.
fn scale_7_to_16(value: u8) -> u16 {
    let value = u16::from(value & 0x7F);
    let shifted = value << 9;

    if value <= 64 {
        return shifted;
    }

    let repeat = value & 0x3F;
    shifted | (repeat << 3) | (repeat >> 3)
}

#[derive(Debug, PartialEq)]
enum ReadStatus {
    Read,
    NotAClipFile,
    TooLarge,
}

#[derive(Debug)]
struct PastedClip {
    status: ReadStatus,
    ticks_per_quarter_note: u16,
    beats_per_minute: Option<f64>, // from the header, for reference
    name: String,
    notes: Vec<Note>, // in the file's ticks, from Start of Clip
    end_tick: u64,
    truncated: bool,      // the data ended before End of Clip
    skipped_notes: usize, // over MAXIMUM_NOTES
}

fn read_clip_file(bytes: &[u8]) -> PastedClip {
    let mut pasted = PastedClip {
        status: ReadStatus::NotAClipFile,
        ticks_per_quarter_note: 960,
        beats_per_minute: None,
        name: String::new(),
        notes: Vec::new(),
        end_tick: 0,
        truncated: false,
        skipped_notes: 0,
    };

    if bytes.len() > MAXIMUM_CLIPBOARD_BYTES {
        pasted.status = ReadStatus::TooLarge;
        return pasted;
    }

    if !bytes.starts_with(b"SMF2CLIP") {
        return pasted;
    }

    pasted.status = ReadStatus::Read;

    // Note ons still waiting for their note off, oldest first, by group, channel and note.
    let mut open: BTreeMap<u32, VecDeque<usize>> = BTreeMap::new();

    let mut in_clip = false;
    let mut ended = false;
    let mut tick: u64 = 0; // 64 bits: a hostile file can add up to far more than 32
    let mut clip_start: u64 = 0;
    let mut messages = 0usize;
    let mut position = 8usize;
    let mut name: Vec<u8> = Vec::new();

    while !ended {
        // Every length is a claim to check against the bytes that are really there.
        let Some(first) = bytes.get(position..position + 4) else {
            pasted.truncated = true;
            break;
        };

        let count = ump_word_count(u32::from_be_bytes([first[0], first[1], first[2], first[3]]));

        let Some(packet) = bytes.get(position..position + count * 4) else {
            pasted.truncated = true;
            break;
        };

        let mut words = [0u32; 4];
        for (i, word) in words.iter_mut().take(count).enumerate() {
            let at = i * 4;
            *word =
                u32::from_be_bytes([packet[at], packet[at + 1], packet[at + 2], packet[at + 3]]);
        }

        position += count * 4;
        messages += 1;

        if messages > MAXIMUM_MESSAGES {
            pasted.truncated = true;
            break;
        }

        let message_type = words[0] >> 28;
        let status4 = (words[0] >> 20) & 0x0F;

        match message_type {
            0x0 => {
                if status4 == 0x4 {
                    tick += u64::from(words[0] & 0xFFFFF); // Delta Clockstamp
                } else if status4 == 0x3 {
                    let ticks = (words[0] & 0xFFFF) as u16;
                    pasted.ticks_per_quarter_note = if ticks == 0 { 960 } else { ticks };
                    // 0 is reserved
                }
                continue;
            }
            0xF => {
                let status = (words[0] >> 16) & 0x3FF;
                if status == 0x20 && !in_clip {
                    in_clip = true;
                    clip_start = tick;
                } else if status == 0x21 && in_clip {
                    ended = true;
                }
                continue;
            }
            _ => {}
        }

        // Set Tempo in the Clip Configuration Header, for reference.
        if !in_clip {
            if message_type == 0xD && (words[0] & 0xFFFF) == 0x0000 && words[1] != 0 {
                pasted.beats_per_minute = Some(6.0e9 / f64::from(words[1]));
            }
            continue;
        }

        let at = tick - clip_start;

        // MIDI Clip Name: Flex Data, status bank 1, status 3. Form 0 and 1 start the
        // text, and 0 and 3 finish it.
        if message_type == 0xD && ((words[0] >> 8) & 0xFF) == 0x01 && (words[0] & 0xFF) == 0x03 {
            let form = (words[0] >> 22) & 0x03;

            if form == 0 || form == 1 {
                name.clear();
            }

            let text = words[1..].iter().flat_map(|word| word.to_be_bytes());
            for value in text.take_while(|value| *value != 0) {
                if name.len() < MAXIMUM_NAME_BYTES {
                    name.push(value);
                }
            }

            if (form == 0 || form == 3) && pasted.name.is_empty() {
                pasted.name = String::from_utf8_lossy(&name).into_owned();
            }
            continue;
        }

        // Notes: MIDI 2.0 (message type 4) and MIDI 1.0 (message type 2).
        // Everything else is skipped.
        if (message_type != 0x4 && message_type != 0x2) || (status4 != 0x9 && status4 != 0x8) {
            continue;
        }

        let mut note = Note {
            tick: at,
            group: ((words[0] >> 24) & 0x0F) as u8,
            channel: ((words[0] >> 16) & 0x0F) as u8,
            number: ((words[0] >> 8) & 0x7F) as u8,
            ..Default::default()
        };

        let key =
            (u32::from(note.group) << 11) | (u32::from(note.channel) << 7) | u32::from(note.number);

        let (is_on, velocity) = if message_type == 0x4 {
            // A MIDI 2.0 note on at velocity 0 is still a note on.
            note.attribute_type = (words[0] & 0xFF) as u8;
            note.attribute_data = (words[1] & 0xFFFF) as u16;
            (status4 == 0x9, (words[1] >> 16) as u16)
        } else {
            // A MIDI 1.0 note on at velocity 0 is a note off.
            let velocity7 = (words[0] & 0x7F) as u8;
            let is_on = status4 == 0x9 && velocity7 > 0;
            (
                is_on,
                if is_on || status4 == 0x8 {
                    scale_7_to_16(velocity7)
                } else {
                    0
                },
            )
        };

        if is_on {
            if pasted.notes.len() >= MAXIMUM_NOTES {
                pasted.skipped_notes += 1;
                continue;
            }

            note.velocity = velocity;
            open.entry(key).or_default().push_back(pasted.notes.len());
            pasted.notes.push(note);
        } else if let Some(index) = open.get_mut(&key).and_then(|waiting| waiting.pop_front()) {
            let started = &mut pasted.notes[index];
            started.length = (at - started.tick).max(1);
            started.release_velocity = velocity;
        }
    }

    // With no End of Clip, the clip ends where the data ends.
    pasted.end_tick = tick.saturating_sub(clip_start);

    if !ended {
        pasted.truncated = true;
    }

    // A note with no note off ends at End of Clip.
    for index in open.values().flatten() {
        let note = &mut pasted.notes[*index];
        note.length = pasted.end_tick.saturating_sub(note.tick).max(1);
    }

    pasted
}

// ---- the Windows clipboard --------------------------------------------------

fn wide(text: &str) -> Vec<u16> {
    text.encode_utf16().chain(std::iter::once(0)).collect()
}

/// Another app can have the clipboard open for a moment, so try a few times.
/// The clipboard closes when this is dropped.
struct OpenedClipboard;

impl OpenedClipboard {
    fn open(owner: HWND) -> Option<Self> {
        for _ in 0..10 {
            if unsafe { OpenClipboard(owner) } != 0 {
                return Some(OpenedClipboard);
            }
            unsafe { Sleep(50) };
        }
        None
    }

    fn set_bytes(&self, format: u32, data: &[u8]) -> bool {
        unsafe {
            let memory = GlobalAlloc(GMEM_MOVEABLE, data.len());
            if memory.is_null() {
                return false;
            }

            let locked = GlobalLock(memory) as *mut u8;
            if locked.is_null() {
                GlobalFree(memory);
                return false;
            }

            copy_nonoverlapping(data.as_ptr(), locked, data.len());
            GlobalUnlock(memory);

            // Once SetClipboardData succeeds, the clipboard owns the memory.
            if SetClipboardData(format, memory).is_null() {
                GlobalFree(memory);
                return false;
            }
        }
        true
    }

    /// None when the format isn't there. GlobalSize can be larger than the data;
    /// the reader goes by End of Clip.
    fn get_bytes(&self, format: u32) -> Option<Result<Vec<u8>, ReadStatus>> {
        unsafe {
            let memory = GetClipboardData(format);
            if memory.is_null() {
                return None;
            }

            let size = GlobalSize(memory);
            if size > MAXIMUM_CLIPBOARD_BYTES {
                return Some(Err(ReadStatus::TooLarge));
            }

            let locked = GlobalLock(memory) as *const u8;
            if locked.is_null() {
                return None;
            }

            let bytes = std::slice::from_raw_parts(locked, size).to_vec();
            GlobalUnlock(memory);
            Some(Ok(bytes))
        }
    }
}

impl Drop for OpenedClipboard {
    fn drop(&mut self) {
        unsafe { CloseClipboard() };
    }
}

fn sample_notes() -> Vec<Note> {
    // Two notes, a quarter note each at 960 ticks per quarter note: middle C, then E.
    let note = |tick, number, velocity| Note {
        tick,
        length: 960,
        number,
        velocity,
        release_velocity: 0x8000,
        ..Default::default()
    };

    vec![note(0, 60, 0xC000), note(960, 64, 0xA000)]
}

const SAMPLE_NAME: &str = "Two notes";

fn print_hex(title: &str, bytes: &[u8]) {
    print!("{title}, {} bytes:", bytes.len());
    for (i, byte) in bytes.iter().enumerate() {
        if i % 16 == 0 {
            print!("\n  {byte:02X}");
        } else {
            print!(" {byte:02X}");
        }
    }
    println!();
}

/// Prints what "copy" would put on the clipboard, and checks the reader against
/// it, without touching the clipboard.
fn show() -> i32 {
    let notes = sample_notes();
    let clip_file = write_clip_file(&notes, SAMPLE_NAME, 120.0, 4, 2);
    print_hex("MIDI 2.0 Clip File", &clip_file);
    print_hex(
        "Standard MIDI File",
        &write_standard_midi_file(&notes, SAMPLE_NAME, 120.0, 4, 2),
    );
    print!("Text:\n{}", write_ump_word_text(&notes));

    let pasted = read_clip_file(&clip_file);
    let mut ok = pasted.status == ReadStatus::Read
        && !pasted.truncated
        && pasted.name == SAMPLE_NAME
        && pasted.end_tick == 1920
        && pasted.notes == notes;

    // Cut short at every length: the reader has to stop cleanly every time.
    for size in 0..clip_file.len() {
        let part = read_clip_file(&clip_file[..size]);
        ok &= if size < 8 {
            part.status == ReadStatus::NotAClipFile
        } else {
            part.status == ReadStatus::Read && part.truncated
        };
    }

    // Damage each byte in turn: the reader has to cope with whatever it finds.
    for at in 8..clip_file.len() {
        let mut damaged = clip_file.clone();
        damaged[at] ^= 0xFF;
        ok &= read_clip_file(&damaged).status == ReadStatus::Read;
    }

    println!(
        "Read back: {}",
        if ok { "every check passed" } else { "FAILED" }
    );
    if ok {
        0
    } else {
        1
    }
}

fn copy(owner: HWND, clip_file_format: u32, standard_midi_file_format: u32) -> i32 {
    let notes = sample_notes();
    let clip_file = write_clip_file(&notes, SAMPLE_NAME, 120.0, 4, 2);
    let standard_midi_file = write_standard_midi_file(&notes, SAMPLE_NAME, 120.0, 4, 2);
    let text: Vec<u8> = wide(&write_ump_word_text(&notes))
        .iter()
        .flat_map(|unit| unit.to_le_bytes())
        .collect();

    let Some(clipboard) = OpenedClipboard::open(owner) else {
        println!("Couldn't open the clipboard.");
        return 1;
    };

    // Put all three on at once, so every app finds the best one it knows.
    let ok = unsafe { EmptyClipboard() } != 0
        && clipboard.set_bytes(clip_file_format, &clip_file)
        && clipboard.set_bytes(standard_midi_file_format, &standard_midi_file)
        && clipboard.set_bytes(u32::from(CF_UNICODETEXT), &text);

    drop(clipboard);

    if !ok {
        println!("Couldn't copy the notes.");
        return 1;
    }

    println!(
        "Copied 2 notes: {} bytes of clip file, {} bytes of Standard MIDI File, and text.",
        clip_file.len(),
        standard_midi_file.len()
    );
    0
}

fn paste(owner: HWND, clip_file_format: u32) -> i32 {
    let Some(clipboard) = OpenedClipboard::open(owner) else {
        println!("Couldn't open the clipboard.");
        return 1;
    };

    let bytes = clipboard.get_bytes(clip_file_format);
    drop(clipboard);

    let pasted = match bytes {
        Some(Ok(bytes)) => read_clip_file(&bytes),
        Some(Err(_)) => {
            println!("The clip file on the clipboard is too large to read.");
            return 1;
        }
        None => read_clip_file(&[]),
    };

    if pasted.status != ReadStatus::Read {
        println!("There's no MIDI 2.0 Clip File on the clipboard.");
        return 1;
    }

    print!(
        "Clip \"{}\", {} ticks per quarter note",
        pasted.name, pasted.ticks_per_quarter_note
    );
    if let Some(bpm) = pasted.beats_per_minute {
        print!(", copied at {bpm:.2} BPM");
    }
    println!(
        ", {} notes, {} ticks long{}",
        pasted.notes.len(),
        pasted.end_tick,
        if pasted.truncated {
            " (the data ended early)"
        } else {
            ""
        }
    );

    for note in &pasted.notes {
        println!(
            "  tick {:6}  length {:6}  group {:2}  channel {:2}  note {:3}  velocity 0x{:04X}  release 0x{:04X}",
            note.tick,
            note.length,
            note.group + 1,
            note.channel + 1,
            note.number,
            note.velocity,
            note.release_velocity
        );
    }

    if pasted.skipped_notes > 0 {
        println!("{} notes were left out.", pasted.skipped_notes);
    }
    0
}

fn main() {
    let command = std::env::args().nth(1).unwrap_or_default();

    let code = match command.as_str() {
        "show" => show(),
        "" | "copy" | "paste" => {
            let clip_file_format =
                unsafe { RegisterClipboardFormatW(wide(CLIP_FILE_FORMAT_NAME).as_ptr()) };
            let standard_midi_file_format =
                unsafe { RegisterClipboardFormatW(wide(STANDARD_MIDI_FILE_FORMAT_NAME).as_ptr()) };

            if clip_file_format == 0 || standard_midi_file_format == 0 {
                println!("Couldn't register the clipboard formats.");
                std::process::exit(1);
            }

            // SetClipboardData needs a window to own the clipboard. A message-only window is enough.
            let class = wide("STATIC");
            let owner = unsafe {
                CreateWindowExW(
                    0,
                    class.as_ptr(),
                    null(),
                    0,
                    0,
                    0,
                    0,
                    0,
                    HWND_MESSAGE,
                    null_mut(),
                    GetModuleHandleW(null()),
                    null(),
                )
            };

            if owner.is_null() {
                println!("Couldn't create a window to own the clipboard.");
                std::process::exit(1);
            }

            let mut code = 0;
            if command != "paste" {
                code = copy(owner, clip_file_format, standard_midi_file_format);
            }
            if code == 0 && command != "copy" {
                code = paste(owner, clip_file_format);
            }

            unsafe { DestroyWindow(owner) };
            code
        }
        _ => {
            println!("Usage: midi-clipboard [copy | paste | show]");
            2
        }
    };

    std::process::exit(code);
}
