// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The transpose source (design section 67): which keys from the keyboard set live transpose, and
// what happens to the rest.
class TransposeSourceTests : public WEX::TestClass<TransposeSourceTests>
{
public:

    BEGIN_TEST_CLASS(TransposeSourceTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(KeysInsideTheRangeAreTakenAndTheRestPlayOn);
    TEST_METHOD(TheGroupAndChannelChooseWhatIsTaken);
    TEST_METHOD(ANoteOffGoesWhereItsNoteOnWent);
    TEST_METHOD(WhileHeldGoesBackOnceEveryKeyIsUp);
    TEST_METHOD(PerNoteMessagesOfATakenKeyAreTakenToo);
    TEST_METHOD(OtherTrafficIsLeftAlone);
    TEST_METHOD(ATrackSharesTheKeyboardOnlyWhereGroupsAndChannelsMeet);
};
