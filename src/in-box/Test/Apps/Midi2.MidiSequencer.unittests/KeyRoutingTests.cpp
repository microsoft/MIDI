// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "KeyRoutingTests.h"

#include "KeyRouting.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

void KeyRoutingTests::TheWindowKeepsItsKeysWhenNothingThatWantsThemHasTheFocus()
{
    for (auto const part : { FocusedPart::Other, FocusedPart::Timeline })
    {
        for (auto const key : { WindowKey::Space, WindowKey::Delete, WindowKey::Home, WindowKey::End, WindowKey::PageUp, WindowKey::Other })
        {
            VERIFY_IS_FALSE(FocusedPartTakesKey(part, key, false, true));
        }
    }
}

void KeyRoutingTests::ThePatternEditorTakesDeleteAndTakesSpaceOnlyForAStepPickedByKeys()
{
    // Delete turns the step off; it must never reach the timeline's clip.
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::PatternEditor, WindowKey::Delete, false, false));

    // After a click Space still plays and stops. After the arrow keys it turns the step on or off.
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PatternEditor, WindowKey::Space, false, false));
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::PatternEditor, WindowKey::Space, false, true));

    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PatternEditor, WindowKey::Home, false, true));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PatternEditor, WindowKey::Other, true, true));
}

void KeyRoutingTests::TheClipEditorAndTheLauncherTakeDeleteButNotSpace()
{
    for (auto const part : { FocusedPart::ClipEditor, FocusedPart::Launcher })
    {
        VERIFY_IS_TRUE(FocusedPartTakesKey(part, WindowKey::Delete, false, false));
        VERIFY_IS_FALSE(FocusedPartTakesKey(part, WindowKey::Space, false, true));
        VERIFY_IS_FALSE(FocusedPartTakesKey(part, WindowKey::Home, false, false));
    }
}

void KeyRoutingTests::ListsSlidersAndTheTimelineBarKeepHomeEndAndThePageKeys()
{
    for (auto const key : { WindowKey::Home, WindowKey::End, WindowKey::PageUp, WindowKey::PageDown })
    {
        VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::PageKeys, key, false, false));
    }

    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::Space, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::Delete, false, false));

    // Ctrl+Home and Ctrl+End go with them, so the bar under the timeline scrolls rather than moving the playhead.
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::Home, true, false));
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::End, true, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::PageUp, true, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::PageKeys, WindowKey::Other, true, false));

    // Anywhere else Ctrl+Home and Ctrl+End go to the window, so they move the playhead; a box keeps them for its text.
    for (auto const part : { FocusedPart::Other, FocusedPart::Timeline, FocusedPart::OwnKeys, FocusedPart::PatternEditor, FocusedPart::ClipEditor })
    {
        VERIFY_IS_FALSE(FocusedPartTakesKey(part, WindowKey::Home, true, false));
        VERIFY_IS_FALSE(FocusedPartTakesKey(part, WindowKey::End, true, false));
    }
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::Text, WindowKey::Home, true, false));
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::Text, WindowKey::End, true, false));
}

void KeyRoutingTests::BoxesTakeEveryKeyAndDrawingsLeaveTheCtrlKeys()
{
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::Text, WindowKey::Space, false, false));
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::Text, WindowKey::Other, true, false));

    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::OwnKeys, WindowKey::Other, false, false));
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::OwnKeys, WindowKey::Space, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::OwnKeys, WindowKey::Other, true, false));
}

void KeyRoutingTests::AStagePadTakesSpaceSoItLaunchesInsteadOfPlaying()
{
    VERIFY_IS_TRUE(FocusedPartTakesKey(FocusedPart::StagePad, WindowKey::Space, false, false));

    // The transport's other keys still work from a pad, and Ctrl+Space isn't the pad's.
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::StagePad, WindowKey::Home, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::StagePad, WindowKey::Delete, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::StagePad, WindowKey::Space, true, false));
}

void KeyRoutingTests::ATracksMuteOrSoloLeavesSpaceToPlayAndStop()
{
    // Space plays and stops from a focused M or S, as from R, T, I and E (design section 76).
    // Enter, which holds M or S, isn't a window key.
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::TrackFlag, WindowKey::Space, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::TrackFlag, WindowKey::Space, false, true));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::TrackFlag, WindowKey::Delete, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::TrackFlag, WindowKey::Home, false, false));
    VERIFY_IS_FALSE(FocusedPartTakesKey(FocusedPart::Other, WindowKey::Space, false, false));
}
