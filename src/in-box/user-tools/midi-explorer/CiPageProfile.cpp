// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "CiPage.h"
#include "CiPageForm.h"
#include "CiPageParts.h"
#include "StringResources.h"

namespace midiexplorer
{
    namespace
    {
        // more than any device has, so one that lists profiles without end can't grow this without end
        constexpr size_t MaximumHeldProfiles{ 1024 };

        // "profile:20:00:details": the profile's bank and number in hex, then the request's id
        std::wstring RequestKeyFor(ci::ProfileDefinition const& profile, ci::ProfileRequest const& request)
        {
            return std::format(L"{}{:02X}:{:02X}:{}", ProfileRequestKeyPrefix, profile.Bank, profile.Number, request.Id);
        }
    }

    _Use_decl_annotations_
    void CiPage::AddProfileRequestItems(controls::ItemCollection const& items, winrt::hstring const& previousId, bool offered, int32_t& selected)
    {
        for (auto const& profile : m_catalog.Profiles())
        {
            for (auto const& request : profile.Requests)
            {
                // loading the catalog checks that the message is there; this keeps a catalog that didn't load from being a crash
                auto const message = m_catalog.FindMessage(request.Message);

                if (message == nullptr)
                {
                    continue;
                }

                auto const key = RequestKeyFor(profile, request);

                if (previousId == key)
                {
                    selected = static_cast<int32_t>(items.Size());
                }

                items.Append(MakeRequestItem(*message, offered, &request, key));
            }
        }
    }

