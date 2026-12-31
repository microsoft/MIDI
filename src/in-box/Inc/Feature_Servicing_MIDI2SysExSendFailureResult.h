// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// SysEx send failures are logged and reported through the Boolean result.
// Rollback restores the original WinRT async error status and HRESULT.

class Feature_Servicing_MIDI2SysExSendFailureResult
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2SysExSendFailureResult_IsEnabled()
{
    return true;
}
