// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>
#undef GetObject

#include <algorithm>
#include <bitset>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "CiPatchbayExport.h"
#include "MidiCiConversation.h"
#include "MidiCiPropertyBody.h"

namespace ci = ::midiapp::ci;
namespace json = ::winrt::Windows::Data::Json;

namespace midiexplorer
{
    namespace
    {
        using Kind = ci::CiFileProblemKind;
        using Section = ci::CiFileSection;
        using Problems = std::vector<ci::CiFileProblem>;

        struct CapturedResource
        {
            ci::CiResource Value{};
            std::map<uint32_t, json::JsonArray> Pages{};
            std::optional<uint32_t> TotalCount{};
            bool Closed{ false };
        };

        bool CaptureProfiles(
            _In_ ci::DecodedMessage const& message,
            _In_ ci::MidiCapabilityInquiryCatalog const& catalog,
            _Inout_ std::vector<ci::CiProfile>& profiles,
            _Inout_ Problems& problems)
        {
            auto const badProfile = [&]()
            {
                problems.push_back({ Kind::BadProfile, static_cast<int32_t>(profiles.size()), {}, Section::Profiles });
                return false;
            };

            if (!message.Problems.empty()) return badProfile();

            ci::CiProfile address{};
            if (message.DeviceId <= 0x0F)
            {
                address.Target = ci::CiProfileTarget::Channel;
                address.Channel = message.DeviceId;
            }
            else if (message.DeviceId == ci::DeviceIdGroup)
            {
                address.Target = ci::CiProfileTarget::Group;
            }
            else if (message.DeviceId != ci::DeviceIdFunctionBlock)
            {
                return badProfile();
            }

            auto const readId = [&](ci::DecodedField const& field, ci::CiProfile& profile)
            {
                auto const id = message.BytesOf(field);
                if (id.size() != profile.Id.size()) return false;
                std::copy(id.begin(), id.end(), profile.Id.begin());
                return true;
            };
            auto const append = [&](ci::CiProfile profile)
            {
                if (profiles.size() >= ci::MaximumCiProfiles)
                {
                    problems.push_back({ Kind::TooMany, static_cast<int32_t>(profiles.size()), L"profiles", Section::Profiles });
                    return false;
                }
                if (profile.Id[0] == ci::UniversalNonRealTime)
                {
                    if (auto const known = catalog.FindProfile(profile.Id[1], profile.Id[2])) profile.Name = known->Title;
                }
                profiles.push_back(std::move(profile));
                return true;
            };

            auto const& id = message.Definition->Id;
            if (id == L"ProfileInquiryReply")
            {
                // Keep repeats within a reply so the document writer can flag them.
                for (auto const enabled : { true, false })
                {
                    auto const list = message.Find(enabled ? L"enabled" : L"disabled");
                    if (!list) continue;
                    for (auto const& item : list->Items)
                    {
                        auto profile = address;
                        if (!readId(item, profile)) return badProfile();
                        profile.Enabled = enabled;
                        if (!append(std::move(profile))) return false;
                    }
                }
                return true;
            }

            auto const field = message.Find(L"profileId");
            auto profile = address;
            if (!field || !readId(*field, profile)) return badProfile();
            auto const found = std::find_if(profiles.begin(), profiles.end(),
                [&](auto const& other) { return profile.SameIdAndAddress(other); });

            if (id == L"ProfileRemovedReport")
            {
                if (found != profiles.end()) profiles.erase(found);
                return true;
            }

            if (id == L"ProfileDetailsInquiryReply")
            {
                // Details alone don't tell us whether the profile is enabled.
                if (found == profiles.end()) return true;
                auto const target = message.Number(L"target");
                auto const data = message.Find(L"data");
                if (!target || *target > 127 || !data) return badProfile();
                auto const bytes = message.BytesOf(*data);
                auto& details = found->Details;
                auto detail = std::find_if(details.begin(), details.end(), [&](auto const& d) { return d.Target == *target; });
                if (detail == details.end())
                {
                    if (details.size() >= ci::MaximumCiProfileDetails) return badProfile();
                    details.push_back({ static_cast<uint8_t>(*target), {} });
                    detail = std::prev(details.end());
                }
                detail->Data.assign(bytes.begin(), bytes.end());
                return true;
            }

            // Added means offered but off until an Enabled report says otherwise.
            auto& current = found != profiles.end() ? *found : profile;
            current.Enabled = id == L"ProfileEnabledReport";
            if (current.Target == ci::CiProfileTarget::Channel)
            {
                if (auto const count = message.Number(L"channelCount"))
                {
                    current.ChannelCount = static_cast<uint16_t>(*count);
                }
            }
            if (found == profiles.end()) return append(std::move(profile));
            return true;
        }

