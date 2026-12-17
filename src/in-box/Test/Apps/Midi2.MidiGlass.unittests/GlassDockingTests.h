// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The layout editor's panes and keys, in editor\GlassDocking.cpp
class GlassDockingTests : public WEX::TestClass<GlassDockingTests>
{
public:

    BEGIN_TEST_CLASS(GlassDockingTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(TheDefaultLayoutLooksLikeTheOldWindow);
    TEST_METHOD(TheDefaultLayoutKeepsTheSizesFromBefore);
    TEST_METHOD(EachPaneOpensWhereItBelongs);
    TEST_METHOD(ALostPagePaneIsPutBack);
    TEST_METHOD(ATextBoxKeepsItsEditingKeys);
    TEST_METHOD(ThePageKeysAreScopedToThePagePane);
};
