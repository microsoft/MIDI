// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiPropertySetRequest.g.h"
#include "MidiCapabilityInquiryValueCopies.h"

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiPropertySetRequest : MidiPropertySetRequestT<MidiPropertySetRequest>
    {
        MidiPropertySetRequest() = default;

        winrt::hstring Resource() const noexcept { return m_resource; }
        winrt::hstring ResourceId() const noexcept { return m_resourceId; }
        bool IsPartial() const noexcept { return m_isPartial; }
        winrt::hstring HeaderText() const noexcept { return m_headerText; }
        json::JsonObject Header() const noexcept { return CopyJsonObject(m_header); }
        winrt::hstring MediaType() const noexcept { return m_mediaType; }
        winrt::hstring MutualEncoding() const noexcept { return m_mutualEncoding; }

        // The property data as it arrived, still encoded.
        foundation::Collections::IVectorView<uint8_t> Body() const noexcept { return NewByteView(m_body); }

        winrt::hstring BodyAsText() const noexcept { return m_bodyAsText; }
        json::IJsonValue BodyAsJson() const noexcept { return CopyJsonValue(m_bodyAsJson); }

        ci::MidiUniqueId InitiatorMuid() const noexcept { return NewMuid(m_initiatorMuid); }
        ci::MidiUniqueId DestinationMuid() const noexcept { return NewMuid(m_destinationMuid); }
        midi2::MidiGroup Group() const noexcept { return NewGroup(m_groupIndex); }
        uint8_t RequestId() const noexcept { return m_requestId; }

        // Not projected.
        void InternalSetResource(
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& resourceId,
            _In_ bool const isPartial) noexcept
        {
            m_resource = resource;
            m_resourceId = resourceId;
            m_isPartial = isPartial;
        }

        void InternalSetHeader(
            _In_ winrt::hstring const& headerText,
            _In_ json::JsonObject const& header) noexcept
        {
            m_headerText = headerText;
            m_header = CopyJsonObject(header);
        }

        void InternalSetEncoding(
            _In_ winrt::hstring const& mediaType,
            _In_ winrt::hstring const& mutualEncoding) noexcept
        {
            m_mediaType = mediaType;
            m_mutualEncoding = mutualEncoding;
        }

        void InternalSetBody(
            _In_ std::vector<uint8_t> const& body,
            _In_ winrt::hstring const& bodyAsText,
            _In_ json::IJsonValue const& bodyAsJson)
        {
            m_body = body;
            m_bodyAsText = bodyAsText;
            m_bodyAsJson = CopyJsonValue(bodyAsJson);
        }

        void InternalSetAddressing(
            _In_ ci::MidiUniqueId const& initiatorMuid,
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ midi2::MidiGroup const& group,
            _In_ uint8_t const requestId) noexcept
        {
            m_initiatorMuid = MuidValueOf(initiatorMuid);
            m_destinationMuid = MuidValueOf(destinationMuid);
            m_groupIndex = GroupIndexOf(group);
            m_requestId = requestId;
        }

    private:
        winrt::hstring m_resource{};
        winrt::hstring m_resourceId{};
        bool m_isPartial{ false };

        winrt::hstring m_headerText{};
        json::JsonObject m_header{ nullptr };

        winrt::hstring m_mediaType{};
        winrt::hstring m_mutualEncoding{};

        std::vector<uint8_t> m_body{};
        winrt::hstring m_bodyAsText{};
        json::IJsonValue m_bodyAsJson{ nullptr };

        std::optional<uint32_t> m_initiatorMuid{};
        std::optional<uint32_t> m_destinationMuid{};
        std::optional<uint8_t> m_groupIndex{};
        uint8_t m_requestId{ 0 };
    };
}