    _Use_decl_annotations_
    void CiPage::ShowProfileRequest(std::wstring_view key) noexcept
    {
        try
        {
            // the key can point into a list item the page is about to rebuild
            std::wstring const wanted{ key };

            ci::ProfileDefinition const* profile{ nullptr };
            ci::ProfileRequest const* request{ nullptr };

            for (auto const& candidate : m_catalog.Profiles())
            {
                for (auto const& entry : candidate.Requests)
                {
                    if (RequestKeyFor(candidate, entry) == wanted)
                    {
                        profile = &candidate;
                        request = &entry;
                    }
                }
            }

            auto const message = request == nullptr ? nullptr : m_catalog.FindMessage(request->Message);

            if (message == nullptr)
            {
                return;
            }

            ShowForm(message);

            if (m_form)
            {
                m_form->RequestKey = wanted;
                ApplyProfileRequest(*profile, *request);
                UpdateFormPreview();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show a profile's request.")
    }

    _Use_decl_annotations_
    void CiPage::ApplyProfileRequest(ci::ProfileDefinition const& profile, ci::ProfileRequest const& request) noexcept
    {
        try
        {
            if (!m_form)
            {
                return;
            }

            auto& form = *m_form;

            // the profile this asks about, to find what the device said about it
            std::vector<uint8_t> wanted{};

            for (auto const& field : form.Fields)
            {
                if (field.Definition->Type == ci::FieldType::ProfileId)
                {
                    if (auto const value = request.Values.find(field.Definition->Id); value != request.Values.end())
                    {
                        ParseHex(value->second, wanted);
                    }

                    break;
                }
            }

            // Where the device said it has the profile, and at what level. A device may only answer
            // to the level it listed, and a profile that's only listed still gets asked about.
            ProfileHeld const* held{ nullptr };

            if (auto const device = SelectedDevice(); device != nullptr && wanted.size() == 5)
            {
                for (auto const& candidate : device->Profiles)
                {
                    bool const same = std::equal(wanted.begin(), wanted.begin() + 4, candidate.Id.begin());

                    if (same && (held == nullptr || (candidate.Enabled && !held->Enabled)))
                    {
                        held = &candidate;
                    }
                }
            }

            auto fill = [](auto& field, std::wstring const& text)
            {
                uint32_t number{ 0 };
                bool const isNumber = ci::ParseCatalogNumber(text, number);

                switch (field.Kind)
                {
                case Form::Input::Number:
                    if (isNumber)
                    {
                        field.Number.Value(static_cast<double>(number));
                    }

                    break;

                case Form::Input::Choice:
                    for (uint32_t i = 0; isNumber && i < field.Choice.Items().Size(); i++)
                    {
                        if (winrt::unbox_value_or<uint32_t>(field.Choice.Items().GetAt(i).template as<controls::ComboBoxItem>().Tag(), UINT32_MAX) == number)
                        {
                            field.Choice.SelectedIndex(static_cast<int32_t>(i));
                            break;
                        }
                    }

                    break;

                case Form::Input::Flags:
                    for (auto const& [box, mask] : field.Flags)
                    {
                        box.IsChecked(isNumber && (number & mask) == mask);
                    }

                    break;

                default:
                    field.Text.Text(winrt::hstring{ text });
                    break;
                }
            };

            for (auto& field : form.Fields)
            {
                auto const value = request.Values.find(field.Definition->Id);

                if (value == request.Values.end())
                {
                    continue;
                }

                bool const isProfileId = field.Definition->Type == ci::FieldType::ProfileId;
                fill(field, isProfileId && held != nullptr ? ci::HexBytes(held->Id) : value->second);
            }

            std::optional<uint32_t> deviceId{ request.DeviceId };

            if (held != nullptr)
            {
                deviceId = held->DeviceId;
            }

            if (deviceId.has_value() && form.DeviceId != nullptr)
            {
                for (uint32_t i = 0; i < form.DeviceId.Items().Size(); i++)
                {
                    if (winrt::unbox_value_or<uint32_t>(form.DeviceId.Items().GetAt(i).as<controls::ComboBoxItem>().Tag(), UINT32_MAX) == *deviceId)
                    {
                        form.DeviceId.SelectedIndex(static_cast<int32_t>(i));
                        break;
                    }
                }
            }

            if (auto const title = m_catalog.Title(request.Title, request.TitleResource); !title.empty())
            {
                m_controls.InspectorTitle.Text(winrt::hstring{ title });
            }

            if (auto const description = m_catalog.Title(request.Description, request.DescriptionResource); !description.empty())
            {
                m_controls.InspectorSubtitle.Text(winrt::hstring{ description });
                m_controls.InspectorSubtitle.Visibility(xaml::Visibility::Visible);
            }

            // the document that gives the request, as a tag beside the message's number
            if (!profile.Spec.empty())
            {
                m_controls.InspectorChips.Children().Append(MakeChip(winrt::hstring{ profile.Spec }));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to fill in a profile's request.")
    }

    _Use_decl_annotations_
    void CiPage::LearnProfiles(ci::DecodedMessage const& decoded) noexcept
    {
        try
        {
            auto const device = FindDevice(decoded.SourceMuid);

            if (device == nullptr || decoded.Definition == nullptr)
            {
                return;
            }

            auto& held = device->Profiles;
            auto const address = decoded.DeviceId;
            auto const& id = decoded.Definition->Id;

            auto readId = [&](ci::DecodedField const& field, std::array<uint8_t, 5>& profile)
            {
                auto const bytes = decoded.BytesOf(field);

                if (bytes.size() != profile.size())
                {
                    return false;
                }

                std::copy(bytes.begin(), bytes.end(), profile.begin());
                return true;
            };

            auto remember = [&](std::array<uint8_t, 5> const& profile, bool enabled)
            {
                for (auto& entry : held)
                {
                    if (entry.DeviceId == address && entry.Id == profile)
                    {
                        entry.Enabled = enabled;
                        return;
                    }
                }

                if (held.size() < MaximumHeldProfiles)
                {
                    held.push_back(ProfileHeld{ address, profile, enabled });
                }
            };

            if (id == L"ProfileInquiryReply")
            {
                // the reply lists everything at that address, so it replaces what was held for it
                std::erase_if(held, [&](ProfileHeld const& entry) { return entry.DeviceId == address; });

                for (auto const enabled : { true, false })
                {
                    auto const list = decoded.Find(enabled ? L"enabled" : L"disabled");

                    if (list == nullptr)
                    {
                        continue;
                    }

                    for (auto const& item : list->Items)
                    {
                        std::array<uint8_t, 5> profile{};

                        if (readId(item, profile))
                        {
                            remember(profile, enabled);
                        }
                    }
                }

                return;
            }

            auto const field = decoded.Find(L"profileId");
            std::array<uint8_t, 5> profile{};

            if (field == nullptr || !readId(*field, profile))
            {
                return;
            }

            if (id == L"ProfileRemovedReport")
            {
                std::erase_if(held, [&](ProfileHeld const& entry) { return entry.DeviceId == address && entry.Id == profile; });
            }
            else
            {
                // one that's added is listed but not on, until a report says it's on
                remember(profile, id == L"ProfileEnabledReport");
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to learn a device's profiles.")
    }
}
