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

// The steps under test read their message facts from this table, so it's built before any test
// runs, the way Windows MIDI Patchbay builds it before routing starts.
MODULE_SETUP(BuildUmpMessageFacts);
bool BuildUmpMessageFacts()
{
    return midiapp::UmpMessageFacts::Initialize();
}
