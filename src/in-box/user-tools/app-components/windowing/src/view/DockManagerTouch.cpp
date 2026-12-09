// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Touch and pen near splitters: the last input decides how wide splitters are to the pointer
// (SplitterHitWidth). Every window reports the pointers pressed or moved in it, handled or not.

#include "pch.h"
#include "DockManager.h"

namespace docking::ui
{
    _Use_decl_annotations_
    void DockManager::NoteInputDevice(winrt::Microsoft::UI::Input::PointerDeviceType device)
    {
        bool touch = device != winrt::Microsoft::UI::Input::PointerDeviceType::Mouse;

        if (touch == m_touchInput)
        {
            return;
        }

        m_touchInput = touch;
        std::erase_if(m_splitterHits, [this, touch](auto& entry)
            {
                if (!entry.first.get())
                {
                    return true;
                }

                CallApp(entry.second, touch);
                return false;
            });
    }

    _Use_decl_annotations_
    void DockManager::TrackSplitter(xaml::UIElement const& splitter, std::function<void(bool touch)> apply)
    {
        std::erase_if(m_splitterHits, [&](auto const& entry)
            {
                auto alive = entry.first.get();
                return !alive || alive == splitter;
            });
        m_splitterHits.emplace_back(winrt::make_weak(splitter), std::move(apply));
    }
}
