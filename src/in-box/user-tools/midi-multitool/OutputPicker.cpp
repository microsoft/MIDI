// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "OutputPicker.h"
#include "AppSettings.h"
#include "CardBuilder.h"
#include "MidiEndpointHelpers.h"
#include "StringResources.h"

namespace res = ::midimultitool::resources;
namespace automation = ::winrt::Microsoft::UI::Xaml::Automation;

namespace midimultitool::ui
{
    _Use_decl_annotations_
    OutputPicker::OutputPicker(std::shared_ptr<MidiOutput> const& output, std::function<void()> const& changed, bool forInput, bool oneRow) :
        m_output(output),
        m_changed(changed),
        m_forInput(forInput)
    {
        auto const& settings = AppSettings::Current();

        std::vector<winrt::hstring> numbers{};

        for (int32_t i = 1; i <= 16; ++i)
        {
            numbers.push_back(winrt::to_hstring(i));
        }

        // the device goes on its own line above the rest, so the picker stays narrow enough for
        // the Play button's flyout in a small window
        m_device = MakeComboBox(res::GetString(forInput ? L"InputDeviceLabel" : L"OutputDeviceLabel"), {}, -1, 250);
        m_group = MakeComboBox(res::GetString(L"OutputGroupLabel"), numbers, settings.OutputAddress().Group, 70);
        m_channel = MakeComboBox(res::GetString(L"OutputChannelLabel"), numbers, settings.OutputAddress().Channel, 70);
        m_velocity = MakeNumberBox(res::GetString(L"OutputVelocityLabel"), settings.Velocity(), 1, 127, 90);

        if (forInput)
        {
            m_root = MakeFieldRow({ m_device });
        }
        else if (oneRow)
        {
            m_root = MakeFieldRow({ m_device, m_group, m_channel, m_velocity });
        }
        else
        {
            controls::StackPanel stacked{};
            stacked.Spacing(8);
            stacked.Children().Append(m_device);
            stacked.Children().Append(MakeFieldRow({ m_group, m_channel, m_velocity }));
            m_root = stacked;
        }

        // The service is only asked for the list once someone wants it. Pointing at the box or
        // tabbing to it asks, so the list is usually ready by the time the box opens.
        auto const start = [this](auto&&, auto&&)
            {
                if (m_output)
                {
                    m_output->Start();
                }
            };

        m_device.PointerEntered(start);
        m_device.GotFocus(start);
        m_device.DropDownOpened(start);

        m_device.SelectionChanged([this](auto&&, auto&&)
            {
                auto const selected = m_device.SelectedItem();

                if (m_updating || !selected)
                {
                    return;
                }

                // every endpoint is an EndpointChoice; the input list's "none" is a NamedChoice
                auto const choice = selected.try_as<appshared::EndpointChoice>();

                if (!choice && !m_forInput)
                {
                    return;
                }

                auto& settings = AppSettings::Current();
                std::wstring const id{ choice ? choice.EndpointDeviceId() : winrt::hstring{} };
                std::wstring const name{ choice ? choice.DisplayName() : winrt::hstring{} };

                if (m_forInput)
                {
                    // no endpoint choice means not listening
                    settings.InputEndpointId(id);
                    settings.InputEndpointName(id.empty() ? std::wstring{} : name);

                    if (m_output)
                    {
                        m_output->ListenTo(id);
                    }
                }
                else
                {
                    if (id.empty())
                    {
                        return;
                    }

                    settings.OutputEndpointId(id);
                    settings.OutputEndpointName(name);
                }

                if (m_changed)
                {
                    m_changed();
                }
            });

        auto const addressChanged = [this](auto&&, auto&&)
            {
                if (m_updating || m_group.SelectedIndex() < 0 || m_channel.SelectedIndex() < 0)
                {
                    return;
                }

                AppSettings::Current().OutputAddress({ static_cast<uint8_t>(m_group.SelectedIndex()), static_cast<uint8_t>(m_channel.SelectedIndex()) });

                if (m_changed)
                {
                    m_changed();
                }
            };

        m_group.SelectionChanged(addressChanged);
        m_channel.SelectionChanged(addressChanged);

        m_velocity.ValueChanged([this](auto&&, auto&&)
            {
                if (m_updating || std::isnan(m_velocity.Value()))
                {
                    return;
                }

                AppSettings::Current().Velocity(static_cast<uint8_t>(std::clamp(std::lround(m_velocity.Value()), 1l, 127l)));

                if (m_changed)
                {
                    m_changed();
                }
            });

        if (m_output)
        {
            m_listener = m_output->Listen([this]() { FillDevices(); });
        }

        FillDevices();
    }

