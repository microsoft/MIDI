// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The event list: a window of its own, shared by Windows MIDI Sequencer and Windows MIDI Player,
// that lists every event of a song in time order, like a tracker. It filters by track, channel,
// type and text, follows playback, jumps playback to a row, and, when the app allows it, edits
// and deletes events.
//
// It knows nothing about either app. The app hands it a snapshot of rows (EventListRows.h) and
// callbacks for where playback is, jumping, editing and deleting. The window belongs to the app's
// main window: it stays above it, isn't on the taskbar on its own, remembers its own size and
// place, and closes with the app.

#include "EventListRows.h"
#include "MidiAppSettings.h"
#include "UmpDescriber.h"

#include "WindowChrome.h"

#include <atomic>
#include <memory>
#include <optional>

namespace midiapp
{
    // Every word the window shows, from the app's own resources.
    struct EventListStrings;

    // Fills the window's words from the app's resources, by the key names both apps' Resources.resw
    // share (EventList..., and Decode... for the message details).
    EventListStrings MakeEventListStrings(_In_ std::function<winrt::hstring(std::wstring_view)> const& getString);

    struct EventListStrings
    {
        winrt::hstring Title{};
        winrt::hstring ListName{};

        winrt::hstring ColumnTime{};
        winrt::hstring ColumnTrack{};
        winrt::hstring ColumnGroup{};
        winrt::hstring ColumnChannel{};
        winrt::hstring ColumnType{};
        winrt::hstring ColumnDetails{};
        winrt::hstring ColumnLength{};

        winrt::hstring ScopeName{};
        winrt::hstring TrackFilterName{};
        winrt::hstring TrackAll{};
        winrt::hstring ChannelFilterName{};
        winrt::hstring ChannelAll{};
        winrt::hstring KindsButton{};
        winrt::hstring KindsAll{};
        std::array<winrt::hstring, EventListKindCount> KindNames{};

        winrt::hstring FindPlaceholder{};
        winrt::hstring FindName{};

        winrt::hstring TimeBars{};
        winrt::hstring TimeClock{};
        winrt::hstring TimeTip{};
        winrt::hstring Follow{};
        winrt::hstring FollowTip{};

        winrt::hstring CountFormat{};           // "{0} events"
        winrt::hstring CountFilteredFormat{};   // "{0} of {1} events"
        winrt::hstring TruncatedFormat{};       // "Only the first {0} events are listed."
        winrt::hstring Searching{};
        winrt::hstring Empty{};

        winrt::hstring ChannelNameFormat{};     // "Channel {0}", for a screen reader
        winrt::hstring GroupNameFormat{};       // "Group {0}"
        winrt::hstring LengthNameFormat{};      // "Length {0}"
        winrt::hstring Generated{};             // the tag on a row a generator worked out

        winrt::hstring EditHeading{};
        winrt::hstring Apply{};
        winrt::hstring ApplyTip{};
        winrt::hstring EditPickOne{};
        winrt::hstring EditPickedMany{};

        UmpDescriptionLabels Labels{};
    };

    // One box in the edit strip under the list. The id is the app's.
    struct EventListEditField
    {
        uint32_t Id{ 0 };
        winrt::hstring Label{};
        winrt::hstring Value{};
    };

    struct EventListEditFields
    {
        std::vector<EventListEditField> Fields{};

        // Shown instead of the boxes when the row can't be edited, saying why.
        winrt::hstring ReadOnlyReason{};
    };

    struct EventListFieldValue
    {
        uint32_t Id{ 0 };
        std::wstring Text{};
    };

    struct EventListCallbacks
    {
        // Where playback is now, in ticks. Nothing when nothing is loaded to play.
        std::function<std::optional<int64_t>()> CurrentTick{};

        // Enter or a double-click on a row.
        std::function<void(EventListRow const&)> Jump{};

        // One row picked, for showing it in the app as well. Optional.
        std::function<void(EventListRow const&)> Selected{};

        // Without these the list is read only and has no edit strip.
        std::function<EventListEditFields(EventListRow const&)> EditFields{};

        // The boxes that changed, all at once, so they make one undo step. Returns a problem to
        // show, or nothing when the edit was made. The app hands in a new snapshot itself.
        std::function<std::wstring(EventListRow const&, std::vector<EventListFieldValue> const&)> ApplyEdit{};

        // Delete on the selected rows. Returns what to say, which can be empty.
        std::function<std::wstring(std::vector<EventListRow> const&)> DeleteRows{};

        // The scope picker, when the app offers one.
        std::function<void(int32_t)> ScopeChanged{};

        // About ten times a second while the window is open, for the app to notice changes.
        std::function<void()> Heartbeat{};

        // After the window has closed.
        std::function<void()> Closed{};
    };

    struct EventListOptions
    {
        HWND Owner{ nullptr };

        // Where the window's own settings and placement are kept, with names starting with
        // SettingsPrefix. The window's appearance follows the app's settings.
        MidiAppSettings* Settings{ nullptr };
        std::wstring SettingsPrefix{ L"EventList" };

        uint16_t IconResourceId{ 0 };

        // Names for a scope picker, such as "Selected tracks" and "Whole song". Empty for none.
        std::vector<winrt::hstring> Scopes{};
        int32_t Scope{ 0 };
    };

