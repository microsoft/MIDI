// Copyright (c) Microsoft Corporation. All rights reserved.

#pragma once

// The MIDI-CI Default Drum Note Map profile (M2-125-UM) on the channels that play a drum kit. The
// ones that need a kit load the sound set Windows installed, and skip when there is none.
class MidiSynthDrumNoteMapTests : public WEX::TestClass<MidiSynthDrumNoteMapTests>
{
public:
    BEGIN_TEST_CLASS(MidiSynthDrumNoteMapTests)
        TEST_CLASS_PROPERTY(L"TestClassification:Unit", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TestDiscoveryDeclaresProfiles);
    TEST_METHOD(TestProfileInquiryListsTheDrumChannel);
    TEST_METHOD(TestProfileDetailsListTheKitsNotes);
    TEST_METHOD(TestMelodyChannelRefusesTheProfile);
    TEST_METHOD(TestAnswersBeforeTheEngineHasASoundSet);
};
