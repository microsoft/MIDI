// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The send page: what's in the chosen file, and the status in the middle of the window.

#include "pch.h"
#include "ThemeBrushes.h"
#include "MainWindow.xaml.h"

#include "MidiAppBackgroundWork.h"
#include "MidiAppUtf8.h"
#include "StringResources.h"
#include "resource.h"

namespace native = ::midisysextool;
namespace res = ::midisysextool::resources;

namespace winrt::midisysextool::implementation
{
    namespace
    {
        std::wstring Grouped(_In_ uint64_t value)
        {
            winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter{};
            formatter.FractionDigits(0);
            formatter.IsGrouped(true);

            return std::wstring{ formatter.FormatUInt(value) };
        }

        std::wstring Hex(_In_ std::span<uint8_t const> bytes)
        {
            std::wstring text{};

            for (auto const value : bytes)
            {
                if (!text.empty())
                {
                    text += L' ';
                }

                text += std::format(L"{:02X}", value);
            }

            return text;
        }

        winrt::hstring ByteCount(_In_ uint64_t count)
        {
            return count == 1
                ? res::GetString(L"FactBytesOne")
                : res::FormatString(L"FactBytesFormat", Grouped(count));
        }

        // Sub-ID #1 values the MIDI Association has assigned. Only these have names in the resources.
        bool IsNamedUniversalSubId(_In_ native::SysExIdKind kind, _In_ uint8_t subId1) noexcept
        {
            if (kind == native::SysExIdKind::UniversalNonRealTime)
            {
                return (subId1 >= 0x01 && subId1 <= 0x0D) || subId1 >= 0x7B;
            }

            return subId1 >= 0x01 && subId1 <= 0x0C;
        }

        std::wstring LoadBuiltInResourceText(_In_ uint16_t resourceId) noexcept
        {
            try
            {
                auto const instance = ::GetModuleHandleW(nullptr);
                auto const found = ::FindResourceW(instance, MAKEINTRESOURCEW(resourceId), RT_RCDATA);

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

                return midiapp::Utf8ToWide(midiapp::WithoutUtf8ByteOrderMark(std::string_view{ data, size }));
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to read the built-in SysEx ID list.")

            return {};
        }
    }

    // ------------------------------------------------------------------------------------
    // What's in the file
    // ------------------------------------------------------------------------------------

    void MainWindow::EnsureSysExIdsLoaded() noexcept
    {
        if (m_sysExIdsLoaded)
        {
            return;
        }

        m_sysExIdsLoaded = true;

        if (!m_sysExIds.Load(LoadBuiltInResourceText(IDR_MIDI_SYSEX_IDS)))
        {
            MIDIAPP_LOG_INFO(L"The built-in SysEx ID list could not be read.");
        }
    }

    winrt::fire_and_forget MainWindow::CheckSendFileAsync()
    {
        auto lifetime = get_strong();

        try
        {
            auto const generation = ++m_fileCheckGeneration;
            auto const path = m_sendFilePath;

            m_sendFileFacts.reset();
            m_fileReadFailed = false;
            m_checkingFile = !path.empty();
            m_sendResult = SendResult::None;
            m_sendResultDetail = {};
            m_sendBegan = false;

            ShowFileFacts();
            UpdateCommandStates();
            UpdateSendStatus();

            if (path.empty())
            {
                co_return;
            }

            auto facts = std::make_shared<::midisysextool::SysExFileFacts>();
            auto failed = std::make_shared<bool>(true);

            // a firmware file can run to many megabytes, so it's read away from the UI thread
            co_await midiapp::RunOnBackgroundAsync([path, facts, failed]()
                {
                    wil::unique_hfile file{ ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr) };

                    if (!file)
                    {
                        return;
                    }

                    ::midisysextool::SysExFileScanner scanner{};
                    std::vector<uint8_t> chunk(64 * 1024);

                    for (;;)
                    {
                        DWORD read{ 0 };

                        if (!::ReadFile(file.get(), chunk.data(), static_cast<DWORD>(chunk.size()), &read, nullptr))
                        {
                            return;
                        }

                        if (read == 0)
                        {
                            break;
                        }

                        scanner.Append(std::span<uint8_t const>{ chunk.data(), read });
                    }

                    *facts = scanner.Finish();
                    *failed = false;
                });

            // a newer file was chosen, or the window closed, while this one was being read
            if (m_closed || generation != m_fileCheckGeneration)
            {
                co_return;
            }

            m_checkingFile = false;
            m_fileReadFailed = *failed;

            if (!*failed)
            {
                m_sendFileFacts = std::move(*facts);
            }

            ShowFileFacts();
            UpdateCommandStates();
            UpdateSendStatus();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();

            m_checkingFile = false;
            m_fileReadFailed = true;

            ShowFileFacts();
            UpdateCommandStates();
            UpdateSendStatus();
        }
    }

