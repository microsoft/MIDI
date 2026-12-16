// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What scripts and MCP clients may run in a patch window, in PatchbayAutomation.cpp
class PatchbayAutomationTests : public WEX::TestClass<PatchbayAutomationTests>
{
public:

    BEGIN_TEST_CLASS(PatchbayAutomationTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OnlyCheckedCommandsCanBeRequested);
    TEST_METHOD(EachLevelRunsOnlyWhatItMay);
    TEST_METHOD(SettingsListEveryRequestableCommand);
    TEST_METHOD(McpRunsInspectionAndUndoableEditsOnly);
    TEST_METHOD(McpLeavesTypingAndDialogsAlone);
    TEST_METHOD(ARequestForAnotherPatchIsRefused);
    TEST_METHOD(InspectionReadsTheOpenPatch);
    TEST_METHOD(McpToolsNameThePatchTheyActOn);
    TEST_METHOD(McpToolsListAndOpenPatches);
    TEST_METHOD(McpToolsCreateAPatchThatDoesNotRoute);
};
