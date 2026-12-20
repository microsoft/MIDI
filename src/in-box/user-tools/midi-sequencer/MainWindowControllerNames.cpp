// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "MainWindow.xaml.h"
#include "BackgroundWork.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        namespace ci = winrt::Windows::Devices::Midi2::CapabilityInquiry;
        namespace json = winrt::Windows::Data::Json;

        wchar_t const* ReadControllerNames(
            _In_ ci::MidiCapabilityInquirySession const& session, _In_ std::wstring const& id,
            _In_ uint8_t group, _In_ std::atomic<bool> const& closing, _Out_ seq::ControllerNames& names)
        {
            auto const device = midi2enum::MidiEndpointDeviceInformation::CreateFromEndpointDeviceId(id);
            if (!device || closing) { return L"ControllerNamesFailed"; }

            // With no declared blocks each group is its own implicit block.
            auto first = group;
            uint8_t number{ 0x7F };
            auto const blocks = device.GetDeclaredFunctionBlocks();
            if (blocks && blocks.Size() != 0)
            {
                for (auto const& block : blocks)
                {
                    if (!block || !block.IsActive() || !block.FirstGroup() ||
                        block.Direction() == midi2enum::MidiFunctionBlockDirection::BlockOutput) { continue; }
                    auto const start = block.FirstGroup().Index();
                    if (group < start || group >= start + block.GroupCount()) { continue; }
                    if (number != 0x7F || block.Number() > 31) { return L"ControllerNamesAmbiguous"; }
                    first = start;
                    number = block.Number();
                }
                if (number == 0x7F) { return L"ControllerNamesUnavailable"; }
            }

            auto const replies = midiapp::DiscoverForPropertyExchange(session, group);
            if (replies.empty() || closing) { return L"ControllerNamesFailed"; }
            ci::MidiCapabilityInquiryResponder responder{ nullptr };
            for (auto const& peer : replies)
            {
                if (!peer.SupportsPropertyExchange() ||
                    (peer.MessageVersion() >= 2 && peer.FunctionBlockNumber() != number)) { continue; }
                if (responder) { return L"ControllerNamesAmbiguous"; }
                responder = peer;
            }
            if (!responder) { return L"ControllerNamesUnavailable"; }

            auto const muid = responder.Muid();
            auto const request = session.GetResourceListAsync(muid);
            if (!request) { return L"ControllerNamesFailed"; }
            auto const resources = request.get();
            if (closing) { return L"ControllerNamesFailed"; }
            if (resources && resources.Entries().Size() > 0 && !resources.SupportsResource(L"AllCtrlList"))
            {
                return L"ControllerNamesUnavailable";
            }

            json::JsonObject header{};
            header.SetNamedValue(L"resource", json::JsonValue::CreateStringValue(L"AllCtrlList"));
            auto const get = session.GetPropertyDataAsync(muid, header);
            if (!get) { return L"ControllerNamesFailed"; }
            auto const reply = get.get();
            if (!reply || reply.Status() != ci::MidiCapabilityInquiryStatus::Success) { return L"ControllerNamesFailed"; }
            auto const body = reply.BodyAsJson();
            if (!body || body.ValueType() != json::JsonValueType::Array) { return L"ControllerNamesInvalid"; }
            names = seq::ControllerNames::Read(body.GetArray(), group, first);
            if (names.HasInvalidEntries()) { return names.Empty() ? L"ControllerNamesInvalid" : L"ControllerNamesPartial"; }
            return names.Empty() ? L"ControllerNamesUnavailable" : L"ControllerNamesFound";
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::AskDeviceForControllerNames(std::wstring trackId)
    {
        auto strong = get_strong();
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);
            if (!track || track->IsFolder || m_closing) { co_return; }
            if (m_ciAsking || m_soundQuery)
            {
                ShowMessage(res::GetString(L"CiAskBusy"));
                co_return;
            }
            auto const song = m_document.Id();
            auto const destination = track->Destination;
            auto const endpoint = m_directory->Resolve(destination.Endpoint);
            if (!endpoint || endpoint->Live.EndpointDeviceId.empty() || DestinationTurnedOff(destination))
            {
                ShowMessage(res::GetString(L"ControllerNamesOffline"));
                co_return;
            }

            m_ciAsking = true;
            auto release = wil::scope_exit([this]() noexcept { m_ciAsking = false; });
            auto const id = endpoint->Live.EndpointDeviceId;
            auto const group = destination.Group;
            auto const midiSession = m_session;
            ShowMessage(res::FormatString(L"SoundAskingFormat", endpoint->Live.Name));

            seq::ControllerNames names{};
            wchar_t const* status = L"ControllerNamesFailed";
            co_await ::midisequencer::RunOnBackgroundAsync([&]()
            {
                if (auto const session = CiSessionFor(midiSession, id, group))
                {
                    status = ReadControllerNames(session, id, group, m_ciClosing, names);
                }
            });

            if (m_closing || song != m_document.Id()) { co_return; }
            auto const current = seq::FindTrack(m_doc, trackId);
            if (!current || current->Destination != destination || m_directory->ResolveId(destination.Endpoint) != id ||
                DestinationTurnedOff(destination)) { co_return; }

            auto const key = std::make_pair(id, group);
            if (names.Empty()) { m_controllerNames.erase(key); }
            else { m_controllerNames.insert_or_assign(key, std::move(names)); }
            RefreshControllerNames();
            ShowMessage(res::FormatString(status, endpoint->Live.Name));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to ask for controller names.")
    }

    void MainWindow::RefreshControllerNames()
    {
        RebuildHeaders();
        InvalidateEditor();
        ForEachClipEditorPane([](auto& pane) { pane.InvalidateEditor(); });
        RefreshEventList();
    }
}
