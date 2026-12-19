// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: an interrupted read could turn part of the caller's data into a valid MIDI-CI
// message. A session could also return a partial list or fault a request on an SDK failure.
//
// Fix: discard incomplete input and snapshots, and report failures through the result of
// the MIDI-CI operation instead of an exception.
//
// Rollback restores the previous input, snapshot and request handling. The WinRT noexcept
// annotations and the protection at the ABI boundary apply to both paths.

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
