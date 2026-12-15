// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include <sal.h>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace midisequencer
{
    // Review, hash and load the same snapshot. A file can change while its dialog is open.
    class MidiScriptSource
    {
    public:
        static std::optional<MidiScriptSource> Read(_In_ std::string bytes);
        static bool ContainsHidden(_In_ std::wstring_view text) noexcept;
        static std::wstring WithVisibleMarkers(_In_ std::wstring_view text);
        std::string const& Bytes() const noexcept { return m_bytes; }
        std::string const& Hash() const noexcept { return m_hash; }
        std::wstring const& ReviewText() const noexcept { return m_reviewText; }
        bool HasHiddenCharacters() const noexcept { return m_hidden; }
    private:
        MidiScriptSource() = default;
        std::string m_bytes;
        std::string m_hash;
        std::wstring m_reviewText;
        bool m_hidden{};
    };

    // A user-local file, never a sequence or a pack manifest. Reading and writing are off the MIDI path.
    class MidiScriptApprovals
    {
    public:
        explicit MidiScriptApprovals(_In_ std::filesystem::path file) : m_file(std::move(file)) {}
        bool Allows(_In_ MidiScriptSource const& source) const;
        std::set<std::string> ApprovedHashes() const;
        void Approve(_In_ MidiScriptSource const& source) const;
        void ForgetAll() const;
    private:
        std::filesystem::path m_file;
    };
}