        bool AddDeviceInfo(_In_ json::IJsonValue const& data, _Inout_ ci::CiDocument& document, _Inout_ Problems& problems)
        {
            if (data.ValueType() != json::JsonValueType::Object)
            {
                problems.push_back({ Kind::BadDeviceInfo, -1, {}, Section::DeviceInfo });
                return false;
            }

            // Only the names belong in the file. The responder step supplies the numbers.
            auto const object = data.GetObject();
            auto& info = document.DeviceInfo.emplace();
            auto const copy = [&](wchar_t const* key, std::string& target)
            {
                auto const value = object.TryLookup(key);
                if (!value) return true;
                if (value.ValueType() != json::JsonValueType::String)
                {
                    problems.push_back({ Kind::BadDeviceInfo, -1, key, Section::DeviceInfo });
                    return false;
                }
                target = winrt::to_string(value.GetString());
                return true;
            };

            return copy(L"manufacturer", info.Manufacturer) && copy(L"family", info.Family) &&
                copy(L"model", info.Model) && copy(L"version", info.Version);
        }

        bool AddProperty(
            _In_ ci::MidiCapabilityInquiryConversation const& conversation,
            _In_ ci::ConversationRow const& row,
            _Inout_ ci::CiDocument& document,
            _Inout_ std::vector<CapturedResource>& resources,
            _Inout_ Problems& problems)
        {
            auto index = static_cast<int32_t>(resources.size());
            auto const badResource = [&](wchar_t const* key)
            {
                problems.push_back({ Kind::BadResource, index, key, Section::Resources });
                return false;
            };

            auto const header = conversation.Header(row);
            if (header)
            {
                auto const status = header.TryLookup(L"status");
                if (status && status.ValueType() != json::JsonValueType::Number) return badResource(L"status");
                if (status && status.GetNumber() != 200) return true;
            }

            auto const request = conversation.Row(row.Answers);
            auto const asked = request == nullptr ? nullptr : conversation.Header(*request);
            if (!asked) return badResource(L"resource");
            auto const nameValue = asked.TryLookup(L"resource");
            if (!nameValue || nameValue.ValueType() != json::JsonValueType::String) return badResource(L"resource");
            auto const name = winrt::to_string(nameValue.GetString());
            if (name == "ResourceList" || (name == "DeviceInfo" && document.DeviceInfo)) return true;

            auto const idValue = asked.TryLookup(L"resId");
            if (idValue && idValue.ValueType() != json::JsonValueType::String) return badResource(L"resId");
            auto const resId = idValue ? winrt::to_string(idValue.GetString()) : std::string{};
            auto const offsetValue = asked.TryLookup(L"offset");
            auto const paged = offsetValue || asked.HasKey(L"limit");
            auto existing = std::find_if(resources.begin(), resources.end(), [&](auto const& r)
                { return r.Value.Name == name && r.Value.ResourceId == resId; });
            if (existing != resources.end())
            {
                // Never mix pages from opposite sides of a complete reply.
                if (!paged) existing->Closed = true;
                if (existing->Closed) return true;
                index = static_cast<int32_t>(existing - resources.begin());
            }

            auto const readNumber = [](json::IJsonValue const& value, uint32_t& result)
            {
                if (value.ValueType() != json::JsonValueType::Number) return false;
                auto const number = value.GetNumber();
                if (!std::isfinite(number) || number < 0 || number > UINT32_MAX || std::floor(number) != number) return false;
                result = static_cast<uint32_t>(number);
                return true;
            };
            uint32_t offset{};
            if (offsetValue && !readNumber(offsetValue, offset)) return badResource(L"offset");
            if (existing != resources.end() && existing->Pages.contains(offset)) return true;

            auto const body = ci::DecodePropertyBody(header, conversation.JoinedBody(row));
            if (!body.Decoded || !body.Json) return badResource(L"data");
            if (name == "DeviceInfo") return AddDeviceInfo(body.Json, document, problems);

            if (existing == resources.end())
            {
                if (resources.size() >= ci::MaximumCiResources)
                {
                    problems.push_back({ Kind::TooMany, index, L"resources", Section::Resources });
                    return false;
                }
                resources.push_back({ { name, resId, {} } });
                existing = std::prev(resources.end());
            }

            if (header)
            {
                if (auto const total = header.TryLookup(L"totalCount"))
                {
                    uint32_t count{};
                    if (!readNumber(total, count) || (existing->TotalCount && *existing->TotalCount != count))
                    {
                        return badResource(L"totalCount");
                    }
                    existing->TotalCount = count;
                }
            }

            if (!paged)
            {
                if (existing->TotalCount && (body.Json.ValueType() != json::JsonValueType::Array ||
                    body.Json.GetArray().Size() != *existing->TotalCount)) return badResource(L"totalCount");
                existing->Value.Json = winrt::to_string(body.Json.Stringify());
                existing->Closed = true;
                return true;
            }

            if (body.Json.ValueType() != json::JsonValueType::Array) return badResource(L"offset");
            auto const page = body.Json.GetArray();
            existing->Closed = offset == 0 && existing->TotalCount == page.Size();
            existing->Pages.emplace(offset, page);
            return true;
        }
    }

