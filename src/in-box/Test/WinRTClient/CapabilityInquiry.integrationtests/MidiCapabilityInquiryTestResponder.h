// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// A device, for the session to talk to. It sits on the other end of a diagnostic loopback, decodes
// what arrives and answers it, which is the only way to test an initiator without hardware.
//
// It is deliberately simple-minded: it answers what a test tells it to answer, including answering
// wrongly or not at all, because half of what the session has to get right is what it does when a
// device misbehaves.
class MidiCapabilityInquiryTestResponder
{
public:

    MidiCapabilityInquiryTestResponder() = default;
    ~MidiCapabilityInquiryTestResponder() { Stop(); }

    void Start(
        winrt::Windows::Devices::Midi2::MidiEndpointConnection const& connection,
        uint32_t muid);

    void Stop();

    winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId Muid() const { return m_muid; }

    // What to answer a Discovery with. Silence means the session should report nothing found.
    void AnswerDiscovery(bool value) { m_answerDiscovery = value; }

    // The property data to hand back, and the reply header status to hand back with it. A test
    // that wants a device which declines sets the status to something other than 200.
    void SetResource(std::string const& resource, std::string const& body);
    void SetResourceStatus(int32_t value) { m_resourceStatus = value; }

    // Replaces the whole reply header to a Get with this JSON text, for a test that needs a header
    // the responder wouldn't write itself: no status, an encoding, a media type or a cache time.
    void SetReplyHeader(std::string const& headerJson);

    // Answer every property request with a negative acknowledgment instead of a reply.
    void AnswerWithNak(bool value) { m_answerWithNak = value; }

    // Answer nothing at all, so the session has to time out.
    void AnswerNothing(bool value) { m_answerNothing = value; }

    // Pretend to be a device with a small system exclusive buffer, which is what forces chunking.
    void SetReceivableMaximumSystemExclusiveSize(uint32_t value) { m_maximumSystemExclusiveSize = value; }

    // A paged list. The responder slices this itself according to the offset and limit it is sent,
    // and reports the total, exactly as a workstation would.
    void SetPagedEntries(std::vector<std::string> const& entries);

    void SetProfiles(
        std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId> const& enabled,
        std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId> const& disabled);

    // Sends a report nobody asked for, to prove the session raises it as an event.
    void SendProfileEnabledReport(
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId const& profileId,
        uint16_t channelCount);

    // Answer Discovery as a MIDI-CI version 1.1 device: version byte 0x01 and a reply that stops
    // after the receivable size, with no output path id and no function block number. That is what
    // most shipping capability inquiry hardware sends.
    void AnswerAsVersion11(bool value) { m_answerAsVersion11 = value; }

    // Sends Invalidate MUID for its own identifier, as a device does when it shuts down.
    void SendInvalidateMuid();

    // Refuse every subscription, which is what a device that does not support them does.
    void AcceptSubscriptions(bool value) { m_acceptSubscriptions = value; }

    // Pushes the current value of a resource to everyone subscribed to it, as a device would
    // after something on it changed. Returns how many subscribers were told.
    uint32_t NotifyResourceChanged(std::string const& resource);

    // Ends every subscription from the responder's side.
    uint32_t EndAllSubscriptions();

    uint32_t SubscriptionCount() const;

    uint32_t RequestCount() const { return m_requestCount; }

    // The header text of every subscription message that arrived, exactly as it was sent.
    std::vector<std::wstring> SubscriptionHeaderTexts() const;

    // Every message type this responder was handed, in arrival order, so a test can assert what
    // the session sent and in what order.
    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessageType>
        MessageLog() const;

    // What the last Discovery to arrive declared about the initiator, read straight out of the
    // payload. This is how a test checks that what an application set is what went on the wire.
    uint8_t LastInitiatorCategories() const { return m_lastInitiatorCategories; }
    uint32_t LastInitiatorReceivableSize() const { return m_lastInitiatorReceivableSize; }

    // Called with every message from the session before the responder answers it. Returning true
    // skips the normal answer, so a test can answer in its own way, late, or not at all.
    using MessageHook = std::function<bool(winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage const&)>;
    void SetMessageHook(MessageHook const& hook);

    // Every message this responder was handed, in arrival order, for a test that needs more than
    // the type.
    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage>
        ReceivedMessages() const;

    // The group each of those messages arrived on, in the same order.
    std::vector<uint8_t> ReceivedGroups() const;

    // How many Property Exchange requests at once the capabilities reply declares, and how long the
    // responder waits before sending that reply.
    void SetSimultaneousRequests(uint8_t value) { m_simultaneousRequests = value; }
    void SetCapabilitiesReplyDelay(uint32_t milliseconds) { m_capabilitiesReplyDelay = milliseconds; }

