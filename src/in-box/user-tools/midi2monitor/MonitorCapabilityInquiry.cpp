// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MonitorCapabilityInquiry.h"

#include "MidiCiCatalog.h"
#include "MidiCiFieldCodec.h"
#include "resource.h"
#include "StringResources.h"

namespace ci = ::midiapp::ci;

namespace midi2monitor
{
    namespace
    {
        // a field's value can be a whole Property Exchange body; the tooltip needs only the start
        constexpr size_t MaximumValueCharacters{ 120 };
        constexpr size_t MaximumFieldLines{ 32 };
        constexpr wchar_t Ellipsis{ L'\u2026' };

        std::wstring Utf8ToWide(_In_ std::string_view text) noexcept
        {
            try
            {
                if (text.size() >= 3 &&
                    static_cast<uint8_t>(text[0]) == 0xEF &&
                    static_cast<uint8_t>(text[1]) == 0xBB &&
                    static_cast<uint8_t>(text[2]) == 0xBF)
                {
                    text.remove_prefix(3);
                }

                if (text.empty())
                {
                    return {};
                }

                auto const count = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);

                if (count <= 0)
                {
                    return {};
                }

                std::wstring wide(static_cast<size_t>(count), L'\0');
                ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), count);
                return wide;
            }
            catch (...)
            {
            }

            return {};
        }

        std::wstring LoadCatalogText() noexcept
        {
            auto const instance = ::GetModuleHandleW(nullptr);
            auto const found = ::FindResourceW(instance, MAKEINTRESOURCEW(IDR_MIDI_CI_CATALOG), RT_RCDATA);

            if (found == nullptr)
            {
                return {};
            }

            auto const size = ::SizeofResource(instance, found);
            auto const loaded = ::LoadResource(instance, found);
            auto const data = loaded == nullptr ? nullptr : static_cast<char const*>(::LockResource(loaded));

            if (data == nullptr || size == 0)
            {
                return {};
            }

            return Utf8ToWide(std::string_view{ data, size });
        }

        // the catalog's titles, from this app's resources when it has them
        std::wstring TryGetString(_In_ std::wstring_view key) noexcept
        {
            try
            {
                auto const text = resources::GetString(key);

                // the loader gives back the key itself when it has nothing
                if (text.empty() || std::wstring_view{ text } == key)
                {
                    return {};
                }

                return std::wstring{ text };
            }
            catch (...)
            {
            }

            return {};
        }

        // Loaded the first time a MIDI-CI message arrives, then only read, so any thread can use it.
        ci::MidiCapabilityInquiryCatalog const& Catalog() noexcept
        {
            static ci::MidiCapabilityInquiryCatalog const catalog = []() noexcept
                {
                    ci::MidiCapabilityInquiryCatalog loaded{};

                    try
                    {
                        loaded.SetResourceLookup([](std::wstring_view key) { return TryGetString(key); });

                        if (!loaded.Load(LoadCatalogText(), L"MidiCiCatalog.json", true))
                        {
                            MIDI_MONITOR_LOG_INFO(L"The built-in MIDI-CI catalog could not be read.");
                        }
                    }
                    MIDI_MONITOR_CATCH_AND_LOG(L"Unable to load the MIDI-CI catalog.")

                    return loaded;
                }();

            return catalog;
        }

        bool IsCapabilityInquiry(_In_ std::span<uint8_t const> payload) noexcept
        {
            return payload.size() >= ci::CommonHeaderByteCount &&
                payload[0] == ci::UniversalNonRealTime &&
                payload[2] == ci::SubId1CapabilityInquiry;
        }

        std::wstring OneLine(_In_ std::wstring const& text)
        {
            std::wstring line{};
            line.reserve(std::min(text.size(), MaximumValueCharacters + 1));

            for (auto const c : text)
            {
                if (line.size() >= MaximumValueCharacters)
                {
                    line.push_back(Ellipsis);
                    break;
                }

                line.push_back((c == L'\r' || c == L'\n' || c == L'\t') ? L' ' : c);
            }

            return line;
        }

        std::wstring FieldsText(
            _In_ ci::MidiCapabilityInquiryCatalog const& catalog,
            _In_ ci::DecodedMessage const& decoded)
        {
            std::wstring text{};
            size_t lines{ 0 };

            for (auto const& field : decoded.Fields)
            {
                if (field.Definition == nullptr || !field.Present)
                {
                    continue;
                }

                if (lines >= MaximumFieldLines)
                {
                    text += L'\n';
                    text.push_back(Ellipsis);
                    break;
                }

                auto const name = catalog.Title(field.Definition->Title, field.Definition->TitleResource);
                auto const value = ci::DescribeFieldValue(catalog, decoded, field);
                auto const& meaning = value.Meaning.empty() ? value.RangeMeaning : value.Meaning;

                if (!text.empty())
                {
                    text += L'\n';
                }

                text += meaning.empty()
                    ? std::wstring{ resources::FormatString(L"CiFieldLineFormat", name, OneLine(value.Value)) }
                    : std::wstring{ resources::FormatString(L"CiFieldLineMeaningFormat", name, OneLine(value.Value), OneLine(meaning)) };

                lines++;
            }

            return text;
        }
    }

    _Use_decl_annotations_
    std::shared_ptr<CapabilityInquiryDescription const> DescribeCapabilityInquiry(std::span<uint8_t const> payload) noexcept
    {
        try
        {
            if (!IsCapabilityInquiry(payload))
            {
                return nullptr;
            }

            auto const& catalog = Catalog();
            auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

            auto description = std::make_shared<CapabilityInquiryDescription>();

            description->Title = decoded.Definition == nullptr
                ? std::wstring{ resources::FormatString(L"CiUnknownMessageFormat", std::format(L"0x{:02X}", decoded.SubId2)) }
                : catalog.Title(decoded.Definition->Title, decoded.Definition->TitleResource);

            description->SourceMuid = decoded.SourceMuid;
            description->DestinationMuid = decoded.DestinationMuid;
            description->Version = decoded.Version;
            description->FieldsText = FieldsText(catalog, decoded);

            return description;
        }
        catch (...)
        {
        }

        return nullptr;
    }

    _Use_decl_annotations_
    std::wstring CapabilityInquiryMuidText(uint32_t muid) noexcept
    {
        try
        {
            auto const text = ci::MuidText(muid);

            if (muid == ci::BroadcastMuid)
            {
                return std::wstring{ resources::FormatString(L"CiBroadcastMuidFormat", text) };
            }

            return text;
        }
        catch (...)
        {
        }

        return {};
    }

    _Use_decl_annotations_
    std::shared_ptr<CapabilityInquiryDescription const> CapabilityInquiryTracker::Add(
        uint16_t sourceSlot,
        std::span<uint32_t const> words,
        uint64_t timestamp) noexcept
    {
        try
        {
            if (words.empty())
            {
                return nullptr;
            }

            auto assembler = m_assemblers.find(sourceSlot);

            if (assembler == m_assemblers.end())
            {
                // nothing to join until a SysEx packet arrives from this source
                if ((words[0] >> 28) != 0x3)
                {
                    return nullptr;
                }

                assembler = m_assemblers.try_emplace(sourceSlot, MaximumMessageBytes).first;
            }

            m_finished.clear();
            assembler->second.Add(words, timestamp, m_finished);

            std::shared_ptr<CapabilityInquiryDescription const> result{};

            for (auto const& message : m_finished)
            {
                // only a message that ended with this packet belongs on this row
                if (message.Complete &&
                    message.Problems.empty() &&
                    !message.Packets.empty() &&
                    message.Packets.back().Word0 == words[0] &&
                    IsCapabilityInquiry(message.Payload))
                {
                    result = DescribeCapabilityInquiry(message.Payload);
                }
            }

            m_finished.clear();
            return result;
        }
        catch (...)
        {
        }

        return nullptr;
    }

    void CapabilityInquiryTracker::Reset() noexcept
    {
        m_assemblers.clear();
        m_finished.clear();
    }
}
