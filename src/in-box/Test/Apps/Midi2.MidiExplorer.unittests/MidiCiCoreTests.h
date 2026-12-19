// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class MidiCiCoreTests : public WEX::TestClass<MidiCiCoreTests>
{
public:

    BEGIN_TEST_CLASS(MidiCiCoreTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_CLASS_SETUP(ClassSetup);

    // ---- the catalog ----
    TEST_METHOD(BuiltInCatalogLoadsCleanly);
    TEST_METHOD(BuiltInCatalogCoversEveryMessageTypeInTheApi);
    TEST_METHOD(BuiltInCatalogTitlesAllHaveResources);
    TEST_METHOD(ExtraCatalogReportsMistakesWithTheirLine);
    TEST_METHOD(ExtraCatalogStopsAtAListInsideAListItem);
    TEST_METHOD(ExtraCatalogCannotReplaceBuiltInEntries);
    TEST_METHOD(ExtraCatalogAddsAMessage);
    TEST_METHOD(ExtraCatalogAddsAListThatRunsToTheEnd);
    TEST_METHOD(ExtraCatalogChecksProfileRequestsAndEndLists);
    TEST_METHOD(ExtraCatalogChecksFieldPlots);

    // ---- reading messages ----
    TEST_METHOD(DecodesDiscoveryReplyWithPositions);
    TEST_METHOD(OlderFormatLeavesOutLaterFields);
    TEST_METHOD(DecodesPropertyExchangeReply);
    TEST_METHOD(DecodesProfileInquiryReplyLists);
    TEST_METHOD(DecodesDrumNoteMapProfileDetails);
    TEST_METHOD(DecodesPianoProfileDetails);
    TEST_METHOD(DecodesPianoVelocityCurves);
    TEST_METHOD(DescribesNakStatusAndRange);
    TEST_METHOD(ReportsLengthThatRunsPastTheEnd);
    TEST_METHOD(UnknownMessageKeepsItsBytes);
    TEST_METHOD(NotCapabilityInquiryIsSaidSo);

    // ---- building messages ----
    TEST_METHOD(EncodingMatchesTheNativeBuilders);
    TEST_METHOD(EveryRequestRoundTripsWithDefaults);
    TEST_METHOD(EncoderFillsInLengthsAndCounts);
    TEST_METHOD(EncoderReportsBadValues);
    TEST_METHOD(PianoRequestsBuildTheBytesTheSpecShows);

    // ---- SysEx7 packets ----
    TEST_METHOD(AssemblerJoinsPackets);
    TEST_METHOD(AssemblerAllowsRealTimeInsideSysEx);
    TEST_METHOD(AssemblerReportsInterruptions);
    TEST_METHOD(AssemblerKeepsGroupsApart);
    TEST_METHOD(AssemblerStopsEndlessEmptyPackets);

    // ---- the conversation ----
    TEST_METHOD(ConversationPairsByRequestId);
    TEST_METHOD(ConversationJoinsChunksAndFindsGaps);
    TEST_METHOD(ConversationCollectsBroadcastReplies);
    TEST_METHOD(ConversationTimesOutUnansweredRequests);
    TEST_METHOD(ConversationGuessesForOldNak);
    TEST_METHOD(ConversationPairsProfileSpecificDataWithItself);

    // ---- Save for MIDI Patchbay ----
    TEST_METHOD(PatchbayExportUsesTheNewestRepliesAndJoinsPages);
    TEST_METHOD(PatchbayExportFollowsProfileChanges);
    TEST_METHOD(PatchbayExportDoesNotShiftOrRepeatListItems);
    TEST_METHOD(PatchbayExportDoesNotTruncateLists);
    TEST_METHOD(PatchbayEditorRejectsWhatTheReaderWouldSkip);
    TEST_METHOD(PatchbayWriterChecksEditsAtTheLimits);

    // ---- Property Exchange bodies ----
    TEST_METHOD(Mcoded7RoundTrips);
    TEST_METHOD(AsciiJsonEscapesEverythingElse);
    TEST_METHOD(PrettyJsonKeepsOrder);
    TEST_METHOD(PrettyJsonIndentStaysSmallWhenDeep);
    TEST_METHOD(BodyDecodesNamedEncoding);
    TEST_METHOD(BodyDecodesZlibMcoded7);
    TEST_METHOD(SubscriptionUpdateGetsReply);
    TEST_METHOD(PropertyEditModelRoundTrip);

    // ---- manufacturer names ----
    TEST_METHOD(SysExIdListReadsShippedCopy);
    TEST_METHOD(SysExIdTableParsesPageRows);
};
