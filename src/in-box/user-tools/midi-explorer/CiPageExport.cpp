// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"

#include <fstream>
#include "CiPage.h"
#include "CiPageParts.h"
#include "CiPatchbayExport.h"
#include "MidiAppFileIo.h"
#include "MidiCiPropertyBody.h"
#include "StringResources.h"
#include "ThemeBrushes.h"

namespace res = ::midiexplorer::resources;

namespace midiexplorer
{
    namespace
    {
        constexpr wchar_t SysExIdSource[] = L"https://midi.org/sysexidtable";

        // MIDI Patchbay's own folder for patches and the MIDI-CI files beside them
        constexpr wchar_t PatchbayFolderName[] = L"MIDI Patches";

        std::wstring TodayUtc()
        {
            SYSTEMTIME now{};
            ::GetSystemTime(&now);
            return std::format(L"{:04}-{:02}-{:02}", now.wYear, now.wMonth, now.wDay);
        }

        std::wstring NowUtc()
        {
            SYSTEMTIME now{};
            ::GetSystemTime(&now);
            return std::format(L"{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        }

        std::wstring SafeFileName(std::wstring name)
        {
            for (auto& c : name)
            {
                if (c < 0x20 || std::wstring_view{ L"<>:\"/\\|?*" }.find(c) != std::wstring_view::npos)
                {
                    c = L'_';
                }
            }

            while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
            {
                name.pop_back();
            }

            return name.empty() ? std::wstring{ L"device" } : name;
        }

        // The Win32 save dialog, synchronous on the UI thread like the rest of the tools'.
        std::filesystem::path AskWhereToSave(HWND owner, std::filesystem::path const& folder, std::wstring const& fileName, std::wstring const& filterName, std::wstring const& extension)
        {
            try
            {
                auto dialog = wil::CoCreateInstance<IFileSaveDialog>(CLSID_FileSaveDialog);

                auto const pattern = L"*" + extension;
                COMDLG_FILTERSPEC const filters[]{ { filterName.c_str(), pattern.c_str() } };

                THROW_IF_FAILED(dialog->SetFileTypes(1, filters));
                THROW_IF_FAILED(dialog->SetDefaultExtension(extension.c_str() + 1));
                THROW_IF_FAILED(dialog->SetFileName(fileName.c_str()));

                if (!folder.empty())
                {
                    std::error_code ec{};
                    std::filesystem::create_directories(folder, ec);

                    wil::com_ptr<IShellItem> folderItem{};

                    if (SUCCEEDED(::SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(folderItem.put()))))
                    {
                        dialog->SetFolder(folderItem.get());
                    }
                }

                if (FAILED(dialog->Show(owner)))
                {
                    return {};
                }

                wil::com_ptr<IShellItem> result{};
                THROW_IF_FAILED(dialog->GetResult(result.put()));

                wil::unique_cotaskmem_string path{};
                THROW_IF_FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, path.put()));

                return std::filesystem::path{ path.get() };
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the save dialog.")

            return {};
        }

