// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PageSettingsJournal.h"

#include <cstdint>
#include <exception>
#include <limits>
#include <stdexcept>
#include <utility>

namespace midisequencer
{
    namespace
    {
        constexpr size_t SyncFields{ 8 };
        constexpr size_t PortFields{ 5 };

        // Undoes m_applying however the change ends.
        class ApplyingScope
        {
        public:
            explicit ApplyingScope(_Inout_ bool& applying) noexcept : m_applying(applying) { m_applying = true; }
            ~ApplyingScope() noexcept { m_applying = false; }
            ApplyingScope(ApplyingScope const&) = delete;
            ApplyingScope& operator=(ApplyingScope const&) = delete;

        private:
            bool& m_applying;
        };

        // Digits only, no sign and no spaces, the way std::to_wstring writes them.
        std::optional<uint64_t> Unsigned(_In_ std::wstring_view text, _In_ uint64_t most) noexcept
        {
            if (text.empty() || text.size() > 19)
            {
                return std::nullopt;
            }

            uint64_t number{ 0 };

            for (auto const character : text)
            {
                if (character < L'0' || character > L'9')
                {
                    return std::nullopt;
                }

                number = number * 10u + static_cast<uint64_t>(character - L'0');
            }

            return number <= most ? std::optional{ number } : std::nullopt;
        }

        std::optional<int32_t> Signed(_In_ std::wstring_view text) noexcept
        {
            auto const negative = !text.empty() && text.front() == L'-';
            auto const magnitude = Unsigned(negative ? text.substr(1) : text,
                negative ? static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) + 1u : static_cast<uint64_t>(std::numeric_limits<int32_t>::max()));

            if (!magnitude)
            {
                return std::nullopt;
            }

            return negative ? static_cast<int32_t>(-static_cast<int64_t>(*magnitude)) : static_cast<int32_t>(*magnitude);
        }

        std::optional<uint8_t> Group(_In_ std::wstring_view text) noexcept
        {
            auto const group = Unsigned(text, 15);
            return group ? std::optional{ static_cast<uint8_t>(*group) } : std::nullopt;
        }