    // Runs an action on its own thread after a delay. Stop waits for every one of them.
    void Defer(uint32_t delayMilliseconds, std::function<void()> const& action);

    void Send(
        winrt::Windows::Foundation::Collections::IVector<winrt::Windows::Devices::Midi2::MidiMessage64> const& messages);

    // Packs raw seven bit system exclusive bytes, for a message the builder cannot produce.
    void SendRawSystemExclusive(std::vector<uint8_t> const& payload, uint8_t group = 0);

    // One Property Exchange chunk built by hand, so a test can send chunks out of order, a
    // chunk numbered 0, or a legacy Notify.
    void SendPropertyChunk(
        uint8_t messageType,
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId const& destination,
        uint8_t requestId,
        std::string const& headerJson,
        uint16_t chunkCount,
        uint16_t thisChunk,
        std::string const& data,
        uint8_t deviceId = 0x7F,
        uint8_t messageVersion = 0x02);

    // An ACK or NAK for a message from the session.
    void SendAcknowledgment(
        bool negative,
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId const& destination,
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessageType originalType,
        uint8_t statusCode,
        uint8_t statusData,
        std::vector<uint8_t> const& details);

    // The bytes SendPropertyChunk sends, for a test that puts several messages in one batch.
    std::vector<uint8_t> PropertyChunkPayload(
        uint8_t messageType,
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId const& destination,
        uint8_t requestId,
        std::string const& headerJson,
        uint16_t chunkCount,
        uint16_t thisChunk,
        std::string const& data,
        uint8_t deviceId = 0x7F,
        uint8_t messageVersion = 0x02) const;

    // The packets SendRawSystemExclusive sends.
    static std::vector<winrt::Windows::Devices::Midi2::MidiMessage64> PackSystemExclusive(
        std::vector<uint8_t> const& payload,
        uint8_t group = 0);

    // Sends packets in one call, so the other side reads them back to back.
    void SendPackets(std::vector<winrt::Windows::Devices::Midi2::MidiMessage64> const& packets);

private:

    void OnMessageReceived(
        winrt::Windows::Foundation::IInspectable const& sender,
        winrt::Windows::Devices::Midi2::MidiMessageReceivedEventArgs const& args);

    void HandleMessage(
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage const& message,
        uint8_t receivedGroup);

    void HandlePropertyGet(
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage const& message);

    void HandleSubscription(
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage const& message);

    winrt::Windows::Devices::Midi2::MidiEndpointConnection m_connection{ nullptr };
    winrt::event_token m_token{};

    // Revoking the handler doesn't wait for a callback that's already running, so Stop waits for
    // these to finish before the responder can be destroyed.
    std::atomic<bool> m_stopped{ false };
    std::atomic<uint32_t> m_callbacksInFlight{ 0 };

    winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId m_muid{ nullptr };

    std::atomic<bool> m_answerDiscovery{ true };
    std::atomic<bool> m_answerAsVersion11{ false };

    std::atomic<uint8_t> m_lastInitiatorCategories{ 0 };
    std::atomic<uint32_t> m_lastInitiatorReceivableSize{ 0 };
    std::atomic<bool> m_answerWithNak{ false };
    std::atomic<bool> m_answerNothing{ false };
    std::atomic<int32_t> m_resourceStatus{ 200 };
    std::atomic<uint32_t> m_maximumSystemExclusiveSize{ 512 };
    std::atomic<uint32_t> m_requestCount{ 0 };

    mutable std::mutex m_lock;

    std::map<std::string, std::string> m_resources{};
    std::vector<std::string> m_pagedEntries{};
    std::string m_replyHeader{};
    std::vector<std::wstring> m_subscriptionHeaderTexts{};

    std::atomic<bool> m_acceptSubscriptions{ true };

    struct TestSubscription
    {
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiUniqueId InitiatorMuid{ nullptr };
        std::string Resource{};
    };

    std::map<std::string, TestSubscription> m_subscriptions{};
    uint32_t m_nextSubscribeId{ 1 };
    uint8_t m_nextRequestId{ 1 };

    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId> m_enabledProfiles{};
    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiProfileId> m_disabledProfiles{};

    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessageType>
        m_messageLog{};

    std::vector<uint8_t> m_incoming{};
    bool m_incomingIsOpen{ false };

    std::atomic<uint8_t> m_simultaneousRequests{ 4 };
    std::atomic<uint32_t> m_capabilitiesReplyDelay{ 0 };

    MessageHook m_messageHook{};

    std::vector<winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquiryMessage>
        m_receivedMessages{};
    std::vector<uint8_t> m_receivedGroups{};

    std::mutex m_deferredLock;
    std::vector<std::thread> m_deferred{};
};
