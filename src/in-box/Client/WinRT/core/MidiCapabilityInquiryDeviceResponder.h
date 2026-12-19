// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once
#include "CapabilityInquiry.MidiCapabilityInquiryDeviceResponder.g.h"

#include "MidiCiTransaction.h"
#include "MidiCiReport.h"
#include "MidiCiDecisionHandlers.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace winrt::Windows::Devices::Midi2::CapabilityInquiry::implementation
{
    struct MidiPropertySetRequestedEventArgs;
    struct MidiMessageReportRequestedEventArgs;

    struct MidiCapabilityInquiryDeviceResponder : MidiCapabilityInquiryDeviceResponderT<MidiCapabilityInquiryDeviceResponder>
    {
        MidiCapabilityInquiryDeviceResponder() = default;

        bool IsEnabled() const noexcept { return m_isEnabled; }
        void IsEnabled(_In_ bool const value) noexcept { m_isEnabled = value; }

        ci::MidiUniqueId GetMuid(_In_ uint8_t const functionBlockNumber) noexcept;
        bool RegenerateMuid(_In_ uint8_t const functionBlockNumber) noexcept;

        ci::MidiCapabilityInquiryCategories SupportedCategories() noexcept;

        uint32_t ReceivableMaximumSystemExclusiveSize() const noexcept { return m_maximumSystemExclusiveSize; }
        void ReceivableMaximumSystemExclusiveSize(_In_ uint32_t const value) noexcept;

        ci::MidiDeviceInfo DeviceInfo() noexcept;
        void DeviceInfo(_In_ ci::MidiDeviceInfo const& value) noexcept;

        ci::MidiChannelList ChannelList() noexcept;
        void ChannelList(_In_ ci::MidiChannelList const& value) noexcept;

        ci::MidiResourceList ResourceList() noexcept;
        void ResourceList(_In_ ci::MidiResourceList const& value) noexcept;

        void SetProgramList(_In_ winrt::hstring const& resourceId, _In_ ci::MidiProgramList const& programList) noexcept;
        ci::MidiProgramList GetProgramList(_In_ winrt::hstring const& resourceId) noexcept;

        void SetResource(
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& resourceId,
            _In_ winrt::hstring const& jsonData) noexcept;

        bool RemoveResource(_In_ winrt::hstring const& resource, _In_ winrt::hstring const& resourceId) noexcept;

        void SetResourceSubscribable(_In_ winrt::hstring const& resource, _In_ bool const canSubscribe) noexcept;
        bool IsResourceSubscribable(_In_ winrt::hstring const& resource) noexcept;

        uint32_t NotifyResourceChanged(
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& resourceId) noexcept;

        void SetProfiles(
            _In_ uint8_t const deviceId,
            _In_ foundation::Collections::IIterable<ci::MidiProfileId> const& enabledProfiles,
            _In_ foundation::Collections::IIterable<ci::MidiProfileId> const& disabledProfiles) noexcept;

        bool SendProfileEnabledReport(_In_ uint8_t const functionBlockNumber, _In_ uint8_t const deviceId, _In_ ci::MidiProfileId const& profileId, _In_ uint16_t const channelCount) noexcept;
        bool SendProfileDisabledReport(_In_ uint8_t const functionBlockNumber, _In_ uint8_t const deviceId, _In_ ci::MidiProfileId const& profileId, _In_ uint16_t const channelCount) noexcept;
        bool SendProfileAddedReport(_In_ uint8_t const functionBlockNumber, _In_ uint8_t const deviceId, _In_ ci::MidiProfileId const& profileId) noexcept;
        bool SendProfileRemovedReport(_In_ uint8_t const functionBlockNumber, _In_ uint8_t const deviceId, _In_ ci::MidiProfileId const& profileId) noexcept;

        winrt::event_token MessageReceived(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiCapabilityInquiryMessageReceivedEventArgs> const& handler)
        {
            return m_messageReceivedEvent.add(handler);
        }

        void MessageReceived(_In_ winrt::event_token const& token) noexcept
        {
            m_messageReceivedEvent.remove(token);
        }

        // Not projected. The virtual device owns this responder and drives it.
        void InternalAttach(
            _In_ midi2::MidiEndpointConnection const& connection,
            _In_ midi2enum::MidiDeclaredDeviceIdentity const& identity,
            _In_ winrt::hstring const& productInstanceId) noexcept;

        void InternalDetach() noexcept;

        // A function block the virtual device declares, as the responder needs it.
        struct InternalFunctionBlock
        {
            uint8_t Number{ 0 };
            uint8_t FirstGroup{ 0 };
            uint8_t GroupCount{ 1 };
            bool IsActive{ false };
            uint8_t CiVersionFormat{ 0 };
        };

        // Not projected. Replaces the declared function blocks. A block that moved, changed size,
        // went inactive, stopped declaring MIDI-CI or disappeared loses its MUID.
        void InternalSetFunctionBlocks(_In_ std::vector<InternalFunctionBlock> const& blocks) noexcept;

        // Not projected. The endpoint name, used as the model name in a DeviceInfo the
        // application didn't fill in.
        void InternalSetEndpointName(_In_ winrt::hstring const& name) noexcept;

        // Feeds one seven bit system exclusive packet in. Returns true when the packet belonged to
        // a capability inquiry message, so the caller knows whether it handled it.
        bool InternalProcessSystemExclusivePacket(
            _In_ uint32_t const word0,
            _In_ uint32_t const word1,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

    private:
        void HandleMessage(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

        void HandleDiscovery(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;
        void HandlePropertyGet(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;
        void HandleSubscription(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;
        void HandleProfileInquiry(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;

        // Returns false for a status it cannot answer, which leaves that inquiry to the application.
        bool HandleEndpointInquiry(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;

        // What to chunk an outgoing message against. An initiator we have not heard a Discovery
        // from gets the minimum every implementation must accept.
        uint32_t MaximumSystemExclusiveSizeFor(_In_ uint32_t const initiatorMuid) noexcept;

        uint8_t NextRequestId() noexcept;

        bool Send(_In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages) noexcept;

        // The identifier a reply carries. A message addressed to a function block this responder
        // does not have still gets answered from the first one, because a device with a single
        // function block is by far the common case and refusing would look like a dead device.
        ci::MidiUniqueId MuidForReply() noexcept;

        // Serializes whichever resource a header named, or an empty string when there is none.
        std::string ResourceDataFor(
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& resourceId,
            _In_ int32_t const offset,
            _In_ int32_t const limit,
            _Out_ int32_t& totalCount) noexcept;

        std::string BuildResourceListJson() noexcept;

        static std::string ResourceKey(_In_ winrt::hstring const& resource, _In_ winrt::hstring const& resourceId) noexcept;

        std::atomic<bool> m_isEnabled{ false };
        std::atomic<uint32_t> m_maximumSystemExclusiveSize{ 512 };

        midi2::MidiEndpointConnection m_connection{ nullptr };
        midi2enum::MidiDeclaredDeviceIdentity m_identity{ nullptr };
        winrt::hstring m_productInstanceId{};

        mutable std::mutex m_lock;

        std::map<uint8_t, ci::MidiUniqueId> m_muids{};

        // What each initiator said it can receive, so a reply to it is chunked to fit.
        std::map<uint32_t, uint32_t> m_initiatorMaximumSystemExclusiveSizes{};

        ci::MidiDeviceInfo m_deviceInfo{ nullptr };
        ci::MidiChannelList m_channelList{ nullptr };
        ci::MidiResourceList m_resourceList{ nullptr };

        std::map<std::wstring, ci::MidiProgramList> m_programLists{};
        std::map<std::string, std::string> m_resources{};

        struct ProfileSet
        {
            std::vector<ci::MidiProfileId> Enabled{};
            std::vector<ci::MidiProfileId> Disabled{};
        };

        std::map<uint8_t, ProfileSet> m_profiles{};

        // Resources an application said may be subscribed to, and who is subscribed to what. Keyed
        // by the identifier this responder assigned, which is what an update carries.
        std::set<std::wstring> m_subscribableResources{};

        struct DeviceSubscription
        {
            uint32_t InitiatorMuid{ 0 };
            ci::MidiUniqueId InitiatorId{ nullptr };
            std::wstring Resource{};
            std::wstring ResourceId{};

            // The group the subscription arrived on, and the local MUID it was addressed to.
            uint8_t Group{ 0 };
            ci::MidiUniqueId LocalId{ nullptr };
        };

        std::map<std::wstring, DeviceSubscription> m_subscribers{};

        using SubscriberList = std::vector<std::pair<std::wstring, DeviceSubscription>>;

        // Removes the subscribers to a resource. With matchResourceId false, every resource id
        // of that resource matches. The caller must hold m_lock.
        SubscriberList TakeSubscribersLocked(
            _In_ std::wstring const& resource,
            _In_ std::wstring const& resourceId,
            _In_ bool const matchResourceId);

        // Tells each subscriber its subscription has ended. Must be called without m_lock held.
        void SendSubscriptionEnd(_In_ SubscriberList const& ended) noexcept;

        // True when this responder has property exchange data to serve. The caller must hold m_lock.
        bool HasPropertyExchangeLocked() const noexcept;
        uint32_t m_nextSubscribeId{ 1 };
        std::atomic<uint8_t> m_nextRequestId{ 1 };

        // Subscription messages this responder sent that the initiator hasn't answered yet. A
        // Request ID isn't used again for that initiator while a message with it is unanswered.
        struct OutstandingUpdate
        {
            std::wstring SubscribeId{};
            uint64_t SentAt{ 0 };
        };

        // A subscription message waiting until its initiator can take another. A full update
        // reads the resource when it goes out, so it carries the data as it is then.
        struct HeldSubscriptionMessage
        {
            std::wstring SubscribeId{};
            DeviceSubscription Subscription{};
            bool IsEnd{ false };
        };

        struct InitiatorUpdates
        {
            ::WindowsMidiServicesCapabilityInquiry::RequestIdPool Pool{};
            std::map<uint8_t, OutstandingUpdate> Sent{};

            // M2-103-UM section 5.3: how many requests at once the initiator said it takes. 1,
            // the least any device supports, until it says.
            uint8_t Limit{ 1 };

            // Messages held until the initiator answers an earlier one, oldest first, and
            // whether one of them is going out now.
            std::deque<HeldSubscriptionMessage> Held{};
            bool HeldMessageGoingOut{ false };
        };

        std::map<uint32_t, InitiatorUpdates> m_outstandingUpdates{};

        // Takes a free Request ID for a subscription message to an initiator. Returns false when
        // the message has to be held instead: the initiator already has as many unanswered as
        // it takes, or messages are held for it. The caller must hold m_lock.
        bool TryAllocateUpdateRequestIdLocked(
            _In_ uint32_t const initiatorMuid,
            _In_ std::wstring const& subscribeId,
            _Out_ uint8_t& requestId);

        // Takes a Request ID unless the initiator already has as many unanswered as it takes.
        // The caller must hold m_lock.
        bool TryTakeUpdateSlotLocked(
            _Inout_ InitiatorUpdates& updates,
            _In_ std::wstring const& subscribeId,
            _In_ uint64_t const now,
            _Out_ uint8_t& requestId);

        // Gives up on messages that have waited too long for an answer, and returns how long
        // until the next one is given up on, or 0 when none is waiting. The caller must hold m_lock.
        static uint64_t ExpireUnansweredUpdatesLocked(_Inout_ InitiatorUpdates& updates, _In_ uint64_t const now) noexcept;

        // Frees a Request ID taken with TryAllocateUpdateRequestIdLocked. The caller must hold m_lock.
        void ReleaseUpdateRequestIdLocked(_In_ uint32_t const initiatorMuid, _In_ uint8_t const requestId) noexcept;

        // Matches a reply or NAK to a subscription message this responder sent. Returns true when
        // it was an answer to one of them.
        bool HandleSubscriptionAnswer(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        // Sends a full update or an end with a Request ID already taken for it, and frees the ID
        // when nothing went out. Must be called without m_lock held.
        bool SendSubscriptionMessage(
            _In_ std::wstring const& subscribeId,
            _In_ DeviceSubscription const& subscription,
            _In_ bool const isEnd,
            _In_ std::string const& data,
            _In_ uint8_t const requestId) noexcept;

        // Holds a message until its initiator can take it. A subscription has at most one held
        // message, and an end takes the place of a full update. The caller must hold m_lock.
        void HoldSubscriptionMessageLocked(
            _In_ std::wstring const& subscribeId,
            _In_ DeviceSubscription const& subscription,
            _In_ bool const isEnd);

        // Takes the next held message that can go out now, and a Request ID for it. When none
        // can, waitMilliseconds is how long until an unanswered message is given up on, or 0
        // when nothing is held. The caller must hold m_lock.
        bool TakeNextHeldMessageLocked(
            _Out_ uint32_t& initiatorMuid,
            _Out_ HeldSubscriptionMessage& message,
            _Out_ uint8_t& requestId,
            _Out_ uint64_t& waitMilliseconds);

        // The caller must hold m_lock.
        void ClearHeldSubscriptionMessagesLocked() noexcept;

        // Starts sending held messages, or wakes the sender that's waiting. Must be called
        // without m_lock held.
        void WakeHeldSubscriptionMessageSender() noexcept;

        // Sends held messages, oldest first, as initiators answer earlier ones or those go
        // unanswered too long. One runs at a time.
        winrt::fire_and_forget SendHeldSubscriptionMessages();

        bool m_heldMessageSenderRunning{ false };
        wil::unique_event_nothrow m_heldMessageSenderWake{};

        std::vector<uint8_t> m_incoming{};
        bool m_incomingIsOpen{ false };

        // One buffer per group, because System Exclusive on different groups can interleave.
        std::array<std::vector<uint8_t>, 16> m_incomingByGroup{};
        std::array<bool, 16> m_incomingIsOpenByGroup{};

        // Multi-chunk replies and updates still going out, so a NAK or Notify from the initiator
        // can stop them. The caller must hold m_lock.
        ::WindowsMidiServicesCapabilityInquiry::OutgoingTransferStops m_outgoingStops{};

        // Held for the whole of each Send, so the responder's own messages go out whole. A leaf
        // lock: nothing else is taken, and no event is raised, while it's held.
        std::mutex m_sendLock;

        // Answers a Get. Replies of more than one chunk go out from a background worker.
        void ServePropertyGet(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;

        // Sends a reply or update one chunk at a time, stopping when its entry in m_outgoingStops
        // is gone or the responder is disabled or detached. Removes its own entry when it ends.
        // Returns false when no chunk went out.
        bool SendChunksUntilStopped(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> const& messages,
            _In_ uint32_t const initiatorMuid,
            _In_ uint8_t const messageType,
            _In_ uint8_t const requestId,
            _In_ uint64_t const generation) noexcept;

        winrt::fire_and_forget SendReplyInBackground(
            _In_ foundation::Collections::IVector<midi2::MidiMessage64> messages,
            _In_ uint32_t const initiatorMuid,
            _In_ uint8_t const requestId,
            _In_ uint64_t const generation);

        // Stops what a NAK or a PE Notify from an initiator ends.
        void StopOutgoingTransfers(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        // True when the stored data of a resource can be paged: it has at least one value and
        // every value is a JSON array. The caller must hold m_lock.
        bool StoredResourceIsPagedLocked(_In_ std::wstring const& resource) const;

        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiCapabilityInquiryMessageReceivedEventArgs>> m_messageReceivedEvent;


        // ------------------------------------------------------------------ request handling

    public:
        bool SupportsRequestHandling() const noexcept;

        bool NakUnansweredInquiries() const noexcept;
        void NakUnansweredInquiries(_In_ bool const value) noexcept;

        winrt::event_token UnansweredInquiryReceived(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiUnansweredInquiryReceivedEventArgs> const& handler) noexcept;
        void UnansweredInquiryReceived(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token MuidInvalidated(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMuidInvalidatedEventArgs> const& handler) noexcept;
        void MuidInvalidated(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token ProfileChangeRequested(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiProfileChangeRequestedEventArgs> const& handler) noexcept;
        void ProfileChangeRequested(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token PropertySetRequested(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiPropertySetRequestedEventArgs> const& handler) noexcept;
        void PropertySetRequested(_In_ winrt::event_token const& token) noexcept;

        winrt::event_token MidiMessageReportRequested(
            _In_ foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMessageReportRequestedEventArgs> const& handler) noexcept;
        void MidiMessageReportRequested(_In_ winrt::event_token const& token) noexcept;

        bool AddProfile(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ bool const enabled,
            _In_ uint16_t const channelCount) noexcept;

        bool RemoveProfile(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId) noexcept;

        bool SetProfileEnabled(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ bool const enabled) noexcept;

        foundation::Collections::IVectorView<ci::MidiDeviceProfileState> GetProfiles() noexcept;

        bool SetProfileDetails(
            _In_ ci::MidiProfileAddress const& address,
            _In_ ci::MidiProfileId const& profileId,
            _In_ uint8_t const inquiryTarget,
            _In_ foundation::Collections::IIterable<uint8_t> const& targetData) noexcept;

        bool SetResourceCanSet(
            _In_ winrt::hstring const& resource,
            _In_ winrt::hstring const& canSet) noexcept;

        winrt::hstring GetResourceCanSet(_In_ winrt::hstring const& resource) noexcept;

        uint32_t ReceivablePropertySetMaximumSize() const noexcept;
        bool TrySetReceivablePropertySetMaximumSize(_In_ uint32_t const byteCount) noexcept;

        bool SetMidiMessageReportSupport(
            _In_ uint8_t const functionBlockNumber,
            _In_ midi2::MidiGroup const& group,
            _In_ uint16_t const channelsInUse,
            _In_ ci::MidiMessageReportSystemMessages const systemMessages,
            _In_ ci::MidiMessageReportChannelControllerMessages const channelControllerMessages,
            _In_ ci::MidiMessageReportNoteDataMessages const noteDataMessages) noexcept;

    private:
        // A local identity: the key into m_muids and the groups it answers on.
        struct LocalBlock
        {
            uint8_t Key{ 0 };
            ci::MidiUniqueId Muid{ nullptr };
            uint8_t FirstGroup{ 0 };
            uint8_t GroupCount{ 1 };

            // True when no blocks are declared and Key is a group index.
            bool IsImplicit{ false };
        };

        // The blocks that answer on a group, each with a MUID, drawing one where needed.
        std::vector<LocalBlock> EligibleBlocksFor(_In_ uint8_t const group) noexcept;

        // The eligible block on a group that owns a MUID. Returns false when there is none.
        bool TryFindLocalBlock(_In_ uint32_t const muid, _In_ uint8_t const group, _Out_ LocalBlock& block) noexcept;

        // True when a MUID is one this responder uses, on any group. Sets key when it is.
        bool IsLocalMuid(_In_ uint32_t const muid, _Out_ uint8_t& key) noexcept;

        // The first group of the block a key names. The caller must hold m_lock.
        uint8_t FirstGroupForKeyLocked(_In_ uint8_t const key) const noexcept;

        // The group a report about a function block goes out on.
        midi2::MidiGroup ReportGroupFor(_In_ uint8_t const functionBlockNumber) noexcept;

        // Retires a local MUID: drops the work tied to it, draws a replacement when asked to,
        // optionally sends Invalidate MUID for it on the given group, and raises MuidInvalidated.
        void RetireLocalMuid(
            _In_ uint8_t const key,
            _In_ uint32_t const expectedMuid,
            _In_ bool const replace,
            _In_ bool const sendInvalidate,
            _In_ uint8_t const group) noexcept;

        // Drops everything kept for a peer identity that went away. Returns true when there was
        // anything to drop.
        bool ForgetPeer(_In_ uint32_t const muid) noexcept;

        // Drops the subscriptions addressed to a retired local MUID. The caller must hold m_lock.
        void DropLocalWorkLocked(_In_ uint32_t const localMuid);

        // A fresh random MUID that differs from the one it replaces.
        static ci::MidiUniqueId NewMuidReplacing(_In_ ci::MidiUniqueId const& previous);

        void RaiseMuidInvalidated(
            _In_ ci::MidiUniqueId const& invalidated,
            _In_ ci::MidiUniqueId const& replacement,
            _In_ bool const isLocal,
            _In_ std::optional<uint8_t> const group,
            _In_ std::optional<uint8_t> const functionBlockNumber) noexcept;

        void RaiseMessageReceived(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

        // Handles a message after the addressing checks.
        void HandleAddressedMessage(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ internal::MidiTimestamp const timestamp) noexcept;

        bool HandleEndpointInquiryChecked(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group) noexcept;

        void SendNegativeAcknowledgment(
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ ci::MidiUniqueId const& localMuid,
            _In_ uint8_t const statusCode) noexcept;

        std::atomic<bool> m_nakUnansweredInquiries{ false };
        std::vector<InternalFunctionBlock> m_functionBlocks{};
        winrt::hstring m_endpointName{};

        // The Discovery Replies sent most recently, so a reflected copy is known as an echo and
        // not taken for another device using the same MUID.
        std::vector<std::vector<uint8_t>> m_sentDiscoveryReplies{};

        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiUnansweredInquiryReceivedEventArgs>> m_unansweredInquiryReceivedEvent;
        winrt::event<foundation::TypedEventHandler<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMuidInvalidatedEventArgs>> m_muidInvalidatedEvent;

        // The decision events keep their own handler lists, because winrt::event swallows a
        // handler's exception and a failing handler has to refuse.
        MidiCiDecisionHandlers<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiProfileChangeRequestedEventArgs> m_profileChangeRequestedHandlers{};
        MidiCiDecisionHandlers<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiPropertySetRequestedEventArgs> m_propertySetHandlers{};
        MidiCiDecisionHandlers<ci::MidiCapabilityInquiryDeviceResponder, ci::MidiMessageReportRequestedEventArgs> m_midiMessageReportRequestedHandlers{};


        // ------------------------------------------------------------------ managed profiles

        // Where a profile is registered. A missing group or channel is 0xFF.
        struct ProfileLocation
        {
            uint8_t Kind{ 0 };
            uint8_t Block{ 0 };
            uint8_t Group{ 0xFF };
            uint8_t Channel{ 0xFF };

            uint32_t Key() const noexcept
            {
                return (static_cast<uint32_t>(Kind) << 24) | (static_cast<uint32_t>(Block) << 16) |
                    (static_cast<uint32_t>(Group) << 8) | static_cast<uint32_t>(Channel);
            }
        };

        struct ManagedProfile
        {
            ProfileLocation Location{};

            // MidiProfileAddress has no setters, so it can be shared.
            ci::MidiProfileAddress Address{ nullptr };
            std::array<uint8_t, 5> Id{};
            bool Enabled{ false };
            uint16_t ChannelCount{ 0 };

            // Profile Details target data, by inquiry target.
            std::map<uint8_t, std::vector<uint8_t>> Details{};
        };

        // A report waiting to be sent, in the order the changes were made.
        struct ProfileReport
        {
            uint8_t MessageType{ 0 };
            uint8_t Group{ 0 };
            uint8_t DeviceId{ 0 };
            ci::MidiUniqueId SourceMuid{ nullptr };
            std::array<uint8_t, 5> Id{};
            uint16_t ChannelCount{ 0 };
        };

        // The location a profile message arriving on a group for a block is about. Returns false
        // for a reserved Device ID.
        static bool TryLocationForMessage(
            _In_ LocalBlock const& block,
            _In_ uint8_t const group,
            _In_ uint8_t const deviceId,
            _Out_ ProfileLocation& location) noexcept;

        // The location an application's address names. Returns false for a null address.
        static bool TryLocationForAddress(_In_ ci::MidiProfileAddress const& address, _Out_ ProfileLocation& location) noexcept;

        // Whether a location belongs to the declared blocks. The caller must hold m_lock.
        bool IsValidLocationLocked(_In_ ProfileLocation const& location) const noexcept;

        // The registration at a location with exactly this ID, or end. The caller must hold m_lock.
        std::vector<ManagedProfile>::iterator FindManagedProfileLocked(_In_ ProfileLocation const& location, _In_ std::array<uint8_t, 5> const& id);

        bool IsLocationInUseLocked(_In_ ProfileLocation const& location) const noexcept;

        // Queues the report for a registration's current state, or for an Added or Removed. The
        // caller must hold m_lock.
        void QueueProfileReportLocked(_In_ ManagedProfile const& profile, _In_ uint8_t const messageType);

        // Turns off any other level of the same profile and version at the same address, so two
        // levels are never enabled together. The caller must hold m_lock.
        void DisableOtherLevelsLocked(_In_ ManagedProfile const& profile);

        // Sends queued reports in order, without holding m_lock while sending.
        void SendQueuedProfileReports() noexcept;

        // The legacy list replies to a Profile Inquiry, with a whole-block inquiry answered in full.
        void HandleLegacyProfileInquiry(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;

        void HandleManagedProfileInquiry(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;
        void HandleManagedProfileChange(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;
        void HandleManagedProfileDetails(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;

        // Decides one Set Profile On or Off off the receive thread.
        winrt::fire_and_forget DecideProfileChange(
            _In_ ci::MidiCapabilityInquiryMessage message,
            _In_ midi2::MidiGroup group,
            _In_ LocalBlock block,
            _In_ ProfileLocation location,
            _In_ uint64_t arrived);

        std::vector<ManagedProfile> m_managedProfiles{};
        bool m_profilesAreManaged{ false };

        // Counts local changes, so a decision made while the application changed the same
        // registration doesn't overwrite it.
        uint64_t m_profileRevision{ 0 };

        std::deque<ProfileReport> m_profileReports{};
        bool m_profileReportsSending{ false };

        // Locations with a Set Profile On or Off being decided. One at a time per location.
        std::set<uint32_t> m_busyProfileLocations{};
        std::condition_variable m_profileLocationFreed{};


        // ------------------------------------------------------------------ managed Sets

        // One incoming Property Exchange Set, from its first chunk until the reply.
        struct IncomingSet
        {
            uint32_t Peer{ 0 };
            uint32_t Local{ 0 };
            uint8_t RequestId{ 0 };
            uint64_t Generation{ 0 };

            WindowsMidiServicesCapabilityInquiry::ChunkSequence Sequence{};
            winrt::hstring HeaderText{};
            json::JsonObject Header{ nullptr };
            std::vector<uint8_t> Body{};
            uint8_t Format{ 0 };

            // The receivable size when the first chunk arrived.
            size_t Limit{ 0 };

            uint64_t LastChunk{ 0 };

            // Answered or abandoned. Later chunks of the same request are ignored until it expires.
            bool Finished{ false };

            // Complete, and waiting for the application's decision.
            bool Deciding{ false };
        };

        // A complete, valid Set on its way to the application.
        struct PendingSet
        {
            uint64_t Key{ 0 };
            uint64_t Generation{ 0 };
            ci::MidiUniqueId Peer{ nullptr };
            ci::MidiUniqueId Local{ nullptr };
            midi2::MidiGroup Group{ nullptr };
            uint8_t RequestId{ 0 };
            uint16_t LastChunk{ 0 };
            uint64_t Arrived{ 0 };
            bool TimeoutWaitAllowed{ false };

            winrt::hstring Resource{};
            winrt::hstring ResourceId{};
            bool IsPartial{ false };

            // The value an SDK write would store, and the revision of the data it was made from.
            bool CanApply{ false };
            std::string NewValue{};
            uint64_t Revision{ 0 };

            ci::MidiPropertySetRequest Request{ nullptr };
        };

        static uint64_t IncomingSetKey(_In_ uint32_t const peer, _In_ uint32_t const local, _In_ uint8_t const requestId) noexcept;

        // Drops collectors that stopped receiving chunks. The caller must hold m_lock.
        void ExpireIncomingSetsLocked(_In_ uint64_t const now);

        // The canSet in force for a resource. The caller must hold m_lock.
        std::wstring EffectiveCanSetLocked(_In_ std::wstring const& resource) const;

        // Collects one chunk of a Set once the responder has opted in, and checks a complete one.
        void HandleManagedPropertySet(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;

        // Checks a complete Set. Returns 0 when it goes to the application, or the reply status.
        int32_t CheckPropertySet(
            _In_ IncomingSet const& incoming,
            _In_ ci::MidiCapabilityInquiryMessage const& message,
            _In_ midi2::MidiGroup const& group,
            _In_ LocalBlock const& block,
            _Inout_ PendingSet& pending) noexcept;

        // Ends a pending Set because its initiator sent a NAK for it. Returns true when one ended.
        bool RetireIncomingSetForNak(_In_ ci::MidiCapabilityInquiryMessage const& message) noexcept;

        void SendPropertySetReply(
            _In_ midi2::MidiGroup const& group,
            _In_ ci::MidiUniqueId const& local,
            _In_ ci::MidiUniqueId const& peer,
            _In_ uint8_t const requestId,
            _In_ int32_t const status,
            _In_ winrt::hstring const& statusMessage) noexcept;

        // Decides one Set off the receive thread, and replies.
        winrt::fire_and_forget DecidePropertySet(_In_ PendingSet pending);

        // Raises PropertySetRequested off the decision thread, so Timeout Wait still goes out
        // while a handler runs.
        winrt::fire_and_forget RaisePropertySetRequested(_In_ winrt::com_ptr<MidiPropertySetRequestedEventArgs> args);

        bool m_setsAreManaged{ false };

        // canSet by resource name. A resource that isn't here can't be set.
        std::map<std::wstring, std::wstring> m_canSet{};

        std::atomic<uint32_t> m_receivablePropertySetMaximumSize{ 256 * 1024 };

        std::map<uint64_t, IncomingSet> m_incomingSets{};
        uint64_t m_nextIncomingSetGeneration{ 1 };

        // The revision of each stored resource, by ResourceKey. Changed on every local write.
        std::map<std::string, uint64_t> m_resourceRevisions{};
        uint64_t m_resourceRevisionCounter{ 0 };

        // The message format each peer used in its most recent Discovery.
        std::map<uint32_t, uint8_t> m_peerDiscoveryFormats{};


        // ------------------------------------------------------------------ MIDI Message Reports

        // A report between its inquiry and the end of its output. Removing it stops the report.
        struct PendingReport
        {
            uint32_t Peer{ 0 };
            uint32_t Local{ 0 };
            uint8_t BlockKey{ 0 };
            bool IsImplicit{ false };
        };

        // Everything a report needs once it leaves the receive thread.
        struct ReportJob
        {
            uint64_t Id{ 0 };
            ci::MidiCapabilityInquiryMessage Request{ nullptr };
            midi2::MidiGroup Group{ nullptr };
            LocalBlock Block{};
            ::WindowsMidiServicesCapabilityInquiry::ReportRequest Parsed{};
            ::WindowsMidiServicesCapabilityInquiry::ReportScope Scope{};
            uint64_t Arrived{ 0 };

            // False for a report the SDK answers alone, with no state.
            bool AsksApplication{ false };
        };

        static uint16_t ReportRegistrationKey(_In_ uint8_t const functionBlockNumber, _In_ uint8_t const group) noexcept
        {
            return static_cast<uint16_t>((static_cast<uint16_t>(functionBlockNumber) << 8) | group);
        }

        // The registrations that apply to a block, at most one per group. The caller must hold m_lock.
        std::vector<::WindowsMidiServicesCapabilityInquiry::ReportRegistration> ReportRegistrationsForLocked(_In_ LocalBlock const& block) const;

        // True when some registration on the block promises at least one family. The caller must hold m_lock.
        bool HasReportableSupportLocked(_In_ LocalBlock const& block) const;

        // True when any registration promises at least one family. The caller must hold m_lock.
        bool HasAnyReportableSupportLocked() const;

        // Answers Process Inquiry Capabilities. Returns false when the block has no registration.
        bool HandleProcessInquiryCapabilities(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;

        // Answers a MIDI Message Report Inquiry. Returns false when the block has no registration.
        bool HandleMidiMessageReportInquiry(_In_ ci::MidiCapabilityInquiryMessage const& message, _In_ midi2::MidiGroup const& group, _In_ LocalBlock const& block) noexcept;

        // Decides one report off the receive thread, and sends it or a NAK.
        winrt::fire_and_forget RunMidiMessageReport(_In_ ReportJob job);

        winrt::fire_and_forget RaiseMidiMessageReportRequested(_In_ winrt::com_ptr<MidiMessageReportRequestedEventArgs> args);

        // True while the report is still wanted: same identities, same registration, still attached.
        bool IsReportCurrent(_In_ uint64_t const id) noexcept;

        void RemovePendingReport(_In_ uint64_t const id) noexcept;

        enum class ReportSendResult
        {
            Sent,

            // The report stopped being current. Nothing more goes out for it.
            Stale,

            Failed,
        };

        // Sends Begin, the state and End in whole units, as few connection calls as fit.
        ReportSendResult SendReport(
            _In_ ReportJob const& job,
            _In_ std::vector<uint32_t> const& stateWords,
            _In_ std::vector<uint8_t> const& stateWordCounts) noexcept;

        // Registrations by ReportRegistrationKey.
        std::map<uint16_t, ::WindowsMidiServicesCapabilityInquiry::ReportRegistration> m_reportRegistrations{};

        std::map<uint64_t, PendingReport> m_pendingReports{};
        uint64_t m_nextReportId{ 1 };

        // One report is written at a time, so two never interleave on the connection.
        std::mutex m_reportWriter{};
    };
}
