// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <WexTestClass.h>

#include "UmpMessageFacts.h"

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
    return TRUE;
}

// The engine reads word counts, groups and channels from this table, so it's built before any
// test runs, the way a host builds it before routing starts.
MODULE_SETUP(BuildUmpMessageFacts);
bool BuildUmpMessageFacts()
{
    return midiapp::UmpMessageFacts::Initialize();
}
