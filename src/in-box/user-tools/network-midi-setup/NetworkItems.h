// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "PendingInvitationItem.g.h"
#include "RemoteHostItem.g.h"
#include "HostConnectionItem.g.h"
#include "KnownClientItem.g.h"
#include "RemoteClientSpeedItem.g.h"
#include "LocalHostItem.g.h"
#include "RtpRemoteHostItem.g.h"
#include "Midi1PortGroupItem.g.h"
#include "PageLayout.g.h"

#include "AppSettings.h"
#include "Midi1PortLayout.h"
#include "StringResources.h"

#include <chrono>

// The pages refresh from the service on a timer, so every row type raises property changed
// rather than being replaced. Nothing here throws: a failing notification must never take
// down a UI callback.
#define MIDI_NETSETUP_OBSERVABLE_ITEM()                                                        \
    public:                                                                                    \
        winrt::event_token PropertyChanged(                                                    \
            winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler)      \
        {                                                                                      \
            return m_propertyChanged.add(handler);                                             \
        }                                                                                      \
                                                                                               \
        void PropertyChanged(winrt::event_token const& token) noexcept                         \
        {                                                                                      \
            m_propertyChanged.remove(token);                                                   \
        }                                                                                      \
                                                                                               \
    private:                                                                                   \
        void RaisePropertyChanged(std::wstring_view const name) noexcept                       \
        {                                                                                      \
            try                                                                                \
            {                                                                                  \
                m_propertyChanged(                                                             \
                    *this,                                                                     \
                    winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventArgs{ name });       \
            }                                                                                  \
            catch (...)                                                                        \
            {                                                                                  \
            }                                                                                  \
        }                                                                                      \
                                                                                               \
        template <typename TValue>                                                             \
        bool UpdateField(TValue& field, TValue const& value, std::wstring_view const name) noexcept \
        {                                                                                      \
            if (field == value)                                                                \
            {                                                                                  \
                return false;                                                                  \
            }                                                                                  \
                                                                                               \
            field = value;                                                                     \
            RaisePropertyChanged(name);                                                        \
                                                                                               \
            return true;                                                                       \
        }                                                                                      \
                                                                                               \
        winrt::event<winrt::Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged{};

