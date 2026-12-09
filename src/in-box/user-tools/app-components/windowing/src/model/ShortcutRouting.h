// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "DockLayout.h"
#include "EscapeRule.h"
#include "Shortcuts.h"

#include <cstdint>
#include <functional>
#include <set>

namespace docking
{
    enum class ShortcutRoute
    {
        Registry,
        Handled,
        FocusedControl,
    };

    struct ShortcutKeyEvent
    {
        WindowId window = NoWindow;
        uint16_t key = 0;
        uint8_t modifiers = 0; // commandkit::Modifiers flags
        bool down = false;
        EscapeOwner escapeOwner = EscapeOwner::Nobody;
    };

    using ShortcutRouter = std::function<ShortcutRoute(ShortcutKeyEvent const&)>;

    class ShortcutRouting
    {
    public:
        // A control's held key must still reach it if a docking mode starts before key-up.
        bool ReleaseToControl(_In_ ShortcutKeyEvent const& event)
        {
            return !event.down && m_controlKeys.erase(event.key) != 0;
        }

        ShortcutRoute Route(_In_ ShortcutKeyEvent const& event, _In_ ShortcutRouter const& router)
        {
            if (!router)
            {
                return ShortcutRoute::Registry;
            }

            ShortcutRoute result = ShortcutRoute::Registry;
            if (event.key == 0x1B && event.modifiers == 0)
            {
                switch (event.escapeOwner)
                {
                case EscapeOwner::Popup:
                case EscapeOwner::Editor:
                case EscapeOwner::PaneContent:
                    result = ShortcutRoute::FocusedControl;
                    break;
                case EscapeOwner::Nobody:
                    result = router(event);
                    break;
                default:
                    // Docking modes, slide-out and filled-window restoration keep their order.
                    break;
                }
            }
            else
            {
                result = router(event);
            }

            if (event.down && result == ShortcutRoute::FocusedControl && !commandkit::IsModifierKey(event.key))
            {
                m_controlKeys.insert(event.key);
            }
            else if (event.down)
            {
                m_controlKeys.erase(event.key);
            }
            return result;
        }

    private:
        std::set<uint16_t> m_controlKeys;
    };
}
