// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <WexTestClass.h>

// The Settings window's catalog and commands, in GlassSettingsCatalog.cpp, and the keyboard
// shortcuts it saves for the layout editors.
class GlassSettingsTests : public WEX::TestClass<GlassSettingsTests>
{
public:

    BEGIN_TEST_CLASS(GlassSettingsTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(EveryAreaTabAndSettingIsThereInOrder);
    TEST_METHOD(DefaultsMatchANewInstall);
    TEST_METHOD(ThemeBackdropAndColorWordsRoundTrip);
    TEST_METHOD(SetAndResetChangeTheStore);
    TEST_METHOD(ASettingThatRefusesTheChangeFails);
    TEST_METHOD(SettingsOpensWithCtrlComma);
    TEST_METHOD(ShortcutOverridesRoundTripThroughTheFile);
    TEST_METHOD(AnOverrideThatClashesIsFound);
    TEST_METHOD(EveryAddPaneControlHasANameAndADescription);
};
