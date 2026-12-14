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
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <algorithm>
#include <cwchar>
#include <exception>
#include <format>
#include <initializer_list>
#include <iterator>

namespace themeengine
{
    namespace
    {
        namespace mux = ::winrt::Microsoft::UI::Xaml;
        namespace wgcx = ::winrt::Microsoft::Graphics::Canvas::UI::Xaml;
        namespace dispatching = ::winrt::Microsoft::UI::Dispatching;

        // Long enough for WinUI to raise the Loaded that follows an Unloaded when a panel moves.
        constexpr std::chrono::milliseconds StuckCanvasWait{ 250 };

        // How often a canvas is looked at again while its owner is in a drag or an edit.
        constexpr std::chrono::milliseconds BusyOwnerWait{ 500 };

        // How long after a failed try the next one is, and how many tries there are.
        constexpr std::chrono::milliseconds FailedTryWait{ 1000 };
        constexpr uint32_t MostTries{ 3 };

        std::function<void(CanvasReplacementReport const&)>& ReplacementObserver()
        {
            static std::function<void(CanvasReplacementReport const&)> observer{};
            return observer;
        }

        CanvasProblemLog& ProblemLog() noexcept
        {
            static CanvasProblemLog log{};
            return log;
        }

        struct CanvasWatch
        {
            winrt::weak_ref<wgcx::CanvasControl> Canvas{};
            std::wstring What{};
            std::function<CanvasReplacement(wgcx::CanvasControl const&)> Replace{};
            dispatching::DispatcherQueueTimer Timer{ nullptr };
            winrt::event_token LoadedToken{};
            winrt::event_token UnloadedToken{};

            // The same count the canvas keeps: Loaded adds one and Unloaded takes one away.
            int32_t Loads{};
            uint32_t Failures{};

            // What went wrong in this try after the new canvas was in place (ReplaceCanvas).
            std::wstring Problem{};

            // A long drag or edit is reported once, not every time the canvas is looked at.
            bool Deferring{};

            // Replaced, no longer needed, or given up on.
            bool Done{};
        };

        // The watch whose replace is running, so ReplaceCanvas can say which canvas a problem is in.
        // Everything here runs on the canvas's own thread.
        CanvasWatch*& Replacing() noexcept
        {
            thread_local CanvasWatch* watch{};
            return watch;
        }

        // What the exception being handled says. Only for use inside a catch.
        std::wstring CaughtProblem() noexcept
        {
            try
            {
                try
                {
                    throw;
                }
                catch (winrt::hresult_error const& error)
                {
                    return std::format(L"0x{:08X} {}", static_cast<uint32_t>(error.code().value), std::wstring_view{ error.message() });
                }
                catch (std::exception const& error)
                {
                    return std::wstring{ winrt::to_hstring(error.what()) };
                }
                catch (...)
                {
                    return std::wstring{ L"an unknown exception" };
                }
            }
            catch (...)
            {
                // Describing it failed too, which only running out of memory does.
                return std::wstring{};
            }
        }

        // Puts the pieces together, cut short if they're long, without taking any memory, since
        // this can run when there's none left. They go to the log the app gave, or the debugger.
        void Tell(_In_ std::initializer_list<std::wstring_view> pieces) noexcept
        {
            wchar_t text[512]{};
            size_t used{};

            for (auto const piece : pieces)
            {
                auto const count = (std::min)(std::size(text) - 1 - used, piece.size());

                if (count > 0)
                {
                    std::wmemcpy(text + used, piece.data(), count);
                    used += count;
                }
            }

            text[used] = L'\0';

            if (auto const log = ProblemLog())
            {
                log(text);
            }
            else
            {
                ::OutputDebugStringW(text);
                ::OutputDebugStringW(L"\n");
            }
        }

        void Report(
            _In_ std::wstring_view what,
            _In_ std::optional<CanvasReplacement> outcome,
            _In_ uint32_t failures,
            _In_ bool gaveUp,
            _In_ std::wstring_view problem) noexcept
        {
            bool told{};

            try
            {
                if (auto const& observer = ReplacementObserver())
                {
                    observer(CanvasReplacementReport{ what, outcome, failures, gaveUp, problem });
                    told = true;
                }
            }
            catch (...)
            {
                auto const why = CaughtProblem();
                Tell({ L"A canvas replacement observer failed while reporting on ", what, L": ", why });
            }

            if (!told && (!problem.empty() || gaveUp || outcome == CanvasReplacement::Failed))
            {
                Tell({ L"A canvas that stopped drawing, ", what, gaveUp ? L", was given up on: " : L", had a problem: ", problem });
            }
        }

