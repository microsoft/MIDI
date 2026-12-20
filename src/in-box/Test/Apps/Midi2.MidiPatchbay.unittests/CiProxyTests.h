// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// A MIDI-CI proxy's rules, in CiProxyRules.cpp: when its Default Control Change Mapping profile
// may be on, what turns it off, and what an app's request does. The responder is a fake.
class CiProxyTests : public WEX::TestClass<CiProxyTests>
{
public:

    BEGIN_TEST_CLASS(CiProxyTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheProfileIsOnOnlyWhenEveryRuleHolds);
    TEST_METHOD(AnAppCanAlwaysTurnTheProfileOff);
    TEST_METHOD(OnlyTheDocumentsMappingProfileIsDeclared);
    TEST_METHOD(StartListensThenAddsThenResponds);
    TEST_METHOD(NoProfileIsClaimedWhenWindowsCantManageIt);
    TEST_METHOD(BypassingOrChangingTheRoutesWithdrawsTheProfile);
    TEST_METHOD(WithdrawTurnsTheProfileAndTheResponderOff);
    TEST_METHOD(AnAppsOffLastsAsLongAsTheDevice);
    TEST_METHOD(AnotherProgramPausesTheProfileUntilConfirmed);
    TEST_METHOD(TheTrackerReadsBothProtocols);
    TEST_METHOD(TheProxysMidiCiTrafficIsDropped);
};