// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The MIDI-CI Profile Builder: its controller catalog, checks, MIDI Learn and .midici file, in
// midi-app-shared, and what Apply to patch does, in ProfileBuilderApply.cpp.
class ProfileBuilderTests : public WEX::TestClass<ProfileBuilderTests>
{
public:

    BEGIN_TEST_CLASS(ProfileBuilderTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheCatalogFollowsAppendixA);
    TEST_METHOD(WideValuesKeepTheTopAndTheCenter);
    TEST_METHOD(AnUncheckedFunctionMeansNoClaim);
    TEST_METHOD(EveryFunctionPresentIsAFullClaim);
    TEST_METHOD(AnAbsentFunctionIsAPartialClaim);
    TEST_METHOD(AClashMeansNoClaim);
    TEST_METHOD(AStandardFunctionHasToArriveAsAControlChange);
    TEST_METHOD(TheRowsThatCantWorkAreReported);
    TEST_METHOD(CapturedRowsWaitToBeAccepted);
    TEST_METHOD(OtherProgramsBlockTheClaimUnlessItCanPause);
    TEST_METHOD(AMovedFunctionTakesItsLowHalfAndHoldsBackTheNumber);
    TEST_METHOD(LearnKeepsMidi2Resolution);
    TEST_METHOD(LearnPutsMidi1ParametersBackTogether);
    TEST_METHOD(LearnNeverTakesAPerNoteControllerForAControlChange);
    TEST_METHOD(LearnSaysWhenItHearsAnotherChannelOrAProgram);
    TEST_METHOD(TryAValueSendsWhatTheControllerNeeds);
    TEST_METHOD(TheMidiCiFileRoundTrips);
    TEST_METHOD(TheMidiCiFileKeepsWhatTheDraftDoesntOwn);
    TEST_METHOD(TheProxyPublishesOnlyItsChannelsControls);
    TEST_METHOD(NoClaimTakesTheProfileOffTheChannel);
    TEST_METHOD(ApplyAddsTheStepsInOrder);
    TEST_METHOD(ApplyingTwiceChangesNothing);
    TEST_METHOD(ApplyResetsStepsItNoLongerNeeds);
    TEST_METHOD(ApplyKeepsAnExistingResponder);
    TEST_METHOD(ApplyLeavesThePatchAloneWhenItCant);
    TEST_METHOD(ProxyApplyPutsTheStepsBetweenTheProxyAndTheInstrument);
    TEST_METHOD(ProxyApplyingTwiceChangesNothing);
    TEST_METHOD(AProxyIsReadyOnlyWhileItsStepsRunUnchanged);
};
