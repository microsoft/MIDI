// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "FocusRoutingTests.h"

#include "FocusRouting.h"

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    constexpr uint32_t KeyE{ 0x45 };
    constexpr uint32_t KeyZ{ 0x5A };

    KeyRoute Route(FocusArea area, FocusedPart part, uint32_t key, bool control = false, bool picked = false)
    {
        return RouteKey(FocusState{ area, part, picked }, KeyChord{ key, control });
    }

    void VerifyRoute(KeyRoute expected, KeyRoute actual)
    {
        VERIFY_ARE_EQUAL(static_cast<int>(expected), static_cast<int>(actual));
    }
}

void FocusRoutingTests::TheSetlistKeysWorkWhileTyping()
{
    VerifyRoute(KeyRoute::SetlistStep, Route(FocusArea::Main, FocusedPart::Text, RoutedKeys::F7));
    VerifyRoute(KeyRoute::SetlistStep, Route(FocusArea::Main, FocusedPart::Text, RoutedKeys::F8));
    VerifyRoute(KeyRoute::SetlistStep, Route(FocusArea::StagePane, FocusedPart::StagePad, RoutedKeys::F8));

    // Only the keys a footswitch sends; Ctrl+F8 isn't one.
    VERIFY_IS_FALSE(Route(FocusArea::Main, FocusedPart::Other, RoutedKeys::F8, true) == KeyRoute::SetlistStep);
    for (auto const chord : { KeyChord{ RoutedKeys::F7, false, true },
        KeyChord{ RoutedKeys::F8, false, false, true }, KeyChord{ RoutedKeys::F8, false, false, false, true } })
    {
        VerifyRoute(KeyRoute::Shortcut, RouteKey({ FocusArea::Main, FocusedPart::Other }, chord));
        VerifyRoute(KeyRoute::FocusedPart, RouteKey({ FocusArea::Main, FocusedPart::Text }, chord));
    }
    VerifyRoute(KeyRoute::SetlistStep, Route(FocusArea::EventList, FocusedPart::Text, RoutedKeys::F8));
}

void FocusRoutingTests::SpaceTogglesPickedPatternStepsOtherwisePlays()
{
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::PatternEditor, RoutedKeys::Space, false, true));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::PatternEditor, RoutedKeys::Space));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Other, RoutedKeys::Space));
}

void FocusRoutingTests::SpaceLaunchesAFocusedStagePad()
{
    auto const route = Route(FocusArea::StagePane, FocusedPart::StagePad, RoutedKeys::Space);
    VerifyRoute(KeyRoute::FocusedPart, route);
    VERIFY_IS_FALSE(WindowHandlesKey(route));

    // With no pad focused, Space in the Stage view plays and stops.
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::StagePane, FocusedPart::Other, RoutedKeys::Space));
}

void FocusRoutingTests::ATrackFlagKeepsEnterAndLeavesSpaceToPlay()
{
    // Enter clicks or holds the flag, so its key-up reaches the flag and ends the hold, whatever
    // shortcut is later bound to Enter.
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::TrackFlag, RoutedKeys::Enter));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::TrackFlag, RoutedKeys::Space));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::TrackFlag, RoutedKeys::Delete));
}

void FocusRoutingTests::DeleteGoesToTheFocusedEditor()
{
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::ClipEditor, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::PatternEditor, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::Launcher, RoutedKeys::Delete));

    // The arrangement's selection: the window's Delete.
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Timeline, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Other, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, 'A', true));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, 'F', true));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, RoutedKeys::Enter, true));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, RoutedKeys::F2));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, RoutedKeys::Home));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::EventList, FocusedPart::Other, RoutedKeys::Down));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::EventList, FocusedPart::Other, KeyZ, true));
}

void FocusRoutingTests::ABoxKeepsCtrlKeysAndNothingElseDoes()
{
    // Ctrl+E in a search box is typing, not the Event list.
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::Text, KeyE, true));
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::Text, KeyZ, true));

    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::OwnKeys, KeyZ, true));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::ClipEditor, KeyZ, true));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::PageKeys, KeyZ, true));

    // A list, a slider and the bar under the timeline keep Ctrl+Home and Ctrl+End; everywhere else they go to the song.
    VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::PageKeys, RoutedKeys::Home, true));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Other, RoutedKeys::Home, true));
}

void FocusRoutingTests::TheStageViewLeavesOutEditingKeysOnlyWhileFocused()
{
    VerifyRoute(KeyRoute::StageLeavesOut, Route(FocusArea::StagePane, FocusedPart::Other, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::StageLeavesOut, Route(FocusArea::StagePane, FocusedPart::Other, KeyZ, true));
    VerifyRoute(KeyRoute::StageLeavesOut, Route(FocusArea::StagePane, FocusedPart::Other, RoutedKeys::T, true));
    VERIFY_IS_FALSE(WindowHandlesKey(KeyRoute::StageLeavesOut));

    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::StagePane, FocusedPart::Other, RoutedKeys::T));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::StagePane, FocusedPart::Other, RoutedKeys::F11));
    for (auto const key : { RoutedKeys::NumberPad0, RoutedKeys::Multiply, RoutedKeys::Add,
        RoutedKeys::Subtract, RoutedKeys::Divide })
    {
        VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::StagePane, FocusedPart::Other, key));
        VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::StagePane, FocusedPart::Text, key));
        VerifyRoute(KeyRoute::FocusedPart, Route(FocusArea::Main, FocusedPart::OwnKeys, key));
        VerifyRoute(KeyRoute::StageLeavesOut, Route(FocusArea::StagePane, FocusedPart::Other, key, true));
    }

    // The Stage view open on another screen, with the focus in the main window.
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Other, RoutedKeys::Delete));
    VerifyRoute(KeyRoute::Shortcut, Route(FocusArea::Main, FocusedPart::Other, KeyZ, true));
}

void FocusRoutingTests::ABoxInTheStageViewStillTypes()
{
    // No shortcut runs, so the box gets Delete, as it does today.
    VERIFY_IS_FALSE(WindowHandlesKey(Route(FocusArea::StagePane, FocusedPart::Text, RoutedKeys::Delete)));
    VERIFY_IS_FALSE(WindowHandlesKey(Route(FocusArea::StagePane, FocusedPart::Text, RoutedKeys::Space)));
}

void FocusRoutingTests::AnAssignedShortcutComesBeforeTheDefaults()
{
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutLayer::Assigned), static_cast<int>(PickShortcutLayer(true, true, true)));
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutLayer::Sequencer), static_cast<int>(PickShortcutLayer(false, true, true)));
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutLayer::Docking), static_cast<int>(PickShortcutLayer(false, false, true)));
    VERIFY_ARE_EQUAL(static_cast<int>(ShortcutLayer::None), static_cast<int>(PickShortcutLayer(false, false, false)));
}