    class EventListWindow : public std::enable_shared_from_this<EventListWindow>
    {
    public:
        EventListWindow() = default;
        ~EventListWindow() noexcept;

        EventListWindow(EventListWindow const&) = delete;
        EventListWindow& operator=(EventListWindow const&) = delete;

        bool Open(
            _In_ EventListOptions options,
            _In_ EventListStrings strings,
            _In_ EventListCallbacks callbacks) noexcept;

        // Replaces what the list shows. Keeps the filters, and where the list was scrolled to as
        // near as it can.
        void SetSnapshot(_In_ std::shared_ptr<EventListSnapshot const> snapshot) noexcept;

        // Selects a row of the current snapshot and scrolls to it, when the filters show it.
        void SelectRow(_In_ size_t rowIndex) noexcept;

        // Says something on the status line under the list, and to a screen reader.
        void ShowMessage(_In_ winrt::hstring const& text) noexcept;

        void Activate() noexcept;
        void Close() noexcept;

        bool IsOpen() const noexcept { return m_window != nullptr && !m_closing; }

    private:
        void Build() noexcept;
        void PlaceWindow() noexcept;
        void OnClosed() noexcept;
        void OnTick() noexcept;

        void ApplyFilters() noexcept;
        winrt::fire_and_forget FindAsync(_In_ uint64_t generation, _In_ std::wstring text, _In_ std::vector<uint32_t> candidates);
        void ShowFiltered(_In_ std::vector<uint32_t> filtered) noexcept;
        void UpdateCount() noexcept;
        void FillTrackFilter() noexcept;

        void ShowRow(_In_ winrt::Microsoft::UI::Xaml::Controls::ContainerContentChangingEventArgs const& args) noexcept;
        void MarkCurrent(_In_ winrt::Microsoft::UI::Xaml::Controls::ListViewItem const& container, _In_ bool current) noexcept;
        void SetCurrentRow(_In_ size_t filteredIndex) noexcept;
        void ScrollToFiltered(_In_ size_t filteredIndex) noexcept;

        void PauseFollow() noexcept;
        void SetFollow(_In_ bool on) noexcept;

        void OnListKey(_In_ winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args) noexcept;
        void OnSelectionChanged() noexcept;
        void JumpToSelected() noexcept;
        void DeleteSelected() noexcept;
        void ShowEditStrip() noexcept;
        void ApplyEditStrip() noexcept;

        std::vector<EventListRow> SelectedRows() const;
        size_t SelectedCount() const;
        EventListRow const* RowAt(_In_ size_t filteredIndex) const noexcept;

        std::wstring TimeText(_In_ EventListRow const& row) const;
        std::wstring TypeText(_In_ EventListRow const& row) const;
        std::wstring DetailsText(_In_ EventListRow const& row) const;
        std::wstring LengthText(_In_ EventListRow const& row) const;
        std::wstring TrackText(_In_ EventListRow const& row) const;
        std::wstring RowName(_In_ EventListRow const& row) const;

        winrt::Microsoft::UI::Xaml::Controls::ScrollViewer ListScroller() noexcept;

        EventListOptions m_options{};
        EventListStrings m_strings{};
        EventListCallbacks m_callbacks{};

        winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
        WindowChrome m_chrome{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_findTimer{ nullptr };

        std::shared_ptr<EventListSnapshot const> m_snapshot{};

        // The rows the filters and Find let through, as indexes into the snapshot, in order.
        std::shared_ptr<std::vector<uint32_t> const> m_filtered{};
        EventListFilter m_filter{};
        std::wstring m_findText{};

        // Counts up with every new filter, so a search still running away from the window can
        // tell that it's old. Shared, because the search may finish after the window has gone.
        std::shared_ptr<std::atomic<uint64_t>> m_findGenerationShared{ std::make_shared<std::atomic<uint64_t>>(0) };

        // Follow playback. Scrolling the list by hand pauses it until it's turned back on, or
        // playback jumps somewhere.
        bool m_follow{ true };
        bool m_followPaused{ false };
        bool m_showBars{ true };
        std::optional<int64_t> m_lastTick{};
        size_t m_currentFiltered{ SIZE_MAX };
        bool m_scrollToCurrent{ false };
        bool m_holdScroll{ false };
        double m_rowHeight{ 28.0 };

        bool m_closing{ false };
        bool m_suppressEvents{ false };

        winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView m_list{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ScrollViewer m_scroller{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_scopeBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_trackBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox m_channelBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox m_findBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton m_timeToggle{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton m_followToggle{ nullptr };
        std::vector<winrt::Microsoft::UI::Xaml::Controls::CheckBox> m_kindBoxes{};
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_noteText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_countText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_emptyText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_messageText{ nullptr };
        winrt::Microsoft::UI::Xaml::FrameworkElement m_editStrip{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel m_editFields{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_editHint{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button m_applyButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_valueBrushSource{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_quietBrushSource{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Border m_currentBrushSource{ nullptr };

        // The edit strip's boxes, and what each held when it was filled.
        std::optional<EventListRow> m_editRow{};
        std::vector<std::pair<EventListEditField, winrt::Microsoft::UI::Xaml::Controls::TextBox>> m_editBoxes{};
    };
}
