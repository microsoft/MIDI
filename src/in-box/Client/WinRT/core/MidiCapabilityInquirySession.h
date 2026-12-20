// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiCapabilityInquirySession.g.h"

#include "MidiCapabilityInquiryMessageBuilder.h"
#include "MidiCiTransaction.h"
#include "MidiCiReport.h"
#include "MidiMessageReportResponse.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <vector>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiProfileInquiryResponse;

    // A MUID that one thread can replace while others read it. Every read returns its own
    // reference, so a reader never holds an object the writer is releasing.
    class SharedMuid
    {
    public:
        SharedMuid& operator=(_In_ ci::MidiUniqueId const& value) noexcept
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_value = value;
            return *this;
        }

        operator ci::MidiUniqueId() const noexcept
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_value;
        }

        bool operator==(_In_ std::nullptr_t) const noexcept
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_value == nullptr;
        }

        uint32_t AsCombined28BitValue() const noexcept
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_value == nullptr ? 0 : m_value.AsCombined28BitValue();
        }

    private:
        mutable std::mutex m_lock;
        ci::MidiUniqueId m_value{ nullptr };
    };

    struct MidiCapabilityInquirySession : MidiCapabilityInquirySessionT<MidiCapabilityInquirySession>
    {
        MidiCapabilityInquirySession() = default;
        ~MidiCapabilityInquirySession() { Close(); }

        static ci::MidiCapabilityInquirySession Create(
            _In_ midi2::MidiEndpointConnection const& connection) noexcept;

        static ci::MidiCapabilityInquirySession Create(
            _In_ midi2::MidiEndpointConnection const& connection,
            _In_ midi2enum::MidiDeclaredDeviceIdentity const& identity) noexcept;

        ci::MidiUniqueId SourceMuid() const noexcept { return m_sourceMuid; }

        midi2::MidiGroup Group() const noexcept;
        void Group(_In_ midi2::MidiGroup const& value) noexcept;

        uint32_t ResponseTimeoutMilliseconds() const noexcept;
        void ResponseTimeoutMilliseconds(_In_ uint32_t const value) noexcept;

        midi2enum::MidiDeclaredDeviceIdentity Identity() const noexcept;
        void Identity(_In_ midi2enum::MidiDeclaredDeviceIdentity const& value) noexcept;

        ci::MidiCapabilityInquiryCategories SupportedCategories() const noexcept { return m_supportedCategories; }
        void SupportedCategories(_In_ ci::MidiCapabilityInquiryCategories const value) noexcept { m_supportedCategories = value; }

        uint32_t ReceivableMaximumSystemExclusiveSize() const noexcept { return m_receivableMaximumSystemExclusiveSize; }
        void ReceivableMaximumSystemExclusiveSize(_In_ uint32_t const value) noexcept;

        bool IsOpen() const noexcept { return m_isOpen; }

        foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder> GetResponders() noexcept;
        ci::MidiCapabilityInquiryResponder GetResponder(_In_ ci::MidiUniqueId const& muid) noexcept;

        foundation::IAsyncOperation<foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder>>
            DiscoverAsync() noexcept;

        bool SendInvalidateMuid() noexcept;

        foundation::IAsyncOperation<ci::MidiCapabilityInquiryStatus>
            RequestPropertyExchangeCapabilitiesAsync(_In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse> GetPropertyDataAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ json::JsonObject const& header) noexcept;

        foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse> SetPropertyDataAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ json::JsonObject const& header,
            _In_ foundation::Collections::IIterable<uint8_t> const& body) noexcept;

        foundation::IAsyncOperation<ci::MidiResourceList> GetResourceListAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiDeviceInfo> GetDeviceInfoAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiChannelList> GetChannelListAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiProgramList> GetProgramListAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ winrt::hstring const& resourceId) noexcept;

        foundation::IAsyncOperation<ci::MidiProgramList> GetProgramListPageAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ winrt::hstring const& resourceId,
            _In_ uint32_t offset,
            _In_ uint32_t limit) noexcept;

        foundation::IAsyncOperation<ci::MidiPropertySubscription> SubscribeAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& resourceId) noexcept;

        foundation::IAsyncOperation<bool> UnsubscribeAsync(
            _In_ ci::MidiPropertySubscription const& subscription) noexcept;

        foundation::Collections::IVectorView<ci::MidiPropertySubscription> GetSubscriptions() noexcept;

        foundation::IAsyncOperation<ci::MidiProfileInquiryResponse> GetProfilesAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t deviceId) noexcept;

        bool SendSetProfileOn(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint16_t const channelCount) noexcept;

        bool SendSetProfileOff(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiProfileId const& profileId) noexcept;

        winrt::event_token ProfileStateChanged(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs> const& handler);
        void ProfileStateChanged(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token ResponderFound(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryResponder> const& handler);
        void ResponderFound(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token PropertySubscriptionUpdated(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiPropertySubscriptionUpdatedEventArgs> const& handler);
        void PropertySubscriptionUpdated(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token MessageReceived(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs> const& handler);
        void MessageReceived(_In_ winrt::event_token const& token) noexcept;

        void Close() noexcept;

        // Not projected. Called by the static Create methods once the object exists, because
        // subscribing to the connection needs a reference to this session.
        bool InternalInitialize(
            _In_ midi2::MidiEndpointConnection const& connection,
            _In_ midi2enum::MidiDeclaredDeviceIdentity const& identity) noexcept;

    private:
        // The public methods guard argument copies and coroutine allocation. Only these
        // workers suspend, so they own their arguments and keep the session alive.
        foundation::IAsyncOperation<foundation::Collections::IVectorView<ci::MidiCapabilityInquiryResponder>>
            DiscoverInternalAsync();
        foundation::IAsyncOperation<ci::MidiCapabilityInquiryStatus> RequestPropertyExchangeCapabilitiesInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);
        foundation::IAsyncOperation<ci::MidiPropertyExchangeResponse> RequestPropertyInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ json::JsonObject header,
            _In_ foundation::Collections::IIterable<uint8_t> body,
            _In_ bool isSet);
        foundation::IAsyncOperation<ci::MidiResourceList> GetResourceListInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);
        foundation::IAsyncOperation<ci::MidiDeviceInfo> GetDeviceInfoInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);
        foundation::IAsyncOperation<ci::MidiChannelList> GetChannelListInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);
        foundation::IAsyncOperation<ci::MidiProgramList> GetProgramListInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ winrt::hstring resourceId);
        foundation::IAsyncOperation<ci::MidiProgramList> GetProgramListPageInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ winrt::hstring resourceId,
            _In_ uint32_t offset,
            _In_ uint32_t limit);
        foundation::IAsyncOperation<ci::MidiPropertySubscription> SubscribeInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ winrt::hstring resource,
            _In_ winrt::hstring resourceId);
        foundation::IAsyncOperation<bool> UnsubscribeInternalAsync(
            _In_ ci::MidiPropertySubscription subscription);
        foundation::IAsyncOperation<ci::MidiProfileInquiryResponse> GetProfilesInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ uint8_t deviceId);

        // One outstanding request. The waiting coroutine owns it; the receive handler fills it in
        // and signals it.
        enum class TransactionOutcome
        {
            Pending,
            Answered,
            InvalidResponse,
            TooLarge,
            Canceled,
            TimedOut,
        };

        // Profile Configuration exchanges have no Request ID, so their replies are matched by
        // content instead.
        enum class ProfileExchange
        {
            None,
            AllProfiles,
            Change,
            Details,
        };

        // A MIDI Message Report being collected, from its inquiry to its End.
        struct ReportCollection
        {
            ::WindowsMidiServicesCapabilityInquiry::ReportRequest Request{};
            uint8_t InquiryGroup{ 0 };

            // Begin has arrived, so state messages are collected until End. Its masks.
            bool Begun{ false };
            uint8_t BeginSystem{ 0 };
            uint8_t BeginChannelController{ 0 };
            uint8_t BeginNoteData{ 0 };

            // More state than this computer keeps. The rest of the report is ignored.
            bool LimitExceeded{ false };

            std::vector<MidiMessageReportPacket> Messages{};
        };

        struct PendingRequest
        {
            ci::MidiCapabilityInquiryMessageType ExpectedReply{ ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiryReply };

            uint32_t DestinationMuid{ 0 };
            uint8_t RequestId{ 0 };
            uint8_t DeviceId{ 0x7F };

            bool IsComplete{ false };

            // Property exchange replies arrive in chunks, and the header comes only on the first.
            uint16_t ChunkCount{ 0 };
            uint16_t ChunksReceived{ 0 };

            ci::MidiCapabilityInquiryMessage FirstMessage{ nullptr };
            std::vector<uint8_t> Body{};

            // The resource asked for. A reply doesn't repeat it, and its media defaults depend on it.
            winrt::hstring Resource{};

            // The Sub-ID#2 of the message that was sent, so an ACK or NAK can be matched to it.
            // 0 when the sender didn't record it.
            uint8_t OriginalType{ 0 };
            bool HasRequestId{ false };

            ::WindowsMidiServicesCapabilityInquiry::ChunkSequence Chunks{};

            // When the wait ends, in steady clock milliseconds. 0 until the request is sent.
            uint64_t Deadline{ 0 };

            // When the latest chunk of an incoming update arrived, in steady clock milliseconds.
            uint64_t LastChunkAt{ 0 };

            TransactionOutcome Outcome{ TransactionOutcome::Pending };

            ProfileExchange Profile{ ProfileExchange::None };

            // The group a channel or group address lives on. A reply on another group is about
            // another address.
            std::optional<uint8_t> GroupToMatch{};
            std::array<uint8_t, 5> ProfileIdBytes{};
            uint8_t InquiryTarget{ 0 };
            bool TurnOn{ false };

            // The group the reply arrived on.
            uint8_t ArrivalGroup{ 0 };

            // Every Profile Inquiry Reply to a whole-block inquiry, with its arrival group.
            std::vector<std::pair<ci::MidiCapabilityInquiryMessage, uint8_t>> Replies{};

            // Set for a MIDI Message Report Inquiry.
            std::shared_ptr<ReportCollection> Report{};
        };

        void OnMessageReceived(
            _In_ foundation::IInspectable const& sender,
            _In_ midi2::MidiMessageReceivedEventArgs const& args) noexcept;

        void HandleCompleteTransfer(
            _In_ std::vector<uint8_t> const& payload,
            _In_ midi2::MidiGroup const& group,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

        // Returns true when the message answered something this session asked for.
        bool TryCompleteRequest(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        void RecordResponder(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        bool Send(_In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept;

        uint8_t NextRequestId() noexcept;

        // Waits for the pending request at this key, or for the timeout. Returns false on timeout
        // or when the session closed while waiting.
        bool WaitForRequest(_In_ uint64_t const key) noexcept;

        void RemoveRequest(_In_ uint64_t const key) noexcept;

        uint32_t MaximumSystemExclusiveSizeFor(_In_ uint32_t const muid) noexcept;

        // Which MIDI-CI format to address a responder in. Several messages grew a tail in 1.2 and
        // a 1.1 device reads a fixed length, so speaking the newest version at one can leave it
        // with nothing it recognizes. Falls back to the current version for an unknown responder.
        uint8_t MessageVersionFor(_In_ uint32_t const muid) noexcept;

        // The capabilities transaction, blocking. The projected method and the automatic one below
        // are both this.
        ci::MidiCapabilityInquiryStatus RequestPropertyExchangeCapabilities(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        // Runs the capabilities transaction the first time this session asks a responder for a
        // property, because the specification puts it ahead of everything else in property
        // exchange and it is how the responder declares the limits the session has to honor.
        void EnsurePropertyExchangeCapabilities(_In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        // Fills in a response object from a completed request, including the negative
        // acknowledgment case.
        ci::MidiPropertyExchangeResponse BuildPropertyResponse(
            _In_ PendingRequest const& request,
            _In_ bool const timedOut) noexcept;

        ci::MidiPropertyExchangeResponse RequestProperty(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ json::JsonObject const& header,
            _In_ foundation::Collections::IIterable<uint8_t> const& body,
            _In_ bool const isSet) noexcept;

        // A subscription start or end. Blocking, like every other request here.
        ci::MidiPropertyExchangeResponse SendSubscriptionCommand(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ json::JsonObject const& header) noexcept;

        // An update a device sent us, reassembled. Raises the event and sends the reply the
        // specification requires.
        void CompleteIncomingUpdate(
            _In_ uint64_t const key,
            _In_ PendingRequest const& update) noexcept;

        // Collects the chunks of an unsolicited subscription message. Returns true when it was
        // consumed here, whether or not it finished the transfer.
        bool TryCollectSubscriptionUpdate(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        void EndAllSubscriptions() noexcept;

        // Drops everything held for a responder that withdrew its identifier, and tells anything
        // subscribed to it that the subscription is over.
        void ForgetResponder(_In_ ci::MidiUniqueId const& muid) noexcept;

        // ------------------------------------------------------------ transactions

        static uint64_t NowMilliseconds() noexcept;

        // TryCompleteRequest for a session that tracks transactions in full: ACK Timeout Wait,
        // legacy Notify, NAK matching and ordered chunks.
        bool TryCompleteTransaction(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ uint8_t const arrivalGroup) noexcept;

        bool WaitForTransaction(_In_ uint64_t const key) noexcept;

        enum class SlotResult
        {
            Acquired,
            Canceled,
            Failed,
        };

        // Waits, in arrival order, until the responder can take one more Property Exchange request,
        // then reserves a Request ID for it.
        SlotResult AcquireTransactionSlot(
            _In_ uint32_t const muid,
            _Out_ uint8_t& requestId,
            _Out_ uint64_t& generation) noexcept;

        void ReleaseTransactionSlot(
            _In_ uint32_t const muid,
            _In_ uint8_t const requestId,
            _In_ uint64_t const generation) noexcept;

        // Sends one system exclusive message at a time, and stops early if the transaction ended
        // between them.
        bool SendTransactionMessages(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages,
            _In_ uint64_t const key) noexcept;

        ci::MidiPropertyExchangeResponse RunPropertyTransaction(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiCapabilityInquiryMessageType const requestType,
            _In_ ci::MidiCapabilityInquiryMessageType const expectedReply,
            _In_ json::JsonObject const& header,
            _In_ foundation::Collections::IIterable<uint8_t> const& body) noexcept;

        void SendNegativeAcknowledgment(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiCapabilityInquiryMessageType const originalType,
            _In_ uint8_t const statusCode,
            _In_ uint8_t const requestId) noexcept;

        void SendSubscriptionReplyStatus(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t const requestId,
            _In_ int32_t const status) noexcept;

        bool TryCollectSubscriptionMessage(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        winrt::fire_and_forget RefreshSubscriptionAsync(
            _In_ ci::MidiPropertySubscription subscription,
            _In_ winrt::hstring command);

        struct PeerState
        {
            // How many Property Exchange requests the responder takes at once. 1 until its
            // capabilities reply says otherwise.
            uint8_t Limit{ 1 };
            uint32_t Active{ 0 };

            ::WindowsMidiServicesCapabilityInquiry::RequestIdPool RequestIds{};

            // Tickets of the requests waiting for a slot, oldest first.
            std::deque<uint64_t> Waiting{};

            enum class CapabilitiesState { NotAsked, Asking, Done };
            CapabilitiesState Capabilities{ CapabilitiesState::NotAsked };

            // Changes when the responder is forgotten, so a slot taken before then isn't
            // returned to a newer entry for the same MUID.
            uint64_t Generation{ 0 };
        };

        std::map<uint32_t, PeerState> m_peers{};
        uint64_t m_nextTicket{ 1 };

        // Subscription transfers from a responder that are left to the application, by the same
        // key as m_incomingUpdates, with when their latest chunk arrived.
        std::map<uint64_t, uint64_t> m_unclaimedTransfers{};

        std::atomic<bool> m_responseTimeoutWasSet{ false };
        std::atomic<bool> m_handleUnclaimedSubscriptionsManually{ false };
        std::atomic<bool> m_autoRefreshSubscriptions{ false };

        std::atomic<bool> m_isOpen{ false };

        midi2::MidiEndpointConnection m_connection{ nullptr };
        winrt::event_token m_messageReceivedToken{};

        SharedMuid m_sourceMuid{};
        std::atomic<uint32_t> m_sourceMuidValue{ 0 };

        midi2::MidiGroup m_group{ nullptr };
        midi2enum::MidiDeclaredDeviceIdentity m_identity{ nullptr };

        std::atomic<uint32_t> m_responseTimeoutMilliseconds{ 2000 };
        std::atomic<uint8_t> m_nextRequestId{ 1 };

        // What Discovery declares. The defaults are what this class did before either could be
        // set, so an application that does not care keeps the behavior it had.
        std::atomic<ci::MidiCapabilityInquiryCategories> m_supportedCategories{
            ci::MidiCapabilityInquiryCategories::PropertyExchange |
            ci::MidiCapabilityInquiryCategories::ProfileConfiguration };

        std::atomic<uint32_t> m_receivableMaximumSystemExclusiveSize{
            MidiCapabilityInquiryMessageBuilder::MinimumReceivableSystemExclusiveSize() };

        // Guards everything below, and is not held while an event is raised.
        mutable std::mutex m_lock;
        std::condition_variable m_requestCompleted;

        std::map<uint64_t, PendingRequest> m_pendingRequests{};
        std::map<uint32_t, ci::MidiCapabilityInquiryResponder> m_responders{};

        // Live subscriptions, by the identifier the device assigned. A device is free to hand out
        // the same identifier as another device, so the responder identifier is part of the key.
        std::map<std::wstring, ci::MidiPropertySubscription> m_subscriptions{};

        // Subscription updates arriving now, keyed the same way as a pending request. A device
        // owns the request identifier on an update, so these cannot share that map.
        std::map<uint64_t, PendingRequest> m_incomingUpdates{};

        // Responders this session has already run the capabilities transaction with, whatever the
        // outcome was, so a device which does not answer it is asked only once.
        std::set<uint32_t> m_propertyExchangeCapabilitiesAsked{};

        // Reassembly of the system exclusive transfer currently arriving.
        std::vector<uint8_t> m_incoming{};
        bool m_incomingIsOpen{ false };

        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs>> m_profileStateChangedEvent;
        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryResponder>> m_responderFoundEvent;
        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiPropertySubscriptionUpdatedEventArgs>> m_propertySubscriptionUpdatedEvent;
        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiCapabilityInquiryMessageReceivedEventArgs>> m_messageReceivedEvent;


        // ------------------------------------------------------------------ extended transactions

    public:
        bool SupportsExtendedTransactions() const noexcept;

        bool RespondToDiscovery() const noexcept;
        void RespondToDiscovery(_In_ bool const value) noexcept;

        bool NakUnansweredInquiries() const noexcept;
        void NakUnansweredInquiries(_In_ bool const value) noexcept;

        bool HandleUnclaimedSubscriptionsManually() const noexcept;
        void HandleUnclaimedSubscriptionsManually(_In_ bool const value) noexcept;

        bool AutoRefreshSubscriptions() const noexcept;
        void AutoRefreshSubscriptions(_In_ bool const value) noexcept;

        winrt::event_token UnansweredInquiryReceived(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiUnansweredInquiryReceivedEventArgs> const& handler) noexcept;
        void UnansweredInquiryReceived(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token MuidInvalidated(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiMuidInvalidatedEventArgs> const& handler) noexcept;
        void MuidInvalidated(_In_ winrt::event_token const& token) noexcept;

        foundation::IAsyncOperation<ci::MidiAllProfilesResponse> GetAllProfilesAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiProfileDetailsResponse> GetProfileDetailsAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint8_t const inquiryTarget) noexcept;

        foundation::IAsyncOperation<ci::MidiEndpointProductInstanceIdResponse> GetEndpointProductInstanceIdAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiProfileChangeResponse> SetProfileOnAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint16_t const channelCount) noexcept;

        foundation::IAsyncOperation<ci::MidiProfileChangeResponse> SetProfileOffAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId) noexcept;

        bool SendProfileSpecificData(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ foundation::Collections::IIterable<uint8_t> const& data) noexcept;

        foundation::IAsyncOperation<ci::MidiProcessInquiryCapabilitiesResponse> GetProcessInquiryCapabilitiesAsync(
            _In_ ci::MidiUniqueId const& destinationMuid) noexcept;

        foundation::IAsyncOperation<ci::MidiMessageReportResponse> GetMidiMessageReportAsync(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t const deviceId,
            _In_ ci::MidiMessageReportDataControl const dataControl,
            _In_ ci::MidiMessageReportSystemMessages const systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept;

    private:
        // A function block the endpoint declares, as far as group membership goes.
        struct DeclaredBlock
        {
            uint8_t Number{ 0 };
            uint8_t FirstGroup{ 0 };
            uint8_t GroupCount{ 0 };
        };

        foundation::IAsyncOperation<ci::MidiEndpointProductInstanceIdResponse> GetEndpointProductInstanceIdInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);

        foundation::IAsyncOperation<ci::MidiProcessInquiryCapabilitiesResponse> GetProcessInquiryCapabilitiesInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);

        foundation::IAsyncOperation<ci::MidiMessageReportResponse> GetMidiMessageReportInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ uint8_t deviceId,
            _In_ ci::MidiMessageReportDataControl dataControl,
            _In_ ci::MidiMessageReportSystemMessages systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages noteDataMessages);

        // Adds a request under a key apart from every other kind of request. Returns the key.
        uint64_t AddProcessInquiryRequest(
            _In_ uint32_t const destinationValue,
            _In_ PendingRequest const& request);

        // Takes Begin and End of a report this session is collecting. Returns true when the
        // message belonged to one.
        bool TryCollectReportFraming(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ uint8_t const arrivalGroup) noexcept;

        // Offers one message that isn't system exclusive to the reports being collected.
        void CollectReportPacket(
            _In_reads_(wordCount) uint32_t const* const words,
            _In_ uint32_t const wordCount,
            _In_ uint64_t const timestamp) noexcept;

        // Reports this session is collecting, read without the lock on every message received.
        std::atomic<uint32_t> m_reportCollections{ 0 };

        foundation::IAsyncOperation<ci::MidiAllProfilesResponse> GetAllProfilesInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid);

        foundation::IAsyncOperation<ci::MidiProfileDetailsResponse> GetProfileDetailsInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ ci::MidiProfileAddress address,
            _In_ ci::MidiProfileId profileId,
            _In_ uint8_t inquiryTarget);

        foundation::IAsyncOperation<ci::MidiProfileChangeResponse> ChangeProfileInternalAsync(
            _In_ ci::MidiUniqueId destinationMuid,
            _In_ ci::MidiProfileAddress address,
            _In_ ci::MidiProfileId profileId,
            _In_ bool turnOn,
            _In_ uint16_t channelCount);

        // A Profile Inquiry for one device ID, serialized with the responder's other profile
        // exchanges.
        void RunDirectProfileInquiry(
            _In_ ci::MidiUniqueId const& destinationMuid,
            _In_ uint8_t const deviceId,
            _In_ MidiProfileInquiryResponse& response) noexcept;

        // Waits until no other profile exchange with this responder is running, so their answers
        // can't be confused. Returns false when the session closed first.
        bool AcquireProfileExchange(_In_ uint32_t const muid) noexcept;
        void ReleaseProfileExchange(_In_ uint32_t const muid) noexcept;

        // Sends a profile request and waits for it to finish. Returns the finished request, or
        // nothing when it couldn't be sent.
        std::optional<PendingRequest> RunProfileExchange(
            _In_ PendingRequest const& request,
            _In_ uint64_t const keyTag,
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept;

        // The request fields and the group to send on for a profile address.
        midi2::MidiGroup ProfileRequestGroup(_In_ ci::MidiProfileAddress const& address) noexcept;
        static void SetProfileRequestTarget(
            _In_ PendingRequest& request,
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId) noexcept;

        // Handles one packet: the group check, then reassembly, bounded by the declared size.
        void HandleIncomingPacket(_In_ midi2::MidiMessageReceivedEventArgs const& args) noexcept;

        void HandleCompleteTransferChecked(
            _In_ std::vector<uint8_t> const& payload,
            _In_ midi2::MidiGroup const& group,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

        // Records a Discovery Reply. Returns false when it duplicated another responder's MUID
        // in the same discovery round, and that MUID was invalidated instead.
        bool RecordDiscoveryReply(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ std::vector<uint8_t> const& payload,
            _In_ midi2::MidiGroup const& group) noexcept;

        void AnswerDiscovery(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group) noexcept;

        // Ends everything tied to this session's MUID, draws a new one when the session is
        // still open, and raises MuidInvalidated. Sends Invalidate MUID for the old one when
        // asked to. Does nothing when the MUID is no longer expectedMuid.
        bool RetireLocalMuid(
            _In_ uint32_t const expectedMuid,
            _In_ bool const sendInvalidate,
            _In_ midi2::MidiGroup const& group) noexcept;

        // Reads the function blocks the endpoint declares, for group membership.
        void RefreshDeclaredBlocks() noexcept;
        void RefreshDeclaredBlocksForAddress(_In_ ci::MidiProfileAddress const& address) noexcept;

        // True when a group belongs to the function block of a discovered responder. The caller
        // must hold m_lock.
        bool GroupIsMemberLocked(_In_ uint8_t const group, _In_ std::optional<uint32_t> const muid) const noexcept;

        // Sends a NAK for a message received on a group, from the current MUID.
        void SendNakFor(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ uint8_t const statusCode) noexcept;

        void RaiseMuidInvalidated(
            _In_ ci::MidiUniqueId const& invalidated,
            _In_ ci::MidiUniqueId const& replacement,
            _In_ bool const isLocal,
            _In_ midi2::MidiGroup const& group,
            _In_ std::optional<uint8_t> const functionBlockNumber) noexcept;

        // Remembers a Discovery or Discovery Reply this session sent, so a copy coming back is
        // known as an echo. The caller must hold m_lock.
        void RememberSentLocked(_In_ std::vector<uint8_t>&& payload);

        std::atomic<bool> m_respondToDiscovery{ false };
        std::atomic<bool> m_nakUnansweredInquiries{ false };

        // Reassembly per group, because a responder's function block can span several.
        std::array<std::vector<uint8_t>, 16> m_incomingByGroup{};
        std::array<bool, 16> m_incomingOpenByGroup{};

        std::vector<DeclaredBlock> m_declaredBlocks{};

        // Responders with a profile exchange running.
        std::set<uint32_t> m_profileExchangesBusy{};

        // The function block each responder named in its Discovery Reply. A version 1 reply
        // doesn't carry one, and 7F means no block, so neither is recorded.
        std::map<uint32_t, uint8_t> m_responderBlocks{};

        std::vector<std::vector<uint8_t>> m_sentDiscoveryPayloads{};

        // The Discovery Replies of the discovery round in progress, by MUID.
        bool m_discoveryRoundIsOpen{ false };
        std::map<uint32_t, std::vector<uint8_t>> m_roundReplies{};
        std::set<uint32_t> m_roundInvalidated{};

        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiUnansweredInquiryReceivedEventArgs>> m_unansweredInquiryReceivedEvent;
        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquirySession, ci::MidiMuidInvalidatedEventArgs>> m_muidInvalidatedEvent;
    };
}

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::factory_implementation
{
    struct MidiCapabilityInquirySession : MidiCapabilityInquirySessionT<MidiCapabilityInquirySession, implementation::MidiCapabilityInquirySession>
    {
    };
}
