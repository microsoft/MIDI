// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// Error codes the transport puts in a configuration reply. An SDK enum for these has to use the
// same values, so this file must contain only defines that are valid in both C++ and MIDL.

#define VIRTUAL_DEVICE_ERROR_CODE_UNKNOWN_ERROR             0x00000000

#define VIRTUAL_DEVICE_ERROR_CODE_DEVICE_CREATION_FAILED    0x00000021

#define VIRTUAL_DEVICE_ERROR_CODE_DUPLICATE_UNIQUE_ID       0x00000041