    bool MainWindow::IsSendFileReady() const noexcept
    {
        return !m_sendFilePath.empty() && !m_checkingFile && m_sendFileFacts.has_value() && m_sendFileFacts->IsSendable();
    }

    void MainWindow::ShowFileFacts() noexcept
    {
        try
        {
            if (!m_sendFileFacts.has_value())
            {
                FileFactsPanel().Visibility(m_fileReadFailed ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                FileFactsGrid().Visibility(xaml::Visibility::Collapsed);

                FileProblemInfoBar().Title(res::GetString(L"FileProblemTitle"));
                FileProblemInfoBar().Message(res::GetString(L"FileReadFailed"));
                FileProblemInfoBar().IsOpen(m_fileReadFailed);
                return;
            }

            EnsureSysExIdsLoaded();

            auto const& facts = *m_sendFileFacts;

            FileFactsPanel().Visibility(xaml::Visibility::Visible);
            FileFactsGrid().Visibility(xaml::Visibility::Visible);

            // who the data is for
            auto const idHex = Hex(facts.Id);
            auto const mixed = facts.DistinctIds > 1;

            winrt::hstring idText{};

            if (mixed)
            {
                idText = res::FormatString(L"FactIdMultipleFormat", Grouped(facts.DistinctIds));
            }
            else
            {
                switch (facts.IdKind)
                {
                case native::SysExIdKind::Manufacturer:
                {
                    auto const name = m_sysExIds.NameFor(facts.Id);

                    idText = name.empty()
                        ? res::FormatString(L"FactIdUnlistedFormat", idHex)
                        : res::FormatString(L"FactIdManufacturerFormat", name, idHex);
                    break;
                }
                case native::SysExIdKind::UniversalNonRealTime:
                    idText = res::FormatString(L"FactIdUniversalNonRealTimeFormat", idHex);
                    break;
                case native::SysExIdKind::UniversalRealTime:
                    idText = res::FormatString(L"FactIdUniversalRealTimeFormat", idHex);
                    break;
                case native::SysExIdKind::NonCommercial:
                    idText = res::FormatString(L"FactIdNonCommercialFormat", idHex);
                    break;
                default:
                    idText = res::GetString(L"FactNone");
                    break;
                }
            }

            FactIdValue().Text(idText);

            auto const universal = !mixed &&
                (facts.IdKind == native::SysExIdKind::UniversalNonRealTime || facts.IdKind == native::SysExIdKind::UniversalRealTime);
            auto const manufacturer = !mixed && facts.IdKind == native::SysExIdKind::Manufacturer;

            FactHeaderPanel().Visibility((universal || manufacturer) ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            FactTypePanel().Visibility(universal ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (universal)
            {
                FactHeaderLabel().Text(res::GetString(L"FactDeviceIdLabel"));
                xaml::Controls::ToolTipService::SetToolTip(FactHeaderPanel(), nullptr);

                winrt::hstring device{};

                if (facts.DeviceIdsDiffer)
                {
                    device = res::GetString(L"FactMultiple");
                }
                else if (!facts.HasDeviceId)
                {
                    device = res::GetString(L"FactNone");
                }
                else if (facts.DeviceId == 0x7F)
                {
                    device = res::FormatString(L"FactDeviceAllFormat", std::format(L"{:02X}", facts.DeviceId));
                }
                else
                {
                    device = winrt::hstring{ std::format(L"{:02X}", facts.DeviceId) };
                }

                FactHeaderValue().Text(device);

                winrt::hstring type{};

                if (facts.SubIdsDiffer)
                {
                    type = res::GetString(L"FactMultiple");
                }
                else if (!facts.HasSubId1)
                {
                    type = res::GetString(L"FactNone");
                }
                else
                {
                    // 7B to 7F are handshakes, where the next byte is a packet number, not a sub-ID
                    auto const handshake = facts.IdKind == native::SysExIdKind::UniversalNonRealTime && facts.SubId1 >= 0x7B;

                    auto ids = std::format(L"{:02X}", facts.SubId1);

                    if (facts.HasSubId2 && !handshake)
                    {
                        ids += std::format(L" {:02X}", facts.SubId2);
                    }

                    if (IsNamedUniversalSubId(facts.IdKind, facts.SubId1))
                    {
                        auto const key = std::format(L"{}{:02X}",
                            facts.IdKind == native::SysExIdKind::UniversalNonRealTime ? L"UniversalNonRealTime" : L"UniversalRealTime",
                            facts.SubId1);

                        type = res::FormatString(L"FactTypeFormat", res::GetString(key), ids);
                    }
                    else
                    {
                        type = res::FormatString(L"FactTypeUnknownFormat", ids);
                    }
                }

                FactTypeValue().Text(type);
            }
            else if (manufacturer)
            {
                FactHeaderLabel().Text(res::GetString(L"FactHeaderBytesLabel"));
                xaml::Controls::ToolTipService::SetToolTip(FactHeaderPanel(), winrt::box_value(res::GetString(L"FactHeaderBytesHelp")));

                winrt::hstring header{};

                if (!facts.CommonHeader.empty())
                {
                    header = winrt::hstring{ Hex(facts.CommonHeader) };
                }
                else
                {
                    header = res::GetString(facts.Messages > 1 ? L"FactVaries" : L"FactNone");
                }

                FactHeaderValue().Text(header);
            }

            // how much of it there is
            FactMessagesValue().Text(winrt::hstring{ Grouped(facts.Messages) });
            FactDataBytesValue().Text(ByteCount(facts.DataBytes));
            FactFileSizeValue().Text(ByteCount(facts.FileBytes));
            FactLargestValue().Text(facts.Messages > 0 ? ByteCount(facts.LargestMessageBytes) : res::GetString(L"FactNone"));

            // what's wrong with it, if anything
            winrt::hstring problem{};

            auto const offset = Grouped(facts.ProblemOffset);
            auto const offsetHex = std::format(L"0x{:X}", facts.ProblemOffset);
            auto const value = std::format(L"{:02X}", facts.ProblemByte);

            switch (facts.Problem)
            {
            case native::SysExFileProblem::Empty:
                problem = res::GetString(L"FileProblemEmpty");
                break;
            case native::SysExFileProblem::NoMessages:
                problem = res::GetString(L"FileProblemNoMessages");
                break;
            case native::SysExFileProblem::OutsideMessage:
                problem = res::FormatString(L"FileProblemOutsideMessageFormat", offset, offsetHex, value);
                break;
            case native::SysExFileProblem::StartInsideMessage:
                problem = res::FormatString(L"FileProblemStartInsideMessageFormat", offset, offsetHex);
                break;
            case native::SysExFileProblem::StatusInsideMessage:
                problem = res::FormatString(L"FileProblemStatusInsideMessageFormat", offset, offsetHex, value);
                break;
            case native::SysExFileProblem::EndOutsideMessage:
                problem = res::FormatString(L"FileProblemEndOutsideMessageFormat", offset, offsetHex);
                break;
            case native::SysExFileProblem::Unterminated:
                problem = res::GetString(L"FileProblemUnterminated");
                break;
            default:
                break;
            }

            FileProblemInfoBar().Title(res::GetString(L"FileProblemTitle"));
            FileProblemInfoBar().Message(problem);
            FileProblemInfoBar().IsOpen(!problem.empty());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show what's in the file.")
    }

    // ------------------------------------------------------------------------------------
    // The status in the middle of the send page
    // ------------------------------------------------------------------------------------

    void MainWindow::UpdateSendStatus() noexcept
    {
        try
        {
            winrt::hstring title{};
            winrt::hstring note{};
            bool critical{ false };
            bool showProgress{ false };

            auto const ready = !SelectedEndpointDeviceId().empty() && SelectedGroupNumber() > 0;

            if (m_isSending)
            {
                title = res::GetString(L"SendStatusSending");
                showProgress = true;
            }
            else if (m_sendResult != SendResult::None)
            {
                showProgress = m_sendBegan;

                switch (m_sendResult)
                {
                case SendResult::Succeeded:
                    title = res::GetString(L"SendStatusComplete");
                    note = res::GetString(L"SendStatusCompleteDetail");
                    break;
                case SendResult::Canceled:
                    title = res::GetString(L"SendStatusCanceled");
                    note = res::GetString(L"SendCanceled");
                    break;
                default:
                    title = res::GetString(L"SendStatusFailed");
                    note = m_sendResultDetail;
                    critical = true;
                    break;
                }
            }
            else if (m_checkingFile)
            {
                title = res::GetString(L"FileChecking");
            }
            else if (m_fileReadFailed || (m_sendFileFacts.has_value() && !m_sendFileFacts->IsSendable()))
            {
                // the reason is in the box under the file name
                title = res::GetString(L"FileProblemTitle");
                critical = true;
            }
            else if (m_sendFilePath.empty() || !m_sendFileFacts.has_value())
            {
                title = res::GetString(L"SendReady");
            }
            else if (!ready)
            {
                title = res::GetString(L"SendErrorNoDestination");
            }
            else
            {
                title = res::GetString(L"SendStatusReady");
                note = res::GetString(L"SendStatusReadyDetail");
            }

            SendStatusTitle().Text(title);

            if (critical)
            {
                SendStatusTitle().Foreground(::midiapp::ThemeBrushes::Current().Get(L"SystemFillColorCriticalBrush"));
            }
            else
            {
                SendStatusTitle().ClearValue(controls::TextBlock::ForegroundProperty());
            }

            auto const progressVisibility = showProgress ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

            SendPercentText().Visibility(progressVisibility);
            SendProgressBar().Visibility(progressVisibility);
            SendProgressText().Visibility(progressVisibility);
            SendPacketsText().Visibility(progressVisibility);

            if (showProgress)
            {
                auto const total = m_sendTotalBytes;
                auto const read = m_sendResult == SendResult::Succeeded && total > 0 ? total : m_sendBytesRead;

                if (total > 0)
                {
                    auto const percent = std::clamp(
                        (static_cast<double>(read) / static_cast<double>(total)) * 100.0, 0.0, 100.0);

                    // whole percent, rounded down, so it never says 100 before the last byte
                    auto const shown = m_sendResult == SendResult::Succeeded ? 100 : static_cast<int32_t>(percent);

                    SendProgressBar().IsIndeterminate(false);
                    SendProgressBar().Value(percent);
                    SendPercentText().Text(res::FormatString(L"SendPercentFormat", shown));
                    SendPercentText().Visibility(xaml::Visibility::Visible);
                }
                else
                {
                    // a file with no reported size can't show how far along it is
                    SendProgressBar().IsIndeterminate(m_isSending);
                    SendPercentText().Visibility(xaml::Visibility::Collapsed);
                }

                // bytes read from the file, not bytes the device has acknowledged
                SendProgressText().Text(res::FormatString(L"SendProgressFormat", Grouped(read), Grouped(total)));

                SendPacketsText().Text(m_sendPacketsSent == 1
                    ? res::GetString(L"SendPacketsOne")
                    : res::FormatString(L"SendPacketsFormat", Grouped(m_sendPacketsSent)));
            }
            else
            {
                SendProgressBar().IsIndeterminate(false);
                SendProgressBar().Value(0);
            }

            SendNoteText().Text(note);
            SendNoteText().Visibility(note.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to update the send status.")
    }
}