        // The Win32 open dialog, for a saved conversation.
        std::filesystem::path AskWhichFile(HWND owner, std::wstring const& filterName, std::wstring const& extension)
        {
            try
            {
                auto dialog = wil::CoCreateInstance<IFileOpenDialog>(CLSID_FileOpenDialog);

                auto const pattern = L"*" + extension;
                COMDLG_FILTERSPEC const filters[]{ { filterName.c_str(), pattern.c_str() } };

                THROW_IF_FAILED(dialog->SetFileTypes(1, filters));

                if (FAILED(dialog->Show(owner)))
                {
                    return {};
                }

                wil::com_ptr<IShellItem> result{};
                THROW_IF_FAILED(dialog->GetResult(result.put()));

                wil::unique_cotaskmem_string path{};
                THROW_IF_FAILED(result->GetDisplayName(SIGDN_FILESYSPATH, path.put()));

                return std::filesystem::path{ path.get() };
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the open dialog.")

            return {};
        }

        // "2026-12-06T17:32:17.125Z" as a FILETIME, or 0 when it isn't one
        int64_t FileTimeFromUtcText(std::wstring const& text)
        {
            unsigned year{}, month{}, day{}, hour{}, minute{}, second{}, millisecond{};
            auto const read = ::swscanf_s(text.c_str(), L"%4u-%2u-%2uT%2u:%2u:%2u.%3u", &year, &month, &day, &hour, &minute, &second, &millisecond);

            if (read < 6)
            {
                return 0;
            }

            SYSTEMTIME time{};
            time.wYear = static_cast<WORD>(year);
            time.wMonth = static_cast<WORD>(month);
            time.wDay = static_cast<WORD>(day);
            time.wHour = static_cast<WORD>(hour);
            time.wMinute = static_cast<WORD>(minute);
            time.wSecond = static_cast<WORD>(second);
            time.wMilliseconds = static_cast<WORD>(read == 7 ? millisecond : 0);

            FILETIME fileTime{};

            if (!::SystemTimeToFileTime(&time, &fileTime))
            {
                return 0;
            }

            return (static_cast<int64_t>(fileTime.dwHighDateTime) << 32) | fileTime.dwLowDateTime;
        }

        std::wstring UtcTextFromFileTime(int64_t value)
        {
            FILETIME fileTime{ static_cast<DWORD>(value & 0xFFFFFFFF), static_cast<DWORD>(value >> 32) };
            SYSTEMTIME time{};

            if (value <= 0 || !::FileTimeToSystemTime(&fileTime, &time))
            {
                return {};
            }

            return std::format(L"{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
        }

        std::wstring StringOf(json::JsonObject const& item, wchar_t const* key)
        {
            if (item.HasKey(key) && item.Lookup(key).ValueType() == json::JsonValueType::String)
            {
                return std::wstring{ item.GetNamedString(key) };
            }

            return {};
        }

        std::optional<double> NumberOf(json::JsonObject const& item, wchar_t const* key)
        {
            if (item.HasKey(key) && item.Lookup(key).ValueType() == json::JsonValueType::Number)
            {
                return item.GetNamedNumber(key);
            }

            return std::nullopt;
        }

        // a saved conversation is bigger than a catalog: up to 5,000 rows, each with its fields
        constexpr size_t MaximumConversationFileBytes{ 64 * 1024 * 1024 };
        constexpr size_t MaximumConversationMessages{ 50000 };

        std::wstring ProblemText(ci::CatalogProblem const& problem)
        {
            wchar_t const* key{ L"CiCatalogProblemBadValue" };

            switch (problem.Kind)
            {
            case ci::CatalogProblemKind::NotJson: key = L"CiCatalogProblemNotJson"; break;
            case ci::CatalogProblemKind::WrongFormatVersion: key = L"CiCatalogProblemFormat"; break;
            case ci::CatalogProblemKind::UnknownKey: key = L"CiCatalogProblemUnknownKey"; break;
            case ci::CatalogProblemKind::MissingKey: key = L"CiCatalogProblemMissingKey"; break;
            case ci::CatalogProblemKind::UnknownType: key = L"CiCatalogProblemUnknownType"; break;
            case ci::CatalogProblemKind::UnknownValueSet: key = L"CiCatalogProblemUnknownValueSet"; break;
            case ci::CatalogProblemKind::UnknownFieldReference: key = L"CiCatalogProblemUnknownField"; break;
            case ci::CatalogProblemKind::DuplicateOfBuiltIn: key = L"CiCatalogProblemDuplicate"; break;
            case ci::CatalogProblemKind::ReadFailed: key = L"CiCatalogProblemReadFailed"; break;
            default: break;
            }

            auto const what = res::FormatString(key, problem.Detail);
            return problem.Line > 0
                ? std::wstring{ res::FormatString(L"CiCatalogProblemLineFormat", problem.Source, static_cast<int32_t>(problem.Line), what) }
                : std::wstring{ res::FormatString(L"CiCatalogProblemFormat2", problem.Source, what) };
        }
    }

    // ------------------------------------------------------------------------------------ copy

    void CiPage::CopySelected() noexcept
    {
        try
        {
            auto const row = m_conversation->Row(m_selectedRow);

            if (row == nullptr)
            {
                return;
            }

            std::wstring text{ RowTitle(*row) + L"\n" };

            for (auto const number : row->Messages)
            {
                if (auto const message = m_conversation->Message(number))
                {
                    std::vector<uint8_t> bytes{ 0xF0 };
                    bytes.insert(bytes.end(), message->Decoded.Payload.begin(), message->Decoded.Payload.end());
                    bytes.push_back(0xF7);
                    text += ci::HexBytes(bytes) + L"\n";
                }
            }

            text += ci::PrettyJson(m_conversation->HeaderText(*row));
            CopyText(text);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to copy the message.")
    }

    // --------------------------------------------------------------------------- save conversation

    std::wstring CiPage::ConversationJson() const
    {
        json::JsonObject root{};
        root.Insert(L"$comment", json::JsonValue::CreateStringValue(L"A MIDI-CI conversation saved by Windows MIDI Explorer. Field names come from the MIDI-CI catalog and don't change between releases."));
        root.Insert(L"conversationFormat", json::JsonValue::CreateNumberValue(1));
        root.Insert(L"savedAt", json::JsonValue::CreateStringValue(NowUtc()));
        root.Insert(L"catalogVersion", json::JsonValue::CreateStringValue(m_catalog.BuiltInVersion()));
        root.Insert(L"catalogDescribes", json::JsonValue::CreateStringValue(m_catalog.Describes()));
        root.Insert(L"endpoint", json::JsonValue::CreateStringValue(m_host.EndpointName ? m_host.EndpointName() : winrt::hstring{}));
        root.Insert(L"group", json::JsonValue::CreateNumberValue(static_cast<double>(GroupForSending()) + 1));
        root.Insert(L"thisAppMuid", json::JsonValue::CreateStringValue(ci::MuidText(ShownMuid())));
        if (auto const started = UtcTextFromFileTime(m_firstWallTime); !started.empty())
        {
            root.Insert(L"startedAt", json::JsonValue::CreateStringValue(started));
        }

        root.Insert(L"timestampFrequency", json::JsonValue::CreateNumberValue(static_cast<double>(midi2::MidiClock::TimestampFrequency())));

        json::JsonArray rows{};

        for (auto const& row : m_conversation->Rows())
        {
            json::JsonObject item{};
            item.Insert(L"row", json::JsonValue::CreateNumberValue(row.Number));
            item.Insert(L"title", json::JsonValue::CreateStringValue(RowTitle(row)));

            auto const kind = row.Kind == ci::RowKind::Request ? L"request" : row.Kind == ci::RowKind::Reply ? L"reply" : row.Kind == ci::RowKind::Report ? L"report" : L"unasked";
            auto const state = row.State == ci::RowState::Waiting ? L"waiting" : row.State == ci::RowState::Answered ? L"answered"
                : row.State == ci::RowState::NoReply ? L"noReply" : row.State == ci::RowState::Incomplete ? L"incomplete" : L"done";

            item.Insert(L"kind", json::JsonValue::CreateStringValue(kind));
            item.Insert(L"state", json::JsonValue::CreateStringValue(state));

            if (row.Answers != 0)
            {
                item.Insert(L"answers", json::JsonValue::CreateNumberValue(row.Answers));
                item.Insert(L"pairingGuessed", json::JsonValue::CreateBooleanValue(row.Guessed));
            }

            json::JsonArray messages{};

            for (auto const number : row.Messages)
            {
                if (auto const message = m_conversation->Message(number))
                {
                    json::JsonObject parsed{ nullptr };

                    if (json::JsonObject::TryParse(MessageJson(*message), parsed))
                    {
                        messages.Append(parsed);
                    }
                }
            }

            item.Insert(L"messages", messages);

            if (row.HasChunks)
            {
                json::JsonValue header{ nullptr };

                if (json::JsonValue::TryParse(m_conversation->HeaderText(row), header))
                {
                    item.Insert(L"header", header);
                }

                auto const body = ci::DecodePropertyBody(m_conversation->Header(row), m_conversation->JoinedBody(row));

                if (body.Json != nullptr)
                {
                    item.Insert(L"body", body.Json);
                }
                else if (!body.Text.empty())
                {
                    item.Insert(L"bodyText", json::JsonValue::CreateStringValue(body.Text));
                }
            }

            rows.Append(item);
        }

        root.Insert(L"rows", rows);
        return ci::PrettyJson(std::wstring{ root.Stringify() });
    }

    namespace
    {
        // "Documents\MIDI-CI Catalogs", with Documents in the customer's language: shorter than the
        // full path, and it keeps a user name out of screenshots and bug reports
        std::wstring ShownCatalogFolder()
        {
            std::wstring documents{};
            winrt::com_ptr<IShellItem> item{};

            if (SUCCEEDED(::SHGetKnownFolderItem(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(item.put()))))
            {
                wil::unique_cotaskmem_string name{};

                if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, name.put())))
                {
                    documents = name.get();
                }
            }

            auto const folder = std::wstring{ res::GetString(L"CiCatalogFolderName") };
            return documents.empty() ? ExtraCatalogFolder().wstring() : documents + L"\\" + folder;
        }
    }

