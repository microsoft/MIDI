// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

class AppSettingsCommandTests : public WEX::TestClass<AppSettingsCommandTests>
{
public:
    BEGIN_TEST_CLASS(AppSettingsCommandTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(SettingsUseTypedArgumentsAndOneJournal);
    TEST_METHOD(ResetTabKeepsSharedMiddleC);
    TEST_METHOD(SettingFailuresKeepTheirResult);
    TEST_METHOD(TabResetReportsPartialFailure);
    TEST_METHOD(WindowAndHarmonyTogglesUseTheirOwnHistoryRules);
};
