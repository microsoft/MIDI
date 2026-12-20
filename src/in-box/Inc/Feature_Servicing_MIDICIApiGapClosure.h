// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: the SDK's MIDI-CI session and device responder didn't follow MIDI-CI 1.2.1 and
// the Common Rules for Property Exchange 1.2 in ways apps and devices can see. An interrupted
// read could turn part of the caller's data into a valid message, and a request could return
// a partial list. Property Exchange ignored Timeout Wait, Notify, chunk order, status codes,
// media types and Mcoded7, reused Request IDs, and matched a NAK to the wrong request. The
// session never answered Discovery or Invalidate MUID. The responder answered for blocks that
// don't declare MIDI-CI, reassembled every group in one buffer, and sent each message one
// packet at a time from several threads.
// Apps had no way to manage profiles by address, accept a Property Exchange Set, or use
// Process Inquiry and MIDI Message Reports.
//
// Fix: both roles follow those specifications, report failures through the result of each
// operation, and the contract 2 members add managed profiles, Property Exchange Set, Process
// Inquiry and MIDI Message Reports.
//
// Rollback restores the previous behavior of every existing path. The contract 2 members then
// fail without sending anything, their options read false, and their events never fire. The
// WinRT noexcept annotations and the protection at the ABI boundary apply to both paths.

class Feature_Servicing_MIDICIApiGapClosure
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDICIApiGapClosure_IsEnabled()
{
    return Feature_Servicing_MIDICIApiGapClosure::IsEnabled();
}
