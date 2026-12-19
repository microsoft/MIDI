// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The editor window's panes and keys, in PatchbayDocking.cpp
class PatchbayDockingTests : public WEX::TestClass<PatchbayDockingTests>
{
public:

    BEGIN_TEST_CLASS(PatchbayDockingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheDefaultLayoutLooksLikeTheOldWindow);
    TEST_METHOD(TheDefaultLayoutGivesTheRestToTheCanvas);
    TEST_METHOD(EachPaneOpensWhereItBelongs);
    TEST_METHOD(ALostPatchPaneIsPutBack);
    TEST_METHOD(TraceOpensInAWindowOfItsOwn);
    TEST_METHOD(TheScriptPaneOpensBesideTheDetails);
    TEST_METHOD(TheProfileBuilderOpensBesideTheDetails);
    TEST_METHOD(AnEarlierStepEditorPaneIsDroppedFromASavedLayout);
    TEST_METHOD(ATextBoxKeepsItsKeysButF6AndThePaneMenus);
};
