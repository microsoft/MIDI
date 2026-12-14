// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ShellCommandTargets.h"

namespace midisequencer
{
    namespace xaml = winrt::Microsoft::UI::Xaml;

    struct ShellCommandTargets::Target
    {
        winrt::weak_ref<xaml::XamlRoot> Root{};
        winrt::weak_ref<xaml::FrameworkElement> Content{};
        std::weak_ptr<ShellCommandTarget const> Lease{};
        winrt::event_token Unloaded{};
        bool Valid{ true };

        ~Target()
        {
            try
            {
                if (auto content = Content.get(); content != nullptr && Unloaded)
                {
                    content.Unloaded(Unloaded);
                }
            }
            CATCH_LOG()
        }
    };

    ShellCommandTargets::~ShellCommandTargets() = default;

    _Use_decl_annotations_
    std::shared_ptr<ShellCommandTarget const> ShellCommandTargets::Capture(xaml::XamlRoot const& root)
    {
        std::erase_if(m_targets, [](auto const& entry) { return entry.second->Lease.expired(); });
        auto const content = root != nullptr ? root.Content().try_as<xaml::FrameworkElement>() : nullptr;
        if (content == nullptr || !content.IsLoaded() || content.XamlRoot() != root)
        {
            return {};
        }
        if (!m_nextId)
        {
            winrt::throw_hresult(E_BOUNDS);
        }

        auto const id = m_nextId++;
        auto const lease = std::make_shared<ShellCommandTarget const>(ShellCommandTarget{ id });
        auto target = std::make_shared<Target>();
        target->Root = winrt::make_weak(root);
        target->Content = winrt::make_weak(content);
        target->Lease = lease;
        target->Unloaded = content.Unloaded([weak = std::weak_ptr<Target>{ target }](auto&&, auto&&) noexcept
        {
            if (auto record = weak.lock())
            {
                record->Valid = false;
            }
        });
        if (!m_targets.emplace(id, std::move(target)).second)
        {
            winrt::throw_hresult(E_UNEXPECTED);
        }
        return lease;
    }

    _Use_decl_annotations_
    xaml::XamlRoot ShellCommandTargets::Resolve(std::shared_ptr<ShellCommandTarget const> const& lease) const
    {
        if (!lease || !lease->Id)
        {
            return nullptr;
        }
        auto const entry = m_targets.find(lease->Id);
        if (entry == m_targets.end())
        {
            return nullptr;
        }
        auto const& target = entry->second;
        if (!target->Valid || target->Lease.lock() != lease)
        {
            return nullptr;
        }
        auto const root = target->Root.get();
        auto const content = target->Content.get();
        if (root == nullptr || content == nullptr || !content.IsLoaded() ||
            root.Content() != content || content.XamlRoot() != root)
        {
            return nullptr;
        }
        return root;
    }

    _Use_decl_annotations_
    void ShellCommandTargets::ReleaseRoot(xaml::XamlRoot const& root) noexcept
    {
        for (auto entry = m_targets.begin(); entry != m_targets.end();)
        {
            bool remove{ true };
            try
            {
                auto const captured = entry->second->Root.get();
                remove = captured == nullptr || captured == root;
            }
            CATCH_LOG()
            if (remove)
            {
                entry->second->Valid = false;
                entry = m_targets.erase(entry);
            }
            else
            {
                ++entry;
            }
        }
    }

    void ShellCommandTargets::Clear() noexcept
    {
        m_targets.clear();
    }
}
