// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Problem: the Virtual MIDI transport refuses a virtual device whose product instance id has a
// character a device instance id can't hold, such as a dot or a space. The SDK sends the product
// instance id unchanged. Duplicate replies lack an error code and message, and a failure
// HRESULT from device creation prevents the service from forwarding the reply.
// CreateVirtualDevice returns null in either case.
//
// Fix: an id the transport would have refused is replaced with a decimal hash of the whole id,
// lowercased, which then goes through the normal truncate, lowercase and duplicate checks. The
// same id always gives the same device, and ids that differ only in case give the same device.
// Ids that are already valid are not changed. A refused duplicate and a failed device creation
// now set an error code and a message in the reply.
//
// Rollback restores the previous behavior: an id with invalid characters is refused, a duplicate
// reply carries no error code or message, and a failed device creation returns its HRESULT
// without a reply.

class Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId
{
public:
    static bool IsEnabled()
    {
        return true;
    }
};

inline bool Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId_IsEnabled()
{
    return true;
}
