// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The MIDI Script engine running real scripts in QuickJS-ng, through the step a host uses. These
// cover what the JSON conformance cases can't: real time limits, real memory limits, the stack,
// the sandbox, and the order of calls and deliveries (MIDI Script contract, sections 14 and 15).
class EngineTests : public WEX::TestClass<EngineTests>
{
public:
    BEGIN_TEST_CLASS(EngineTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(RunawayCallsTripTheBreaker);
    TEST_METHOD(RunawayTopLevelCodeDoesntLoad);
    TEST_METHOD(OutOfMemoryReloadsUntilTheBreakerTrips);
    TEST_METHOD(OutOfMemoryInTopLevelCodeDoesntRetry);
    TEST_METHOD(StackOverflowIsARangeError);
    TEST_METHOD(RefusedJavaScriptDoesntLoad);
    TEST_METHOD(CompilersAreGone);
    TEST_METHOD(GlobalsMatchTheCatalog);
    TEST_METHOD(MessageBuffersStayPut);
    TEST_METHOD(MistakesAreIgnoredAndCounted);
    TEST_METHOD(CheckingModeThrowsInstead);
    TEST_METHOD(HostGlobalsCantBeReplaced);
    TEST_METHOD(DeclareAppliesItsSettings);
    TEST_METHOD(DeclareRefusesBadSettings);
    TEST_METHOD(ForwardChecksItsArguments);
    TEST_METHOD(ForwardsCarryTheirRunValues);
    TEST_METHOD(AnErrorPassesTheOriginalThrough);
    TEST_METHOD(NotesEndWhenACopyIsThrownAway);
    TEST_METHOD(ACallInsideACallIsRefused);
    TEST_METHOD(SharedAndHostValuesReachTheHost);
};
