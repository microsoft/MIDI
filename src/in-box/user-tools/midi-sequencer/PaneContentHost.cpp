// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "PaneContentHost.h"

namespace midisequencer
{
    namespace
    {
        namespace dispatching = ::winrt::Microsoft::UI::Dispatching;

        struct PaneContentHostState
        {
            // Strong, so the content can go back in: the host's own handlers own this state.
            xaml::UIElement Content{ nullptr };
            winrt::weak_ref<controls::Border> Host;
            winrt::hstring Id;
            winrt::weak_ref<xaml::XamlRoot> Root;
            xaml::XamlRoot::Changed_revoker RootChanged;
            bool HostVisible{};
            bool RefreshQueued{};
        };

        template <typename Visit>
        void ForEachCanvas(_In_ xaml::DependencyObject const& node, _In_ Visit const& visit)
        {
            if (auto const canvas = node.try_as<canvasXaml::CanvasControl>())
            {
                visit(canvas);
                return;
            }
            auto const count = media::VisualTreeHelper::GetChildrenCount(node);
            for (int32_t index = 0; index < count; ++index)
            {
                ForEachCanvas(media::VisualTreeHelper::GetChild(node, index), visit);
            }
        }

        // Loaded and Unloaded are raised a while after the change that caused them, and the host
        // may have moved again by then. This looks at where the host is now.
        bool InWindow(_In_ xaml::FrameworkElement const& element)
        {
            auto const root = element.XamlRoot();
            auto const top = root ? root.Content() : nullptr;
            if (!top) { return false; }
            for (xaml::DependencyObject current = element; current; current = media::VisualTreeHelper::GetParent(current))
            {
                if (current == top) { return true; }
            }
            return false;
        }

        bool HasParent(_In_ xaml::UIElement const& element)
        {
            auto const framework = element.try_as<xaml::FrameworkElement>();
            return (framework && framework.Parent()) || media::VisualTreeHelper::GetParent(element);
        }

        void Refresh(_In_ PaneContentHostState& state)
        {
            state.RefreshQueued = false;
            auto const host = state.Host.get();
            if (!host || host.Child() != state.Content || !InWindow(host)) { return; }
            uint32_t canvases{};
            ForEachCanvas(state.Content, [&](canvasXaml::CanvasControl const& canvas)
            {
                ++canvases;
                canvas.Invalidate();
            });
            if (canvases > 0) { TraceOperation(L"pane.canvas.refresh", state.Id.c_str()); }
        }

        void QueueRefresh(_In_ std::shared_ptr<PaneContentHostState> const& state)
        {
            auto const host = state->Host.get();
            if (!host || std::exchange(state->RefreshQueued, true)) { return; }
            auto const queued = host.DispatcherQueue().TryEnqueue(dispatching::DispatcherQueuePriority::Low,
                [weak = std::weak_ptr{ state }]() noexcept
            {
                try
                {
                    if (auto const current = weak.lock()) { Refresh(*current); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to redraw a pane's canvases.")
            });
            if (!queued) { state->RefreshQueued = false; }
        }

        void FollowWindow(_In_ std::shared_ptr<PaneContentHostState> const& state, _In_ xaml::XamlRoot const& root)
        {
            if (root == state->Root.get()) { return; }
            state->RootChanged.revoke();
            state->Root = winrt::make_weak(root);
            state->HostVisible = root.IsHostVisible();
            state->RootChanged = root.Changed(winrt::auto_revoke, [weak = std::weak_ptr{ state }](xaml::XamlRoot const& sender, auto const&)
            {
                try
                {
                    auto const current = weak.lock();
                    if (!current || sender != current->Root.get()) { return; }
                    auto const visible = sender.IsHostVisible();
                    if (std::exchange(current->HostVisible, visible) != visible && visible) { QueueRefresh(current); }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to redraw a pane's canvases when its window was shown.")
            });
        }

        void OnHostLoaded(_In_ std::shared_ptr<PaneContentHostState> const& state)
        {
            auto const host = state->Host.get();
            // Raised late for a host that has already left again; its Unloaded follows.
            if (!host || !InWindow(host)) { return; }
            if (host.Child() != state->Content)
            {
                // The library made this pane's content again somewhere else; leave it there.
                if (HasParent(state->Content)) { return; }
                host.Child(state->Content);
                TraceOperation(L"pane.host.return", state->Id.c_str());
            }
            FollowWindow(state, host.XamlRoot());
            QueueRefresh(state);
        }

        void OnHostUnloaded(_In_ PaneContentHostState& state)
        {
            auto const host = state.Host.get();
            // Raised late for a host that is already back in a window; nothing has changed.
            if (!host || InWindow(host)) { return; }
            if (host.Child() == state.Content) { host.Child(nullptr); }
            state.RootChanged.revoke();
            state.Root = {};
        }
    }

    _Use_decl_annotations_
    xaml::UIElement HostPaneContent(xaml::UIElement const& paneContent, winrt::hstring const& paneId)
    {
        THROW_HR_IF(E_INVALIDARG, !paneContent || HasParent(paneContent));
        controls::Border host;
        auto const state = std::make_shared<PaneContentHostState>();
        state->Content = paneContent;
        state->Host = winrt::make_weak(host);
        state->Id = paneId;
        host.Loaded([state](auto const&, auto const&) noexcept
        {
            try
            {
                OnHostLoaded(state);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show a pane's content in its window.")
        });
        host.Unloaded([state](auto const&, auto const&) noexcept
        {
            try
            {
                OnHostUnloaded(*state);
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to take a hidden pane's content out of its window.")
        });
        host.Child(paneContent);
        return host;
    }
}
