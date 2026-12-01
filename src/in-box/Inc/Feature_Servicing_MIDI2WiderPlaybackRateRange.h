// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: MidiSequencePlayer, and the Windows MIDI Player app built on the same playback engine,
// only played a sequence from 0.25 to 2.0 times the speed it was written at. Customers practicing
// a part asked for slower than a quarter speed, and for faster than double to skim through a song.
//
// Fix: the playback clock accepts rates from 0.1 to 4.0, and MinimumPlaybackRate and
// MaximumPlaybackRate report those limits. No API surface changes.
//
// Rollback: restores the 0.25 to 2.0 range, and the properties report 0.25 and 2.0 again.

class Feature_Servicing_MIDI2WiderPlaybackRateRange
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};
