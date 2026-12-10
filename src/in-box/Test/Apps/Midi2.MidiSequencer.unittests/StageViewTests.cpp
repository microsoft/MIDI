// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "StageViewTests.h"

#include "StageView.h"

#include <cmath>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

namespace
{
    bool Near(double a, double b)
    {
        return std::abs(a - b) < 0.01;
    }
}

void StageViewTests::PadsFillTheSpaceAndStayNearFourByThree()
{
    // Eight scenes on a laptop: four across, two down, as big as the space allows.
    auto layout = StagePadsFor(8, 1200, 600);
    VERIFY_ARE_EQUAL(size_t{ 4 }, layout.Columns);
    VERIFY_ARE_EQUAL(size_t{ 2 }, layout.Rows);
    VERIFY_IS_TRUE(Near(layout.PadWidth, (1200.0 - 3 * StagePadGap) / 4));
    VERIFY_IS_TRUE(Near(layout.PadHeight, layout.PadWidth));
    VERIFY_IS_FALSE(layout.Scrolls);

    // A wide, short space: one row, never wider than the largest pad.
    layout = StagePadsFor(3, 1800, 300);
    VERIFY_ARE_EQUAL(size_t{ 3 }, layout.Columns);
    VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Rows);
    VERIFY_IS_TRUE(Near(layout.PadWidth, MaximumStagePadWidth));
    VERIFY_IS_TRUE(Near(layout.PadHeight, 300));

    // One scene on a big screen is a big pad, not the whole screen.
    layout = StagePadsFor(1, 2000, 1200);
    VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Columns);
    VERIFY_IS_TRUE(Near(layout.PadWidth, MaximumStagePadWidth));
    VERIFY_IS_TRUE(Near(layout.PadHeight, MaximumStagePadHeight));

    // Nothing to show, or no room yet.
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadsFor(0, 1200, 600).Columns);
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadsFor(4, 0, 600).Columns);
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadsFor(4, 1200, std::nan("")).Columns);
}

void StageViewTests::TooManyPadsScrollAtTheSmallestSize()
{
    auto const layout = StagePadsFor(64, 800, 500);

    VERIFY_IS_TRUE(layout.Scrolls);
    VERIFY_ARE_EQUAL(size_t{ 5 }, layout.Columns);
    VERIFY_ARE_EQUAL(size_t{ 13 }, layout.Rows);
    VERIFY_IS_GREATER_THAN_OR_EQUAL(layout.PadWidth, MinimumStagePadWidth);
    VERIFY_IS_GREATER_THAN_OR_EQUAL(layout.PadHeight, MinimumStagePadHeight);

    // The columns still fit across, so only the rows scroll.
    VERIFY_IS_LESS_THAN_OR_EQUAL(static_cast<double>(layout.Columns) * layout.PadWidth + 4 * StagePadGap, 800.01);

    // A space narrower than one pad still gets one column of the smallest pads.
    auto const narrow = StagePadsFor(3, 100, 900);
    VERIFY_ARE_EQUAL(size_t{ 1 }, narrow.Columns);
    VERIFY_IS_TRUE(narrow.Scrolls);
    VERIFY_IS_TRUE(Near(narrow.PadWidth, MinimumStagePadWidth));
}

void StageViewTests::ASceneWaitingToStartLeavesTheOneBeforeItPlaying()
{
    // "Verse, then Chorus in 3 bars": scene 2 launched and counting toward scene 3.
    SceneThenView view{};
    view.Scene = 2;
    view.Counting = true;
    view.NextScene = 3;
    view.BarsLeft = 3;
    view.Progress = 0.5;

    // Still waiting for its quantize point: scene 1 is the one heard.
    auto scenes = StageScenesFrom(view, true, { 2, 2 }, 1, 4);
    VERIFY_ARE_EQUAL(1, scenes.Now);
    VERIFY_ARE_EQUAL(2, scenes.Starting);
    VERIFY_ARE_EQUAL(3, scenes.Next);
    VERIFY_IS_TRUE(scenes.Counting);
    VERIFY_ARE_EQUAL(int64_t{ 3 }, scenes.BarsLeft);

    // Started.
    scenes = StageScenesFrom(view, true, {}, 1, 4);
    VERIFY_ARE_EQUAL(2, scenes.Now);
    VERIFY_ARE_EQUAL(-1, scenes.Starting);

    // Launched again while it plays: nothing was playing before it but itself.
    scenes = StageScenesFrom(view, true, { 2 }, 2, 4);
    VERIFY_ARE_EQUAL(-1, scenes.Now);
    VERIFY_ARE_EQUAL(2, scenes.Starting);

    // A Then that stops goes to no scene.
    view.Stops = true;
    scenes = StageScenesFrom(view, true, {}, 2, 4);
    VERIFY_IS_TRUE(scenes.Stops);
    VERIFY_ARE_EQUAL(-1, scenes.Next);

    // Stopped: the scene Play carries on with, and no countdown.
    scenes = StageScenesFrom(view, false, { 2 }, 1, 4);
    VERIFY_ARE_EQUAL(2, scenes.Now);
    VERIFY_ARE_EQUAL(-1, scenes.Starting);
    VERIFY_IS_FALSE(scenes.Counting);

    // A scene deleted since it was launched.
    view.Scene = 9;
    view.Stops = false;
    view.NextScene = 7;
    scenes = StageScenesFrom(view, true, {}, 1, 4);
    VERIFY_ARE_EQUAL(-1, scenes.Now);
    VERIFY_ARE_EQUAL(-1, scenes.Next);
}

