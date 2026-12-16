// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// What scripts and MCP clients may run in a layout editor, in GlassAutomation.cpp and
// GlassMcpTools.cpp
class GlassAutomationTests : public WEX::TestClass<GlassAutomationTests>
{
public:

    BEGIN_TEST_CLASS(GlassAutomationTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OnlyCheckedCommandsCanBeRequested);
    TEST_METHOD(NothingThatSendsOrRunsCanBeRequested);
    TEST_METHOD(EachLevelRunsOnlyWhatItMay);
    TEST_METHOD(SettingsListEveryRequestableCommand);
    TEST_METHOD(McpRunsInspectionAndUndoableEditsOnly);
    TEST_METHOD(McpLeavesTypingAndDialogsAlone);
    TEST_METHOD(ARequestForAnotherLayoutIsRefused);
    TEST_METHOD(InspectionReadsTheOpenLayout);
    TEST_METHOD(McpToolsNameTheLayoutTheyActOn);
    TEST_METHOD(McpToolsListAndOpenLayouts);
    TEST_METHOD(McpToolsCreateAnEmptyLayout);
};
