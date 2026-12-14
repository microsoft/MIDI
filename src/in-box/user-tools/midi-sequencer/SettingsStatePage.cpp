// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "SettingsStatePage.h"

#include <utility>

namespace midisequencer
{
    _Use_decl_annotations_
    SettingsStatePage::SettingsStatePage(settingskit::ui::SettingsPage& page, SettingsStatePageHost host) :
        m_page(page.weak_from_this()), m_host(std::move(host))
    {
        THROW_HR_IF(E_INVALIDARG, m_page.expired() || !m_host.Build || !m_host.Shows);
    }

    void SettingsStatePage::Build()
    {
        auto const page = m_page.lock();
        THROW_HR_IF(RO_E_CLOSED, !page);

        ++m_generation;
        m_checkQueued = false;

        // The last build's controls go first, so nothing of theirs is kept with the new ones. What
        // they hadn't kept yet was settled before the page was cleared (Check).
        m_built.reset();
        auto const draft = std::exchange(m_draft, nullptr);

        m_panel = controls::StackPanel{};
        m_panel.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);

        std::weak_ptr<SettingsStatePage> const weak{ weak_from_this() };
        auto const generation = m_generation;

        // What it shows is read before it's built, so a change made while it builds is seen.
        m_shown = m_host.Shows();
        m_built = m_host.Build(m_panel, draft, [weak, generation]() noexcept
        {
            if (auto const self = weak.lock(); self && self->m_generation == generation)
            {
                self->Saved();
            }
        });

        page->Body().Children().Append(m_panel);

        auto const check = [weak, generation](auto&&, auto&&) noexcept
        {
            if (auto const self = weak.lock(); self && self->m_generation == generation)
            {
                self->CheckLater();
            }
        };

        // Shown again, or another theme: XAML is still busy with the tree, so it's looked at after.
        m_panel.Loaded(check);
        m_panel.ActualThemeChanged(check);
    }

    void SettingsStatePage::CheckLater() noexcept
    {
        try
        {
            if (m_checkQueued || m_panel == nullptr)
            {
                return;
            }

            std::weak_ptr<SettingsStatePage> const weak{ weak_from_this() };
            auto const generation = m_generation;

            THROW_HR_IF(E_UNEXPECTED, !m_panel.DispatcherQueue().TryEnqueue(
                winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                [weak, generation]() noexcept
                {
                    try
                    {
                        auto const self = weak.lock();

                        if (!self || self->m_generation != generation)
                        {
                            return;
                        }

                        self->m_checkQueued = false;
                        self->Check();
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update a Settings page from the window's state.")
                }));

            m_checkQueued = true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to queue a Settings page update.")
    }

    void SettingsStatePage::Check()
    {
        auto const page = m_page.lock();

        if (!page || m_panel == nullptr || !m_panel.IsLoaded())
        {
            return;
        }

        if (m_host.Shows() == m_shown)
        {
            return;
        }

        // What's been chosen or typed is kept first, or carried to the new controls, so a change
        // made somewhere else doesn't undo it.
        m_draft = nullptr;

        if (m_built)
        {
            try
            {
                m_draft = m_built->Settle();
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to keep what a Settings page was showing before it's drawn again.")
        }

        // Builds this page again, through Build.
        page->Rebuild();
    }

    void SettingsStatePage::Settle() noexcept
    {
        try
        {
            // What can't be kept stays on the controls, which are still on the page.
            if (auto const built = m_built)
            {
                built->Settle();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep what a Settings page was showing.")
    }

    bool SettingsStatePage::HasUnkept() const noexcept
    {
        try
        {
            return m_built != nullptr && m_built->HasUnkept();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to check whether a Settings page has a change waiting.")
        return false;
    }

    void SettingsStatePage::Saved() noexcept
    {
        try
        {
            m_shown = m_host.Shows();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to note a Settings page's own change.")
    }
}
