// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MidiResourceListEntry.h"
#include "CapabilityInquiry.MidiResourceListEntry.g.cpp"

#include "MidiCiProgramList.h"
#include "MidiCiPropertyData.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

namespace native = ::WindowsMidiServicesCapabilityInquiry;

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    namespace
    {
        native::ResourceListDefaults DefaultsFor(_In_ winrt::hstring const& resource) noexcept
        {
            try
            {
                return native::ResourceListDefaultsFor(winrt::to_string(resource).c_str());
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return native::ResourceListDefaults{};
            }
        }

        native::ResourceMediaDefaults MediaDefaultsFor(_In_ winrt::hstring const& resource) noexcept
        {
            try
            {
                return native::ResourceMediaDefaultsFor(winrt::to_string(resource).c_str());
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return native::ResourceMediaDefaults{};
            }
        }

        winrt::hstring CanSetFrom(_In_z_ char const* value) noexcept
        {
            std::string_view const text{ value };

            if (text == "full") return MidiResourceListEntry::CanSetFull();
            if (text == "partial") return MidiResourceListEntry::CanSetPartial();

            return MidiResourceListEntry::CanSetNone();
        }

        constexpr std::wstring_view FieldResource{ L"resource" };
        constexpr std::wstring_view FieldCanGet{ L"canGet" };
        constexpr std::wstring_view FieldCanSet{ L"canSet" };
        constexpr std::wstring_view FieldCanSubscribe{ L"canSubscribe" };
        constexpr std::wstring_view FieldCanPaginate{ L"canPaginate" };
        constexpr std::wstring_view FieldRequireResId{ L"requireResId" };
        constexpr std::wstring_view FieldMediaTypes{ L"mediaTypes" };
        constexpr std::wstring_view FieldEncodings{ L"encodings" };
        constexpr std::wstring_view FieldSchema{ L"schema" };

        bool ReadBoolean(
            _In_ json::JsonObject const& jsonObject,
            _In_ std::wstring_view const& field,
            _In_ bool const defaultValue) noexcept
        {
            try
            {
                winrt::hstring const name{ field };

                if (jsonObject.HasKey(name) &&
                    jsonObject.Lookup(name).ValueType() == json::JsonValueType::Boolean)
                {
                    return jsonObject.Lookup(name).GetBoolean();
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }

            return defaultValue;
        }

        void ReadStringArray(
            _In_ json::JsonObject const& jsonObject,
            _In_ std::wstring_view const& field,
            _In_ foundation::Collections::IVector<winrt::hstring> const& destination) noexcept
        {
            try
            {
                winrt::hstring const name{ field };

                if (!jsonObject.HasKey(name) ||
                    jsonObject.Lookup(name).ValueType() != json::JsonValueType::Array)
                {
                    return;
                }

                for (auto const& element : jsonObject.Lookup(name).GetArray())
                {
                    if (element.ValueType() == json::JsonValueType::String)
                    {
                        destination.Append(element.GetString());
                    }
                }
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }

        // True when the list holds exactly the one value a reader assumes when the property is
        // left out, so writing it would only restate the default.
        bool IsOnlyDefault(
            _In_ foundation::Collections::IVector<winrt::hstring> const& values,
            _In_z_ char const* defaultValue) noexcept
        {
            try
            {
                return values.Size() == 1 && values.GetAt(0) == winrt::to_hstring(defaultValue);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
                return false;
            }
        }

        // A property that is present is read as it is, even when it isn't a list of strings. Only a
        // property that is absent takes the default.
        void ReadStringArrayOrDefault(
            _In_ json::JsonObject const& jsonObject,
            _In_ std::wstring_view const& field,
            _In_z_ char const* defaultValue,
            _In_ foundation::Collections::IVector<winrt::hstring> const& destination) noexcept
        {
            try
            {
                destination.Clear();

                if (!jsonObject.HasKey(winrt::hstring{ field }))
                {
                    destination.Append(winrt::to_hstring(defaultValue));
                    return;
                }

                ReadStringArray(jsonObject, field, destination);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }

        void WriteStringArrayIfAny(
            _In_ json::JsonObject const& jsonObject,
            _In_ std::wstring_view const& field,
            _In_ foundation::Collections::IVector<winrt::hstring> const& source) noexcept
        {
            try
            {
                if (source.Size() == 0) return;

                json::JsonArray array{};

                for (auto const& value : source)
                {
                    array.Append(json::JsonValue::CreateStringValue(value));
                }

                jsonObject.SetNamedValue(winrt::hstring{ field }, array);
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    _Use_decl_annotations_
    MidiResourceListEntry::MidiResourceListEntry(winrt::hstring const& resource) noexcept
        : m_resource(resource)
    {
        auto const defaults = DefaultsFor(resource);

        m_canSet = CanSetFrom(defaults.CanSet);
        m_canPaginate = defaults.CanPaginate;
        m_requireResourceId = defaults.RequireResourceId;

        if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
        {
            try
            {
                auto const mediaDefaults = MediaDefaultsFor(resource);

                m_mediaTypes.Append(winrt::to_hstring(mediaDefaults.MediaType));
                m_encodings.Append(winrt::to_hstring(mediaDefaults.Encoding));
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
        else
        {
            // The media types and encodings start empty.
        }
    }

    json::JsonObject MidiResourceListEntry::GetJson() noexcept
    {
        try
        {
            json::JsonObject jsonObject{};

            jsonObject.SetNamedValue(winrt::hstring{ FieldResource },
                json::JsonValue::CreateStringValue(m_resource));

            // Everything else is written only when it differs from the resource's specification,
            // so a device's list stays as small as the wire format expects rather than restating
            // what a reader would have assumed anyway. M2-103-UM section 14.
            auto const defaults = DefaultsFor(m_resource);

            if (!m_canGet)
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldCanGet },
                    json::JsonValue::CreateBooleanValue(false));
            }

            if (m_canSet != CanSetFrom(defaults.CanSet))
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldCanSet },
                    json::JsonValue::CreateStringValue(m_canSet));
            }

            if (m_canSubscribe)
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldCanSubscribe },
                    json::JsonValue::CreateBooleanValue(true));
            }

            if (m_canPaginate != defaults.CanPaginate)
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldCanPaginate },
                    json::JsonValue::CreateBooleanValue(m_canPaginate));
            }

            if (m_requireResourceId != defaults.RequireResourceId)
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldRequireResId },
                    json::JsonValue::CreateBooleanValue(m_requireResourceId));
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                auto const mediaDefaults = MediaDefaultsFor(m_resource);

                if (!IsOnlyDefault(m_mediaTypes, mediaDefaults.MediaType))
                {
                    WriteStringArrayIfAny(jsonObject, FieldMediaTypes, m_mediaTypes);
                }

                if (!IsOnlyDefault(m_encodings, mediaDefaults.Encoding))
                {
                    WriteStringArrayIfAny(jsonObject, FieldEncodings, m_encodings);
                }
            }
            else
            {
                WriteStringArrayIfAny(jsonObject, FieldMediaTypes, m_mediaTypes);
                WriteStringArrayIfAny(jsonObject, FieldEncodings, m_encodings);
            }

            if (m_schema != nullptr)
            {
                jsonObject.SetNamedValue(winrt::hstring{ FieldSchema }, m_schema);
            }

            return jsonObject;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return nullptr;
        }
    }

    _Use_decl_annotations_
    ci::MidiResourceListEntry MidiResourceListEntry::FromJson(json::JsonObject const& jsonObject) noexcept
    {
        auto entry = winrt::make_self<implementation::MidiResourceListEntry>();

        try
        {
            if (jsonObject == nullptr)
            {
                return *entry;
            }

            winrt::hstring const resourceName{ FieldResource };

            if (jsonObject.HasKey(resourceName) &&
                jsonObject.Lookup(resourceName).ValueType() == json::JsonValueType::String)
            {
                entry->Resource(jsonObject.Lookup(resourceName).GetString());
            }

            // A property the device left out means what the resource's own specification says,
            // which for a ProgramList is paged and needing a resource id.
            auto const defaults = DefaultsFor(entry->Resource());

            entry->CanGet(ReadBoolean(jsonObject, FieldCanGet, true));
            entry->CanSubscribe(ReadBoolean(jsonObject, FieldCanSubscribe, false));
            entry->CanPaginate(ReadBoolean(jsonObject, FieldCanPaginate, defaults.CanPaginate));
            entry->RequireResourceId(ReadBoolean(jsonObject, FieldRequireResId, defaults.RequireResourceId));
            entry->CanSet(CanSetFrom(defaults.CanSet));

            winrt::hstring const canSetName{ FieldCanSet };

            if (jsonObject.HasKey(canSetName) &&
                jsonObject.Lookup(canSetName).ValueType() == json::JsonValueType::String)
            {
                entry->CanSet(jsonObject.Lookup(canSetName).GetString());
            }

            if (Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
            {
                auto const mediaDefaults = MediaDefaultsFor(entry->Resource());

                ReadStringArrayOrDefault(jsonObject, FieldMediaTypes, mediaDefaults.MediaType, entry->MediaTypes());
                ReadStringArrayOrDefault(jsonObject, FieldEncodings, mediaDefaults.Encoding, entry->Encodings());
            }
            else
            {
                ReadStringArray(jsonObject, FieldMediaTypes, entry->MediaTypes());
                ReadStringArray(jsonObject, FieldEncodings, entry->Encodings());
            }

            winrt::hstring const schemaName{ FieldSchema };

            if (jsonObject.HasKey(schemaName) &&
                jsonObject.Lookup(schemaName).ValueType() == json::JsonValueType::Object)
            {
                entry->Schema(jsonObject.Lookup(schemaName).GetObject());
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return *entry;
    }

    winrt::hstring MidiResourceListEntry::ToString()
    {
        return m_resource;
    }
}