    winrt::fire_and_forget CiPage::SaveConversationAsync()
    {
        try
        {
            if (m_conversation->Rows().empty() || !m_host.WindowHandle)
            {
                co_return;
            }

            auto const text = ConversationJson();
            auto const path = AskWhereToSave(m_host.WindowHandle(), {}, SafeFileName(std::wstring{ m_host.EndpointName ? m_host.EndpointName() : winrt::hstring{} }) + L" MIDI-CI.json",
                std::wstring{ res::GetString(L"CiConversationFileType") }, L".json");

            if (!path.empty() && !WriteUtf8File(path, text))
            {
                m_controls.CountText.Text(res::GetString(L"CiSaveFailed"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the conversation.")
    }

    _Use_decl_annotations_
    void CiPage::SaveSysEx(std::vector<uint8_t> const& bytes) noexcept
    {
        try
        {
            if (!m_host.WindowHandle)
            {
                return;
            }

            auto const path = AskWhereToSave(m_host.WindowHandle(), {}, SafeFileName(std::wstring{ m_host.EndpointName ? m_host.EndpointName() : winrt::hstring{} }) + L" MIDI-CI.syx",
                std::wstring{ res::GetString(L"CiSysExFileType") }, L".syx");

            if (path.empty())
            {
                return;
            }

            std::ofstream file{ path, std::ios::binary | std::ios::trunc };
            file.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            file.close();

            if (!file)
            {
                m_controls.CountText.Text(res::GetString(L"CiSaveFailed"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the SysEx.")
    }

    _Use_decl_annotations_
    void CiPage::SaveJson(std::wstring const& text, std::wstring const& name) noexcept
    {
        try
        {
            if (!m_host.WindowHandle)
            {
                return;
            }

            auto const path = AskWhereToSave(m_host.WindowHandle(), {}, SafeFileName(name) + L".json", std::wstring{ res::GetString(L"CiJsonFileType") }, L".json");

            if (!path.empty() && !WriteUtf8File(path, text))
            {
                m_controls.CountText.Text(res::GetString(L"CiSaveFailed"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save the JSON.")
    }

    // ------------------------------------------------------------------------ open conversation

    winrt::fire_and_forget CiPage::OpenConversationAsync()
    {
        try
        {
            if (!m_host.WindowHandle)
            {
                co_return;
            }

            auto const path = AskWhichFile(m_host.WindowHandle(), std::wstring{ res::GetString(L"CiConversationFileType") }, L".json");

            if (path.empty())
            {
                co_return;
            }

            std::wstring problem{};

            if (!LoadConversation(ReadUtf8File(path, MaximumConversationFileBytes), path.filename().wstring(), problem))
            {
                m_controls.CountText.Text(res::FormatString(L"CiOpenFailedFormat", problem));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the conversation.")
    }

    _Use_decl_annotations_
    bool CiPage::LoadConversation(std::wstring const& text, std::wstring const& name, std::wstring& problem) noexcept
    {
        problem.clear();

        try
        {
            json::JsonObject root{ nullptr };

            if (text.empty() || !json::JsonObject::TryParse(winrt::hstring{ text }, root) || NumberOf(root, L"conversationFormat").value_or(0) != 1
                || !root.HasKey(L"rows") || root.Lookup(L"rows").ValueType() != json::JsonValueType::Array)
            {
                problem = res::GetString(L"CiOpenNotConversation");
                return false;
            }

            // everything is read before anything on screen changes, so a bad file changes nothing
            auto const fileFrequency = NumberOf(root, L"timestampFrequency").value_or(0);
            auto const ourFrequency = static_cast<double>(midi2::MidiClock::TimestampFrequency());
            auto const scale = fileFrequency > 0 && ourFrequency > 0 ? ourFrequency / fileFrequency : 1.0;

            std::vector<HeldMessage> messages{};

            for (auto const& rowValue : root.GetNamedArray(L"rows"))
            {
                if (rowValue.ValueType() != json::JsonValueType::Object)
                {
                    continue;
                }

                auto const row = rowValue.GetObject();

                if (!row.HasKey(L"messages") || row.Lookup(L"messages").ValueType() != json::JsonValueType::Array)
                {
                    continue;
                }

                for (auto const& messageValue : row.GetNamedArray(L"messages"))
                {
                    if (messageValue.ValueType() != json::JsonValueType::Object || messages.size() >= MaximumConversationMessages)
                    {
                        continue;
                    }

                    auto const item = messageValue.GetObject();

                    HeldMessage message{};
                    message.Direction = StringOf(item, L"direction") == L"sent" ? ci::MessageDirection::Sent : ci::MessageDirection::Received;
                    message.Group = static_cast<uint8_t>(std::clamp(NumberOf(item, L"group").value_or(1), 1.0, 16.0) - 1);
                    message.Timestamp = static_cast<uint64_t>(std::max(0.0, NumberOf(item, L"timestamp").value_or(0) * scale));

                    // the packets as they were, read again so any problem with them shows again
                    if (item.HasKey(L"ump") && item.Lookup(L"ump").ValueType() == json::JsonValueType::Array)
                    {
                        midiapp::MidiSystemExclusive7Assembler assembler{};
                        std::vector<midiapp::AssembledSysEx7> finished{};

                        for (auto const& word : item.GetNamedArray(L"ump"))
                        {
                            uint32_t words[2]{};

                            if (word.ValueType() == json::JsonValueType::String
                                && ::swscanf_s(word.GetString().c_str(), L"%8x %8x", &words[0], &words[1]) == 2)
                            {
                                assembler.Add(std::span<uint32_t const>{ words, 2 }, message.Timestamp, finished);
                            }
                        }

                        assembler.Flush(finished);

                        if (finished.size() == 1)
                        {
                            message.SysEx = std::move(finished.front());
                        }
                    }

                    // or the bytes, when the packets aren't there
                    if (message.SysEx.Payload.empty())
                    {
                        std::vector<uint8_t> bytes{};

                        if (!ParseHex(StringOf(item, L"sysex"), bytes))
                        {
                            continue;
                        }

                        if (!bytes.empty() && bytes.front() == 0xF0)
                        {
                            bytes.erase(bytes.begin());
                        }

                        if (!bytes.empty() && bytes.back() == 0xF7)
                        {
                            bytes.pop_back();
                        }

                        message.SysEx.Group = message.Group;
                        message.SysEx.Payload = std::move(bytes);
                        message.SysEx.Complete = true;
                    }

                    if (message.SysEx.Payload.size() >= 4 && message.SysEx.Payload[0] == ci::UniversalNonRealTime && message.SysEx.Payload[2] == ci::SubId1CapabilityInquiry)
                    {
                        messages.push_back(std::move(message));
                    }
                }
            }

            if (messages.empty())
            {
                problem = res::GetString(L"CiOpenNoMessages");
                return false;
            }

            // rows are saved in the order they started; the messages go back in the order they came
            std::stable_sort(messages.begin(), messages.end(), [](auto const& a, auto const& b) { return a.Timestamp < b.Timestamp; });

            uint32_t fileMuid{ 0 };
            ::swscanf_s(StringOf(root, L"thisAppMuid").c_str(), L"0x%x", &fileMuid);

            auto const first = messages.front().Timestamp;
            auto const last = messages.back().Timestamp;
            auto const ticksPer100ns = std::max(static_cast<double>(TicksPerMillisecond()) / 10000.0, 1e-9);

            // the wall clock time of the first message: saved since startedAt was added, or worked
            // out from when the file was saved
            auto wallTime = FileTimeFromUtcText(StringOf(root, L"startedAt"));

            if (wallTime == 0)
            {
                if (auto const saved = FileTimeFromUtcText(StringOf(root, L"savedAt")); saved != 0)
                {
                    wallTime = saved - static_cast<int64_t>(static_cast<double>(last - first) / ticksPer100ns);
                }
            }

            // the form shows rows of the conversation it was opened over, so it closes first
            auto const openForm = CloseFormForReload();

            // put the live conversation away; opening a second file keeps the same live one. The
            // new one goes in at the same moment, since the timer and every handler expect one.
            auto fresh = std::make_unique<ci::MidiCapabilityInquiryConversation>(m_catalog);

            if (!m_viewingFile)
            {
                m_liveConversation = std::exchange(m_conversation, std::move(fresh));
                m_liveDevices = std::move(m_devices);
                m_liveSelectedDeviceMuid = m_selectedDeviceMuid;
                m_liveFirstTimestamp = m_firstTimestamp;
                m_liveFirstWallTime = m_firstWallTime;
                m_held.clear();
                m_heldOverflowed = false;
            }
            else
            {
                m_conversation = std::move(fresh);
            }

            m_viewingFile = true;
            m_fileMuid = fileMuid;
            m_devices.clear();
            m_selectedDeviceMuid = 0;
            RebuildConversationList();

            // a first timestamp of 0 would read as "not set yet", so it's moved by one tick
            m_firstTimestamp = std::max<uint64_t>(first, 1);
            m_firstWallTime = wallTime;

            m_addingFromFile = true;
            m_fileTruncated = false;

            for (auto const& message : messages)
            {
                AddMessage(message.Direction, message.Group, std::max<uint64_t>(message.Timestamp, 1), message.SysEx);
            }

            m_addingFromFile = false;

            // close every request the way the app did when it was saved
            auto const timeoutTicks = static_cast<uint64_t>(AppSettings::Current().CiReplyTimeoutMilliseconds()) * TicksPerMillisecond();
            std::vector<uint32_t> changed{};
            m_conversation->Expire(last + timeoutTicks + 1, timeoutTicks, changed);

            for (auto const number : changed)
            {
                RefreshRow(number);
            }

            RefreshDevices();
            UpdateAvailability();
            UpdateCount();
            ReopenFormAfterReload(openForm);

            if (m_controls.ViewingBar != nullptr)
            {
                m_controls.ViewingBar.Title(res::GetString(L"CiViewingTitle"));
                auto message = res::FormatString(L"CiViewingMessageFormat", name, StringOf(root, L"endpoint"));

                if (m_fileTruncated)
                {
                    message = message + L" " + res::GetString(L"CiViewingTruncated");
                }

                m_controls.ViewingBar.Message(message);
                m_controls.ViewingBar.IsOpen(true);
            }

            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the conversation.")

        m_addingFromFile = false;
        problem = res::GetString(L"CiOpenNotConversation");
        return false;
    }

    void CiPage::BackToLiveConversation() noexcept
    {
        try
        {
            if (!m_viewingFile)
            {
                return;
            }

            auto const openForm = CloseFormForReload();

            m_viewingFile = false;
            m_fileMuid = 0;
            m_conversation = m_liveConversation ? std::exchange(m_liveConversation, nullptr) : std::make_unique<ci::MidiCapabilityInquiryConversation>(m_catalog);
            m_devices = std::move(m_liveDevices);
            m_liveDevices.clear();
            m_selectedDeviceMuid = m_liveSelectedDeviceMuid;
            m_firstTimestamp = m_liveFirstTimestamp;
            m_firstWallTime = m_liveFirstWallTime;

            RebuildConversationList();

            // what arrived while the file was shown, in the order it came
            auto held = std::move(m_held);
            m_held.clear();

            for (auto const& message : held)
            {
                AddMessage(message.Direction, message.Group, message.Timestamp, message.SysEx);
            }

            if (m_controls.ViewingBar != nullptr)
            {
                m_controls.ViewingBar.IsOpen(false);
            }

            RefreshDevices();
            UpdateAvailability();
            UpdateCount();
            ReopenFormAfterReload(openForm);

            if (m_heldOverflowed)
            {
                m_controls.CountText.Text(res::GetString(L"CiHeldOverflowed"));
                m_heldOverflowed = false;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to go back to the live conversation.")
    }

    // ------------------------------------------------------------------------- save for Patchbay

    namespace
    {
        winrt::hstring PatchbayProblem(_In_ std::vector<ci::CiFileProblem> const& problems) noexcept
        {
            if (problems.empty()) return res::GetString(L"CiSaveFailed");

            auto const& problem = problems.front();
            auto const number = problem.Index + 1;
            switch (problem.Kind)
            {
            case ci::CiFileProblemKind::Empty:
                return res::GetString(L"CiPatchbayEmpty");
            case ci::CiFileProblemKind::UnknownKey:
                return res::FormatString(L"CiPatchbayUnknownKey", problem.Key);
            case ci::CiFileProblemKind::BadProfile:
                return problem.Index < 0
                    ? res::FormatString(L"CiPatchbayNotList", L"profiles")
                    : res::FormatString(L"CiPatchbayBadProfile", number);
            case ci::CiFileProblemKind::DuplicateProfile:
                return res::FormatString(L"CiPatchbayDuplicateProfile", number);
            case ci::CiFileProblemKind::BadDeviceInfo:
                return problem.Key.empty()
                    ? res::GetString(L"CiPatchbayDeviceInfoNotObject")
                    : res::FormatString(L"CiPatchbayBadDeviceInfo", problem.Key, ci::MaximumCiDeviceInfoLength);
            case ci::CiFileProblemKind::BadResource:
                if (problem.Index < 0) return res::FormatString(L"CiPatchbayNotList", L"resources");
                if (problem.Key == L"resource") return res::FormatString(L"CiPatchbayBadResourceName", number, ci::MaximumCiNameLength);
                if (problem.Key == L"resId") return res::FormatString(L"CiPatchbayBadResourceId", number, ci::MaximumCiNameLength);
                if (problem.Key == L"data") return res::FormatString(L"CiPatchbayNoData", number);
                if (problem.Key == L"offset" || problem.Key == L"totalCount") return res::FormatString(L"CiPatchbayBadPages", number);
                return res::FormatString(L"CiPatchbayBadResource", number);
            case ci::CiFileProblemKind::DuplicateResource:
                return res::FormatString(L"CiPatchbayDuplicateResource", number);
            case ci::CiFileProblemKind::TooMany:
                return problem.Section == ci::CiFileSection::Profiles
                    ? res::FormatString(L"CiPatchbayTooManyProfiles", ci::MaximumCiProfiles)
                    : res::FormatString(L"CiPatchbayTooManyResources", ci::MaximumCiResources);
            case ci::CiFileProblemKind::TooLarge:
                return problem.Section == ci::CiFileSection::Resources
                    ? res::FormatString(L"CiPatchbayDataTooBig", number, ci::MaximumCiResourceBytes / 1024)
                    : res::FormatString(L"CiPatchbayFileTooBig", ci::MaximumCiFileBytes / 1024);
            default:
                return res::GetString(L"CiPatchbayNotJson");
            }
        }
    }

    winrt::fire_and_forget CiPage::SaveForPatchbayAsync()
    {
        try
        {
            if (m_devices.empty() || m_controls.Root == nullptr)
            {
                co_return;
            }

            auto const muid = FindDevice(m_selectedDeviceMuid) != nullptr ? m_selectedDeviceMuid : m_devices.front().Muid;

            std::string bytes{};
            std::vector<ci::CiFileProblem> problems{};
            if (!BuildPatchbayFile(*m_conversation, m_catalog, muid, bytes, problems))
            {
                if (problems.empty() || problems.front().Kind != ci::CiFileProblemKind::Empty)
                {
                    m_controls.CountText.Text(PatchbayProblem(problems));
                    co_return;
                }
                // Start an empty editor, but don't enable Save until there's something to use.
                bytes = "{}";
            }

            controls::StackPanel panel{};
            panel.Spacing(10);
            panel.Width(700);

            panel.Children().Append(MakeLabel(res::FormatString(L"CiPatchbayIntroFormat", DeviceName(muid)), 13));

            controls::TextBox editor{};
            editor.AcceptsReturn(true);
            editor.TextWrapping(xaml::TextWrapping::NoWrap);
            editor.FontFamily(media::FontFamily{ L"Cascadia Mono, Consolas" });
            editor.FontSize(12);
            editor.Height(380);
            editor.IsSpellCheckEnabled(false);
            xaml::Automation::AutomationProperties::SetName(editor, res::GetString(L"CiPatchbayEditorName"));
            controls::ScrollViewer::SetHorizontalScrollBarVisibility(editor, controls::ScrollBarVisibility::Auto);
            controls::ScrollViewer::SetVerticalScrollBarVisibility(editor, controls::ScrollBarVisibility::Auto);
            editor.Text(winrt::hstring{ ci::PrettyJson(Utf8ToWide(bytes)) });
            panel.Children().Append(editor);

            auto status = MakeLabel(L"", 12, L"TextFillColorSecondaryBrush");
            panel.Children().Append(status);
            panel.Children().Append(MakeLabel(res::GetString(L"CiPatchbayHowToUse"), 12, L"TextFillColorSecondaryBrush"));

            controls::ContentDialog dialog{};
            dialog.XamlRoot(m_controls.Root.XamlRoot());

            // a ContentDialog stops at 548 pixels wide unless told otherwise, which cut the text off
            dialog.Resources().Insert(winrt::box_value(L"ContentDialogMaxWidth"), winrt::box_value(760.0));
            dialog.Title(winrt::box_value(res::GetString(L"CiPatchbayTitle")));
            dialog.Content(panel);
            dialog.PrimaryButtonText(res::GetString(L"CiPatchbaySave"));
            dialog.CloseButtonText(res::GetString(L"CommonCancel"));
            dialog.DefaultButton(controls::ContentDialogButton::Primary);

            // weak references: the editor holds this handler, so strong ones would keep the whole
            // dialog alive after it closes
            auto check = [weakEditor = winrt::make_weak(editor), weakStatus = winrt::make_weak(status), weakDialog = winrt::make_weak(dialog)]()
            {
                auto const editor = weakEditor.get();
                auto const status = weakStatus.get();
                auto const dialog = weakDialog.get();

                if (editor == nullptr || status == nullptr || dialog == nullptr)
                {
                    return;
                }

                std::string checkedBytes{};
                std::vector<ci::CiFileProblem> issues{};
                auto const valid = ci::ValidateCiDocument(editor.Text(), checkedBytes, issues);
                status.Text(valid ? res::GetString(L"CiPatchbayLooksGood") : PatchbayProblem(issues));
                status.Foreground(::midiapp::ThemeBrushes::Current().Get(valid ? L"SystemFillColorSuccessBrush" : L"SystemFillColorCriticalBrush"));
                dialog.IsPrimaryButtonEnabled(valid);
            };

            editor.TextChanged([check](auto&&, auto&&) { check(); });
            check();

            auto const alive = m_alive;
            auto const result = co_await dialog.ShowAsync();

            if (!*alive || result != controls::ContentDialogResult::Primary || !m_host.WindowHandle)
            {
                co_return;
            }

            // Recheck the final edit and write those exact UTF-8 bytes, including whitespace.
            if (!ci::ValidateCiDocument(editor.Text(), bytes, problems))
            {
                m_controls.CountText.Text(PatchbayProblem(problems));
                co_return;
            }

            std::filesystem::path folder{};
            wil::unique_cotaskmem_string documents{};

            if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, documents.put())))
            {
                folder = std::filesystem::path{ documents.get() } / PatchbayFolderName;
            }

            auto const path = AskWhereToSave(m_host.WindowHandle(), folder, SafeFileName(DeviceName(muid)) + L".midici",
                std::wstring{ res::GetString(L"CiPatchbayFileType") }, L".midici");

            if (!path.empty() && !midiapp::WriteFileBytes(path.c_str(), bytes).Succeeded())
            {
                m_controls.CountText.Text(res::GetString(L"CiSaveFailed"));
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to save for MIDI Patchbay.")
    }

    // ---------------------------------------------------------------------------------- settings

    void CiPage::LoadExtraCatalogs() noexcept
    {
        try
        {
            m_extraCatalogFiles.clear();
            auto const folder = ExtraCatalogFolder();
            std::error_code ec{};

            if (folder.empty() || !std::filesystem::is_directory(folder, ec))
            {
                return;
            }

            std::vector<std::filesystem::path> files{};

            for (auto const& entry : std::filesystem::directory_iterator(folder, ec))
            {
                auto const name = entry.path().filename().wstring();

                if (entry.is_regular_file(ec) && name.size() > 17 && _wcsicmp(name.c_str() + name.size() - 17, L".midicatalog.json") == 0)
                {
                    files.push_back(entry.path());
                }
            }

            std::sort(files.begin(), files.end());

            for (auto const& file : files)
            {
                m_catalog.Load(ReadUtf8File(file), file.filename().wstring(), false);
                m_extraCatalogFiles.push_back(file.filename().wstring());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to load the extra catalog files.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget CiPage::RefreshSysExIdsAsync(controls::TextBlock status)
    {
        try
        {
            status.Text(res::GetString(L"CiSysExIdsRefreshing"));

            auto const alive = m_alive;
            winrt::Windows::Web::Http::HttpClient client{};
            auto const html = co_await client.GetStringAsync(foundation::Uri{ SysExIdSource });

            if (!*alive)
            {
                co_return;
            }

            std::vector<midiapp::SysExIdEntry> entries{};

            if (!midiapp::ParseSysExIdTable(std::wstring_view{ html }, entries))
            {
                status.Text(res::GetString(L"CiSysExIdsPageChanged"));
                co_return;
            }

            auto const text = midiapp::SysExIdListToJson(entries, SysExIdSource, TodayUtc());
            midiapp::MidiSysExIdList refreshed{};

            if (!refreshed.Load(text) || !WriteUtf8File(RefreshedSysExIdPath(), text))
            {
                status.Text(res::GetString(L"CiSysExIdsSaveFailed"));
                co_return;
            }

            m_sysExIds = std::move(refreshed);
            status.Text(res::FormatString(L"CiSysExIdsSummaryFormat", m_sysExIds.Retrieved(), static_cast<int32_t>(m_sysExIds.Count())));
            RefreshDevices();
        }
        catch (winrt::hresult_error const& error)
        {
            status.Text(res::FormatString(L"CiSysExIdsDownloadFailedFormat", std::wstring{ error.message() }));
        }
        catch (...)
        {
            status.Text(res::GetString(L"CiSysExIdsSaveFailed"));
        }
    }

    xaml::UIElement CiPage::MakeSettingsPanel() noexcept
    {
        try
        {
            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Margin(xaml::ThicknessHelper::FromLengths(0, 12, 0, 0));

            // the same width as the Middle C section above it
            panel.MaxWidth(320);
            panel.HorizontalAlignment(xaml::HorizontalAlignment::Left);

            auto heading = MakeLabel(res::GetString(L"CiSettingsHeading"), 14);
            heading.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
            panel.Children().Append(heading);

            // how long to wait for an answer
            controls::NumberBox timeout{};
            timeout.Width(260);
            timeout.HorizontalAlignment(xaml::HorizontalAlignment::Left);
            timeout.Header(winrt::box_value(res::GetString(L"CiSettingsTimeout")));
            timeout.Minimum(1);
            timeout.Maximum(60);
            timeout.SpinButtonPlacementMode(controls::NumberBoxSpinButtonPlacementMode::Compact);
            timeout.Value(AppSettings::Current().CiReplyTimeoutMilliseconds() / 1000.0);
            timeout.ValueChanged([](controls::NumberBox const& box, auto&&)
            {
                if (!std::isnan(box.Value()))
                {
                    AppSettings::Current().CiReplyTimeoutMilliseconds(static_cast<uint32_t>(std::clamp(box.Value(), 1.0, 60.0) * 1000));
                }
            });
            panel.Children().Append(timeout);

            // a device that sends subscription updates expects an answer to each
            controls::ToggleSwitch answer{};
            answer.Header(winrt::box_value(res::GetString(L"CiSettingsAnswerSubscriptions")));
            answer.IsOn(AppSettings::Current().CiAnswerSubscriptions());
            answer.Toggled([answer](auto&&, auto&&) { AppSettings::Current().CiAnswerSubscriptions(answer.IsOn()); });
            panel.Children().Append(answer);
            panel.Children().Append(MakeLabel(res::GetString(L"CiSettingsAnswerSubscriptionsHint"), 12, L"TextFillColorSecondaryBrush"));

            // this app's MUID, and a way to take a new one
            auto muidText = MakeLabel(res::FormatString(L"CiSettingsMuidFormat", ci::MuidText(m_host.Muid ? m_host.Muid() : 0)), 12, L"TextFillColorSecondaryBrush");
            panel.Children().Append(muidText);

            auto renew = MakeSmallButton(res::GetString(L"CiSettingsNewMuid"), L"\uE8EE");
            controls::ToolTipService::SetToolTip(renew, winrt::box_value(res::GetString(L"CiSettingsNewMuidTip")));
            renew.IsEnabled(m_host.Muid && m_host.Muid() != 0 && !m_viewingFile);
            renew.Click([this, muidText](auto&&, auto&&)
            {
                RenewMuid();
                muidText.Text(res::FormatString(L"CiSettingsMuidFormat", ci::MuidText(m_host.Muid ? m_host.Muid() : 0)));
            });
            panel.Children().Append(renew);

            // what the app knows about MIDI-CI
            panel.Children().Append(MakeLabel(res::FormatString(L"CiSettingsCatalogFormat", m_catalog.BuiltInVersion(), m_catalog.Describes(),
                static_cast<int32_t>(m_catalog.Messages().size()), static_cast<int32_t>(m_catalog.Resources().size()), static_cast<int32_t>(m_catalog.Profiles().size())), 12, L"TextFillColorSecondaryBrush"));

            panel.Children().Append(MakeLabel(res::FormatString(L"CiSettingsExtraFilesFormat", ShownCatalogFolder(), static_cast<int32_t>(m_extraCatalogFiles.size())), 12, L"TextFillColorSecondaryBrush"));

            uint32_t shown{ 0 };

            for (auto const& problem : m_catalog.Problems())
            {
                if (++shown > 12)
                {
                    break;
                }

                panel.Children().Append(MakeLabel(winrt::hstring{ ProblemText(problem) }, 11, L"SystemFillColorCautionBrush"));
            }

            controls::StackPanel catalogButtons{};
            catalogButtons.Orientation(controls::Orientation::Horizontal);
            catalogButtons.Spacing(8);

            auto open = MakeSmallButton(res::GetString(L"CiSettingsOpenFolder"), L"\uE838");
            open.Click([](auto&&, auto&&)
            {
                auto const folder = ExtraCatalogFolder();
                std::error_code ec{};
                std::filesystem::create_directories(folder, ec);
                ::ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            });

            auto reload = MakeSmallButton(res::GetString(L"CiSettingsReload"), L"\uE72C");
            reload.Click([this](auto&&, auto&&)
            {
                // a saved conversation shown now points into the old catalog too
                if (m_viewingFile)
                {
                    m_held.clear();
                    BackToLiveConversation();
                }

                // the conversation and the open form hold pointers into the catalog, so they start again too
                auto const openForm = CloseFormForReload();
                ClearConversation();
                m_conversation.reset();
                m_catalog = ci::MidiCapabilityInquiryCatalog{};
                m_catalog.SetResourceLookup([](std::wstring_view key) { return TryGetString(key); });
                LoadCatalog();
                m_conversation = std::make_unique<ci::MidiCapabilityInquiryConversation>(m_catalog);
                RefreshRequests();
                UpdateCount();
                ReopenFormAfterReload(openForm);
            });

            catalogButtons.Children().Append(open);
            catalogButtons.Children().Append(reload);
            panel.Children().Append(catalogButtons);

            // manufacturer names, refreshed only when asked
            auto status = MakeLabel(res::FormatString(L"CiSysExIdsSummaryFormat", m_sysExIds.Retrieved(), static_cast<int32_t>(m_sysExIds.Count())), 12, L"TextFillColorSecondaryBrush");
            panel.Children().Append(status);

            auto refresh = MakeSmallButton(res::GetString(L"CiSysExIdsRefresh"), L"\uE896");
            refresh.Click([this, status](auto&&, auto&&) { RefreshSysExIdsAsync(status); });
            controls::ToolTipService::SetToolTip(refresh, winrt::box_value(res::GetString(L"CiSysExIdsRefreshTip")));
            panel.Children().Append(refresh);

            return panel;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the MIDI-CI settings.")

        return nullptr;
    }
}
