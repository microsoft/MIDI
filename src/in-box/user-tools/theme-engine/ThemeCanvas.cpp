// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ThemeCanvas.h"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace themeengine
{
    namespace
    {
        namespace mux = ::winrt::Microsoft::UI::Xaml;
        namespace wgcx = ::winrt::Microsoft::Graphics::Canvas::UI::Xaml;
        namespace dispatching = ::winrt::Microsoft::UI::Dispatching;

        // Long enough for WinUI to raise the Loaded that follows an Unloaded when a panel moves.
        constexpr std::chrono::milliseconds StuckCanvasWait{ 250 };

        std::function<void(std::wstring_view, bool)>& ReplacementObserver()
        {
            static std::function<void(std::wstring_view, bool)> observer{};
            return observer;
        }

        struct CanvasWatch
        {
            winrt::weak_ref<wgcx::CanvasControl> Canvas{};
            std::wstring What{};
            std::function<void(wgcx::CanvasControl const&)> Replace{};
            dispatching::DispatcherQueueTimer Timer{ nullptr };

            // The same count the canvas keeps: Loaded adds one and Unloaded takes one away.
            int32_t Loads{};
            bool Replaced{};
        };

        // Loaded and Unloaded are raised a while after the change that caused them, and the canvas
        // may have moved again by then. This looks at where it is now.
        bool InWindow(_In_ mux::FrameworkElement const& element)
        {
            auto const root = element.XamlRoot();
            auto const top = root ? root.Content() : nullptr;

            if (top == nullptr)
            {
                return false;
            }

            for (mux::DependencyObject current = element; current != nullptr; current = mux::Media::VisualTreeHelper::GetParent(current))
            {
                if (current == top)
                {
                    return true;
                }
            }

            return false;
        }

        void CheckCanvas(_In_ std::shared_ptr<CanvasWatch> const& watch)
        {
            auto const canvas = watch->Canvas.get();

            if (canvas == nullptr || watch->Replaced || watch->Loads > 0 || !InWindow(canvas))
            {
                return;
            }

            // Once: a canvas that can't be replaced isn't tried again and again.
            watch->Replaced = true;
            watch->Replace(canvas);

            if (auto const& observer = ReplacementObserver())
            {
                observer(watch->What, !InWindow(canvas));
            }
        }

        void QueueCheck(_In_ std::shared_ptr<CanvasWatch> const& watch, _In_ wgcx::CanvasControl const& canvas)
        {
            if (watch->Replaced || watch->Loads > 0 || !InWindow(canvas))
            {
                return;
            }

            if (watch->Timer == nullptr)
            {
                watch->Timer = canvas.DispatcherQueue().CreateTimer();
                watch->Timer.IsRepeating(false);
                watch->Timer.Interval(StuckCanvasWait);
                watch->Timer.Tick([weak = std::weak_ptr<CanvasWatch>{ watch }](dispatching::DispatcherQueueTimer const&, winrt::Windows::Foundation::IInspectable const&) noexcept
                {
                    try
                    {
                        if (auto const current = weak.lock())
                        {
                            CheckCanvas(current);
                        }
                    }
                    catch (...)
                    {
                    }
                });
            }

            watch->Timer.Stop();
            watch->Timer.Start();
        }

        bool Place(_In_ mux::DependencyObject const& parent, _In_ wgcx::CanvasControl const& stale, _In_ wgcx::CanvasControl const& fresh)
        {
            if (parent == nullptr)
            {
                return false;
            }

            if (auto const panel = parent.try_as<mux::Controls::Panel>())
            {
                uint32_t index{};

                if (!panel.Children().IndexOf(stale, index))
                {
                    return false;
                }

                panel.Children().SetAt(index, fresh);
                return true;
            }

            if (auto const border = parent.try_as<mux::Controls::Border>())
            {
                if (border.Child() != stale)
                {
                    return false;
                }

                border.Child(fresh);
                return true;
            }

            if (auto const presenter = parent.try_as<mux::Controls::ContentPresenter>())
            {
                if (presenter.Content() != stale)
                {
                    return false;
                }

                presenter.Content(fresh);
                return true;
            }

            if (auto const control = parent.try_as<mux::Controls::ContentControl>())
            {
                if (control.Content() != stale)
                {
                    return false;
                }

                control.Content(fresh);
                return true;
            }

            return false;
        }

        // What a canvas's makers and its panel set on it, other than its handlers.
        std::vector<mux::DependencyProperty> const& CopiedProperties()
        {
            static std::vector<mux::DependencyProperty> const properties
            {
                mux::FrameworkElement::WidthProperty(),
                mux::FrameworkElement::HeightProperty(),
                mux::FrameworkElement::MinWidthProperty(),
                mux::FrameworkElement::MinHeightProperty(),
                mux::FrameworkElement::MaxWidthProperty(),
                mux::FrameworkElement::MaxHeightProperty(),
                mux::FrameworkElement::MarginProperty(),
                mux::FrameworkElement::HorizontalAlignmentProperty(),
                mux::FrameworkElement::VerticalAlignmentProperty(),
                mux::FrameworkElement::NameProperty(),
                mux::FrameworkElement::TagProperty(),
                mux::FrameworkElement::FlowDirectionProperty(),
                mux::UIElement::VisibilityProperty(),
                mux::UIElement::OpacityProperty(),
                mux::UIElement::IsHitTestVisibleProperty(),
                mux::UIElement::ManipulationModeProperty(),
                mux::UIElement::IsTabStopProperty(),
                mux::UIElement::TabIndexProperty(),
                mux::UIElement::UseSystemFocusVisualsProperty(),
                mux::Controls::Control::IsEnabledProperty(),
                mux::Controls::Grid::RowProperty(),
                mux::Controls::Grid::ColumnProperty(),
                mux::Controls::Grid::RowSpanProperty(),
                mux::Controls::Grid::ColumnSpanProperty(),
                mux::Controls::Canvas::LeftProperty(),
                mux::Controls::Canvas::TopProperty(),
                mux::Controls::Canvas::ZIndexProperty(),
                mux::Automation::AutomationProperties::AutomationIdProperty(),
                mux::Automation::AutomationProperties::NameProperty(),
                mux::Automation::AutomationProperties::HelpTextProperty(),
                mux::Automation::AutomationProperties::AccessibilityViewProperty(),
            };

            return properties;
        }

        void FocusWhenLoaded(_In_ wgcx::CanvasControl const& fresh)
        {
            if (fresh.Focus(mux::FocusState::Programmatic))
            {
                return;
            }

            auto const token = std::make_shared<winrt::event_token>();
            *token = fresh.Loaded([token](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
            {
                try
                {
                    auto const element = sender.as<wgcx::CanvasControl>();
                    element.Loaded(*token);
                    element.Focus(mux::FocusState::Programmatic);
                }
                catch (...)
                {
                }
            });
        }

        bool Same(double a, double b) noexcept
        {
            // An unset size is NaN, which is never the same.
            return std::abs(a - b) < 0.001;
        }

        void Fit(mux::FrameworkElement const& element)
        {
            auto const root = element.XamlRoot();

            if (root == nullptr)
            {
                return;
            }

            // Where the parent put it, margins and all.
            auto const scale = root.RasterizationScale();
            auto const slot = mux::Controls::Primitives::LayoutInformation::GetLayoutSlot(element);
            auto const margin = element.Margin();

            auto const width = WholePixelLength(static_cast<double>(slot.Width) - margin.Left - margin.Right, scale);
            auto const height = WholePixelLength(static_cast<double>(slot.Height) - margin.Top - margin.Bottom, scale);

            if (!Same(element.Width(), width))
            {
                element.Width(width);
            }

            if (!Same(element.Height(), height))
            {
                element.Height(height);
            }
        }
    }

    _Use_decl_annotations_
    void KeepWholePixels(winrt::Microsoft::UI::Xaml::FrameworkElement const& element)
    {
        if (element == nullptr)
        {
            return;
        }

        element.HorizontalAlignment(mux::HorizontalAlignment::Left);
        element.VerticalAlignment(mux::VerticalAlignment::Top);

        // After every layout: its space may have changed, or the scale with the window's display.
        // Setting the size lays it out once more, and then there's nothing to change.
        element.LayoutUpdated([weak = winrt::make_weak(element)](winrt::Windows::Foundation::IInspectable const&, winrt::Windows::Foundation::IInspectable const&)
        {
            try
            {
                if (auto const strong = weak.get())
                {
                    Fit(strong);
                }
            }
            catch (...)
            {
            }
        });
    }

    _Use_decl_annotations_
    void SteadyCanvas::Draw(
        winrt::Microsoft::Graphics::Canvas::UI::Xaml::CanvasControl const& sender,
        winrt::Microsoft::Graphics::Canvas::UI::Xaml::CanvasDrawEventArgs const& args,
        std::function<void(winrt::Microsoft::Graphics::Canvas::CanvasDrawingSession const&)> const& draw)
    {
        namespace wgc = ::winrt::Microsoft::Graphics::Canvas;

        auto const size = sender.Size();
        auto const dpi = sender.Dpi();
        auto const target = args.DrawingSession();

        if (size.Width <= 0.0f || size.Height <= 0.0f)
        {
            return;
        }

        // A new picture for a new size, display, or device.
        if (m_picture == nullptr || m_picture.Size() != size || m_picture.Dpi() != dpi || m_picture.Device() != sender.Device())
        {
            m_picture = wgc::CanvasRenderTarget{ sender, size.Width, size.Height, dpi };
        }

        {
            auto const ds = m_picture.CreateDrawingSession();
            ds.Clear(winrt::Microsoft::UI::Colors::Transparent());
            draw(ds);
        }

        // Pixel for pixel: a hair off still lands each on the same pixel.
        target.DrawImage(m_picture, 0.0f, 0.0f, winrt::Windows::Foundation::Rect{ 0.0f, 0.0f, size.Width, size.Height }, 1.0f,
            wgc::CanvasImageInterpolation::NearestNeighbor);
    }

    _Use_decl_annotations_
    void ObserveCanvasReplacements(std::function<void(std::wstring_view, bool)> observer)
    {
        ReplacementObserver() = std::move(observer);
    }

    _Use_decl_annotations_
    void WatchCanvas(
        wgcx::CanvasControl const& canvas,
        std::wstring what,
        std::function<void(wgcx::CanvasControl const&)> replace)
    {
        if (canvas == nullptr || !replace)
        {
            return;
        }

        auto const watch = std::make_shared<CanvasWatch>();
        watch->Canvas = winrt::make_weak(canvas);
        watch->What = std::move(what);
        watch->Replace = std::move(replace);

        // The canvas keeps its handlers and they keep the watch, so the watch lasts as long as the
        // canvas does. replace has to hold its owner weakly.
        canvas.Loaded([watch](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
        {
            try
            {
                ++watch->Loads;
                QueueCheck(watch, sender.as<wgcx::CanvasControl>());
            }
            catch (...)
            {
            }
        });

        canvas.Unloaded([watch](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
        {
            try
            {
                --watch->Loads;
                QueueCheck(watch, sender.as<wgcx::CanvasControl>());
            }
            catch (...)
            {
            }
        });
    }

    _Use_decl_annotations_
    bool ReplaceCanvas(wgcx::CanvasControl const& stale, wgcx::CanvasControl const& fresh)
    {
        if (stale == nullptr || fresh == nullptr || stale == fresh)
        {
            return false;
        }

        bool const hadFocus = stale.FocusState() != mux::FocusState::Unfocused;

        for (auto const& property : CopiedProperties())
        {
            auto const value = stale.ReadLocalValue(property);

            if (value != mux::DependencyProperty::UnsetValue())
            {
                fresh.SetValue(property, value);
            }
        }

        // A tooltip can have only one owner.
        if (auto const tip = mux::Controls::ToolTipService::GetToolTip(stale))
        {
            stale.ClearValue(mux::Controls::ToolTipService::ToolTipProperty());
            mux::Controls::ToolTipService::SetToolTip(fresh, tip);
        }

        if (!Place(stale.Parent(), stale, fresh) && !Place(mux::Media::VisualTreeHelper::GetParent(stale), stale, fresh))
        {
            return false;
        }

        if (hadFocus)
        {
            FocusWhenLoaded(fresh);
        }

        fresh.Invalidate();
        return true;
    }
}
