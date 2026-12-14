// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Runs every MIDI Script conformance test file (MIDI Script contract, section 16). By default
// they're the files copied next to this DLL, in MidiScriptConformance. To run one file or another
// folder, pass its path:
//
//   te Midi2.MidiScript.unittests.dll /name:ConformanceTests::* /p:ConformancePath=C:\path\to\test.json
class ConformanceTests : public WEX::TestClass<ConformanceTests>
{
public:
    BEGIN_TEST_CLASS(ConformanceTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryCasePasses);
};