    void OutputPicker::FillDevices()
    {
        auto const& settings = AppSettings::Current();
        auto const& savedId = m_forInput ? settings.InputEndpointId() : settings.OutputEndpointId();
        auto const& savedName = m_forInput ? settings.InputEndpointName() : settings.OutputEndpointName();

        m_updating = true;

        auto const state = m_output ? m_output->CurrentState() : MidiOutput::State::NotStarted;
        int32_t selected{ -1 };
        std::vector<winrt::Windows::Foundation::IInspectable> wanted{};

        // a device to listen to can be none at all
        if (m_forInput)
        {
            wanted.push_back(::midiapp::MakeChoice(res::GetString(L"InputDeviceNone"), 0));
            selected = savedId.empty() ? 0 : -1;
        }

        if (state == MidiOutput::State::Ready)
        {
            for (auto const& endpoint : m_output->Endpoints())
            {
                if (midiapp::EndpointIdsMatch(endpoint.Id, winrt::hstring{ savedId }))
                {
                    selected = static_cast<int32_t>(wanted.size());
                }

                wanted.push_back(::midiapp::MakeEndpointChoice(endpoint.Name, endpoint.Id));
            }
        }
        else if (!savedId.empty() && !savedName.empty())
        {
            // before the list is read, the saved device by the name it had
            selected = static_cast<int32_t>(wanted.size());
            wanted.push_back(::midiapp::MakeEndpointChoice(savedName, savedId));
        }

        // The list changes in place, keeping the entries already there, so the list arriving
        // while the box is open doesn't close it.
        auto const same = [](winrt::Windows::Foundation::IInspectable const& left, winrt::Windows::Foundation::IInspectable const& right)
            {
                return static_cast<bool>(left.try_as<appshared::EndpointChoice>()) == static_cast<bool>(right.try_as<appshared::EndpointChoice>())
                    && ::midiapp::ChoiceEndpointIdsMatch(::midiapp::ChoiceKey(left), ::midiapp::ChoiceKey(right))
                    && ::midiapp::ChoiceDisplayName(left) == ::midiapp::ChoiceDisplayName(right);
            };

        auto items = m_device.Items();

        for (uint32_t i = 0; i < wanted.size(); ++i)
        {
            if (i < items.Size() && same(items.GetAt(i), wanted[i]))
            {
                continue;
            }

            items.InsertAt(i, wanted[i]);
        }

        while (items.Size() > wanted.size())
        {
            items.RemoveAtEnd();
        }

        switch (state)
        {
        case MidiOutput::State::Starting:
            m_device.PlaceholderText(res::GetString(L"OutputDeviceLoading"));
            break;
        case MidiOutput::State::ServiceUnavailable:
            m_device.PlaceholderText(res::GetString(L"OutputDeviceNoService"));
            break;
        case MidiOutput::State::LegacyApiMode:
            m_device.PlaceholderText(res::GetString(L"OutputDeviceLegacyMode"));
            break;
        default:
            m_device.PlaceholderText(res::GetString(L"OutputDeviceChoose"));
            break;
        }

        m_device.SelectedIndex(selected);
        m_updating = false;
    }

    void OutputPicker::Sync()
    {
        auto const& settings = AppSettings::Current();

        m_updating = true;
        m_group.SelectedIndex(settings.OutputAddress().Group);
        m_channel.SelectedIndex(settings.OutputAddress().Channel);
        m_velocity.Value(settings.Velocity());
        m_updating = false;

        // the device list only needs filling again when another picker chose another device
        auto const showing = ::midiapp::SelectedChoiceKey(m_device);

        if (!midiapp::EndpointIdsMatch(showing, winrt::hstring{ m_forInput ? settings.InputEndpointId() : settings.OutputEndpointId() }))
        {
            FillDevices();
        }
    }
}