void StageViewTests::ArrowKeysStopAtTheEdgesAndReachAShortLastRow()
{
    // Seven pads, three across:
    //   0 1 2
    //   3 4 5
    //   6
    VERIFY_ARE_EQUAL(size_t{ 3 }, StagePadAfterMove(2, 7, 3, StageMove::Right));
    VERIFY_ARE_EQUAL(size_t{ 6 }, StagePadAfterMove(6, 7, 3, StageMove::Right));
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadAfterMove(0, 7, 3, StageMove::Left));
    VERIFY_ARE_EQUAL(size_t{ 1 }, StagePadAfterMove(1, 7, 3, StageMove::Up));
    VERIFY_ARE_EQUAL(size_t{ 2 }, StagePadAfterMove(5, 7, 3, StageMove::Up));
    VERIFY_ARE_EQUAL(size_t{ 4 }, StagePadAfterMove(1, 7, 3, StageMove::Down));
    VERIFY_ARE_EQUAL(size_t{ 6 }, StagePadAfterMove(4, 7, 3, StageMove::Down));
    VERIFY_ARE_EQUAL(size_t{ 6 }, StagePadAfterMove(6, 7, 3, StageMove::Down));
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadAfterMove(5, 7, 3, StageMove::First));
    VERIFY_ARE_EQUAL(size_t{ 6 }, StagePadAfterMove(0, 7, 3, StageMove::Last));

    // A pad past the end (scenes deleted) moves from the last one; no pads goes nowhere.
    VERIFY_ARE_EQUAL(size_t{ 5 }, StagePadAfterMove(40, 7, 3, StageMove::Left));
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadAfterMove(3, 0, 3, StageMove::Down));
}

void StageViewTests::ArrowKeysGoPastPadsThatAreOff()
{
    // Seven pads, three across, with 0, 3 and 5 on:
    //   0 - -
    //   3 - 5
    //   -
    std::vector<bool> const usable{ true, false, false, true, false, true, false };

    VERIFY_ARE_EQUAL(size_t{ 3 }, StagePadAfterMove(0, 7, 3, StageMove::Right, usable));
    VERIFY_ARE_EQUAL(size_t{ 3 }, StagePadAfterMove(5, 7, 3, StageMove::Left, usable));
    VERIFY_ARE_EQUAL(size_t{ 3 }, StagePadAfterMove(0, 7, 3, StageMove::Down, usable));

    // Nothing on that way: the focus stays.
    VERIFY_ARE_EQUAL(size_t{ 5 }, StagePadAfterMove(5, 7, 3, StageMove::Right, usable));
    VERIFY_ARE_EQUAL(size_t{ 3 }, StagePadAfterMove(3, 7, 3, StageMove::Down, usable));
    VERIFY_ARE_EQUAL(size_t{ 5 }, StagePadAfterMove(5, 7, 3, StageMove::Up, usable));

    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadAfterMove(5, 7, 3, StageMove::First, usable));
    VERIFY_ARE_EQUAL(size_t{ 5 }, StagePadAfterMove(0, 7, 3, StageMove::Last, usable));

    // A pad missing from the list is off, and with every pad off nothing moves.
    VERIFY_ARE_EQUAL(size_t{ 1 }, StagePadAfterMove(1, 3, 3, StageMove::Right, std::vector<bool>{ true, true }));
    VERIFY_ARE_EQUAL(size_t{ 2 }, StagePadAfterMove(2, 3, 3, StageMove::First, std::vector<bool>(3, false)));
    VERIFY_ARE_EQUAL(size_t{ 0 }, StagePadAfterMove(0, 0, 3, StageMove::Right, usable));
}

void StageViewTests::OnlyScenesWithSomethingToLaunchHavePadsOn()
{
    Sequence sequence{};
    sequence.Scenes.resize(7);
    sequence.Scenes[4].Then.Action = SceneThenAction::Pick;
    sequence.Scenes[5].State = L"st-loud";
    sequence.Scenes[6].State = L"st-gone";

    PerformanceState loud{};
    loud.Id = L"st-loud";
    sequence.States.push_back(loud);

    Clip clip{};
    clip.Id = L"c-verse";
    sequence.Clips.push_back(clip);

    // Scene 0 has a clip in a track, scene 1 in a track inside a folder. The folder's own slot
    // (scene 2) and a slot naming a clip that's gone (scene 3) don't count.
    Track keys{};
    keys.Id = L"t-keys";
    keys.Slots = { L"c-verse", L"", L"", L"c-gone", L"", L"", L"" };

    Track inside{};
    inside.Id = L"t-inside";
    inside.Slots = { L"", L"c-verse", L"", L"", L"", L"", L"" };

    Track folder{};
    folder.Id = L"t-folder";
    folder.IsFolder = true;
    folder.Slots = { L"", L"", L"c-verse", L"", L"", L"", L"" };
    folder.Children.push_back(inside);

    sequence.Tracks = { keys, folder };

    // 4 has a Then and 5 a performance state; 6's state is gone.
    std::vector<bool> const expected{ true, true, false, false, true, true, false };
    VERIFY_IS_TRUE(ScenesWithSomethingToLaunch(sequence) == expected);

    // A track with fewer slots than scenes, and no scenes at all.
    sequence.Tracks[0].Slots.resize(1);
    VERIFY_IS_TRUE(ScenesWithSomethingToLaunch(sequence) == expected);
    VERIFY_IS_TRUE(ScenesWithSomethingToLaunch(Sequence{}).empty());
}