namespace winrt::midinetworksetup::implementation
{
    // The stored value is a file path, which will not bind to Image.Source. Null when it cannot
    // be loaded.
    inline winrt::Microsoft::UI::Xaml::Media::ImageSource EndpointImageSourceFromPath(_In_ winrt::hstring const& imagePath) noexcept
    {
        if (imagePath.empty())
        {
            return nullptr;
        }

        try
        {
            winrt::Windows::Foundation::Uri const uri{ L"file:///" + imagePath };

            std::wstring const path{ imagePath };

            // BitmapImage cannot render SVG, and the shipped endpoint art is SVG
            if (path.size() > 4 && _wcsicmp(path.c_str() + path.size() - 4, L".svg") == 0)
            {
                winrt::Microsoft::UI::Xaml::Media::Imaging::SvgImageSource svg{};

                svg.UriSource(uri);

                return svg;
            }

            winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap{};

            bitmap.DecodePixelHeight(72);
            bitmap.UriSource(uri);

            return bitmap;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    // Round trip latency over a rolling window, rendered as a filled sparkline. Shared by the
    // remote host rows and by the per-connection rows on the This PC page.
    //
    // The axis is real elapsed time rather than one step per sample: a refresh is also requested
    // by navigation, the Refresh button and settings changes, and a tick is skipped when the
    // previous refresh is still running, so a per-sample axis scrolls at an uneven rate.
    struct LatencyHistory
    {
        // how many polls' worth of history the window covers
        static constexpr size_t SampleCapacity = 100;

        // hard ceiling, in case something requests refreshes far faster than the poll interval
        static constexpr size_t MaxSamples = 400;

        winrt::Microsoft::UI::Xaml::Media::PointCollection LinePoints{ nullptr };
        winrt::Microsoft::UI::Xaml::Media::PointCollection FillPoints{ nullptr };
        winrt::hstring PeakText{};

        bool HasSamples() const noexcept { return !m_samples.empty(); }

        void Record(
            _In_ uint64_t const ticks,
            _In_ bool const isConnected,
            _In_ double const graphWidth,
            _In_ double const graphHeight) noexcept
        {
            if (!isConnected)
            {
                if (!m_samples.empty())
                {
                    m_samples.clear();
                    Rebuild(Clock::now(), graphWidth, graphHeight);
                }

                return;
            }

            auto const now = Clock::now();

            // Zero means the ping has not been answered yet. Carrying the previous value keeps a
            // gap from reading as a latency collapse to zero.
            auto const milliseconds = ticks == 0 ?
                (m_samples.empty() ? 0.0 : m_samples.back().second) :
                static_cast<double>(ticks) / 10000.0;

            m_samples.push_back({ now, milliseconds });

            auto const window = std::chrono::duration<double>{ WindowSeconds() };

            while (m_samples.size() > 1 && (now - m_samples.front().first) > window)
            {
                m_samples.pop_front();
            }

            while (m_samples.size() > MaxSamples)
            {
                m_samples.pop_front();
            }

            Rebuild(now, graphWidth, graphHeight);
        }

    private:
        using Clock = std::chrono::steady_clock;

        static double WindowSeconds() noexcept
        {
            auto const interval = ::midinetworksetup::AppSettings::Current().RefreshIntervalSeconds();

            return static_cast<double>(SampleCapacity) *
                static_cast<double>(interval == 0 ? 1 : interval);
        }

        void Rebuild(
            _In_ Clock::time_point const now,
            _In_ double const graphWidth,
            _In_ double const graphHeight) noexcept
        {
            try
            {
                winrt::Microsoft::UI::Xaml::Media::PointCollection line{};
                winrt::Microsoft::UI::Xaml::Media::PointCollection fill{};

                if (m_samples.empty())
                {
                    LinePoints = line;
                    FillPoints = fill;
                    PeakText = winrt::hstring{};

                    return;
                }

                auto const peak = std::max_element(
                    m_samples.begin(),
                    m_samples.end(),
                    [](auto const& left, auto const& right) { return left.second < right.second; })->second;

                // A flat trace at the very top would imply the scale means something absolute, so
                // the axis keeps a little headroom above the peak.
                auto const scale = peak > 0.0 ? peak * 1.15 : 1.0;

                // Logarithmic, because a single wake-from-idle spike is often two orders of
                // magnitude above the settled latency and would otherwise flatten the whole trace
                // onto the baseline. log1p keeps zero at the baseline instead of diverging.
                auto const scaleLog = std::log1p(scale);

                auto const window = WindowSeconds();

                for (auto const& sample : m_samples)
                {
                    auto const age = std::chrono::duration<double>{ now - sample.first }.count();

                    auto x = graphWidth - ((age / window) * graphWidth);

                    x = std::clamp(x, 0.0, graphWidth);

                    auto const normalized = scaleLog > 0.0 ?
                        std::clamp(std::log1p(sample.second) / scaleLog, 0.0, 1.0) : 0.0;

                    auto const y = graphHeight - (normalized * graphHeight);

                    line.Append(winrt::Windows::Foundation::Point{
                        static_cast<float>(x), static_cast<float>(y) });
                }

                for (auto const& point : line)
                {
                    fill.Append(point);
                }

                // close the area down to the baseline so the polygon fills under the trace
                fill.Append(winrt::Windows::Foundation::Point{
                    static_cast<float>(line.GetAt(line.Size() - 1).X), static_cast<float>(graphHeight) });

                fill.Append(winrt::Windows::Foundation::Point{
                    static_cast<float>(line.GetAt(0).X), static_cast<float>(graphHeight) });

                LinePoints = line;
                FillPoints = fill;

                PeakText = ::midinetworksetup::resources::FormatString(L"LatencyPeakFormat", peak);
            }
            catch (...)
            {
            }
        }

        std::deque<std::pair<Clock::time_point, double>> m_samples{};
    };

    struct Midi1PortGroupItem : Midi1PortGroupItemT<Midi1PortGroupItem>
    {
        Midi1PortGroupItem() = default;

        uint8_t GroupIndex() const noexcept { return m_groupIndex; }
        winrt::hstring GroupText() const noexcept { return m_groupText; }

        winrt::hstring Name() const noexcept { return m_name; }
        void Name(winrt::hstring const& value) noexcept { UpdateField(m_name, value, L"Name"); }

        bool HasInput() const noexcept { return m_hasInput; }
        void HasInput(bool const value) noexcept { UpdateField(m_hasInput, value, L"HasInput"); }

        bool HasOutput() const noexcept { return m_hasOutput; }
        void HasOutput(bool const value) noexcept { UpdateField(m_hasOutput, value, L"HasOutput"); }

        winrt::Microsoft::UI::Xaml::Visibility NameVisibility() const noexcept
        {
            return m_offerName ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::hstring NameAutomationName() const noexcept { return m_nameAutomationName; }
        winrt::hstring InputAutomationName() const noexcept { return m_inputAutomationName; }
        winrt::hstring OutputAutomationName() const noexcept { return m_outputAutomationName; }

        void InternalInitialize(
            _In_ Midi1PortGroupChoice const& choice,
            _In_ bool const offerName,
            _In_ winrt::hstring const& groupText,
            _In_ winrt::hstring const& nameAutomationName,
            _In_ winrt::hstring const& inputAutomationName,
            _In_ winrt::hstring const& outputAutomationName) noexcept
        {
            m_groupIndex = choice.GroupIndex;
            m_name = winrt::hstring{ choice.Name };
            m_hasInput = choice.HasInput;
            m_hasOutput = choice.HasOutput;
            m_offerName = offerName;
            m_groupText = groupText;
            m_nameAutomationName = nameAutomationName;
            m_inputAutomationName = inputAutomationName;
            m_outputAutomationName = outputAutomationName;
        }

    private:
        uint8_t m_groupIndex{ 0 };
        winrt::hstring m_groupText{};
        winrt::hstring m_name{};
        bool m_hasInput{ false };
        bool m_hasOutput{ false };
        bool m_offerName{ true };
        winrt::hstring m_nameAutomationName{};
        winrt::hstring m_inputAutomationName{};
        winrt::hstring m_outputAutomationName{};

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };

    struct PageLayout : PageLayoutT<PageLayout>
    {
        PageLayout() = default;

        static midinetworksetup::PageLayout Current();

        bool IsNarrow() const noexcept { return m_isNarrow; }

        winrt::Microsoft::UI::Xaml::Visibility WideVisibility() const noexcept
        {
            return m_isNarrow ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // Not in the IDL: only the window sets it
        void InternalSetNarrow(_In_ bool const isNarrow) noexcept
        {
            if (m_isNarrow == isNarrow)
            {
                return;
            }

            m_isNarrow = isNarrow;

            RaisePropertyChanged(L"IsNarrow");
            RaisePropertyChanged(L"WideVisibility");
        }

    private:
        bool m_isNarrow{ false };

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct PendingInvitationItem : PendingInvitationItemT<PendingInvitationItem>
    {
        PendingInvitationItem() = default;

        winrt::hstring HostId() const noexcept { return m_hostId; }
        winrt::hstring RemoteName() const noexcept { return m_remoteName; }
        winrt::hstring RemoteProductInstanceId() const noexcept { return m_remoteProductInstanceId; }
        bool IsRtpMidi() const noexcept { return m_isRtpMidi; }

        winrt::hstring Headline() const noexcept { return m_headline; }
        winrt::hstring Detail() const noexcept { return m_detail; }

        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool const value) noexcept { UpdateField(m_isBusy, value, L"IsBusy"); }

        void InternalInitialize(
            _In_ winrt::hstring const& hostId,
            _In_ winrt::hstring const& remoteName,
            _In_ winrt::hstring const& remoteProductInstanceId,
            _In_ bool const isRtpMidi = false) noexcept
        {
            m_hostId = hostId;
            m_remoteName = remoteName;
            m_remoteProductInstanceId = remoteProductInstanceId;
            m_isRtpMidi = isRtpMidi;
        }

        void InternalUpdateText(
            _In_ winrt::hstring const& headline,
            _In_ winrt::hstring const& detail) noexcept
        {
            UpdateField(m_headline, headline, L"Headline");
            UpdateField(m_detail, detail, L"Detail");
        }

    private:
        winrt::hstring m_hostId{};
        winrt::hstring m_remoteName{};
        winrt::hstring m_remoteProductInstanceId{};
        winrt::hstring m_headline{};
        winrt::hstring m_detail{};
        bool m_isRtpMidi{ false };
        bool m_isBusy{ false };

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct RemoteHostItem : RemoteHostItemT<RemoteHostItem>
    {
        RemoteHostItem() = default;

        winrt::hstring MatchKey() const noexcept { return m_matchKey; }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring SubtitleText() const noexcept { return m_subtitleText; }
        winrt::hstring ProductInstanceId() const noexcept { return m_productInstanceId; }
        winrt::hstring ProductInstanceIdLabel() const noexcept { return m_productInstanceIdLabel; }
        winrt::hstring AddressesText() const noexcept { return m_addressesText; }
        winrt::hstring DeviceId() const noexcept { return m_deviceId; }
        winrt::hstring ConnectAddress() const noexcept { return m_connectAddress; }
        uint16_t ConnectPort() const noexcept { return m_connectPort; }
        winrt::hstring StatusText() const noexcept { return m_statusText; }
        winrt::hstring StatisticsText() const noexcept { return m_statisticsText; }
        winrt::hstring EndpointDeviceId() const noexcept { return m_endpointDeviceId; }
        winrt::hstring ImagePath() const noexcept { return m_imagePath; }

        // built on first use: the stored value is a file path, which will not bind to Image.Source
        winrt::Microsoft::UI::Xaml::Media::ImageSource ImageSource() const noexcept
        {
            if (m_imageSource == nullptr)
            {
                m_imageSource = EndpointImageSourceFromPath(m_imagePath);
            }

            return m_imageSource;
        }
        winrt::hstring ClientId() const noexcept { return m_clientId; }

        bool IsConnected() const noexcept { return m_isConnected; }
        bool IsConfigured() const noexcept { return m_isConfigured; }
        winrt::hstring DisconnectLabel() const noexcept { return m_disconnectLabel; }
        bool IsAdvertised() const noexcept { return m_isAdvertised; }

        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool const value) noexcept
        {
            if (UpdateField(m_isBusy, value, L"IsBusy"))
            {
                RaiseButtonVisibilities();
            }
        }

        winrt::Microsoft::UI::Xaml::Visibility ConnectVisibility() const noexcept
        {
            return (!m_isConfigured && !m_isBusy) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        // a configured entry which is not in a session can be re-armed rather than recreated
        winrt::Microsoft::UI::Xaml::Visibility RetryVisibility() const noexcept
        {
            return (m_isConfigured && !m_isConnected && !m_isBusy) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility DisconnectVisibility() const noexcept
        {
            return (m_isConfigured && !m_isBusy) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        // Offered only when the saved device is missing from the network. Re-pointing an entry
        // whose device is present would just be a disguised way of connecting to something else.
        // Shown as "Relink" in the UI, deliberately not worded as connecting.
        winrt::Microsoft::UI::Xaml::Visibility ReassociateVisibility() const noexcept
        {
            return (m_isConfigured && !m_isAdvertised && !m_isBusy) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility NotAdvertisedVisibility() const noexcept
        {
            return m_isAdvertised ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility ConnectedBadgeVisibility() const noexcept
        {
            return m_isConnected ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility EndpointDeviceIdVisibility() const noexcept
        {
            return m_endpointDeviceId.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility ImageVisibility() const noexcept
        {
            return m_imagePath.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // A customization is matched on the endpoint's device instance id, which can only be read
        // from an endpoint that exists. Offering this earlier would have nothing to key it on.
        winrt::Microsoft::UI::Xaml::Visibility CustomizeVisibility() const noexcept
        {
            return (!m_endpointDeviceId.empty() && !m_isBusy) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::hstring SendSpeedText() const noexcept { return m_sendSpeedText; }
        uint32_t SendSpeedLimit() const noexcept { return m_sendSpeedLimit; }
        bool ReduceSendSpeedAutomatically() const noexcept { return m_reduceSendSpeedAutomatically; }
        bool SkipInBetweenValuesToCatchUp() const noexcept { return m_skipInBetweenValuesToCatchUp; }

        // the text is only filled in for a device this PC has an entry for
        winrt::Microsoft::UI::Xaml::Visibility SendSpeedVisibility() const noexcept
        {
            return m_sendSpeedText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // Only filled in for a saved entry which creates MIDI 1.0 ports, on a transport which can
        // name them
        winrt::hstring Midi1PortsText() const noexcept { return m_midi1PortsText; }

        winrt::Microsoft::UI::Xaml::Visibility Midi1PortsVisibility() const noexcept
        {
            return m_midi1PortsText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        void InternalUpdateMidi1Ports(_In_ winrt::hstring const& midi1PortsText) noexcept
        {
            if (UpdateField(m_midi1PortsText, midi1PortsText, L"Midi1PortsText"))
            {
                RaisePropertyChanged(L"Midi1PortsVisibility");
            }
        }

        // Network MIDI 2.0 only: why the entry isn't trying to connect. Empty hides the warning.
        winrt::hstring WarningText() const noexcept { return m_warningText; }
        bool IsWarningOpen() const noexcept { return !m_warningText.empty(); }

        void InternalUpdateWarning(_In_ winrt::hstring const& warningText) noexcept
        {
            if (UpdateField(m_warningText, warningText, L"WarningText"))
            {
                RaisePropertyChanged(L"IsWarningOpen");
            }
        }

        winrt::Microsoft::UI::Xaml::Visibility LatencyGraphVisibility() const noexcept
        {
            return m_latency.HasSamples() ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyLinePoints() const noexcept
        {
            return m_latency.LinePoints;
        }

        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyFillPoints() const noexcept
        {
            return m_latency.FillPoints;
        }

        winrt::hstring LatencyPeakText() const noexcept { return m_latency.PeakText; }

        void InternalInitialize(_In_ winrt::hstring const& matchKey) noexcept
        {
            m_matchKey = matchKey;
        }

        void InternalUpdateSendSpeed(
            _In_ uint32_t const sendSpeedLimit,
            _In_ bool const reduceSendSpeedAutomatically,
            _In_ bool const skipInBetweenValuesToCatchUp,
            _In_ winrt::hstring const& sendSpeedText) noexcept
        {
            UpdateField(m_sendSpeedLimit, sendSpeedLimit, L"SendSpeedLimit");
            UpdateField(m_reduceSendSpeedAutomatically, reduceSendSpeedAutomatically, L"ReduceSendSpeedAutomatically");
            UpdateField(m_skipInBetweenValuesToCatchUp, skipInBetweenValuesToCatchUp, L"SkipInBetweenValuesToCatchUp");

            if (UpdateField(m_sendSpeedText, sendSpeedText, L"SendSpeedText"))
            {
                RaisePropertyChanged(L"SendSpeedVisibility");
            }
        }

        void InternalUpdate(
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& subtitleText,
            _In_ winrt::hstring const& productInstanceId,
            _In_ winrt::hstring const& productInstanceIdLabel,
            _In_ winrt::hstring const& addressesText,
            _In_ winrt::hstring const& deviceId,
            _In_ winrt::hstring const& connectAddress,
            _In_ uint16_t const connectPort,
            _In_ winrt::hstring const& statusText,
            _In_ winrt::hstring const& statisticsText,
            _In_ winrt::hstring const& endpointDeviceId,
            _In_ winrt::hstring const& imagePath,
            _In_ winrt::hstring const& clientId,
            _In_ uint64_t const latencyTicks,
            _In_ bool const isConnected,
            _In_ bool const isConfigured,
            _In_ bool const isAdvertised,
            _In_ winrt::hstring const& disconnectLabel) noexcept
        {
            UpdateField(m_displayName, displayName, L"DisplayName");
            UpdateField(m_subtitleText, subtitleText, L"SubtitleText");
            UpdateField(m_productInstanceId, productInstanceId, L"ProductInstanceId");
            UpdateField(m_productInstanceIdLabel, productInstanceIdLabel, L"ProductInstanceIdLabel");
            UpdateField(m_addressesText, addressesText, L"AddressesText");
            UpdateField(m_deviceId, deviceId, L"DeviceId");
            UpdateField(m_connectAddress, connectAddress, L"ConnectAddress");
            UpdateField(m_connectPort, connectPort, L"ConnectPort");
            UpdateField(m_statusText, statusText, L"StatusText");
            UpdateField(m_statisticsText, statisticsText, L"StatisticsText");

            if (UpdateField(m_endpointDeviceId, endpointDeviceId, L"EndpointDeviceId"))
            {
                RaisePropertyChanged(L"EndpointDeviceIdVisibility");
                RaisePropertyChanged(L"CustomizeVisibility");
            }

            if (UpdateField(m_imagePath, imagePath, L"ImagePath"))
            {
                m_imageSource = nullptr;

                RaisePropertyChanged(L"ImageSource");
                RaisePropertyChanged(L"ImageVisibility");
            }

            UpdateField(m_clientId, clientId, L"ClientId");
            UpdateField(m_disconnectLabel, disconnectLabel, L"DisconnectLabel");

            auto const connectedChanged = UpdateField(m_isConnected, isConnected, L"IsConnected");
            auto const configuredChanged = UpdateField(m_isConfigured, isConfigured, L"IsConfigured");

            if (UpdateField(m_isAdvertised, isAdvertised, L"IsAdvertised"))
            {
                RaisePropertyChanged(L"NotAdvertisedVisibility");

                // the re-associate button only exists while the device is missing
                RaisePropertyChanged(L"ReassociateVisibility");
            }

            if (connectedChanged)
            {
                RaisePropertyChanged(L"ConnectedBadgeVisibility");
            }

            RecordLatencySample(latencyTicks, isConnected);

            if (connectedChanged || configuredChanged)
            {
                RaiseButtonVisibilities();
            }
        }

    private:
        // must match the sparkline's size in the remote host item template
        static constexpr double LatencyGraphWidth = 360.0;
        static constexpr double LatencyGraphHeight = 44.0;

        void RecordLatencySample(_In_ uint64_t const ticks, _In_ bool const isConnected) noexcept
        {
            m_latency.Record(ticks, isConnected, LatencyGraphWidth, LatencyGraphHeight);

            RaiseLatencyProperties();
        }

        void RaiseLatencyProperties() noexcept
        {
            RaisePropertyChanged(L"LatencyLinePoints");
            RaisePropertyChanged(L"LatencyFillPoints");
            RaisePropertyChanged(L"LatencyPeakText");
            RaisePropertyChanged(L"LatencyGraphVisibility");
        }

        void RaiseButtonVisibilities() noexcept
        {
            RaisePropertyChanged(L"ConnectVisibility");
            RaisePropertyChanged(L"RetryVisibility");
            RaisePropertyChanged(L"ReassociateVisibility");
            RaisePropertyChanged(L"DisconnectVisibility");
            RaisePropertyChanged(L"CustomizeVisibility");
        }

        winrt::hstring m_matchKey{};
        winrt::hstring m_displayName{};
        winrt::hstring m_subtitleText{};
        winrt::hstring m_productInstanceId{};
        winrt::hstring m_productInstanceIdLabel{};
        winrt::hstring m_addressesText{};
        winrt::hstring m_deviceId{};
        winrt::hstring m_connectAddress{};
        uint16_t m_connectPort{ 0 };
        winrt::hstring m_statusText{};
        winrt::hstring m_statisticsText{};

        LatencyHistory m_latency{};

        winrt::hstring m_endpointDeviceId{};
        winrt::hstring m_imagePath{};
        mutable winrt::Microsoft::UI::Xaml::Media::ImageSource m_imageSource{ nullptr };
        winrt::hstring m_clientId{};
        bool m_isConnected{ false };
        bool m_isConfigured{ false };
        winrt::hstring m_disconnectLabel{};
        bool m_isAdvertised{ false };
        bool m_isBusy{ false };

        winrt::hstring m_sendSpeedText{};
        uint32_t m_sendSpeedLimit{ 0 };
        bool m_reduceSendSpeedAutomatically{ false };
        bool m_skipInBetweenValuesToCatchUp{ true };

        winrt::hstring m_midi1PortsText{};
        winrt::hstring m_warningText{};

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct HostConnectionItem : HostConnectionItemT<HostConnectionItem>
    {
        HostConnectionItem() = default;

        winrt::hstring MatchKey() const noexcept { return m_matchKey; }
        winrt::hstring HostId() const noexcept { return m_hostId; }
        uint32_t ConnectionId() const noexcept { return m_connectionId; }

        // The name the remote sent, which may be empty where DisplayName is not. The host keys
        // remembered decisions and speeds on it.
        winrt::hstring RemoteName() const noexcept { return m_remoteName; }

        // which transport's host the connection belongs to
        bool IsRtpMidi() const noexcept { return m_isRtpMidi; }

        // What the host sends to this device at, and whether that was set for this device rather
        // than taken from the host. Read to fill in the speed dialog.
        uint32_t SendSpeedLimit() const noexcept { return m_sendSpeedLimit; }
        bool ReduceSendSpeedAutomatically() const noexcept { return m_reduceSendSpeedAutomatically; }
        bool SkipInBetweenValuesToCatchUp() const noexcept { return m_skipInBetweenValuesToCatchUp; }
        bool UsesOwnSendSpeed() const noexcept { return m_usesOwnSendSpeed; }

        winrt::hstring SendSpeedText() const noexcept { return m_sendSpeedText; }

        winrt::Microsoft::UI::Xaml::Visibility ChangeSendSpeedVisibility() const noexcept
        {
            return m_canChangeSendSpeed ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        // Whether this device has MIDI 1.0 ports of its own on the host, and what they are. Read
        // to fill in the ports dialog.
        bool HasOwnMidi1Ports() const noexcept { return m_hasOwnMidi1Ports; }
        Midi1PortLayout OwnMidi1Ports() const noexcept { return m_ownMidi1Ports; }

        winrt::hstring Midi1PortsText() const noexcept { return m_midi1PortsText; }

        winrt::Microsoft::UI::Xaml::Visibility Midi1PortsVisibility() const noexcept
        {
            return m_midi1PortsText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // like the speed, keyed on the device's name and product instance id together
        winrt::Microsoft::UI::Xaml::Visibility ChangeMidi1PortsVisibility() const noexcept
        {
            return (m_canChangeMidi1Ports && !m_midi1PortsText.empty()) ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        // An empty text hides the line, for a host which doesn't create MIDI 1.0 ports or a
        // transport which can't name them
        void InternalUpdateMidi1Ports(
            _In_ bool const hasOwnMidi1Ports,
            _In_ Midi1PortLayout const& ownMidi1Ports,
            _In_ bool const canChangeMidi1Ports,
            _In_ winrt::hstring const& midi1PortsText) noexcept
        {
            m_hasOwnMidi1Ports = hasOwnMidi1Ports;

            try
            {
                m_ownMidi1Ports = ownMidi1Ports;
            }
            catch (...)
            {
            }

            auto const textChanged = UpdateField(m_midi1PortsText, midi1PortsText, L"Midi1PortsText");
            auto const canChangeChanged = UpdateField(m_canChangeMidi1Ports, canChangeMidi1Ports, L"CanChangeMidi1Ports");

            if (textChanged)
            {
                RaisePropertyChanged(L"Midi1PortsVisibility");
            }

            if (textChanged || canChangeChanged)
            {
                RaisePropertyChanged(L"ChangeMidi1PortsVisibility");
            }
        }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring ProductInstanceId() const noexcept { return m_productInstanceId; }
        winrt::hstring AddressText() const noexcept { return m_addressText; }
        winrt::hstring StatusText() const noexcept { return m_statusText; }
        winrt::hstring StatisticsText() const noexcept { return m_statisticsText; }
        winrt::hstring EndpointDeviceId() const noexcept { return m_endpointDeviceId; }

        bool IsPendingApproval() const noexcept { return m_isPendingApproval; }

        // A network endpoint is bidirectional, so there is always something to watch once one
        // exists. It only exists while the session is up.
        winrt::Microsoft::UI::Xaml::Visibility MonitorVisibility() const noexcept
        {
            return m_endpointDeviceId.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility ConnectedBadgeVisibility() const noexcept
        {
            return m_isSessionActive ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility LatencyGraphVisibility() const noexcept
        {
            return m_latency.HasSamples() ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyLinePoints() const noexcept
        {
            return m_latency.LinePoints;
        }

        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyFillPoints() const noexcept
        {
            return m_latency.FillPoints;
        }

        winrt::hstring LatencyPeakText() const noexcept { return m_latency.PeakText; }

        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool const value) noexcept { UpdateField(m_isBusy, value, L"IsBusy"); }

        void InternalInitialize(
            _In_ winrt::hstring const& matchKey,
            _In_ winrt::hstring const& hostId,
            _In_ winrt::hstring const& productInstanceId,
            _In_ uint32_t const connectionId = 0,
            _In_ winrt::hstring const& remoteName = {},
            _In_ bool const isRtpMidi = false) noexcept
        {
            m_matchKey = matchKey;
            m_hostId = hostId;
            m_productInstanceId = productInstanceId;
            m_connectionId = connectionId;
            m_remoteName = remoteName;
            m_isRtpMidi = isRtpMidi;
        }

        void InternalUpdateSendSpeed(
            _In_ uint32_t const sendSpeedLimit,
            _In_ bool const reduceSendSpeedAutomatically,
            _In_ bool const skipInBetweenValuesToCatchUp,
            _In_ bool const usesOwnSendSpeed,
            _In_ bool const canChangeSendSpeed,
            _In_ winrt::hstring const& sendSpeedText) noexcept
        {
            m_sendSpeedLimit = sendSpeedLimit;
            m_reduceSendSpeedAutomatically = reduceSendSpeedAutomatically;
            m_skipInBetweenValuesToCatchUp = skipInBetweenValuesToCatchUp;
            m_usesOwnSendSpeed = usesOwnSendSpeed;

            UpdateField(m_sendSpeedText, sendSpeedText, L"SendSpeedText");

            if (UpdateField(m_canChangeSendSpeed, canChangeSendSpeed, L"CanChangeSendSpeed"))
            {
                RaisePropertyChanged(L"ChangeSendSpeedVisibility");
            }
        }

        void InternalUpdate(
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& addressText,
            _In_ winrt::hstring const& statusText,
            _In_ winrt::hstring const& statisticsText,
            _In_ winrt::hstring const& endpointDeviceId,
            _In_ uint64_t const latencyTicks,
            _In_ bool const isSessionActive,
            _In_ bool const isPendingApproval) noexcept
        {
            UpdateField(m_displayName, displayName, L"DisplayName");
            UpdateField(m_addressText, addressText, L"AddressText");
            UpdateField(m_statusText, statusText, L"StatusText");
            UpdateField(m_statisticsText, statisticsText, L"StatisticsText");
            UpdateField(m_isPendingApproval, isPendingApproval, L"IsPendingApproval");

            if (UpdateField(m_endpointDeviceId, endpointDeviceId, L"EndpointDeviceId"))
            {
                RaisePropertyChanged(L"MonitorVisibility");
            }

            if (UpdateField(m_isSessionActive, isSessionActive, L"IsSessionActive"))
            {
                RaisePropertyChanged(L"ConnectedBadgeVisibility");
            }

            m_latency.Record(latencyTicks, isSessionActive, LatencyGraphWidth, LatencyGraphHeight);

            RaisePropertyChanged(L"LatencyLinePoints");
            RaisePropertyChanged(L"LatencyFillPoints");
            RaisePropertyChanged(L"LatencyPeakText");
            RaisePropertyChanged(L"LatencyGraphVisibility");
        }

    private:
        // Narrower than the remote host rows: these sit nested inside a host card. Must match the
        // sparkline's size in the connection item template.
        static constexpr double LatencyGraphWidth = 240.0;
        static constexpr double LatencyGraphHeight = 32.0;

        winrt::hstring m_matchKey{};
        winrt::hstring m_hostId{};
        uint32_t m_connectionId{ 0 };
        winrt::hstring m_remoteName{};
        winrt::hstring m_displayName{};
        winrt::hstring m_productInstanceId{};
        winrt::hstring m_addressText{};
        winrt::hstring m_statusText{};
        winrt::hstring m_statisticsText{};
        winrt::hstring m_endpointDeviceId{};

        LatencyHistory m_latency{};

        bool m_isPendingApproval{ false };
        bool m_isSessionActive{ false };
        bool m_isBusy{ false };
        bool m_isRtpMidi{ false };

        winrt::hstring m_sendSpeedText{};
        uint32_t m_sendSpeedLimit{ 0 };
        bool m_reduceSendSpeedAutomatically{ false };
        bool m_skipInBetweenValuesToCatchUp{ true };
        bool m_usesOwnSendSpeed{ false };
        bool m_canChangeSendSpeed{ false };

        bool m_hasOwnMidi1Ports{ false };
        Midi1PortLayout m_ownMidi1Ports{};
        bool m_canChangeMidi1Ports{ false };
        winrt::hstring m_midi1PortsText{};

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct KnownClientItem : KnownClientItemT<KnownClientItem>
    {
        KnownClientItem() = default;

        winrt::hstring MatchKey() const noexcept { return m_matchKey; }
        winrt::hstring HostId() const noexcept { return m_hostId; }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring ProductInstanceId() const noexcept { return m_productInstanceId; }
        winrt::hstring DecisionText() const noexcept { return m_decisionText; }

        bool IsAllowed() const noexcept { return m_isAllowed; }

        void InternalInitialize(
            _In_ winrt::hstring const& matchKey,
            _In_ winrt::hstring const& hostId,
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& productInstanceId,
            _In_ winrt::hstring const& decisionText,
            _In_ bool const isAllowed) noexcept
        {
            m_matchKey = matchKey;
            m_hostId = hostId;
            m_displayName = displayName;
            m_productInstanceId = productInstanceId;
            m_decisionText = decisionText;
            m_isAllowed = isAllowed;
        }

    private:
        winrt::hstring m_matchKey{};
        winrt::hstring m_hostId{};
        winrt::hstring m_displayName{};
        winrt::hstring m_productInstanceId{};
        winrt::hstring m_decisionText{};
        bool m_isAllowed{ true };

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct RemoteClientSpeedItem : RemoteClientSpeedItemT<RemoteClientSpeedItem>
    {
        RemoteClientSpeedItem() = default;

        winrt::hstring MatchKey() const noexcept { return m_matchKey; }
        winrt::hstring HostId() const noexcept { return m_hostId; }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring ProductInstanceId() const noexcept { return m_productInstanceId; }
        winrt::hstring SendSpeedText() const noexcept { return m_sendSpeedText; }

        uint32_t SendSpeedLimit() const noexcept { return m_sendSpeedLimit; }
        bool ReduceSendSpeedAutomatically() const noexcept { return m_reduceSendSpeedAutomatically; }
        bool SkipInBetweenValuesToCatchUp() const noexcept { return m_skipInBetweenValuesToCatchUp; }

        bool IsRtpMidi() const noexcept { return m_isRtpMidi; }

        int32_t OfflineRetentionSeconds() const noexcept { return m_offlineRetentionSeconds; }
        winrt::hstring OfflineRetentionText() const noexcept { return m_offlineRetentionText; }
        bool IsKeptOffline() const noexcept { return m_isKeptOffline; }

        winrt::Microsoft::UI::Xaml::Visibility OfflineRetentionVisibility() const noexcept
        {
            return m_offlineRetentionText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility KeptOfflineVisibility() const noexcept
        {
            return m_isKeptOffline ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        // Called before the row is shown, like the ports below. An empty text hides the line.
        void InternalInitializeOfflineRetention(
            _In_ int32_t const offlineRetentionSeconds,
            _In_ winrt::hstring const& offlineRetentionText,
            _In_ bool const isKeptOffline) noexcept
        {
            m_offlineRetentionSeconds = offlineRetentionSeconds;
            m_offlineRetentionText = offlineRetentionText;
            m_isKeptOffline = isKeptOffline;
        }

        // the name the setting is keyed on, which may be empty where DisplayName is not
        winrt::hstring RemoteName() const noexcept { return m_remoteName; }

        // Network MIDI 2.0 only. An entry can be there only for its MIDI 1.0 ports, keeping the
        // host's speed.
        bool UsesHostSendSpeed() const noexcept { return m_usesHostSendSpeed; }
        bool HasOwnMidi1Ports() const noexcept { return m_hasOwnMidi1Ports; }
        Midi1PortLayout OwnMidi1Ports() const noexcept { return m_ownMidi1Ports; }

        winrt::hstring Midi1PortsText() const noexcept { return m_midi1PortsText; }

        winrt::Microsoft::UI::Xaml::Visibility Midi1PortsVisibility() const noexcept
        {
            return m_midi1PortsText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility UseHostSpeedVisibility() const noexcept
        {
            return m_usesHostSendSpeed ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        void InternalInitialize(
            _In_ winrt::hstring const& matchKey,
            _In_ winrt::hstring const& hostId,
            _In_ winrt::hstring const& remoteName,
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& productInstanceId,
            _In_ uint32_t const sendSpeedLimit,
            _In_ bool const reduceSendSpeedAutomatically,
            _In_ bool const skipInBetweenValuesToCatchUp,
            _In_ winrt::hstring const& sendSpeedText,
            _In_ bool const isRtpMidi) noexcept
        {
            m_matchKey = matchKey;
            m_hostId = hostId;
            m_remoteName = remoteName;
            m_displayName = displayName;
            m_productInstanceId = productInstanceId;
            m_sendSpeedLimit = sendSpeedLimit;
            m_reduceSendSpeedAutomatically = reduceSendSpeedAutomatically;
            m_skipInBetweenValuesToCatchUp = skipInBetweenValuesToCatchUp;
            m_sendSpeedText = sendSpeedText;
            m_isRtpMidi = isRtpMidi;
        }

        // Called before the row is shown, so there is nothing bound to it yet to raise changes
        // for. An empty text hides the ports line.
        void InternalInitializeMidi1Ports(
            _In_ bool const usesHostSendSpeed,
            _In_ bool const hasOwnMidi1Ports,
            _In_ Midi1PortLayout const& ownMidi1Ports,
            _In_ winrt::hstring const& midi1PortsText) noexcept
        {
            m_usesHostSendSpeed = usesHostSendSpeed;
            m_hasOwnMidi1Ports = hasOwnMidi1Ports;
            m_midi1PortsText = midi1PortsText;

            try
            {
                m_ownMidi1Ports = ownMidi1Ports;
            }
            catch (...)
            {
            }
        }

    private:
        winrt::hstring m_matchKey{};
        winrt::hstring m_hostId{};
        winrt::hstring m_remoteName{};
        winrt::hstring m_displayName{};
        winrt::hstring m_productInstanceId{};
        winrt::hstring m_sendSpeedText{};
        uint32_t m_sendSpeedLimit{ 0 };
        bool m_reduceSendSpeedAutomatically{ false };
        bool m_skipInBetweenValuesToCatchUp{ true };
        bool m_isRtpMidi{ false };

        int32_t m_offlineRetentionSeconds{ 0 };
        winrt::hstring m_offlineRetentionText{};
        bool m_isKeptOffline{ false };

        bool m_usesHostSendSpeed{ false };
        bool m_hasOwnMidi1Ports{ false };
        Midi1PortLayout m_ownMidi1Ports{};
        winrt::hstring m_midi1PortsText{};

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct LocalHostItem : LocalHostItemT<LocalHostItem>
    {
        LocalHostItem();

        winrt::hstring HostId() const noexcept { return m_hostId; }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring ServiceInstanceName() const noexcept { return m_serviceInstanceName; }
        winrt::hstring ProductInstanceId() const noexcept { return m_productInstanceId; }
        winrt::hstring AddressText() const noexcept { return m_addressText; }
        winrt::hstring PortText() const noexcept { return m_portText; }
        winrt::hstring StatusText() const noexcept { return m_statusText; }
        winrt::hstring PolicyText() const noexcept { return m_policyText; }
        winrt::hstring ConnectionCountText() const noexcept { return m_connectionCountText; }
        winrt::hstring StartStopLabel() const noexcept { return m_startStopLabel; }

        bool HasStarted() const noexcept { return m_hasStarted; }
        bool CreatesMidi1Ports() const noexcept { return m_createsMidi1Ports; }

        winrt::hstring NetworkAdapterText() const noexcept { return m_networkAdapterText; }
        winrt::hstring NetworkAdapterWarningText() const noexcept { return m_networkAdapterWarningText; }
        bool IsNetworkAdapterWarningOpen() const noexcept { return !m_networkAdapterWarningText.empty(); }

        winrt::hstring NetworkAdapterId() const noexcept { return m_networkAdapterId; }
        winrt::hstring NetworkAdapterName() const noexcept { return m_networkAdapterName; }
        bool AllowNetworkAdapterFallback() const noexcept { return m_allowNetworkAdapterFallback; }

        winrt::hstring SendSpeedText() const noexcept { return m_sendSpeedText; }
        uint32_t SendSpeedLimit() const noexcept { return m_sendSpeedLimit; }
        bool ReduceSendSpeedAutomatically() const noexcept { return m_reduceSendSpeedAutomatically; }
        bool SkipInBetweenValuesToCatchUp() const noexcept { return m_skipInBetweenValuesToCatchUp; }

        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool const value) noexcept { UpdateField(m_isBusy, value, L"IsBusy"); }

        winrt::Microsoft::UI::Xaml::Visibility NoConnectionsVisibility() const noexcept
        {
            return m_connections.Size() == 0 ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility NoKnownClientsVisibility() const noexcept
        {
            return m_knownClients.Size() == 0 ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        winrt::Microsoft::UI::Xaml::Visibility KnownClientsVisibility() const noexcept
        {
            return m_knownClients.Size() == 0 ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Microsoft::UI::Xaml::Visibility RemoteClientSpeedsVisibility() const noexcept
        {
            return m_remoteClientSpeeds.Size() == 0 ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::HostConnectionItem> Connections() const noexcept
        {
            return m_connections;
        }

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::KnownClientItem> KnownClients() const noexcept
        {
            return m_knownClients;
        }

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::RemoteClientSpeedItem> RemoteClientSpeeds() const noexcept
        {
            return m_remoteClientSpeeds;
        }

        void InternalInitialize(_In_ winrt::hstring const& hostId) noexcept
        {
            m_hostId = hostId;
        }

        void InternalUpdate(
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& serviceInstanceName,
            _In_ winrt::hstring const& productInstanceId,
            _In_ winrt::hstring const& addressText,
            _In_ winrt::hstring const& portText,
            _In_ winrt::hstring const& statusText,
            _In_ winrt::hstring const& policyText,
            _In_ winrt::hstring const& connectionCountText,
            _In_ winrt::hstring const& startStopLabel,
            _In_ bool const hasStarted,
            _In_ bool const createsMidi1Ports) noexcept
        {
            UpdateField(m_displayName, displayName, L"DisplayName");
            UpdateField(m_serviceInstanceName, serviceInstanceName, L"ServiceInstanceName");
            UpdateField(m_productInstanceId, productInstanceId, L"ProductInstanceId");
            UpdateField(m_addressText, addressText, L"AddressText");
            UpdateField(m_portText, portText, L"PortText");
            UpdateField(m_statusText, statusText, L"StatusText");
            UpdateField(m_policyText, policyText, L"PolicyText");
            UpdateField(m_connectionCountText, connectionCountText, L"ConnectionCountText");
            UpdateField(m_startStopLabel, startStopLabel, L"StartStopLabel");
            UpdateField(m_hasStarted, hasStarted, L"HasStarted");
            UpdateField(m_createsMidi1Ports, createsMidi1Ports, L"CreatesMidi1Ports");
        }

        void InternalUpdateNetworkAdapter(
            _In_ winrt::hstring const& networkAdapterId,
            _In_ winrt::hstring const& networkAdapterName,
            _In_ bool const allowNetworkAdapterFallback,
            _In_ winrt::hstring const& networkAdapterText,
            _In_ winrt::hstring const& networkAdapterWarningText) noexcept
        {
            UpdateField(m_networkAdapterId, networkAdapterId, L"NetworkAdapterId");
            UpdateField(m_networkAdapterName, networkAdapterName, L"NetworkAdapterName");
            UpdateField(m_allowNetworkAdapterFallback, allowNetworkAdapterFallback, L"AllowNetworkAdapterFallback");
            UpdateField(m_networkAdapterText, networkAdapterText, L"NetworkAdapterText");

            if (m_networkAdapterWarningText != networkAdapterWarningText)
            {
                m_networkAdapterWarningText = networkAdapterWarningText;

                RaisePropertyChanged(L"NetworkAdapterWarningText");
                RaisePropertyChanged(L"IsNetworkAdapterWarningOpen");
            }
        }

        void InternalUpdateSendSpeed(
            _In_ uint32_t const sendSpeedLimit,
            _In_ bool const reduceSendSpeedAutomatically,
            _In_ bool const skipInBetweenValuesToCatchUp,
            _In_ winrt::hstring const& sendSpeedText) noexcept
        {
            UpdateField(m_sendSpeedLimit, sendSpeedLimit, L"SendSpeedLimit");
            UpdateField(m_reduceSendSpeedAutomatically, reduceSendSpeedAutomatically, L"ReduceSendSpeedAutomatically");
            UpdateField(m_skipInBetweenValuesToCatchUp, skipInBetweenValuesToCatchUp, L"SkipInBetweenValuesToCatchUp");
            UpdateField(m_sendSpeedText, sendSpeedText, L"SendSpeedText");
        }

        // Network MIDI 2.0 only: what each device gets unless it has ports of its own. Read to
        // fill in the ports dialog.
        Midi1PortLayout Midi1Ports() const noexcept { return m_midi1Ports; }

        winrt::hstring Midi1PortsText() const noexcept { return m_midi1PortsText; }

        winrt::Microsoft::UI::Xaml::Visibility Midi1PortsVisibility() const noexcept
        {
            return m_midi1PortsText.empty() ?
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed :
                winrt::Microsoft::UI::Xaml::Visibility::Visible;
        }

        // An empty text hides the line, for a host which doesn't create MIDI 1.0 ports or a
        // transport which can't name them
        void InternalUpdateMidi1Ports(
            _In_ Midi1PortLayout const& midi1Ports,
            _In_ winrt::hstring const& midi1PortsText) noexcept
        {
            try
            {
                m_midi1Ports = midi1Ports;
            }
            catch (...)
            {
            }

            if (UpdateField(m_midi1PortsText, midi1PortsText, L"Midi1PortsText"))
            {
                RaisePropertyChanged(L"Midi1PortsVisibility");
            }
        }

        // Network MIDI 2.0 only: the second sessions the host turned away recently, one per line
        winrt::hstring RefusalsText() const noexcept { return m_refusalsText; }

        bool IsRefusalsWarningOpen() const noexcept { return !m_refusalsText.empty(); }

        void InternalUpdateRefusals(_In_ winrt::hstring const& refusalsText) noexcept
        {
            if (UpdateField(m_refusalsText, refusalsText, L"RefusalsText"))
            {
                RaisePropertyChanged(L"IsRefusalsWarningOpen");
            }
        }

        // the empty state placeholders are computed from the collections, so they only change
        // when something is added or removed
        void InternalRaiseEmptyStateChanged() noexcept
        {
            RaisePropertyChanged(L"NoConnectionsVisibility");
            RaisePropertyChanged(L"NoKnownClientsVisibility");
            RaisePropertyChanged(L"KnownClientsVisibility");
            RaisePropertyChanged(L"RemoteClientSpeedsVisibility");
        }

    private:
        winrt::hstring m_hostId{};
        winrt::hstring m_displayName{};
        winrt::hstring m_serviceInstanceName{};
        winrt::hstring m_productInstanceId{};
        winrt::hstring m_addressText{};
        winrt::hstring m_portText{};
        winrt::hstring m_statusText{};
        winrt::hstring m_policyText{};
        winrt::hstring m_connectionCountText{};
        winrt::hstring m_startStopLabel{};
        bool m_hasStarted{ false };
        bool m_createsMidi1Ports{ false };
        bool m_isBusy{ false };

        winrt::hstring m_networkAdapterId{};
        winrt::hstring m_networkAdapterName{};
        bool m_allowNetworkAdapterFallback{ true };
        winrt::hstring m_networkAdapterText{};
        winrt::hstring m_networkAdapterWarningText{};

        winrt::hstring m_sendSpeedText{};
        uint32_t m_sendSpeedLimit{ 0 };
        bool m_reduceSendSpeedAutomatically{ false };
        bool m_skipInBetweenValuesToCatchUp{ true };

        Midi1PortLayout m_midi1Ports{};
        winrt::hstring m_midi1PortsText{};

        winrt::hstring m_refusalsText{};

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::HostConnectionItem> m_connections{
            winrt::single_threaded_observable_vector<midinetworksetup::HostConnectionItem>() };

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::KnownClientItem> m_knownClients{
            winrt::single_threaded_observable_vector<midinetworksetup::KnownClientItem>() };

        winrt::Windows::Foundation::Collections::IObservableVector<midinetworksetup::RemoteClientSpeedItem> m_remoteClientSpeeds{
            winrt::single_threaded_observable_vector<midinetworksetup::RemoteClientSpeedItem>() };

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };


    struct RtpRemoteHostItem : RtpRemoteHostItemT<RtpRemoteHostItem>
    {
        RtpRemoteHostItem() = default;

        winrt::hstring MatchKey() const noexcept { return m_matchKey; }

        winrt::hstring DisplayName() const noexcept { return m_displayName; }
        winrt::hstring SubtitleText() const noexcept { return m_subtitleText; }
        winrt::hstring HostName() const noexcept { return m_hostName; }
        winrt::hstring AddressesText() const noexcept { return m_addressesText; }
        winrt::hstring ServiceInstanceName() const noexcept { return m_serviceInstanceName; }
        winrt::hstring ConnectAddress() const noexcept { return m_connectAddress; }
        uint16_t ConnectPort() const noexcept { return m_connectPort; }
        winrt::hstring StatusText() const noexcept { return m_statusText; }
        winrt::hstring StatisticsText() const noexcept { return m_statisticsText; }
        winrt::hstring EndpointDeviceId() const noexcept { return m_endpointDeviceId; }
        winrt::hstring ImagePath() const noexcept { return m_imagePath; }

        winrt::Microsoft::UI::Xaml::Media::ImageSource ImageSource() const noexcept
        {
            if (m_imageSource == nullptr)
            {
                m_imageSource = EndpointImageSourceFromPath(m_imagePath);
            }

            return m_imageSource;
        }

        winrt::hstring ClientId() const noexcept { return m_clientId; }

        bool IsConnected() const noexcept { return m_isConnected; }
        bool IsConfigured() const noexcept { return m_isConfigured; }
        bool IsAdvertised() const noexcept { return m_isAdvertised; }
        bool AlsoOffersNetworkMidi2() const noexcept { return m_alsoOffersNetworkMidi2; }
        winrt::hstring DisconnectLabel() const noexcept { return m_disconnectLabel; }

        bool IsBusy() const noexcept { return m_isBusy; }
        void IsBusy(bool const value) noexcept
        {
            if (UpdateField(m_isBusy, value, L"IsBusy"))
            {
                RaiseButtonVisibilities();
            }
        }

        winrt::Microsoft::UI::Xaml::Visibility ConnectVisibility() const noexcept
        {
            return VisibleIf(!m_isConfigured && !m_isBusy);
        }

        // Reconnects the saved entry. It also covers an entry which is still retrying on its own,
        // so a device which has just been switched back on does not have to wait for the retry.
        winrt::Microsoft::UI::Xaml::Visibility RetryVisibility() const noexcept
        {
            return VisibleIf(m_isConfigured && !m_isConnected && !m_isBusy);
        }

        winrt::Microsoft::UI::Xaml::Visibility DisconnectVisibility() const noexcept
        {
            return VisibleIf(m_isConfigured && !m_isBusy);
        }

        winrt::Microsoft::UI::Xaml::Visibility NotAdvertisedVisibility() const noexcept
        {
            return VisibleIf(!m_isAdvertised);
        }

        winrt::Microsoft::UI::Xaml::Visibility NetworkMidi2Visibility() const noexcept
        {
            return VisibleIf(m_alsoOffersNetworkMidi2);
        }

        winrt::Microsoft::UI::Xaml::Visibility ConnectedBadgeVisibility() const noexcept
        {
            return VisibleIf(m_isConnected);
        }

        winrt::Microsoft::UI::Xaml::Visibility EndpointDeviceIdVisibility() const noexcept
        {
            return VisibleIf(!m_endpointDeviceId.empty());
        }

        winrt::Microsoft::UI::Xaml::Visibility ImageVisibility() const noexcept
        {
            return VisibleIf(!m_imagePath.empty());
        }

        winrt::Microsoft::UI::Xaml::Visibility CustomizeVisibility() const noexcept
        {
            return VisibleIf(!m_endpointDeviceId.empty() && !m_isBusy);
        }

        winrt::hstring SendSpeedText() const noexcept { return m_sendSpeedText; }
        uint32_t SendSpeedLimit() const noexcept { return m_sendSpeedLimit; }
        bool SkipInBetweenValuesToCatchUp() const noexcept { return m_skipInBetweenValuesToCatchUp; }

        // the text is only filled in for a session this PC has an entry for
        winrt::Microsoft::UI::Xaml::Visibility SendSpeedVisibility() const noexcept
        {
            return VisibleIf(!m_sendSpeedText.empty());
        }

        void InternalUpdateSendSpeed(
            _In_ uint32_t const sendSpeedLimit,
            _In_ bool const skipInBetweenValuesToCatchUp,
            _In_ winrt::hstring const& sendSpeedText) noexcept
        {
            UpdateField(m_sendSpeedLimit, sendSpeedLimit, L"SendSpeedLimit");
            UpdateField(m_skipInBetweenValuesToCatchUp, skipInBetweenValuesToCatchUp, L"SkipInBetweenValuesToCatchUp");

            if (UpdateField(m_sendSpeedText, sendSpeedText, L"SendSpeedText"))
            {
                RaisePropertyChanged(L"SendSpeedVisibility");
            }
        }

        // Order must match the ComboBoxItems in MainWindow.xaml
        static int32_t OfflineRetentionSecondsFromIndex(_In_ int32_t const index) noexcept
        {
            switch (index)
            {
            case 0: return -1;      // keep the endpoint always
            case 1: return 0;       // remove it as soon as the device goes away
            case 2: return 30;
            case 3: return 300;
            default: return 0;
            }
        }

        // A duration set from the console, PowerShell or the API which is not one of the choices
        // shows no selection rather than being rounded to one of them
        static int32_t OfflineRetentionIndexFromSeconds(_In_ int32_t const seconds) noexcept
        {
            switch (seconds)
            {
            case -1: return 0;
            case 0: return 1;
            case 30: return 2;
            case 300: return 3;
            default: return -1;
            }
        }

        int32_t OfflineRetentionIndex() const noexcept { return OfflineRetentionIndexFromSeconds(m_offlineRetentionSeconds); }
        winrt::hstring OfflineRetentionText() const noexcept { return m_offlineRetentionText; }

        winrt::Microsoft::UI::Xaml::Visibility OfflineRetentionVisibility() const noexcept
        {
            return VisibleIf(m_hasOfflineRetention);
        }

        void InternalUpdateOfflineRetention(
            _In_ int32_t const seconds,
            _In_ winrt::hstring const& text,
            _In_ bool const hasEntry) noexcept
        {
            if (m_offlineRetentionSeconds != seconds)
            {
                m_offlineRetentionSeconds = seconds;
                RaisePropertyChanged(L"OfflineRetentionIndex");
            }

            UpdateField(m_offlineRetentionText, text, L"OfflineRetentionText");
            UpdateField(m_hasOfflineRetention, hasEntry, L"OfflineRetentionVisibility");
        }

        // Puts a choice the service did not take back to what it holds, in whichever row shows
        // this device by now
        void InternalRefreshOfflineRetention() noexcept
        {
            RaisePropertyChanged(L"OfflineRetentionIndex");
        }

        winrt::Microsoft::UI::Xaml::Visibility LatencyGraphVisibility() const noexcept
        {
            return VisibleIf(m_latency.HasSamples());
        }

        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyLinePoints() const noexcept { return m_latency.LinePoints; }
        winrt::Microsoft::UI::Xaml::Media::PointCollection LatencyFillPoints() const noexcept { return m_latency.FillPoints; }
        winrt::hstring LatencyPeakText() const noexcept { return m_latency.PeakText; }

        void InternalInitialize(_In_ winrt::hstring const& matchKey) noexcept
        {
            m_matchKey = matchKey;
        }

        void InternalUpdate(
            _In_ winrt::hstring const& displayName,
            _In_ winrt::hstring const& subtitleText,
            _In_ winrt::hstring const& hostName,
            _In_ winrt::hstring const& addressesText,
            _In_ winrt::hstring const& serviceInstanceName,
            _In_ winrt::hstring const& connectAddress,
            _In_ uint16_t const connectPort,
            _In_ winrt::hstring const& statusText,
            _In_ winrt::hstring const& statisticsText,
            _In_ winrt::hstring const& endpointDeviceId,
            _In_ winrt::hstring const& imagePath,
            _In_ winrt::hstring const& clientId,
            _In_ uint64_t const latencyTicks,
            _In_ bool const isConnected,
            _In_ bool const isConfigured,
            _In_ bool const isAdvertised,
            _In_ bool const alsoOffersNetworkMidi2,
            _In_ winrt::hstring const& disconnectLabel) noexcept
        {
            UpdateField(m_displayName, displayName, L"DisplayName");
            UpdateField(m_subtitleText, subtitleText, L"SubtitleText");
            UpdateField(m_hostName, hostName, L"HostName");
            UpdateField(m_addressesText, addressesText, L"AddressesText");
            UpdateField(m_serviceInstanceName, serviceInstanceName, L"ServiceInstanceName");
            UpdateField(m_connectAddress, connectAddress, L"ConnectAddress");
            UpdateField(m_connectPort, connectPort, L"ConnectPort");
            UpdateField(m_statusText, statusText, L"StatusText");
            UpdateField(m_statisticsText, statisticsText, L"StatisticsText");

            if (UpdateField(m_endpointDeviceId, endpointDeviceId, L"EndpointDeviceId"))
            {
                RaisePropertyChanged(L"EndpointDeviceIdVisibility");
                RaisePropertyChanged(L"CustomizeVisibility");
            }

            if (UpdateField(m_imagePath, imagePath, L"ImagePath"))
            {
                m_imageSource = nullptr;

                RaisePropertyChanged(L"ImageSource");
                RaisePropertyChanged(L"ImageVisibility");
            }

            UpdateField(m_clientId, clientId, L"ClientId");
            UpdateField(m_disconnectLabel, disconnectLabel, L"DisconnectLabel");

            auto const connectedChanged = UpdateField(m_isConnected, isConnected, L"IsConnected");
            auto const configuredChanged = UpdateField(m_isConfigured, isConfigured, L"IsConfigured");

            if (UpdateField(m_isAdvertised, isAdvertised, L"IsAdvertised"))
            {
                RaisePropertyChanged(L"NotAdvertisedVisibility");
            }

            if (UpdateField(m_alsoOffersNetworkMidi2, alsoOffersNetworkMidi2, L"AlsoOffersNetworkMidi2"))
            {
                RaisePropertyChanged(L"NetworkMidi2Visibility");
            }

            if (connectedChanged)
            {
                RaisePropertyChanged(L"ConnectedBadgeVisibility");
            }

            m_latency.Record(latencyTicks, isConnected, LatencyGraphWidth, LatencyGraphHeight);

            RaisePropertyChanged(L"LatencyLinePoints");
            RaisePropertyChanged(L"LatencyFillPoints");
            RaisePropertyChanged(L"LatencyPeakText");
            RaisePropertyChanged(L"LatencyGraphVisibility");

            if (connectedChanged || configuredChanged)
            {
                RaiseButtonVisibilities();
            }
        }

    private:
        // must match the sparkline's size in the RTP-MIDI device template
        static constexpr double LatencyGraphWidth = 360.0;
        static constexpr double LatencyGraphHeight = 44.0;

        static winrt::Microsoft::UI::Xaml::Visibility VisibleIf(_In_ bool const visible) noexcept
        {
            return visible ?
                winrt::Microsoft::UI::Xaml::Visibility::Visible :
                winrt::Microsoft::UI::Xaml::Visibility::Collapsed;
        }

        void RaiseButtonVisibilities() noexcept
        {
            RaisePropertyChanged(L"ConnectVisibility");
            RaisePropertyChanged(L"RetryVisibility");
            RaisePropertyChanged(L"DisconnectVisibility");
            RaisePropertyChanged(L"CustomizeVisibility");
        }

        winrt::hstring m_matchKey{};
        winrt::hstring m_displayName{};
        winrt::hstring m_subtitleText{};
        winrt::hstring m_hostName{};
        winrt::hstring m_addressesText{};
        winrt::hstring m_serviceInstanceName{};
        winrt::hstring m_connectAddress{};
        uint16_t m_connectPort{ 0 };
        winrt::hstring m_statusText{};
        winrt::hstring m_statisticsText{};
        winrt::hstring m_endpointDeviceId{};
        winrt::hstring m_imagePath{};
        mutable winrt::Microsoft::UI::Xaml::Media::ImageSource m_imageSource{ nullptr };
        winrt::hstring m_clientId{};
        winrt::hstring m_disconnectLabel{};

        winrt::hstring m_sendSpeedText{};
        uint32_t m_sendSpeedLimit{ 0 };
        bool m_skipInBetweenValuesToCatchUp{ true };

        int32_t m_offlineRetentionSeconds{ 0 };
        winrt::hstring m_offlineRetentionText{};
        bool m_hasOfflineRetention{ false };

        LatencyHistory m_latency{};

        bool m_isConnected{ false };
        bool m_isConfigured{ false };
        bool m_isAdvertised{ false };
        bool m_alsoOffersNetworkMidi2{ false };
        bool m_isBusy{ false };

        MIDI_NETSETUP_OBSERVABLE_ITEM()
    };
}

namespace winrt::midinetworksetup::factory_implementation
{
    struct PendingInvitationItem : PendingInvitationItemT<PendingInvitationItem, implementation::PendingInvitationItem> {};
    struct RemoteHostItem : RemoteHostItemT<RemoteHostItem, implementation::RemoteHostItem> {};
    struct HostConnectionItem : HostConnectionItemT<HostConnectionItem, implementation::HostConnectionItem> {};
    struct KnownClientItem : KnownClientItemT<KnownClientItem, implementation::KnownClientItem> {};
    struct RemoteClientSpeedItem : RemoteClientSpeedItemT<RemoteClientSpeedItem, implementation::RemoteClientSpeedItem> {};
    struct LocalHostItem : LocalHostItemT<LocalHostItem, implementation::LocalHostItem> {};
    struct RtpRemoteHostItem : RtpRemoteHostItemT<RtpRemoteHostItem, implementation::RtpRemoteHostItem> {};
    struct Midi1PortGroupItem : Midi1PortGroupItemT<Midi1PortGroupItem, implementation::Midi1PortGroupItem> {};
    struct PageLayout : PageLayoutT<PageLayout, implementation::PageLayout> {};
}
