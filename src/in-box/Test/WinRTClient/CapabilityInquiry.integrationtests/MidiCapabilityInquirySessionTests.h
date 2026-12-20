// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once


class MidiCapabilityInquirySessionTests
    : public WEX::TestClass<MidiCapabilityInquirySessionTests>
{
public:

    BEGIN_TEST_CLASS(MidiCapabilityInquirySessionTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Integration")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"Windows.Devices.Midi2.dll")
    END_TEST_CLASS()

    TEST_METHOD(TestDiscoveryFindsAResponder);
    TEST_METHOD(TestDiscoveryFindsNothingWhenNobodyAnswers);
    TEST_METHOD(TestGetPropertyDataReturnsTheResource);
    TEST_METHOD(TestDeclaredCapabilitiesAreWhatGoesOnTheWire);
    TEST_METHOD(TestPropertyExchangeCapabilitiesComeFirst);
    TEST_METHOD(TestLargeResourceIsReassembledFromChunks);
    TEST_METHOD(TestSilenceIsReportedAsNoResponse);
    TEST_METHOD(TestNegativeAcknowledgmentIsReported);
    TEST_METHOD(TestDecliningStatusIsReported);
    TEST_METHOD(TestReplyStatusClassesAreReported);
    TEST_METHOD(TestMcoded7ReplyIsDecoded);
    TEST_METHOD(TestMixedCaseMediaTypeIsText);
    TEST_METHOD(TestSessionReportsExtendedTransactions);
    TEST_METHOD(TestNamedResourcesAreParsed);
    TEST_METHOD(TestProgramListPagesUntilItIsComplete);
    TEST_METHOD(TestSharedQueriesRespectSessionTimeout);
    TEST_METHOD(TestSharedDrumQueryCancelsPendingDetails);
    TEST_METHOD(TestProfileInquiryReturnsBothLists);
    TEST_METHOD(TestUnsolicitedProfileReportRaisesAnEvent);

    TEST_METHOD(TestSubscriptionDeliversUpdates);
    TEST_METHOD(TestSubscriptionRefusalIsReported);
    TEST_METHOD(TestUnsubscribeStopsUpdates);
    TEST_METHOD(TestResponderCanEndASubscription);
    TEST_METHOD(TestSubscriptionHeadersPutCommandFirst);

    TEST_METHOD(TestVersion11ResponderIsFoundAndUsable);
    TEST_METHOD(TestInvalidateMuidForgetsTheResponder);

    TEST_METHOD(TestVirtualDeviceAnswersDiscoveryAndResources);
    TEST_METHOD(TestVirtualDeviceSaysNothingUntilEnabled);
    TEST_METHOD(TestVirtualDeviceAnswersProfilesAndUnknownResources);
    TEST_METHOD(TestVirtualDeviceAnswersEndpointInquiry);
    TEST_METHOD(TestVirtualDeviceSendsSevenBitJson);
    TEST_METHOD(TestVirtualDeviceResourceListFollowsTheSpec);
    TEST_METHOD(TestVirtualDeviceEndsSubscriptionsWhenDataGoes);

    TEST_METHOD(TestResponseTimeoutDefaultsToSpecification);
    TEST_METHOD(TestTimeoutWaitAcknowledgmentExtendsTheWait);
    TEST_METHOD(TestLegacyNotifyEndsOrExtendsTheWait);
    TEST_METHOD(TestNakForAnotherMessageIsIgnored);
    TEST_METHOD(TestChunkGapEndsTheReply);
    TEST_METHOD(TestChunkZeroEndsTheReplyAsIncomplete);
    TEST_METHOD(TestCapabilitiesInquiryIsSharedByConcurrentRequests);
    TEST_METHOD(TestPeerRequestLimitIsRespected);
    TEST_METHOD(TestFlowControlRequestIsRefusedBeforeSending);
    TEST_METHOD(TestCloseCancelsAWaitingRequest);
    TEST_METHOD(TestSubscriptionNeedsAUsableId);
    TEST_METHOD(TestDuplicateSubscribeIdDoesNotReplace);
    TEST_METHOD(TestUnsubscribeSaysWhoEndedIt);
    TEST_METHOD(TestNotifyCommandIsRefreshedOnRequest);
    TEST_METHOD(TestUnclaimedSubscriptionCanBeHandledManually);
    TEST_METHOD(TestIncompleteUpdateIsAnsweredAndDropped);
    TEST_METHOD(TestOutOfOrderUpdateIsRejected);
    TEST_METHOD(TestVirtualDeviceEndNeedsTheSubscriber);
    TEST_METHOD(TestVirtualDeviceUpdateRequestIdsAreNotReused);
    TEST_METHOD(TestVirtualDeviceDropsSubscriberThatRejectsAnUpdate);
    TEST_METHOD(TestVirtualDeviceSendsLargeUpdatesInFull);
    TEST_METHOD(TestVirtualDeviceProgramListNeedsResIdWhenThereAreSeveral);
    TEST_METHOD(TestVirtualDeviceStoredResourceCanBePaged);
    TEST_METHOD(TestVirtualDeviceGivesEachFunctionBlockItsOwnMuid);
    TEST_METHOD(TestVirtualDeviceInvalidatesMuidWhenBlockMoves);
    TEST_METHOD(TestVirtualDeviceRejectsAddressedPropertyInquiry);
    TEST_METHOD(TestVirtualDeviceNaksReservedVersionBits);
    TEST_METHOD(TestVirtualDeviceNaksUnansweredInquiries);
    TEST_METHOD(TestVirtualDeviceHonorsInvalidateMuid);
    TEST_METHOD(TestVirtualDeviceResolvesMuidCollision);
    TEST_METHOD(TestVirtualDeviceIgnoresItsOwnEcho);
    TEST_METHOD(TestVirtualDeviceInfoNamesTheEndpoint);
    TEST_METHOD(TestSessionAcceptsMessagesFromMemberGroups);
    TEST_METHOD(TestSessionAnswersDiscoveryOnlyWhenAsked);
    TEST_METHOD(TestSessionNaksUnansweredInquiries);
    TEST_METHOD(TestSessionNaksReservedVersionBits);
    TEST_METHOD(TestSessionTakesANewMuidWhenInvalidated);
    TEST_METHOD(TestSessionSendInvalidateMuidTakesANewMuid);
    TEST_METHOD(TestSessionPeerInvalidationCancelsItsRequests);
    TEST_METHOD(TestSessionInvalidatesDuplicateDiscoveryReplies);
    TEST_METHOD(TestSessionIgnoresItsOwnEchoButNotACollision);
    TEST_METHOD(TestSessionGetsEndpointProductInstanceId);
    TEST_METHOD(TestSessionDropsTransfersLargerThanDeclared);
    TEST_METHOD(TestVirtualDeviceLegacyProfileInquiryEndsWithBlockList);
    TEST_METHOD(TestVirtualDeviceManagedProfileInquiryOrder);
    TEST_METHOD(TestVirtualDeviceProfileChangeFollowsTheApplication);
    TEST_METHOD(TestVirtualDeviceAnswersProfileDetails);
    TEST_METHOD(TestVirtualDeviceReportsRequestHandling);
    TEST_METHOD(TestDiscoveryAdvertisesManagedProfilesAndControllerNames);
    TEST_METHOD(TestVirtualDeviceManagedProfileRouteSequence);
    TEST_METHOD(TestVirtualDeviceLegacyAndManagedProfilesDontMix);
    TEST_METHOD(TestSessionManagesProfilesOnAVirtualDevice);
    TEST_METHOD(TestSessionGetProfilesIgnoresNakForAnotherMessage);
    TEST_METHOD(TestSessionGetAllProfilesNeedsTheBlockReply);
    TEST_METHOD(TestSessionProfileChangeWaitsForTheReport);
    TEST_METHOD(TestSessionGetsProfileDetails);
    TEST_METHOD(TestSessionProfileSpecificDataRespectsSizeLimits);
    TEST_METHOD(TestVirtualDeviceSetPermissionAndLimits);
    TEST_METHOD(TestVirtualDeviceSetRefusesBadRequests);
    TEST_METHOD(TestVirtualDeviceSetFollowsTheApplication);
    TEST_METHOD(TestVirtualDeviceSetResponseMessageLimit);
    TEST_METHOD(TestVirtualDeviceSetDecisionTime);
    TEST_METHOD(TestVirtualDeviceSetBeforeOptInIsTheApplications);
    TEST_METHOD(TestVirtualDeviceProfileChangeHandlerThatThrowsRefuses);
    TEST_METHOD(TestVirtualDeviceReportExampleWords);
    TEST_METHOD(TestVirtualDeviceReportProcessInquiryNeedsAProvider);
    TEST_METHOD(TestVirtualDeviceReportWithoutCallingTheApplication);
    TEST_METHOD(TestVirtualDeviceReportRefusesBadRequests);
    TEST_METHOD(TestVirtualDeviceReportProviderFailures);
    TEST_METHOD(TestVirtualDeviceReportDecisionTime);
    TEST_METHOD(TestVirtualDeviceReportLargerThanOneSend);
    TEST_METHOD(TestSessionGetsMidiMessageReport);
    TEST_METHOD(TestSessionMidiMessageReportOutcomes);
    TEST_METHOD(TestSessionMidiMessageReportFraming);
    TEST_METHOD(TestVirtualDeviceEndSaysTheResponderEndedIt);
    TEST_METHOD(TestVirtualDeviceEchoesOnlyAsciiEncoding);
    TEST_METHOD(TestVirtualDeviceResourceListPagingIsHonest);
    TEST_METHOD(TestVirtualDeviceRefusesFlowControl);
    TEST_METHOD(TestVirtualDeviceTakesFourRequestsAtOnce);
    TEST_METHOD(TestVirtualDeviceStopsReplyOnNak);
    TEST_METHOD(TestVirtualDeviceStopsReplyOnTerminate);
    TEST_METHOD(TestVirtualDeviceNakForAnotherRequestDoesNotStopReply);
    TEST_METHOD(TestVirtualDeviceConcurrentRepliesStayWhole);
    TEST_METHOD(TestVirtualDeviceReassemblesEachGroupSeparately);
    TEST_METHOD(TestVirtualDeviceSetReplyFitsThePeer);
    TEST_METHOD(TestSessionStalledUpdatesAreExpired);
    TEST_METHOD(TestSessionGetAllProfilesRefreshesBlocks);
    TEST_METHOD(TestVirtualDeviceHoldsUpdatesPastTheInitiatorsLimit);
    TEST_METHOD(TestVirtualDeviceFollowsTheInitiatorsRequestLimit);
    TEST_METHOD(TestVirtualDeviceHeldEndTakesThePlaceOfAnUpdate);

private:

};