        // For what goes wrong once a new canvas is in place, which doesn't undo the replacement.
        void NoteProblem(_In_ std::wstring_view step) noexcept
        {
            auto const problem = CaughtProblem();

            if (auto const watch = Replacing())
            {
                try
                {
                    watch->Problem += std::format(L"{}{}: {}", watch->Problem.empty() ? L"" : L"; ", step, problem);
                    return;
                }
                catch (...)
                {
                    // Reported on its own below instead.
                }
            }

            Report(Replacing() ? std::wstring_view{ Replacing()->What } : std::wstring_view{ L"canvas" }, std::nullopt, 0, false, problem);
        }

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

        // A drag on the canvas itself: it still gets the pointer, and a new canvas would lose it.
        bool HoldsPointer(_In_ wgcx::CanvasControl const& canvas)
        {
            auto const captures = canvas.PointerCaptures();
            return captures != nullptr && captures.Size() > 0;
        }

        void Arm(_Inout_ CanvasWatch& watch, _In_ std::chrono::milliseconds wait)
        {
            watch.Timer.Stop();
            watch.Timer.Interval(wait);
            watch.Timer.Start();
        }

        // The watch is over: nothing about this canvas is looked at again.
        void EndWatch(_Inout_ CanvasWatch& watch, _In_ wgcx::CanvasControl const& canvas) noexcept
        {
            watch.Done = true;

            try
            {
                if (watch.Timer != nullptr)
                {
                    watch.Timer.Stop();
                }

                canvas.Loaded(watch.LoadedToken);
                canvas.Unloaded(watch.UnloadedToken);
            }
            catch (...)
            {
                // Done keeps the handlers from acting, so this costs only the memory they hold.
                Report(watch.What, std::nullopt, watch.Failures, false, CaughtProblem());
            }
        }

        void CheckCanvas(_In_ std::shared_ptr<CanvasWatch> const& watch)
        {
            auto const canvas = watch->Canvas.get();

            // A failed try can take the canvas out of the window, as when the owner's panel was
            // cleared to be built again, so after one the owner is asked again wherever it is.
            if (canvas == nullptr || watch->Done || watch->Loads > 0 || (watch->Failures == 0 && !InWindow(canvas)))
            {
                watch->Deferring = false;
                return;
            }

            auto outcome = CanvasReplacement::Deferred;
            std::wstring problem{};

            if (!HoldsPointer(canvas))
            {
                watch->Problem.clear();
                auto const outer = std::exchange(Replacing(), watch.get());

                try
                {
                    outcome = watch->Replace(canvas);
                }
                catch (...)
                {
                    outcome = CanvasReplacement::Failed;
                    problem = CaughtProblem();
                }

                Replacing() = outer;

                if (!watch->Problem.empty())
                {
                    problem = problem.empty() ? std::move(watch->Problem) : problem + L"; " + watch->Problem;
                    watch->Problem.clear();
                }
            }

            switch (outcome)
            {
            case CanvasReplacement::Deferred:
                if (!std::exchange(watch->Deferring, true))
                {
                    Report(watch->What, outcome, watch->Failures, false, problem);
                }

                Arm(*watch, BusyOwnerWait);
                return;

            case CanvasReplacement::Failed:
            {
                watch->Deferring = false;
                ++watch->Failures;
                bool const gaveUp = watch->Failures >= MostTries;

                if (gaveUp)
                {
                    EndWatch(*watch, canvas);
                }
                else
                {
                    Arm(*watch, FailedTryWait);
                }

                Report(watch->What, outcome, watch->Failures, gaveUp, problem);
                return;
            }

            case CanvasReplacement::Replaced:
            case CanvasReplacement::NotNeeded:
            default:
                watch->Deferring = false;
                EndWatch(*watch, canvas);
                Report(watch->What, outcome, watch->Failures, false, problem);
                return;
            }
        }

