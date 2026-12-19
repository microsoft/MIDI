// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The MIDI-CI Profile Builder, opened from the MIDI-CI page in a window of its own. The builder
// itself is shared with MIDI Patchbay and lives in midi-app-shared. Here it gets the device MIDI
// Explorer has open, and learns from and sends to that device through Explorer's own connection.
// Explorer has no patch, so there's no Apply: the builder saves a .midici file for MIDI Patchbay.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "ProfileBuilderWindow.h"
#include "StringResources.h"

namespace native = ::midiexplorer;
namespace res = ::midiexplorer::resources;
namespace builder = ::midiapp::ci::builder;

namespace winrt::midiexplorer::implementation
{
    namespace
    {
        // The folder MIDI Patchbay keeps its patches and .midici files in. Documents when that
        // folder isn't there yet.
        std::wstring PatchFolder() noexcept
        {
            try
            {
                wil::unique_cotaskmem_string documents{};

                if (FAILED(::SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, documents.put())))
                {
                    return {};
                }

                std::filesystem::path const folder{ std::filesystem::path{ documents.get() } / L"MIDI Patches" };
                std::error_code ec{};

                return std::filesystem::is_directory(folder, ec) ? folder.wstring() : std::wstring{ documents.get() };
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            return {};
        }
    }

    std::vector<builder::BuilderEndpoint> MainWindow::ProfileBuilderEndpoints() noexcept
    {
        std::vector<builder::BuilderEndpoint> list{};

        try
        {
            auto const index = EndpointComboBox().SelectedIndex();

            if (index < 0 || static_cast<uint32_t>(index) >= m_endpoints.Size() ||
                static_cast<size_t>(index) >= m_endpointDevices.size())
            {
                return list;
            }

            auto const choice = m_endpoints.GetAt(static_cast<uint32_t>(index));

            builder::BuilderEndpoint item{};
            item.Name = choice.DisplayName();
            item.EndpointDeviceId = choice.EndpointDeviceId();
            item.ImagePath = choice.ImagePath();
            item.Key = item.EndpointDeviceId;
            item.Midi2 = m_endpointDevices[static_cast<size_t>(index)].GetDeclaredEndpointInfo().SupportsMidi20Protocol();

            if (!item.EndpointDeviceId.empty())
            {
                list.push_back(std::move(item));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the device for the Profile Builder.")

        return list;
    }

    void MainWindow::OpenProfileBuilder() noexcept
    {
        try
        {
            if (m_builderWindow == nullptr)
            {
                m_builderWindow = std::make_shared<native::ProfileBuilderWindow>();
            }

            builder::BuilderHost host{};
            auto weak = get_weak();

            host.WindowHandle = [weak]() -> HWND
                {
                    auto const strong = weak.get();
                    return strong != nullptr && strong->m_builderWindow != nullptr ? strong->m_builderWindow->WindowHandle() : nullptr;
                };

            host.Endpoints = [weak]()
                {
                    auto const strong = weak.get();
                    return strong != nullptr ? strong->ProfileBuilderEndpoints() : std::vector<builder::BuilderEndpoint>{};
                };

            // Explorer's connection hears every group on the device, so Learn needs nothing of
            // its own; it only has to be the device the builder is working on.
            host.StartLearn = [weak](builder::BuilderEndpoint const& instrument)
                {
                    auto const strong = weak.get();

                    if (strong == nullptr || !strong->m_link.IsOpen() ||
                        !midiapp::EndpointIdsMatch(strong->m_link.EndpointDeviceId(), winrt::hstring{ instrument.EndpointDeviceId }))
                    {
                        return false;
                    }

                    strong->m_builderLearning = true;
                    return true;
                };

            host.StopLearn = [weak]()
                {
                    if (auto const strong = weak.get())
                    {
                        strong->m_builderLearning = false;
                    }
                };

            host.SendOnce = [weak](builder::BuilderEndpoint const& instrument, std::vector<uint32_t> const& words)
                {
                    auto const strong = weak.get();

                    return strong != nullptr && !words.empty() && strong->m_link.IsOpen() &&
                        midiapp::EndpointIdsMatch(strong->m_link.EndpointDeviceId(), winrt::hstring{ instrument.EndpointDeviceId }) &&
                        strong->m_link.SendWords(std::span<uint32_t const>{ words });
                };

            host.DefaultFolder = []() { return PatchFolder(); };

            // Turning the claim off and on as programs change needs the managed proxy, which
            // MIDI Explorer doesn't run.
            host.CanPauseClaim = false;

            auto const appName = res::GetString(L"AppDisplayName");
            auto const builderName = res::GetString(L"CiBuilderPaneName");
            auto const title = res::FormatString(L"WindowTitleFormat", builderName.c_str(), appName.c_str());

            auto const wasMade = static_cast<bool>(m_builderWindow->Pane());

            if (!m_builderWindow->Show(m_chrome.WindowHandle(), title, std::move(host)))
            {
                return;
            }

            if (!wasMade)
            {
                m_builderWindow->ApplyAppearance();
            }

            RefreshProfileBuilder();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the MIDI-CI Profile Builder.")
    }

    void MainWindow::RefreshProfileBuilder() noexcept
    {
        try
        {
            if (m_builderWindow == nullptr)
            {
                return;
            }

            auto const& pane = m_builderWindow->Pane();

            if (!pane)
            {
                return;
            }

            pane.RefreshEndpoints();

            auto const endpointId = SelectedEndpointDeviceId();

            if (!endpointId.empty())
            {
                pane.SelectEndpoint(std::wstring_view{ endpointId });
            }

            if (auto const group = SelectedGroupNumber(); group > 0)
            {
                pane.SelectGroup(static_cast<uint8_t>(group - 1));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the MIDI-CI Profile Builder.")
    }

    _Use_decl_annotations_
    void MainWindow::FeedProfileBuilder(std::span<::midiexplorer::ReceivedUmp const> messages) noexcept
    {
        try
        {
            if (!m_builderLearning || m_builderWindow == nullptr)
            {
                return;
            }

            auto const& pane = m_builderWindow->Pane();

            if (!pane)
            {
                return;
            }

            for (auto const& message : messages)
            {
                auto const count = (std::min)(static_cast<size_t>(message.WordCount), message.Words.size());

                if (count > 0)
                {
                    pane.Feed(std::span<uint32_t const>{ message.Words.data(), count });
                }

                // Feeding can end Learn, for example after one row has learned its controller.
                if (!m_builderLearning)
                {
                    break;
                }
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to pass what the device sent to the MIDI-CI Profile Builder.")
    }

    void MainWindow::ApplyProfileBuilderAppearance() noexcept
    {
        if (m_builderWindow != nullptr)
        {
            m_builderWindow->ApplyAppearance();
        }
    }

    void MainWindow::CloseProfileBuilder() noexcept
    {
        m_builderLearning = false;

        if (auto const window = std::move(m_builderWindow))
        {
            window->Close();
        }
    }
}