        std::wstring Number(_In_ int64_t value)
        {
            return std::to_wstring(value);
        }
    }

    _Use_decl_annotations_
    PageSettingsJournal::PageSettingsJournal(EditJournal& journal, SettingsJournalTarget* next) :
        m_journal(journal), m_next(next)
    {
    }

    _Use_decl_annotations_
    void PageSettingsJournal::Add(std::wstring_view key, PageSettingAccess access)
    {
        if (key.empty() || access.Name.empty() || !access.Read || !access.Write || !access.Refresh)
        {
            throw std::invalid_argument("A page setting needs a key, a name, and read, write and refresh callbacks.");
        }

        if (Find(key) != nullptr)
        {
            throw std::invalid_argument("A page setting can be added only once.");
        }

        m_settings.push_back(Setting{ std::wstring{ key }, std::move(access) });
    }

    _Use_decl_annotations_
    PageSettingsJournal::Setting const* PageSettingsJournal::Find(std::wstring_view key) const noexcept
    {
        for (auto const& setting : m_settings)
        {
            if (setting.Key == key)
            {
                return &setting;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    CommandResult PageSettingsJournal::Change(std::wstring_view key, std::wstring_view value)
    {
        auto const setting = Find(key);

        if (setting == nullptr)
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"Unknown page setting.");
        }

        if (m_applying)
        {
            return CommandFailed(UnexpectedFailureMessageKey, L"A page setting change is already being applied.");
        }

        ApplyingScope applying{ m_applying };

        auto const before = setting->Access.Read();

        if (before == value)
        {
            return CommandDone();
        }

        switch (Apply(*setting, before, value, true))
        {
        case SettingApplyResult::Done: return CommandDone(setting->Access.Name);
        case SettingApplyResult::Changed: return CommandStale(StaleReason::SettingChanged);
        default: return CommandFailed(UnexpectedFailureMessageKey, L"The page setting could not be applied.");
        }
    }

    _Use_decl_annotations_
    SettingApplyResult PageSettingsJournal::ApplyIfUnchanged(
        std::wstring_view key, std::wstring_view expected, std::wstring_view value)
    {
        auto const setting = Find(key);

        if (setting == nullptr)
        {
            return m_next != nullptr ? m_next->ApplyIfUnchanged(key, expected, value) : SettingApplyResult::Gone;
        }

        if (m_applying)
        {
            return SettingApplyResult::Failed;
        }

        ApplyingScope applying{ m_applying };

        std::wstring const before{ expected };

        if (setting->Access.Read() != before)
        {
            return SettingApplyResult::Changed;
        }

        if (before == value)
        {
            return SettingApplyResult::Done;
        }

        return Apply(*setting, before, value, false);
    }

    _Use_decl_annotations_
    SettingApplyResult PageSettingsJournal::Apply(
        Setting const& setting, std::wstring const& expected, std::wstring_view value, bool record)
    {
        auto const& access = setting.Access;

        try
        {
            if (!access.Write(value))
            {
                return SettingApplyResult::Failed;
            }

            // What's kept may be tidied, such as a list held to what the PC keeps, so what's
            // recorded is what's read back.
            auto const kept = access.Read();
            access.Refresh();

            if (record)
            {
                if (kept != expected)
                {
                    m_journal.RecordSetting({ setting.Key, access.Name, expected, kept });
                }

                return SettingApplyResult::Done;
            }

            if (kept != value)
            {
                return kept == expected ? SettingApplyResult::Failed : SettingApplyResult::Changed;
            }

            return SettingApplyResult::Done;
        }
        catch (...)
        {
            // Takes back this change only. Nothing else can change a page's choice while it's
            // applied, because a nested change is refused.
            try
            {
                if (access.Read() != expected)
                {
                    if (!access.Write(expected) || access.Read() != expected)
                    {
                        throw std::runtime_error("The previous page setting could not be restored.");
                    }

                    access.Refresh();
                }
            }
            catch (...)
            {
                std::throw_with_nested(std::runtime_error("Unable to restore a page setting after a failed change."));
            }

            throw;
        }
    }

    _Use_decl_annotations_
    std::wstring EncodePageSettingFields(std::vector<std::wstring> const& fields)
    {
        std::wstring value{};

        for (auto const& field : fields)
        {
            value += std::to_wstring(field.size());
            value += L':';
            value += field;
        }

        return value;
    }

    _Use_decl_annotations_
    std::optional<std::vector<std::wstring>> DecodePageSettingFields(std::wstring_view value)
    {
        std::vector<std::wstring> fields{};

        while (!value.empty())
        {
            auto const colon = value.find(L':');

            if (colon == std::wstring_view::npos)
            {
                return std::nullopt;
            }

            auto const rest = value.substr(colon + 1);
            auto const length = Unsigned(value.substr(0, colon), rest.size());

            if (!length)
            {
                return std::nullopt;
            }

            auto const size = static_cast<size_t>(*length);
            fields.emplace_back(rest.substr(0, size));
            value = rest.substr(size);
        }

        return fields;
    }

    _Use_decl_annotations_
    std::wstring EncodePageSettingFlag(bool value)
    {
        return value ? L"1" : L"0";
    }

    _Use_decl_annotations_
    std::optional<bool> DecodePageSettingFlag(std::wstring_view value) noexcept
    {
        if (value == L"1")
        {
            return true;
        }

        if (value == L"0")
        {
            return false;
        }

        return std::nullopt;
    }

    // The fifth field, whether playback keeps going when the clock stops, came later: four fields
    // read as Stop.
    _Use_decl_annotations_
    std::wstring EncodeFollowClockSetting(FollowClockSetting const& setting)
    {
        return EncodePageSettingFields({ EncodePageSettingFlag(setting.Enabled), setting.EndpointId, setting.EndpointName, Number(setting.Group),
            EncodePageSettingFlag(setting.KeepPlayingWhenLost) });
    }

    _Use_decl_annotations_
    std::optional<FollowClockSetting> DecodeFollowClockSetting(std::wstring_view value)
    {
        auto const fields = DecodePageSettingFields(value);

        if (!fields || (fields->size() != 4 && fields->size() != 5))
        {
            return std::nullopt;
        }

        auto const enabled = DecodePageSettingFlag((*fields)[0]);
        auto const group = Group((*fields)[3]);
        auto const keepPlaying = fields->size() == 5 ? DecodePageSettingFlag((*fields)[4]) : std::optional<bool>{ false };

        if (!enabled || !group || !keepPlaying)
        {
            return std::nullopt;
        }

        FollowClockSetting setting{};
        setting.Enabled = *enabled;
        setting.EndpointId = (*fields)[1];
        setting.EndpointName = (*fields)[2];
        setting.Group = *group;
        setting.KeepPlayingWhenLost = *keepPlaying;
        return setting;
    }

    _Use_decl_annotations_
    std::wstring EncodeTimeCodeSetting(TimeCodeSetting const& setting)
    {
        return EncodePageSettingFields({ EncodePageSettingFlag(setting.Enabled), setting.EndpointId, setting.EndpointName,
            Number(setting.Group), Number(setting.Rate), setting.Start });
    }

    _Use_decl_annotations_
    std::optional<TimeCodeSetting> DecodeTimeCodeSetting(std::wstring_view value)
    {
        auto const fields = DecodePageSettingFields(value);

        if (!fields || fields->size() != 6)
        {
            return std::nullopt;
        }

        auto const enabled = DecodePageSettingFlag((*fields)[0]);
        auto const group = Group((*fields)[3]);
        auto const rate = Unsigned((*fields)[4], 3);

        if (!enabled || !group || !rate)
        {
            return std::nullopt;
        }

        TimeCodeSetting setting{};
        setting.Enabled = *enabled;
        setting.EndpointId = (*fields)[1];
        setting.EndpointName = (*fields)[2];
        setting.Group = *group;
        setting.Rate = static_cast<int32_t>(*rate);
        setting.Start = (*fields)[5];
        return setting;
    }

    _Use_decl_annotations_
    std::wstring EncodeStudioDevicesSetting(StudioDevicesSetting const& setting)
    {
        std::vector<std::wstring> fields{};
        fields.reserve(2 + setting.Sync.size() * SyncFields + setting.Ports.size() * PortFields);

        fields.push_back(Number(static_cast<int64_t>(setting.Sync.size())));

        for (auto const& sync : setting.Sync)
        {
            fields.push_back(sync.Endpoint.Name);
            fields.push_back(sync.Endpoint.Id);
            fields.push_back(Number(sync.Group));
            fields.push_back(EncodePageSettingFlag(sync.Sync.Clock));
            fields.push_back(EncodePageSettingFlag(sync.Sync.StartStop));
            fields.push_back(EncodePageSettingFlag(sync.Sync.SongPosition));
            fields.push_back(EncodePageSettingFlag(sync.Sync.Tempo));
            fields.push_back(Number(sync.Sync.OffsetMilliseconds));
        }

        fields.push_back(Number(static_cast<int64_t>(setting.Ports.size())));

        for (auto const& port : setting.Ports)
        {
            fields.push_back(port.Endpoint.Name);
            fields.push_back(port.Endpoint.Id);
            fields.push_back(Number(port.Group));
            fields.push_back(EncodePageSettingFlag(port.PlayTo));
            fields.push_back(EncodePageSettingFlag(port.RecordFrom));
        }

        return EncodePageSettingFields(fields);
    }

    _Use_decl_annotations_
    std::optional<StudioDevicesSetting> DecodeStudioDevicesSetting(std::wstring_view value)
    {
        auto const fields = DecodePageSettingFields(value);

        if (!fields || fields->empty())
        {
            return std::nullopt;
        }

        auto const& list = *fields;
        size_t next{ 0 };
        StudioDevicesSetting setting{};

        // Each count is taken before the room left after it is worked out, so a count can never
        // admit a record that runs past the last field.
        auto const& syncCountField = list[next];
        ++next;
        auto const syncCount = Unsigned(syncCountField, (list.size() - next) / SyncFields);

        if (!syncCount)
        {
            return std::nullopt;
        }

        for (uint64_t index = 0; index < *syncCount; ++index)
        {
            auto const group = Group(list[next + 2]);
            auto const clock = DecodePageSettingFlag(list[next + 3]);
            auto const startStop = DecodePageSettingFlag(list[next + 4]);
            auto const songPosition = DecodePageSettingFlag(list[next + 5]);
            auto const tempo = DecodePageSettingFlag(list[next + 6]);
            auto const offset = Signed(list[next + 7]);

            if (!group || !clock || !startStop || !songPosition || !tempo || !offset)
            {
                return std::nullopt;
            }

            DeviceSyncSetting sync{};
            sync.Endpoint = EndpointRef{ list[next], list[next + 1] };
            sync.Group = *group;
            sync.Sync.Clock = *clock;
            sync.Sync.StartStop = *startStop;
            sync.Sync.SongPosition = *songPosition;
            sync.Sync.Tempo = *tempo;
            sync.Sync.OffsetMilliseconds = *offset;
            setting.Sync.push_back(std::move(sync));
            next += SyncFields;
        }

        if (next >= list.size())
        {
            return std::nullopt;
        }

        auto const& portCountField = list[next];
        ++next;
        auto const portCount = Unsigned(portCountField, (list.size() - next) / PortFields);

        if (!portCount || next + *portCount * PortFields != list.size())
        {
            return std::nullopt;
        }

        for (uint64_t index = 0; index < *portCount; ++index)
        {
            auto const group = Group(list[next + 2]);
            auto const playTo = DecodePageSettingFlag(list[next + 3]);
            auto const recordFrom = DecodePageSettingFlag(list[next + 4]);

            if (!group || !playTo || !recordFrom)
            {
                return std::nullopt;
            }

            PortSwitch port{};
            port.Endpoint = EndpointRef{ list[next], list[next + 1] };
            port.Group = *group;
            port.PlayTo = *playTo;
            port.RecordFrom = *recordFrom;
            setting.Ports.push_back(std::move(port));
            next += PortFields;
        }

        return setting;
    }
}
