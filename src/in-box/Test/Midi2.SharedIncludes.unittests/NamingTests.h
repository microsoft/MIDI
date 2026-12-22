// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

//MODULE_SETUP(ModuleSetup);
//bool ModuleSetup()
//{
//    winrt::init_apartment();
//    return true;
//}

class NamingTests
    : public WEX::TestClass<NamingTests>
{
public:

    BEGIN_TEST_CLASS(NamingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_CLASS_SETUP(ClassSetup);
    //TEST_CLASS_CLEANUP(ClassCleanup);

    //TEST_METHOD_SETUP(TestSetup);
    //TEST_METHOD_CLEANUP(TestCleanup);

    //TEST_METHOD(TestGetPreferredName);

    //TEST_METHOD(TestGetSourceEntry);
    //TEST_METHOD(TestGetDestinationEntry);

    //TEST_METHOD(TestUpdateSourceEntryCustomName);
    //TEST_METHOD(TestUpdateDestinationEntryCustomName);


    //TEST_METHOD(TestGetSourceEntryCustomName);
    //TEST_METHOD(TestGetDestinationEntryCustomName);


    //TEST_METHOD(TestPopulateAllEntriesForNativeUmpDevice);
    //TEST_METHOD(TestPopulateAllEntriesForMidi1DeviceUsingUmpDriver);

    TEST_METHOD(TestStringEndsWithSpecifiedNumber);

    // New-style naming. TestDeviceFixtures walks a table of real devices; add a row from a
    // midiksinfo dump rather than acquiring the hardware.
    TEST_METHOD(TestDeviceFixtures);
    TEST_METHOD(TestDeviceFixturesProduceUsableNames);
    TEST_METHOD(TestPlaceholderPortNameDetection);
    TEST_METHOD(TestPortNameCarriesDeviceName);
    TEST_METHOD(TestShortenDeviceNameToFit);
    TEST_METHOD(TestResolveDeviceSuppliedPortNamePrecedence);
    TEST_METHOD(TestPortNameSourceFlags);
    TEST_METHOD(TestResolveAutomaticPortNameSelection);
    TEST_METHOD(TestNameTableRebuild);
    TEST_METHOD(TestSecondDeviceOfSameModel);
    TEST_METHOD(TestFunctionBlockSpanningSeveralGroups);
    TEST_METHOD(TestModelNameRecovery);
    TEST_METHOD(TestRederiveAgainstInProtocolEndpointName);
    TEST_METHOD(TestLegacyDuplicateDeviceMarker);
    TEST_METHOD(TestLegacyPortNameMarkerPlacement);
    TEST_METHOD(TestDuplicateIndexReturnsToTheSameDevice);
    TEST_METHOD(TestDuplicateIndexIsReclaimedAfterADeviceIsRetired);
    TEST_METHOD(TestDuplicateIndexCountsEveryTransport);
    TEST_METHOD(TestDuplicateIndexIgnoresAClaimForAnotherName);
    TEST_METHOD(TestPortNameInputsRoundTrip);
    TEST_METHOD(TestGroupWordGivesWayToTheName);
    TEST_METHOD(TestCustomPortNamesArePublishedVerbatim);
    TEST_METHOD(TestPopulateEntryForNativeUmpDevice);
    TEST_METHOD(TestPopulateEntryForMidi1DeviceUsingUmpDriver);
    TEST_METHOD(TestPopulateEntryForMidi1DeviceUsingMidi1Driver);

    TEST_METHOD(TestValidateMidi1DriverAndMidi2DriverCreateCompatibleLegacyNames);

    TEST_METHOD(TestLegacyNameKeepsNonAsciiCharacters);

    TEST_METHOD(TestGitHubIssue652);
    TEST_METHOD(TestGitHubIssue616);

    // A non-static function block can move to other groups without changing size. The service
    // compares the rebuilt name table with the published one, so tables with the same number of
    // entries on different groups have to compare as different, not crash.
    TEST_METHOD(TestNameTablesOnDifferentGroupsAreNotEqual);
    TEST_METHOD(TestNameTablesWithDestinationsOnDifferentGroupsAreNotEqual);

    // TODO: Need to test reading/writing from property vectors


private:

};

