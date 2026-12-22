// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: when a MIDI 2.0 endpoint whose function blocks are not static moves a block to other
// groups without changing how many groups it spans, midisrv stops with an access violation, and
// every app on the PC loses MIDI. The service compares the MIDI 1.0 port name table built from the
// new blocks with the one it published before. The comparison checks only that the two tables
// have the same number of entries, then reads each group's entry from the other table without
// checking that it exists. The same happens when one of several blocks moves, when an inactive
// block moves, and when a receive-only block moves.
//
// A second problem in the same code: a block's first group and group count come from the device
// unchecked. The loop that names the ports counts groups in 8 bits, so a block whose first group
// plus group count is 256 or more never finishes, and MIDI on the PC stops responding.
//
// Fix: the comparison treats a group that is missing from the other table as a difference, so the
// new table is published and the MIDI 1.0 ports for the old groups are removed and ports for the
// new groups are created. Both loops that walk a block's groups stop after group index 15, the
// last group that exists.
//
// Rollback restores the previous behavior: moving a function block without resizing it stops the
// service, and a block that claims groups past 15 adds name table entries for them, or hangs the
// service when its first group plus group count is 256 or more.

class Feature_Servicing_MIDI2FunctionBlockGroupChanges
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2FunctionBlockGroupChanges_IsEnabled()
{
    return true;
}
