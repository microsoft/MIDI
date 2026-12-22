// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once

// Changes a MIDI 2.0 device makes to its function blocks after discovery, and the MIDI 1.0 ports
// that follow them. A virtual device stands in for any MIDI 2.0 device: the service handles a
// function block change the same way for every transport. Group numbers in the comments are
// indexes, so group index 0 is Group 1.
class MidiVirtualDeviceFunctionBlockChangeTests
    : public WEX::TestClass<MidiVirtualDeviceFunctionBlockChangeTests>
{
public:

    BEGIN_TEST_CLASS(MidiVirtualDeviceFunctionBlockChangeTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
        TEST_CLASS_PROPERTY(L"BinaryUnderTest", L"midisrv.exe")
    END_TEST_CLASS()

    TEST_METHOD_SETUP(TestSetup);
    TEST_METHOD_CLEANUP(TestCleanup);

    // moving blocks
    TEST_METHOD(TestMoveBlockToUnusedGroup);
    TEST_METHOD(TestMoveOneOfSeveralBlocks);
    TEST_METHOD(TestMoveReceiveOnlyBlock);
    TEST_METHOD(TestMoveAndResizeBlock);
    TEST_METHOD(TestMoveBlockOntoSharedGroup);
    TEST_METHOD(TestMoveBlockOffSharedGroup);

    // deactivating and reactivating blocks
    TEST_METHOD(TestDeactivateBlockOnUnusedGroup);
    TEST_METHOD(TestDeactivateBlockOnSharedGroup);
    TEST_METHOD(TestReactivateBlockOnUnusedGroup);
    TEST_METHOD(TestReactivateBlockOnSharedGroup);
    TEST_METHOD(TestMoveInactiveBlockThenReactivate);

    // other changes the specification allows
    TEST_METHOD(TestChangeBlockDirection);
    TEST_METHOD(TestRenameBlock);
    TEST_METHOD(TestChangeOtherBlockFields);

    // changes the specification doesn't allow
    TEST_METHOD(TestStaticBlocksIgnoreChanges);
    TEST_METHOD(TestBlockCountAndStaticFlagCannotChange);
    TEST_METHOD(TestGroupsPastLastGroupAreIgnored);
    TEST_METHOD(TestGroupSpanOf256OrMoreIsHandled);

private:

    MidiTest::DeviceNodeTracker m_deviceNodeTracker{};

};
