// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// A .midici file, independent of the app that edits it or answers for it.

#include <sal.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace midiapp::ci
{
    inline constexpr size_t MaximumCiFileBytes = 1024 * 1024;
    inline constexpr size_t MaximumCiProfiles = 64;
    inline constexpr size_t MaximumCiProfileDetails = 16;
    inline constexpr size_t MaximumCiDetailBytes = 512;
    inline constexpr size_t MaximumCiDeviceInfoLength = 128;
    inline constexpr size_t MaximumCiResources = 64;
    inline constexpr size_t MaximumCiResourceBytes = 256 * 1024;
    inline constexpr size_t MaximumCiNameLength = 64;

    enum class CiProfileTarget : uint8_t
    {
        Channel,
        Group,
        FunctionBlock,
    };

    struct CiProfileDetail
    {
        uint8_t Target{ 0 };
        std::vector<uint8_t> Data{};
    };

    struct CiProfile
    {
        std::array<uint8_t, 5> Id{};
        std::optional<std::wstring> Name{};
        CiProfileTarget Target{ CiProfileTarget::FunctionBlock };

        // The first channel, counted from 0, and how many channels including that one.
        uint8_t Channel{ 0 };
        uint16_t ChannelCount{ 1 };
        bool Enabled{ true };
        std::vector<CiProfileDetail> Details{};

        bool SameIdAndAddress(_In_ CiProfile const& other) const noexcept
        {
            return Id == other.Id && Target == other.Target && Channel == other.Channel;
        }
    };

    struct CiDeviceInfo
    {
        // UTF-8. The device's numbers aren't part of the file.
        std::string Manufacturer{};
        std::string Family{};
        std::string Model{};
        std::string Version{};
    };

    struct CiResource
    {
        std::string Name{};
        std::string ResourceId{};

        // One JSON value, not a quoted copy of it. Accepts UTF-8 when editing. The reader
        // returns compact ASCII JSON with \u escapes, the bytes Property Exchange sends.
        std::string Json{};
    };

    struct CiDocument
    {
        std::vector<CiProfile> Profiles{};
        std::optional<CiDeviceInfo> DeviceInfo{};
        std::vector<CiResource> Resources{};

        bool HasProfiles() const noexcept { return !Profiles.empty(); }
        bool HasProperties() const noexcept { return DeviceInfo.has_value() || !Resources.empty(); }
    };

    enum class CiFileProblemKind : int32_t
    {
        NotJson,
        UnknownKey,
        BadProfile,
        DuplicateProfile,
        BadDeviceInfo,
        BadResource,
        DuplicateResource,
        TooMany,
        TooLarge,
        Empty,
    };

    enum class CiFileSection : int32_t
    {
        File,
        Profiles,
        DeviceInfo,
        Resources,
    };

    struct CiFileProblem
    {
        CiFileProblemKind Kind{ CiFileProblemKind::NotJson };
        int32_t Index{ -1 }; // Counted from 0, or -1 for the section as a whole.
        std::wstring Key{};
        CiFileSection Section{ CiFileSection::File };
    };

    // Optional read output, in Resources order: each array's elements as separate ASCII
    // JSON values. A responder can keep these for paging. They aren't part of an edit.
    using CiResourceItems = std::vector<std::optional<std::vector<std::string>>>;

    // Read what can be used, reporting each mistake. No document for a file that's too
    // large, isn't UTF-8 or isn't a JSON object. A leading UTF-8 byte order mark is allowed.
    std::optional<CiDocument> ReadCiDocument(
        _In_ std::string_view bytes,
        _Out_ std::vector<CiFileProblem>& problems,
        _Out_opt_ CiResourceItems* items = nullptr) noexcept;

    // For a text editor: check the exact text, including whitespace, and return the UTF-8
    // bytes to save only when the reader would use everything and there's something to use.
    bool ValidateCiDocument(
        _In_ std::wstring_view text,
        _Out_ std::string& bytes,
        _Out_ std::vector<CiFileProblem>& problems) noexcept;

    // For a document editor: the same checks, applied to the serialized document. On failure
    // bytes is empty. Don't write a partially read document without addressing its problems.
    bool WriteCiDocument(
        _In_ CiDocument const& document,
        _Out_ std::string& bytes,
        _Out_ std::vector<CiFileProblem>& problems) noexcept;
}
