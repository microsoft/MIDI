// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Intensity and Variation (design section 75): velocity scaled as it's sent, generators varied.
class IntensityTests : public WEX::TestClass<IntensityTests>
{
public:

    BEGIN_TEST_CLASS(IntensityTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(VelocityIsScaledButNeverZero);
    TEST_METHOD(VariationScalesChosenGenerators);
    TEST_METHOD(ControllersReachTheWholeRange);
    TEST_METHOD(EngineScalesOnlyTracksThatFollow);
    TEST_METHOD(FileKeepsIntensityAndVariation);
    TEST_METHOD(RemoteSetsIntensityAndVariation);
};
