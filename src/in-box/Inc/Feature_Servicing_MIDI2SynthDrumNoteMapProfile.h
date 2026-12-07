// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The built-in General MIDI synthesizer answers the MIDI-CI Default Drum Note Map profile
// (M2-125-UM, profile ID 7E 20 03 01 01).
//
// Problem: the synthesizer plays drums on the General MIDI note map, but it answered no MIDI-CI
// profile messages at all, and its Discovery reply did not declare Profile Configuration. An app
// such as Windows MIDI Keyboard could not learn that a channel plays drums or which notes have a
// sound.
//
// Fix: Discovery declares Profile Configuration. Profile Inquiry on a channel playing a drum kit
// lists the profile as on; on the function block, each such channel replies, then an empty reply
// on the function block ends the list (M2-102-U section 2.4). Profile Details Inquiry with target
// 0x01 returns the features byte and one bit for each note from 27 to 88 that the kit's regions
// cover. Set Profile Off is answered with a Profile Enabled Report, because the map can't be
// turned off. Anything else about a profile is refused with NAK status 0x04.
//
// Rolled back: Discovery declares Property Exchange and Process Inquiry only, and every profile
// message goes to the shared responder, which refuses it with NAK status 0x01 (not supported).

class Feature_Servicing_MIDI2SynthDrumNoteMapProfile
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2SynthDrumNoteMapProfile_IsEnabled()
{
    return true;
}