        void QueueCheck(_In_ std::shared_ptr<CanvasWatch> const& watch, _In_ wgcx::CanvasControl const& canvas)
        {
            if (watch->Done || watch->Loads > 0 || !InWindow(canvas))
            {
                return;
            }

            if (watch->Timer == nullptr)
            {
                watch->Timer = canvas.DispatcherQueue().CreateTimer();
                watch->Timer.IsRepeating(false);
                watch->Timer.Tick([weak = std::weak_ptr<CanvasWatch>{ watch }](dispatching::DispatcherQueueTimer const&, winrt::Windows::Foundation::IInspectable const&) noexcept
                {
                    auto const current = weak.lock();

                    if (current == nullptr)
                    {
                        return;
                    }

                    try
                    {
                        CheckCanvas(current);
                    }
                    catch (...)
                    {
                        Report(current->What, std::nullopt, current->Failures, false, CaughtProblem());
                    }
                });
            }

            Arm(*watch, StuckCanvasWait);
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

        void FocusWhenLoaded(_In_ wgcx::CanvasControl const& fresh, _In_ std::wstring what)
        {
            if (fresh.Focus(mux::FocusState::Programmatic))
            {
                return;
            }

            auto const token = std::make_shared<winrt::event_token>();
            *token = fresh.Loaded([token, what = std::move(what)](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
            {
                try
                {
                    auto const element = sender.as<wgcx::CanvasControl>();
                    element.Loaded(*token);
                    element.Focus(mux::FocusState::Programmatic);
                }
                catch (...)
                {
                    Report(what, std::nullopt, 0, false, CaughtProblem());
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
    void ObserveCanvasReplacements(std::function<void(CanvasReplacementReport const&)> observer)
    {
        ReplacementObserver() = std::move(observer);
    }

    _Use_decl_annotations_
    void LogCanvasProblems(CanvasProblemLog log) noexcept
    {
        ProblemLog() = log;
    }

    _Use_decl_annotations_
    void WatchCanvas(
        wgcx::CanvasControl const& canvas,
        std::wstring what,
        std::function<CanvasReplacement(wgcx::CanvasControl const&)> replace)
    {
        if (canvas == nullptr || !replace)
        {
            return;
        }

        auto const watch = std::make_shared<CanvasWatch>();
        watch->Canvas = winrt::make_weak(canvas);
        watch->What = std::move(what);
        watch->Replace = std::move(replace);

        // The canvas keeps its handlers and they keep the watch, until the watch ends and takes
        // them off.
        watch->LoadedToken = canvas.Loaded([watch](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
        {
            try
            {
                ++watch->Loads;
                QueueCheck(watch, sender.as<wgcx::CanvasControl>());
            }
            catch (...)
            {
                Report(watch->What, std::nullopt, watch->Failures, false, CaughtProblem());
            }
        });

        watch->UnloadedToken = canvas.Unloaded([watch](winrt::Windows::Foundation::IInspectable const& sender, mux::RoutedEventArgs const&) noexcept
        {
            try
            {
                --watch->Loads;
                QueueCheck(watch, sender.as<wgcx::CanvasControl>());
            }
            catch (...)
            {
                Report(watch->What, std::nullopt, watch->Failures, false, CaughtProblem());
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

        // A tooltip can have only one owner, so stale lets go of it first, and has it back if fresh
        // can't take its place.
        auto const tip = mux::Controls::ToolTipService::GetToolTip(stale);

        if (tip != nullptr)
        {
            stale.ClearValue(mux::Controls::ToolTipService::ToolTipProperty());
        }

        bool placed{};

        try
        {
            placed = Place(stale.Parent(), stale, fresh) || Place(mux::Media::VisualTreeHelper::GetParent(stale), stale, fresh);
        }
        catch (...)
        {
            if (tip != nullptr)
            {
                mux::Controls::ToolTipService::SetToolTip(stale, tip);
            }

            throw;
        }

        if (!placed)
        {
            if (tip != nullptr)
            {
                mux::Controls::ToolTipService::SetToolTip(stale, tip);
            }

            return false;
        }

        // fresh is in place, so nothing from here on undoes that or stops the caller holding it.
        if (tip != nullptr)
        {
            try
            {
                mux::Controls::ToolTipService::SetToolTip(fresh, tip);
            }
            catch (...)
            {
                NoteProblem(L"tooltip");
            }
        }

        try
        {
            stale.ReleasePointerCaptures();
            stale.RemoveFromVisualTree();
        }
        catch (...)
        {
            NoteProblem(L"retire");
        }

        if (hadFocus)
        {
            try
            {
                FocusWhenLoaded(fresh, Replacing() ? Replacing()->What : std::wstring{ L"canvas" });
            }
            catch (...)
            {
                NoteProblem(L"focus");
            }
        }

        try
        {
            fresh.Invalidate();
        }
        catch (...)
        {
            NoteProblem(L"invalidate");
        }

        return true;
    }
}
