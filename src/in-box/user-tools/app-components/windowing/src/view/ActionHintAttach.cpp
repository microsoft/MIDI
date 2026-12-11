// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ActionHintAttach.h"

#include <utility>

namespace docking::ui
{
    struct ActionHintAttachment::State : std::enable_shared_from_this<State>
    {
        std::weak_ptr<commandkit::ActionHints> hints;
        winrt::weak_ref<xaml::UIElement> element;
        winrt::weak_ref<xaml::UIElement> inputRoot;
        winrt::weak_ref<xaml::DependencyObject> originalSource;
        ContextProvider provider;
        int token{};
        bool over{};
        bool closed{};
        uint64_t generation{};
        ActionHintContext point{};
        foundation::IInspectable entered{ nullptr }, exited{ nullptr }, canceled{ nullptr }, changed{ nullptr };
        foundation::IInspectable keyChanged{ nullptr };
        xaml::RoutedEventHandler focusChanged{ nullptr };
        winrt::event_token unloaded{}, rootGotFocus{}, rootLostFocus{};
        int64_t visibility{};

        static void DropHandler(_In_ xaml::UIElement const& view, _In_ xaml::RoutedEvent const& event, _In_ foundation::IInspectable const& handler) noexcept
        {
            if (!handler) { return; }
            try { view.RemoveHandler(event, handler); }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }

        static size_t Depth(_In_ xaml::DependencyObject const& view)
        {
            size_t depth{};
            for (auto parent = media::VisualTreeHelper::GetParent(view); parent; parent = media::VisualTreeHelper::GetParent(parent)) { ++depth; }
            return depth;
        }

        std::vector<commandkit::ActionHint> Query()
        {
            auto const view = element.get();
            if (closed || !over || !view || !provider) { return {}; }
            if (auto const control = view.try_as<controls::Control>(); control && !control.IsEnabled()) { return {}; }
            auto context = point;
            context.Element = view;
            auto const source = originalSource.get();
            for (auto current = source; current; current = media::VisualTreeHelper::GetParent(current))
            {
                if (current == view) { context.Source = source; break; }
            }
            using winrt::Windows::System::VirtualKey;
            auto const down = [](VirtualKey key)
            {
                return (winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key) &
                    winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) != winrt::Windows::UI::Core::CoreVirtualKeyStates::None;
            };
            context.Control = down(VirtualKey::Control);
            context.Shift = down(VirtualKey::Shift);
            context.Alt = down(VirtualKey::Menu);
            auto const root = view.XamlRoot();
            auto const focused = root ? input::FocusManager::GetFocusedElement(root) : nullptr;
            context.Focused = focused == view;
            for (auto current = focused.try_as<xaml::DependencyObject>(); current; current = media::VisualTreeHelper::GetParent(current))
            {
                if (current == view) { context.FocusWithin = true; break; }
            }
            auto const call = provider;
            return call(context);
        }

