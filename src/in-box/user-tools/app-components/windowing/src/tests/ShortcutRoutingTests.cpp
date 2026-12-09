// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ShortcutRouting.h"
#include "Shortcuts.h"

using namespace docking;

class ShortcutRoutingTests : public WEX::TestClass<ShortcutRoutingTests>
{
public:
    TEST_CLASS(ShortcutRoutingTests);

    TEST_METHOD(UnsetRouterPreservesRegistryHandling)
    {
        ShortcutRouting routing;
        for (auto owner : { EscapeOwner::Nobody, EscapeOwner::Editor, EscapeOwner::LeaveFill })
        {
            ShortcutKeyEvent event{ 7, VK_ESCAPE, 0, true, owner };
            VERIFY_IS_TRUE(routing.Route(event, {}) == ShortcutRoute::Registry);
            event.down = false;
            VERIFY_IS_FALSE(routing.ReleaseToControl(event));
            VERIFY_IS_TRUE(routing.Route(event, {}) == ShortcutRoute::Registry);
        }
    }

    TEST_METHOD(RouterSeesTheOriginModifiersAndBothDirections)
    {
        ShortcutRouting routing;
        auto modifiers = static_cast<uint8_t>(commandkit::Ctrl | commandkit::Alt | commandkit::Shift | commandkit::Win);
        ShortcutKeyEvent event{ 42, 'K', modifiers, true };
        int calls = 0;
        ShortcutRouter router = [&](ShortcutKeyEvent const& received)
        {
            VERIFY_ARE_EQUAL(event.window, received.window);
            VERIFY_ARE_EQUAL(event.key, received.key);
            VERIFY_ARE_EQUAL(event.modifiers, received.modifiers);
            VERIFY_ARE_EQUAL(event.down, received.down);
            ++calls;
            return received.down ? ShortcutRoute::Handled : ShortcutRoute::Registry;
        };
        VERIFY_IS_TRUE(routing.Route(event, router) == ShortcutRoute::Handled);
        event.down = false;
        VERIFY_IS_FALSE(routing.ReleaseToControl(event));
        VERIFY_IS_TRUE(routing.Route(event, router) == ShortcutRoute::Registry);
        VERIFY_ARE_EQUAL(2, calls);
    }

    TEST_METHOD(ControlReleaseSurvivesAChangeOfWindowOrMode)
    {
        ShortcutRouting routing;
        ShortcutRouter control = [](ShortcutKeyEvent const&) { return ShortcutRoute::FocusedControl; };
        ShortcutKeyEvent held{ 2, VK_SPACE, 0, true };
        VERIFY_IS_TRUE(routing.Route(held, control) == ShortcutRoute::FocusedControl);
        VERIFY_IS_FALSE(routing.ReleaseToControl(held));
        held.window = 3;
        held.down = false;
        held.escapeOwner = EscapeOwner::KeyboardMove;
        VERIFY_IS_TRUE(routing.ReleaseToControl(held));
        VERIFY_IS_FALSE(routing.ReleaseToControl(held));
    }

    TEST_METHOD(EscapeOwnershipPrecedesTheApplicationRouter)
    {
        ShortcutRouting routing;
        int calls = 0;
        ShortcutRouter router = [&](ShortcutKeyEvent const&) { ++calls; return ShortcutRoute::Handled; };
        for (auto owner : { EscapeOwner::Popup, EscapeOwner::Editor, EscapeOwner::PaneContent })
        {
            ShortcutKeyEvent event{ 1, VK_ESCAPE, 0, true, owner };
            VERIFY_IS_TRUE(routing.Route(event, router) == ShortcutRoute::FocusedControl);
            event.down = false;
            VERIFY_IS_TRUE(routing.ReleaseToControl(event));
        }
        for (auto owner : { EscapeOwner::Switcher, EscapeOwner::KeyboardMove, EscapeOwner::Drag, EscapeOwner::SlideOut, EscapeOwner::LeaveFill })
        {
            VERIFY_IS_TRUE(routing.Route({ 1, VK_ESCAPE, 0, true, owner }, router) == ShortcutRoute::Registry);
        }
        VERIFY_ARE_EQUAL(0, calls);
        VERIFY_IS_TRUE(routing.Route({ 1, VK_ESCAPE, 0, true }, router) == ShortcutRoute::Handled);
        VERIFY_IS_TRUE(routing.Route({ 1, VK_ESCAPE, commandkit::Ctrl, true, EscapeOwner::Editor }, router) == ShortcutRoute::Handled);
        VERIFY_ARE_EQUAL(2, calls);
    }

    TEST_METHOD(ControlHoldCannotTakeTheSwitchersCommitKey)
    {
        ShortcutRouting routing;
        ShortcutRouter router = [](ShortcutKeyEvent const& event)
        {
            return event.key == VK_CONTROL ? ShortcutRoute::FocusedControl : ShortcutRoute::Registry;
        };
        VERIFY_IS_TRUE(routing.Route({ 1, VK_CONTROL, commandkit::Ctrl, true }, router) == ShortcutRoute::FocusedControl);
        VERIFY_IS_TRUE(routing.Route({ 1, VK_TAB, commandkit::Ctrl, true }, router) == ShortcutRoute::Registry);

        // After the registry opens the switcher, DockManager's switcher branch must see Ctrl-up.
        ShortcutKeyEvent release{ 1, VK_CONTROL, 0, false, EscapeOwner::Switcher };
        VERIFY_IS_FALSE(routing.ReleaseToControl(release));

        // Without a switcher, the same modifier release is still left unhandled for the control.
        release.escapeOwner = EscapeOwner::Nobody;
        VERIFY_IS_FALSE(routing.ReleaseToControl(release));
        VERIFY_IS_TRUE(routing.Route(release, router) == ShortcutRoute::FocusedControl);
    }
};
