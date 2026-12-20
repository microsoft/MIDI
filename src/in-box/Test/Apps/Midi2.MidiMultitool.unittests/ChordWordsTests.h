// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// Which words the apps use for a chord's job and for why a chord was suggested, as theory terms
// or plain words (midi-app-shared\ChordWords.h).
class ChordWordsTests : public WEX::TestClass<ChordWordsTests>
{
public:

    BEGIN_TEST_CLASS(ChordWordsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(CardsNameTheChordsAroundThem);
    TEST_METHOD(InversionsByTheirName);
    TEST_METHOD(OtherQualityIsBrighterOrDarker);
    TEST_METHOD(SentencesWithNoChordBefore);
    TEST_METHOD(FunctionWords);
};
