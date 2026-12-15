// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://github.com/microsoft/MIDI/
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Service-side tests for the Virtual MIDI transport's configuration manager.
//
// These tests check the transport's replies directly, including malformed requests the
// SDK can't produce. A product instance id with spaces can also come from the SDK,
// which sends the id as declared.
//
// Note on scope: this transport's configuration manager implements "create" only, with no
// removal command, so anything successfully created here would live until the service restarts.
// These tests therefore stay on the paths which create nothing.
class VirtualMidiConfigTests
    : public WEX::TestClass<VirtualMidiConfigTests>
{
public:

    BEGIN_TEST_CLASS(VirtualMidiConfigTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    // basic behavior through hand-rolled json
    TEST_METHOD(TestEmptyCreateArrayIsAccepted);
    TEST_METHOD(TestMalformedJsonIsRejected);

    // BEGIN removal of Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId
    // untrusted config entries
    TEST_METHOD(TestUniqueIdWithInvalidCharactersIsRejected);
    TEST_METHOD(TestUniqueIdWithPathCharactersIsRejected);
    TEST_METHOD(TestServiceSurvivesAWholeBatchOfBadEntries);
    // END removal of Feature_Servicing_MIDI2VirtualDeviceHashedUniqueId
};
