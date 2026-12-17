// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "WindowChrome.h"
#include "LibraryItems.h"
#include "LayoutModel.h"

namespace winrt::midiglass::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow() = default;

        // Called before Activate, so the window is sized and placed before its first paint.
        void RestoreWindowPlacement();

        // The tool's Appearance settings, applied again after they change in any window.
        void ApplyAppearance() noexcept;

        // A setting changed in the Settings window: the library shows it.
        void ApplySettingChange(_In_ std::wstring const& id) noexcept;

        // Reads the layouts folder again, after a layout was made somewhere other than here.
        void RefreshLibraryNow() noexcept;

        void OnRootLoaded(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnAppearanceButtonClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnAlwaysOnTopToggled(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        // ---- the toolbar ----

        void OnNewLayoutClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnOpenFileClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnAssistantClick(
            _In_ foundation::IInspectable const& sender,
            _In_ xaml::RoutedEventArgs const& args);

        void OnSearchTextChanged(
            controls::AutoSuggestBox const& sender,
            controls::AutoSuggestBoxTextChangedEventArgs const& args);

        void OnSortSelectionChanged(
            foundation::IInspectable const& sender,
            controls::SelectionChangedEventArgs const& args);

        void OnGridViewToggled(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnListViewToggled(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnLibrarySizeChanged(
            foundation::IInspectable const& sender,
            xaml::SizeChangedEventArgs const& args);

        void OnLayoutContainerContentChanging(
            _In_ controls::ListViewBase const& sender,
            _In_ controls::ContainerContentChangingEventArgs const& args);

        // ---- the cards ----

        void OnLayoutItemClick(
            foundation::IInspectable const& sender,
            controls::ItemClickEventArgs const& args);

        void OnRunLayoutClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnEditLayoutClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnCardMoreClick(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnCardPointerEntered(
            foundation::IInspectable const& sender,
            xaml::Input::PointerRoutedEventArgs const& args);

        void OnCardPointerExited(
            foundation::IInspectable const& sender,
            xaml::Input::PointerRoutedEventArgs const& args);

        void OnCardGotFocus(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnCardLostFocus(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnGridGotFocus(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        void OnGridLostFocus(
            foundation::IInspectable const& sender,
            xaml::RoutedEventArgs const& args);

        // ---- the card menu ----

        void OnCardMenuOpening(
            foundation::IInspectable const& sender,
            foundation::IInspectable const& args);

        void OnCardMenuRun(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuEdit(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuDuplicate(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuRename(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuDescribe(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuFavorite(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuShowInFolder(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuDelete(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // ---- backing up, restoring and moving a layout (MainWindowPackaging.cpp) ----

        void OnCardMenuBackUp(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuRestore(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuPackage(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnImportPackageClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnCardMenuDetails(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnAuthorInfoClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnShowBackupsFolderClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);
        void OnKeepAwakeClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args);

        // ---- sending layouts to another PC and receiving them (MainWindowSync.cpp) ----

        void OnCardMenuSendToDevice(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnReceiveFromDeviceClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnPairedDevicesClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

    private:
        void OnWindowClosed(
            foundation::IInspectable const& sender,
            xaml::WindowEventArgs const& args);

        // A layout double-clicked while the app is open arrives from the second copy as
        // WM_COPYDATA, which XAML does not pass on, so the window is subclassed to see it.
        static LRESULT CALLBACK HandoffSubclassProcedure(
            _In_ HWND window,
            _In_ UINT message,
            _In_ WPARAM wParam,
            _In_ LPARAM lParam,
            _In_ UINT_PTR subclassId,
            _In_ DWORD_PTR referenceData) noexcept;

        void RefreshLibrary();
        void ApplyCards(_In_ std::vector<::midiglass::LayoutCardData> const& cards);
        void RebuildSections();
        void ApplyViewMode();
        void ApplyItemWidths();
        void UpdateStatusBar();

        void ApplyAssistantVisibility() noexcept;

        // A card that is older than its layout, and what is needed to draw it again.
        struct StaleCard
        {
            std::wstring LayoutPath{};
            std::wstring CardPath{};
            glass::LayoutDocument Document{};
        };

        // Cards are drawn by the real surface, which only renders on this window's thread and
        // in this window's tree, so they wait their turn here and are drawn one at a time.
        void QueueStaleCards(_In_ std::vector<StaleCard> stale);
        winrt::fire_and_forget DrawQueuedCardsAsync();

        // The service can stop while the library is open, and a device watcher says nothing
        // about that on its own. This both polls and is called whenever a device arrives or
        // leaves, because a stopping service takes every device with it. Returns true when the
        // state changed, so the caller can decide whether the cards need re-reading.
        bool CheckServiceState();

        void RunCard(_In_ midiglass::LayoutCard const& card);
        void EditCard(_In_ midiglass::LayoutCard const& card);

        // A signed layout is edited as the customer's own copy, so the signed one stays as it was.
        winrt::fire_and_forget EditSignedCardAsync(_In_ midiglass::LayoutCard card);

        // The new layout's path, or empty. The copy gets its own identity and credits the original.
        std::wstring DuplicateLayout(_In_ std::wstring const& filePath);

        // Which backup to put back. A dialog rather than a straight overwrite, because there is
        // usually more than one and they are only told apart by their number.
        winrt::fire_and_forget RestoreCardAsync(_In_ midiglass::LayoutCard card);

        winrt::fire_and_forget BackUpCardAsync(_In_ midiglass::LayoutCard card);
        winrt::fire_and_forget PackageCardAsync(_In_ midiglass::LayoutCard card);

        // What to write when a layout is big enough to be worth asking about.
        enum class PackageChoice : int32_t
        {
            Cancel = 0,
            Everything = 1,

            // Backup only. The clip is still beside the layout on this PC, so a backup that
            // leaves it out still puts the layout back exactly as it was.
            WithoutVideo = 2,
        };

        // How big the zip is about to be, and what to do about it. A layout with a video on it
        // can be larger than everything else this app has ever written put together.
        //
        // Answers as an int32_t because IAsyncOperation only carries WinRT types; the callers
        // turn it straight back into a PackageChoice.
        winrt::Windows::Foundation::IAsyncOperation<int32_t> ConfirmPackageSizeAsync(
            _In_ std::wstring layoutFilePath,
            _In_ bool packaging);

        // Says plainly what happened. A backup nobody was told about is a backup nobody trusts.
        winrt::fire_and_forget ShowNoticeAsync(
            _In_ std::wstring title,
            _In_ std::wstring body);

        // Reads, changes and writes one layout, then refreshes. Everything the card menu does to
        // a file goes through here, so there is one place that knows a save can fail.
        bool EditLayoutFile(
            _In_ std::wstring const& filePath,
            _In_ std::function<void(glass::LayoutDocument&)> const& change);

        foundation::IAsyncAction ShowNewLayoutDialogAsync();
        foundation::IAsyncAction ShowAssistantDialogAsync();
        foundation::IAsyncAction RenameCardAsync(_In_ midiglass::LayoutCard card);
        foundation::IAsyncAction DescribeCardAsync(_In_ midiglass::LayoutCard card);
        foundation::IAsyncAction DeleteCardAsync(_In_ midiglass::LayoutCard card);

        midiapp::WindowChrome m_chrome{};

        // Everything read from disk, before the search and the sort are applied.
        std::vector<::midiglass::LayoutCardData> m_allCards{};

        // What the last read produced. The endpoint list changes whenever anything is plugged
        // in, so a rebuild only happens when something a card actually shows has changed.
        std::wstring m_cardSignature{};

        collections::IObservableVector<foundation::IInspectable> m_favorites{
            winrt::single_threaded_observable_vector<foundation::IInspectable>() };

        collections::IObservableVector<foundation::IInspectable> m_recent{
            winrt::single_threaded_observable_vector<foundation::IInspectable>() };

        // Which card the context menu was opened on. One menu is shared by every card, so this
        // is what tells the handlers which layout they are acting on.
        midiglass::LayoutCard m_menuCard{ nullptr };

        std::wstring m_searchText{};

        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };

        // The library's subscription to the endpoint list. A running layout has its own.
        uint64_t m_endpointsChangedToken{ 0 };

        xaml::DispatcherTimer m_serviceTimer{ nullptr };
        bool m_serviceRunning{ false };

        bool m_refreshing{ false };
        bool m_refreshAgain{ false };
        bool m_updatingChrome{ false };

        std::vector<StaleCard> m_cardQueue{};
        bool m_drawingCards{ false };
    };
}

namespace winrt::midiglass::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