        void QueueRefresh() noexcept
        {
            try
            {
                auto const view = element.get();
                if (closed || !over || !view) { return; }
                auto const expected = generation;
                if (!view.DispatcherQueue().TryEnqueue([weak = weak_from_this(), expected]()
                {
                    if (auto state = weak.lock(); state && !state->closed && state->over && state->generation == expected)
                    {
                        if (auto service = state->hints.lock()) { service->Refresh(); }
                    }
                }))
                {
                    LOG_HR(E_ABORT);
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }

        void RemoveRoot() noexcept
        {
            try
            {
                if (auto root = inputRoot.get())
                {
                    DropHandler(root, xaml::UIElement::KeyDownEvent(), keyChanged);
                    DropHandler(root, xaml::UIElement::KeyUpEvent(), keyChanged);
                    try { if (rootGotFocus) { root.GotFocus(rootGotFocus); } }
                    catch (...) { LOG_CAUGHT_EXCEPTION(); }
                    try { if (rootLostFocus) { root.LostFocus(rootLostFocus); } }
                    catch (...) { LOG_CAUGHT_EXCEPTION(); }
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
            inputRoot = nullptr;
            rootGotFocus = {};
            rootLostFocus = {};
        }

        void ObserveRoot(_In_ xaml::UIElement const& view)
        {
            auto const xamlRoot = view.XamlRoot();
            auto const root = xamlRoot ? xamlRoot.Content() : nullptr;
            if (!root || inputRoot.get() == root) { return; }
            RemoveRoot();
            inputRoot = winrt::make_weak(root);
            root.AddHandler(xaml::UIElement::KeyDownEvent(), keyChanged, true);
            root.AddHandler(xaml::UIElement::KeyUpEvent(), keyChanged, true);
            rootGotFocus = root.GotFocus(focusChanged);
            rootLostFocus = root.LostFocus(focusChanged);
        }

        void Leave() noexcept
        {
            over = false;
            ++generation;
            RemoveRoot();
            if (auto service = hints.lock()) { service->Leave(token); }
        }

        void Observe(_In_ input::PointerRoutedEventArgs const& args) noexcept
        {
            try
            {
                auto const view = element.get();
                if (closed || !view || args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Touch) { return; }
                auto const current = args.GetCurrentPoint(view);
                auto const at = current.Position();
                if (auto const bounds = view.try_as<xaml::FrameworkElement>();
                    !bounds || at.X < 0 || at.Y < 0 || at.X >= bounds.ActualWidth() || at.Y >= bounds.ActualHeight())
                {
                    Leave();
                    return;
                }
                point.Position = at;
                originalSource = winrt::make_weak(args.OriginalSource().try_as<xaml::DependencyObject>());
                point.LeftButton = current.Properties().IsLeftButtonPressed();
                point.RightButton = current.Properties().IsRightButtonPressed();
                over = true;
                ObserveRoot(view);
                if (auto service = hints.lock()) { service->Enter(token, Depth(view), static_cast<uint64_t>(current.FrameId()) + 1); }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); Leave(); }
        }

        void Attach(_In_ std::shared_ptr<commandkit::ActionHints> const& service, _In_ xaml::UIElement const& view)
        {
            hints = service;
            element = winrt::make_weak(view);
            auto const weak = weak_from_this();
            token = service->Register([weak]()
            {
                if (auto state = weak.lock()) { return state->Query(); }
                return std::vector<commandkit::ActionHint>{};
            });
            if (token == 0) { closed = true; return; }
            entered = winrt::box_value(input::PointerEventHandler([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto state = weak.lock()) { state->Observe(args); }
            }));
            exited = winrt::box_value(input::PointerEventHandler([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto state = weak.lock()) { state->Observe(args); }
            }));
            canceled = winrt::box_value(input::PointerEventHandler([weak](auto&&, auto&&)
            {
                if (auto state = weak.lock()) { state->Leave(); }
            }));
            changed = winrt::box_value(input::PointerEventHandler([weak](auto&&, input::PointerRoutedEventArgs const& args)
            {
                if (auto state = weak.lock()) { state->Observe(args); state->QueueRefresh(); }
            }));
            keyChanged = winrt::box_value(input::KeyEventHandler([weak](auto&&, auto&&)
            {
                if (auto state = weak.lock()) { state->QueueRefresh(); }
            }));
            focusChanged = xaml::RoutedEventHandler([weak](auto&&, auto&&)
            {
                if (auto state = weak.lock()) { state->QueueRefresh(); }
            });
            view.AddHandler(xaml::UIElement::PointerEnteredEvent(), entered, true);
            view.AddHandler(xaml::UIElement::PointerMovedEvent(), entered, true);
            view.AddHandler(xaml::UIElement::PointerExitedEvent(), exited, true);
            view.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), exited, true);
            view.AddHandler(xaml::UIElement::PointerCanceledEvent(), canceled, true);
            view.AddHandler(xaml::UIElement::PointerPressedEvent(), changed, true);
            view.AddHandler(xaml::UIElement::PointerReleasedEvent(), changed, true);
            view.AddHandler(xaml::UIElement::PointerWheelChangedEvent(), changed, true);
            if (auto const framework = view.try_as<xaml::FrameworkElement>())
            {
                unloaded = framework.Unloaded([weak](auto&&, auto&&) { if (auto state = weak.lock()) { state->Leave(); } });
            }
            visibility = view.RegisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), [weak](xaml::DependencyObject const& sender, auto&&)
            {
                try
                {
                    if (auto state = weak.lock(); state && sender.as<xaml::UIElement>().Visibility() == xaml::Visibility::Collapsed) { state->Leave(); }
                }
                catch (...) { LOG_CAUGHT_EXCEPTION(); }
            });
        }

        void Close() noexcept
        {
            if (closed) { return; }
            closed = true;
            ++generation;
            RemoveRoot();
            if (auto service = hints.lock()) { service->Unregister(token); }
            token = 0;
            try
            {
                if (auto view = element.get())
                {
                    DropHandler(view, xaml::UIElement::PointerEnteredEvent(), entered);
                    DropHandler(view, xaml::UIElement::PointerMovedEvent(), entered);
                    DropHandler(view, xaml::UIElement::PointerExitedEvent(), exited);
                    DropHandler(view, xaml::UIElement::PointerCaptureLostEvent(), exited);
                    DropHandler(view, xaml::UIElement::PointerCanceledEvent(), canceled);
                    DropHandler(view, xaml::UIElement::PointerPressedEvent(), changed);
                    DropHandler(view, xaml::UIElement::PointerReleasedEvent(), changed);
                    DropHandler(view, xaml::UIElement::PointerWheelChangedEvent(), changed);
                    try { if (unloaded) { view.as<xaml::FrameworkElement>().Unloaded(unloaded); } }
                    catch (...) { LOG_CAUGHT_EXCEPTION(); }
                    try { if (visibility != 0) { view.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), visibility); } }
                    catch (...) { LOG_CAUGHT_EXCEPTION(); }
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
            provider = {};
        }
    };

    _Use_decl_annotations_
    ActionHintAttachment::ActionHintAttachment(std::shared_ptr<commandkit::ActionHints> const& hints, xaml::UIElement const& element, commandkit::ActionHints::Provider provider) :
        ActionHintAttachment(hints, element, provider ? ContextProvider{ [provider = std::move(provider)](ActionHintContext const&) { return provider(); } } : ContextProvider{})
    {
    }

    _Use_decl_annotations_
    ActionHintAttachment::ActionHintAttachment(std::shared_ptr<commandkit::ActionHints> const& hints, xaml::UIElement const& element, ContextProvider provider)
    {
        if (!hints || !element || !provider) { return; }
        m_state = std::make_shared<State>();
        m_state->provider = std::move(provider);
        try { m_state->Attach(hints, element); }
        catch (...) { Detach(); throw; }
    }

    ActionHintAttachment::~ActionHintAttachment() { Detach(); }

    _Use_decl_annotations_
    ActionHintAttachment::ActionHintAttachment(ActionHintAttachment&& other) noexcept :
        m_state(std::move(other.m_state))
    {
    }

    _Use_decl_annotations_
    ActionHintAttachment& ActionHintAttachment::operator=(ActionHintAttachment&& other) noexcept
    {
        if (this != &other) { Detach(); m_state = std::move(other.m_state); }
        return *this;
    }

    void ActionHintAttachment::Detach() noexcept
    {
        if (auto state = std::exchange(m_state, nullptr)) { state->Close(); }
    }

    bool ActionHintAttachment::Attached() const noexcept
    {
        try { return m_state && !m_state->closed && m_state->element.get() != nullptr; }
        catch (...) { LOG_CAUGHT_EXCEPTION(); return false; }
    }
}
