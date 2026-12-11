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
    namespace
    {
        size_t Depth(_In_ xaml::DependencyObject const& element)
        {
            size_t depth{};
            for (auto parent = media::VisualTreeHelper::GetParent(element); parent; parent = media::VisualTreeHelper::GetParent(parent))
            {
                ++depth;
            }
            return depth;
        }

        // Exited comes up from the element's children too, while the pointer is still inside it.
        bool StillOver(_In_ foundation::IInspectable const& sender, _In_ input::PointerRoutedEventArgs const& args)
        {
            auto const element = sender.try_as<xaml::FrameworkElement>();
            if (!element)
            {
                return false;
            }
            auto const at = args.GetCurrentPoint(element).Position();
            return at.X >= 0 && at.Y >= 0 && at.X < element.ActualWidth() && at.Y < element.ActualHeight();
        }

        void Leave(_In_ std::weak_ptr<commandkit::ActionHints> const& hints, _In_ int token) noexcept
        {
            if (auto const service = hints.lock())
            {
                service->Leave(token);
            }
        }
    }

    _Use_decl_annotations_
    ActionHintAttachment::ActionHintAttachment(std::shared_ptr<commandkit::ActionHints> const& hints, xaml::UIElement const& element, commandkit::ActionHints::Provider provider)
    {
        if (!hints || !element)
        {
            return;
        }
        auto const token = hints->Register(std::move(provider));
        if (token == 0)
        {
            return;
        }
        m_hints = hints;
        m_token = token;

        try
        {
            m_element = winrt::make_weak(element);
            std::weak_ptr<commandkit::ActionHints> const weak = hints;

            m_entered = winrt::box_value(input::PointerEventHandler([weak, token](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    if (args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Touch)
                    {
                        return;
                    }
                    auto const service = weak.lock();
                    auto const entered = sender.try_as<xaml::DependencyObject>();
                    if (!service || !entered)
                    {
                        return;
                    }

                    // One movement's events share a frame. + 1 keeps it from being 0, which means "none".
                    service->Enter(token, Depth(entered), static_cast<uint64_t>(args.GetCurrentPoint(nullptr).FrameId()) + 1);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            }));

            auto const leaveWhenOutside = [weak, token](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    if (!StillOver(sender, args))
                    {
                        Leave(weak, token);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            };
            m_exited = winrt::box_value(input::PointerEventHandler(leaveWhenOutside));
            m_captureLost = winrt::box_value(input::PointerEventHandler(leaveWhenOutside));
            m_canceled = winrt::box_value(input::PointerEventHandler([weak, token](auto&&, auto&&) { Leave(weak, token); }));

            element.AddHandler(xaml::UIElement::PointerEnteredEvent(), m_entered, true);
            element.AddHandler(xaml::UIElement::PointerExitedEvent(), m_exited, true);
            element.AddHandler(xaml::UIElement::PointerCaptureLostEvent(), m_captureLost, true);
            element.AddHandler(xaml::UIElement::PointerCanceledEvent(), m_canceled, true);

            if (auto const framework = element.try_as<xaml::FrameworkElement>())
            {
                m_unloaded = framework.Unloaded([weak, token](auto&&, auto&&) { Leave(weak, token); });
            }

            m_visibility = element.RegisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), [weak, token](xaml::DependencyObject const& sender, xaml::DependencyProperty const&)
            {
                try
                {
                    auto const changed = sender.try_as<xaml::UIElement>();
                    if (changed && changed.Visibility() == xaml::Visibility::Collapsed)
                    {
                        Leave(weak, token);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });
        }
        catch (...)
        {
            // The destructor doesn't run for a constructor that throws.
            Detach();
            throw;
        }
    }

    ActionHintAttachment::~ActionHintAttachment()
    {
        Detach();
    }

    ActionHintAttachment::ActionHintAttachment(ActionHintAttachment&& other) noexcept :
        m_hints(std::move(other.m_hints)),
        m_token(std::exchange(other.m_token, 0)),
        m_element(std::move(other.m_element)),
        m_entered(std::move(other.m_entered)),
        m_exited(std::move(other.m_exited)),
        m_canceled(std::move(other.m_canceled)),
        m_captureLost(std::move(other.m_captureLost)),
        m_unloaded(std::exchange(other.m_unloaded, {})),
        m_visibility(std::exchange(other.m_visibility, 0))
    {
    }

    ActionHintAttachment& ActionHintAttachment::operator=(ActionHintAttachment&& other) noexcept
    {
        if (this != &other)
        {
            Detach();
            m_hints = std::move(other.m_hints);
            m_token = std::exchange(other.m_token, 0);
            m_element = std::move(other.m_element);
            m_entered = std::move(other.m_entered);
            m_exited = std::move(other.m_exited);
            m_canceled = std::move(other.m_canceled);
            m_captureLost = std::move(other.m_captureLost);
            m_unloaded = std::exchange(other.m_unloaded, {});
            m_visibility = std::exchange(other.m_visibility, 0);
        }
        return *this;
    }

    void ActionHintAttachment::Detach() noexcept
    {
        if (m_token == 0)
        {
            return;
        }

        try
        {
            // An element that's gone took its handlers with it.
            if (auto const element = m_element.get())
            {
                if (m_entered) { element.RemoveHandler(xaml::UIElement::PointerEnteredEvent(), m_entered); }
                if (m_exited) { element.RemoveHandler(xaml::UIElement::PointerExitedEvent(), m_exited); }
                if (m_captureLost) { element.RemoveHandler(xaml::UIElement::PointerCaptureLostEvent(), m_captureLost); }
                if (m_canceled) { element.RemoveHandler(xaml::UIElement::PointerCanceledEvent(), m_canceled); }
                if (m_unloaded)
                {
                    if (auto const framework = element.try_as<xaml::FrameworkElement>())
                    {
                        framework.Unloaded(m_unloaded);
                    }
                }
                if (m_visibility != 0)
                {
                    element.UnregisterPropertyChangedCallback(xaml::UIElement::VisibilityProperty(), m_visibility);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // Even if the handlers couldn't be removed, the hints go: a handler that runs later finds
        // its token unknown and does nothing.
        if (auto const hints = m_hints.lock())
        {
            hints->Unregister(m_token);
        }

        m_hints.reset();
        m_token = 0;
        m_element = nullptr;
        m_entered = nullptr;
        m_exited = nullptr;
        m_canceled = nullptr;
        m_captureLost = nullptr;
        m_unloaded = {};
        m_visibility = 0;
    }

    bool ActionHintAttachment::Attached() const noexcept
    {
        return m_token != 0;
    }
}