    _Use_decl_annotations_
    bool BuildPatchbayFile(
        ci::MidiCapabilityInquiryConversation const& conversation,
        ci::MidiCapabilityInquiryCatalog const& catalog,
        uint32_t muid,
        std::string& bytes,
        std::vector<ci::CiFileProblem>& problems) noexcept
    {
        bytes.clear();
        problems.clear();
        try
        {
            ci::CiDocument document{};
            std::vector<CapturedResource> resources{};
            std::bitset<UINT8_MAX + 1> haveProfileList{};
            std::vector<ci::DecodedMessage const*> changes{};

            // The newest list replaces the entire list at that address, even when it's empty.
            auto const& rows = conversation.Rows();
            for (auto row = rows.rbegin(); row != rows.rend(); ++row)
            {
                auto const first = conversation.FirstMessage(*row);
                if (first == nullptr || first->Direction != ci::MessageDirection::Received ||
                    first->Decoded.SourceMuid != muid || first->Decoded.Definition == nullptr) continue;

                auto const& message = first->Decoded;
                auto const& id = message.Definition->Id;
                if (id == L"PropertyGetDataInquiryReply" && row->State == ci::RowState::Done && row->Answers != 0)
                {
                    if (!AddProperty(conversation, *row, document, resources, problems)) return false;
                }
                else if (!haveProfileList[message.DeviceId])
                {
                    if (id == L"ProfileInquiryReply")
                    {
                        if (!CaptureProfiles(message, catalog, document.Profiles, problems)) return false;
                        haveProfileList.set(message.DeviceId);
                    }
                    else if (id == L"ProfileAddedReport" || id == L"ProfileRemovedReport" || id == L"ProfileEnabledReport" ||
                        id == L"ProfileDisabledReport" || id == L"ProfileDetailsInquiryReply")
                    {
                        changes.push_back(&message);
                    }
                }
            }

            // Replay changes since each list in arrival order, so removal also clears details.
            for (auto it = changes.rbegin(); it != changes.rend(); ++it)
            {
                if (!CaptureProfiles(**it, catalog, document.Profiles, problems)) return false;
            }

            for (auto& resource : resources)
            {
                if (!resource.Pages.empty())
                {
                    auto const badPages = [&]()
                    {
                        problems.push_back({ Kind::BadResource, static_cast<int32_t>(document.Resources.size()), L"offset", Section::Resources });
                        return false;
                    };
                    json::JsonArray joined{};
                    for (auto const& [offset, page] : resource.Pages)
                    {
                        if (offset != joined.Size()) return badPages();
                        for (auto const& item : page) joined.Append(item);
                    }
                    if (resource.TotalCount && *resource.TotalCount != joined.Size()) return badPages();
                    resource.Value.Json = winrt::to_string(joined.Stringify());
                }

                document.Resources.push_back(std::move(resource.Value));
            }

            return ci::WriteCiDocument(document, bytes, problems);
        }
        catch (...)
        {
            bytes.clear();
            problems.clear();
            return false;
        }
    }
}
