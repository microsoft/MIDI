// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The pure parts of the MIDI Script engine: scaling, message fields, variables, the token scan,
// note tracking and the console. Each case comes from the MIDI Script contract, and where the
// Windows MIDI Services SDK has an answer, from the SDK.
class ScaleTests : public WEX::TestClass<ScaleTests>
{
public:
    BEGIN_TEST_CLASS(ScaleTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ScaleUpKeepsMinCenterAndMax);
    TEST_METHOD(ScaleDownDropsLowBits);
    TEST_METHOD(ScaleZeroMatchesTheSpecTable);
    TEST_METHOD(EverySevenBitValueComesBack);
};

class MessageTests : public WEX::TestClass<MessageTests>
{
public:
    BEGIN_TEST_CLASS(MessageTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(KindFollowsTheContractTable);
    TEST_METHOD(StatusAgreesWithTheSdk);
    TEST_METHOD(WordCountGroupAndChannelComeFromTheSdk);
    TEST_METHOD(VelocityZeroFollowsTheSetting);
    TEST_METHOD(FriendlyFieldsReadTheirBits);
    TEST_METHOD(FullScaleReadsAndWrites);
    TEST_METHOD(FriendlyWritesClamp);
    TEST_METHOD(VelocityWritesNeverMakeANoteOff);
    TEST_METHOD(FieldsAMessageDoesntHaveAreIgnored);
    TEST_METHOD(BankFieldsNeedBankValid);
    TEST_METHOD(RelativeValuesAreSigned);
    TEST_METHOD(RawFieldsAreExact);
    TEST_METHOD(FlexDataChannelNeedsAddressZero);
    TEST_METHOD(BitAndByteHelpersAtTheEdges);
    TEST_METHOD(ResetMatchesTheSdkBuilder);
    TEST_METHOD(ResetRefusesWhatItCantMake);
    TEST_METHOD(LowBitsWrapLikeJavaScript);
};

class VariablesTests : public WEX::TestClass<VariablesTests>
{
public:
    BEGIN_TEST_CLASS(VariablesTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(ReadsFollowSectionSeven);
    TEST_METHOD(ReadAtConverts);
    TEST_METHOD(WritesClamp);
};

class TokenScanTests : public WEX::TestClass<TokenScanTests>
{
public:
    BEGIN_TEST_CLASS(TokenScanTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(RefusesWhatSectionFifteenEightRefuses);
    TEST_METHOD(AllowsTheWordsAfterADotAndInText);
    TEST_METHOD(GivesTheLine);
    TEST_METHOD(FindsTopLevelFunctionDeclarations);
};

class NoteTrackerTests : public WEX::TestClass<NoteTrackerTests>
{
public:
    BEGIN_TEST_CLASS(NoteTrackerTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EndsSoundingNotesInOrder);
    TEST_METHOD(NoteOffsAndAllNotesOffEndNotes);
    TEST_METHOD(VelocityZeroEndsANoteWhateverTheSetting);
};

class ConsoleTests : public WEX::TestClass<ConsoleTests>
{
public:
    BEGIN_TEST_CLASS(ConsoleTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(DropsLinesOverTheRate);
    TEST_METHOD(KeepsTheLastLines);
    TEST_METHOD(FormatsText);
};
