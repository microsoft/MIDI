// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tabs, tab strips, and splitters, with their UI Automation peers. See DockControls.h.

#include "pch.h"
#include "DockControls.h"
#include "DockText.h"
#include "DockManager.h"
#include "DockTrace.h"
#include "Splitters.h"

using winrt::Windows::System::VirtualKey;
using winrt::Windows::System::VirtualKeyModifiers;

namespace docking::ui
{
    namespace
    {
        bool KeyIsDown(_In_ int vk)
        {
            return (GetKeyState(vk) & 0x8000) != 0;
        }

        // ---------------------------------------------------------------- tab peer

        struct DockTabPeer : peers::FrameworkElementAutomationPeerT<DockTabPeer, provider::ISelectionItemProvider>
        {
            using base_type = peers::FrameworkElementAutomationPeerT<DockTabPeer, provider::ISelectionItemProvider>;

            DockTabPeer(_In_ xaml::FrameworkElement const& owner, _In_ DockTab* tab) :
                base_type(owner), m_tab(tab->get_weak())
            {
            }

            winrt::hstring GetClassNameCore() { return L"DockTab"; }
            peers::AutomationControlType GetAutomationControlTypeCore() { return peers::AutomationControlType::TabItem; }

            winrt::hstring GetNameCore()
            {
                auto tab = m_tab.get();
                return tab ? winrt::hstring(tab->manager->PaneTitle(tab->pane)) : winrt::hstring{};
            }

            foundation::IInspectable GetPatternCore(_In_ peers::PatternInterface pattern)
            {
                if (pattern == peers::PatternInterface::SelectionItem)
                {
                    return *this;
                }

                return base_type::GetPatternCore(pattern);
            }

            bool IsSelected()
            {
                auto tab = m_tab.get();
                return tab && tab->selected;
            }

            provider::IRawElementProviderSimple SelectionContainer()
            {
                auto tab = m_tab.get();

                if (!tab || !tab->strip)
                {
                    return nullptr;
                }

                auto peer = peers::FrameworkElementAutomationPeer::FromElement(tab->strip);
                return peer ? ProviderFromPeer(peer) : nullptr;
            }

            void AddToSelection() { Select(); }
            void RemoveFromSelection() {}

            void Select()
            {
                if (auto tab = m_tab.get())
                {
                    tab->manager->ActivatePane(tab->pane);
                }
            }

        private:
            winrt::weak_ref<DockTab> m_tab;
        };

        // ---------------------------------------------------------------- tab strip peer

        struct DockTabStripPeer : peers::FrameworkElementAutomationPeerT<DockTabStripPeer, provider::ISelectionProvider>
        {
            using base_type = peers::FrameworkElementAutomationPeerT<DockTabStripPeer, provider::ISelectionProvider>;

            DockTabStripPeer(_In_ xaml::FrameworkElement const& owner, _In_ DockTabStrip* strip) :
                base_type(owner), m_strip(strip->get_weak())
            {
            }

            winrt::hstring GetClassNameCore() { return L"DockTabStrip"; }
            peers::AutomationControlType GetAutomationControlTypeCore() { return peers::AutomationControlType::Tab; }

            winrt::hstring GetNameCore()
            {
                auto strip = m_strip.get();

                if (strip && !strip->label.empty())
                {
                    return winrt::hstring(strip->label);
                }

                return strip ? winrt::hstring(strip->manager->GroupName(strip->group)) : winrt::hstring{};
            }

            foundation::IInspectable GetPatternCore(_In_ peers::PatternInterface pattern)
            {
                if (pattern == peers::PatternInterface::Selection)
                {
                    return *this;
                }

                return base_type::GetPatternCore(pattern);
            }

            bool CanSelectMultiple() { return false; }
            bool IsSelectionRequired() { return true; }

            winrt::com_array<provider::IRawElementProviderSimple> GetSelection()
            {
                if (auto strip = m_strip.get())
                {
                    for (auto const& tab : strip->tabs)
                    {
                        if (tab->selected)
                        {
                            auto peer = peers::FrameworkElementAutomationPeer::FromElement(tab.as<xaml::UIElement>());

                            if (peer)
                            {
                                return winrt::com_array<provider::IRawElementProviderSimple>{ ProviderFromPeer(peer) };
                            }
                        }
                    }
                }

                return winrt::com_array<provider::IRawElementProviderSimple>{};
            }

        private:
            winrt::weak_ref<DockTabStrip> m_strip;
        };

        // ---------------------------------------------------------------- splitter peer

        struct DockSplitterPeer : peers::FrameworkElementAutomationPeerT<DockSplitterPeer, provider::IRangeValueProvider>
        {
            using base_type = peers::FrameworkElementAutomationPeerT<DockSplitterPeer, provider::IRangeValueProvider>;

            DockSplitterPeer(_In_ xaml::FrameworkElement const& owner, _In_ DockSplitter* splitter) :
                base_type(owner), m_splitter(splitter->get_weak())
            {
            }

            winrt::hstring GetClassNameCore() { return L"DockSplitter"; }
            peers::AutomationControlType GetAutomationControlTypeCore() { return peers::AutomationControlType::Custom; }
            winrt::hstring GetLocalizedControlTypeCore() { return winrt::hstring(text::Get(L"SplitterControlType")); }

            winrt::hstring GetNameCore()
            {
                auto s = m_splitter.get();
                return s ? winrt::hstring(s->name) : winrt::hstring{};
            }

            foundation::IInspectable GetPatternCore(_In_ peers::PatternInterface pattern)
            {
                if (pattern == peers::PatternInterface::RangeValue)
                {
                    return *this;
                }

                return base_type::GetPatternCore(pattern);
            }

            double Value()
            {
                auto s = m_splitter.get();
                return s ? std::round(s->Percent()) : 0.0;
            }

            bool IsReadOnly() { return false; }
            double Maximum() { return 100; }
            double Minimum() { return 0; }
            double LargeChange() { return 10; }
            double SmallChange() { return 1; }

            void SetValue(_In_ double value)
            {
                if (auto s = m_splitter.get())
                {
                    double old = s->Percent();

                    if (s->SetPercent(value))
                    {
                        s->RaiseValueChanged(old);
                    }
                }
            }

        private:
            winrt::weak_ref<DockSplitter> m_splitter;
        };

        // ---------------------------------------------------------------- slide-out grip peer

        struct DockSlideGripPeer : peers::FrameworkElementAutomationPeerT<DockSlideGripPeer, provider::IRangeValueProvider>
        {
            using base_type = peers::FrameworkElementAutomationPeerT<DockSlideGripPeer, provider::IRangeValueProvider>;

            DockSlideGripPeer(_In_ xaml::FrameworkElement const& owner, _In_ DockSlideGrip* grip) :
                base_type(owner), m_grip(grip->get_weak())
            {
            }

            winrt::hstring GetClassNameCore() { return L"DockSlideGrip"; }
            peers::AutomationControlType GetAutomationControlTypeCore() { return peers::AutomationControlType::Custom; }
            winrt::hstring GetLocalizedControlTypeCore() { return winrt::hstring(text::Get(L"SplitterControlType")); }

            winrt::hstring GetNameCore()
            {
                auto g = m_grip.get();
                return g ? winrt::hstring(g->name) : winrt::hstring{};
            }

            foundation::IInspectable GetPatternCore(_In_ peers::PatternInterface pattern)
            {
                if (pattern == peers::PatternInterface::RangeValue)
                {
                    return *this;
                }

                return base_type::GetPatternCore(pattern);
            }

            double Value()
            {
                auto g = m_grip.get();
                return g ? std::round(g->size) : 0.0;
            }

            bool IsReadOnly() { return false; }
            double Maximum() { auto g = m_grip.get(); return g ? g->maxSize : 2000.0; }
            double Minimum() { return 120; }
            double LargeChange() { return 16; }
            double SmallChange() { return 1; }

            void SetValue(_In_ double value)
            {
                if (auto g = m_grip.get())
                {
                    g->Resize(value, true);
                }
            }

        private:
            winrt::weak_ref<DockSlideGrip> m_grip;
        };

        xshapes::Rectangle MakeMark(_In_ int column)
        {
            xshapes::Rectangle mark;
            mark.Style(DockStyle(L"DockAccent"));
            mark.Width(3);
            mark.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 4));
            mark.HorizontalAlignment(column == 0 ? xaml::HorizontalAlignment::Left : xaml::HorizontalAlignment::Right);
            mark.Visibility(xaml::Visibility::Collapsed);
            mark.IsHitTestVisible(false);
            controls::Grid::SetColumnSpan(mark, 3);
            return mark;
        }
    }

    // -------------------------------------------------------------------- DockTab

    _Use_decl_annotations_
    DockTab::DockTab(DockManager* m, PaneId p, NodeId g, Side e) :
        manager(m), pane(std::move(p)), group(g), edge(e)
    {
        IsTabStop(true);
        UseSystemFocusVisuals(true);
        HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
        Padding(xaml::ThicknessHelper::FromUniformLength(0));
        auto const& sizes = manager->Sizes();
        double height = sizes.tabHeight;
        double padLeft = sizes.tabPadding.left;
        double padRight = sizes.tabPadding.right;
        auto look = manager->PaneLookFor(pane);
        Height(height);

        root = controls::Grid();
        root.Style(DockStyle(L"DockTabRoot"));
        root.Padding(xaml::ThicknessHelper::FromLengths(padLeft, 0, padRight, 0));
        root.ColumnSpacing(6);
        auto defs = root.ColumnDefinitions();
        defs.Append(controls::ColumnDefinition());
        defs.Append(controls::ColumnDefinition());
        defs.Append(controls::ColumnDefinition());
        defs.GetAt(0).Width(xaml::GridLengthHelper::Auto());
        defs.GetAt(1).Width(xaml::GridLengthHelper::Auto());
        defs.GetAt(2).Width(xaml::GridLengthHelper::FromPixels(std::min(18.0, height - 2)));

        auto spec = manager->Pane(pane);
        icon = MakeIcon(spec && !spec->glyph.empty() ? spec->glyph.c_str() : L"\uE737", std::clamp(look.tabTitleSize + 2, 10.0, 16.0));
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetAccessibilityView(icon, peers::AccessibilityView::Raw);
        root.Children().Append(icon);

        text = controls::TextBlock();
        text.Style(DockStyle(L"DockTabText"));
        text.Text(manager->PaneTitle(pane));
        text.MaxWidth(180);
        text.FontSize(look.tabTitleSize);
        text.FontFamily(media::FontFamily(manager->GetAppearance().Resolve(FontPlace::Tabs).family));

        if (look.tabTitleColor)
        {
            uint32_t c = *look.tabTitleColor;
            text.Foreground(media::SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(static_cast<uint8_t>(c >> 24), static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c))));
        }
        controls::Grid::SetColumn(text, 1);
        root.Children().Append(text);

        if (spec && !spec->tooltip.empty())
        {
            controls::ToolTipService::SetToolTip(root, winrt::box_value(spec->tooltip));
        }


        close = controls::Button();
        close.Style(DockStyle(L"DockTabCloseButton"));
        close.Width(std::min(18.0, height - 2));
        close.Height(std::min(18.0, height - 2));
        close.Content(MakeIcon(L"\uE8BB", 9));
        automation::AutomationProperties::SetName(close, text::Format(L"CloseName", { manager->PaneTitle(pane) }));
        controls::ToolTipService::SetToolTip(close, winrt::box_value(text::Get(L"CloseTabTooltip")));
        controls::Grid::SetColumn(close, 2);
        close.Visibility(spec && !spec->canClose ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        close.Click([m = manager, p = pane](auto&&, auto&&)
            {
                m->CloseAfterAsking({ p }, [m, p]
                    {
                        std::wstring title = m->PaneArg(p);

                        if (m->ClosePane(p))
                        {
                            m->ReportGesture(L"window.closePane", { { L"Pane", title } });
                        }
                    });
            });
        root.Children().Append(close);

        accent = xshapes::Rectangle();
        accent.Style(DockStyle(L"DockAccent"));
        accent.Height(2);
        accent.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        accent.Margin(xaml::ThicknessHelper::FromLengths(-padLeft, 0, -padRight, 0));
        accent.IsHitTestVisible(false);
        controls::Grid::SetColumnSpan(accent, 3);
        root.Children().Append(accent);

        markBefore = MakeMark(0);
        markBefore.Margin(xaml::ThicknessHelper::FromLengths(-padLeft, 4, 0, 4));
        markAfter = MakeMark(2);
        markAfter.Margin(xaml::ThicknessHelper::FromLengths(0, 4, -padRight, 4));
        root.Children().Append(markBefore);
        root.Children().Append(markAfter);

        if (edge != Side::Center)
        {
            close.Visibility(xaml::Visibility::Collapsed);
            root.Padding(xaml::ThicknessHelper::FromLengths(padLeft, 0, padLeft, 0));
            defs.GetAt(2).Width(xaml::GridLengthHelper::FromPixels(0));
        }

        if (edge == Side::Left || edge == Side::Right)
        {
            // Reads top to bottom: the row is turned a quarter clockwise inside a canvas, which
            // doesn't clip it, and the tab takes the turned size.
            root.Measure(foundation::Size{ std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() });
            double length = root.DesiredSize().Width;

            if (length < 20)
            {
                length = 44 + 7.0 * manager->PaneTitle(pane).size();
            }

            root.Width(length);
            root.Height(height);
            media::CompositeTransform turn;
            turn.Rotation(90);
            turn.TranslateX(height);
            root.RenderTransform(turn);
            controls::Canvas canvas;
            canvas.Width(height);
            canvas.Height(length);
            canvas.Children().Append(root);
            Width(height);
            Height(length);
            Content(canvas);
        }
        else
        {
            Content(root);
        }

        SetSelected(false);

        ContextRequested([m = manager, p = pane](xaml::UIElement const& sender, input::ContextRequestedEventArgs const& args)
            {
                args.Handled(true);
                m->ShowPaneMenu(p, false, sender, ContextPoint(sender, args));
            });
    }

    peers::AutomationPeer DockTab::OnCreateAutomationPeer()
    {
        return winrt::make<DockTabPeer>(get_strong().as<xaml::FrameworkElement>(), this);
    }

    _Use_decl_annotations_
    void DockTab::SetSelected(bool value)
    {
        selected = value;
        root.Style(DockStyle(value ? L"DockTabRootSelected" : L"DockTabRoot"));
        text.Style(DockStyle(value ? L"DockTabTextSelected" : L"DockTabText"));
        accent.Visibility(value ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        close.Opacity(value ? 1.0 : 0.0);
        close.IsHitTestVisible(value);
    }

    _Use_decl_annotations_
    void DockTab::SetInsertMark(bool before, bool after)
    {
        markBefore.Visibility(before ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        markAfter.Visibility(after ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    }

    _Use_decl_annotations_
    void DockTab::OnPointerPressed(input::PointerRoutedEventArgs const& args)
    {
        auto point = args.GetCurrentPoint(*this);

        if (point.Properties().IsMiddleButtonPressed())
        {
            args.Handled(true);
            manager->CloseAfterAsking({ pane }, [m = manager, p = pane]
                {
                    std::wstring title = m->PaneArg(p);

                    if (m->ClosePane(p))
                    {
                        m->ReportGesture(L"window.closePane", { { L"Pane", title } });
                    }
                });

            return;
        }

        if (point.Properties().IsLeftButtonPressed())
        {
            args.Handled(true);
            Focus(xaml::FocusState::Pointer);
            auto self = get_strong().as<xaml::UIElement>();

            if (edge != Side::Center)
            {
                Guarded(L"edge tab press", [&] { manager->OnEdgeTabPointerPressed(pane, self, args); });
            }
            else
            {
                Guarded(L"tab press", [&] { manager->OnTabPointerPressed(pane, self, args); });
            }
        }
    }

    _Use_decl_annotations_
    void DockTab::OnPointerMoved(input::PointerRoutedEventArgs const& args)
    {
        Guarded(L"tab move", [&] { manager->OnTabPointerMoved(args); });
    }

    _Use_decl_annotations_
    void DockTab::OnPointerReleased(input::PointerRoutedEventArgs const& args)
    {
        if (edge != Side::Center)
        {
            args.Handled(true);
            Guarded(L"edge tab release", [&] { manager->OnEdgeTabPointerReleased(pane); });
            return;
        }

        Guarded(L"tab release", [&] { manager->OnTabPointerReleased(args); });
    }

    _Use_decl_annotations_
    void DockTab::OnPointerCaptureLost(input::PointerRoutedEventArgs const& args)
    {
        Trace(L"tab capture lost");
        Guarded(L"tab capture lost", [&] { manager->OnTabPointerReleased(args); });
    }

    _Use_decl_annotations_
    void DockTab::OnKeyDown(input::KeyRoutedEventArgs const& args)
    {
        if (edge != Side::Center)
        {
            // Along a collapsed-panes strip: any arrow moves to the next tab; Enter slides it out.
            auto key = args.Key();
            int delta = (key == VirtualKey::Down || key == VirtualKey::Right) ? 1 : (key == VirtualKey::Up || key == VirtualKey::Left) ? -1 : 0;
            auto s = owner;

            if (delta != 0 && s && !KeyIsDown(VK_CONTROL) && !KeyIsDown(VK_MENU))
            {
                args.Handled(true);
                auto& tabs = s->tabs;
                auto it = std::find_if(tabs.begin(), tabs.end(), [this](auto const& t) { return t.get() == this; });

                if (it != tabs.end())
                {
                    int n = static_cast<int>(tabs.size());
                    int i = static_cast<int>(it - tabs.begin());
                    tabs[static_cast<size_t>((i + delta + n) % n)]->Focus(xaml::FocusState::Keyboard);
                }
            }
            else if (key == VirtualKey::Enter || key == VirtualKey::Space)
            {
                args.Handled(true);
                manager->ActivatePane(pane);
            }

            return;
        }

        switch (args.Key())
        {
        case VirtualKey::Left:
        case VirtualKey::Right:
            if (!KeyIsDown(VK_CONTROL) && !KeyIsDown(VK_MENU))
            {
                args.Handled(true);
                manager->NextTab(args.Key() == VirtualKey::Left);
            }

            break;
        case VirtualKey::Enter:
        case VirtualKey::Space:
            args.Handled(true);
            manager->ActivatePane(pane);
            break;
        default:
            break;
        }
    }

    // -------------------------------------------------------------------- DockTabStrip

    _Use_decl_annotations_
    DockTabStrip::DockTabStrip(DockManager* m, NodeId g) :
        manager(m), group(g)
    {
        Orientation(controls::Orientation::Horizontal);
    }

    peers::AutomationPeer DockTabStrip::OnCreateAutomationPeer()
    {
        return winrt::make<DockTabStripPeer>(get_strong().as<xaml::FrameworkElement>(), this);
    }

    // -------------------------------------------------------------------- DockSplitter

    _Use_decl_annotations_
    DockSplitter::DockSplitter(DockManager* m, NodeId s, size_t i, Orientation o, std::wstring n) :
        manager(m), split(s), index(i), orientation(o), name(std::move(n))
    {
        IsTabStop(true);
        UseSystemFocusVisuals(true);
        HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
        Padding(xaml::ThicknessHelper::FromUniformLength(0));

        line = xshapes::Rectangle();
        line.Style(DockStyle(L"DockSplitterLine"));
        controls::Grid hit;
        hit.Background(media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
        hit.Children().Append(line);
        Content(hit);
        SetGap(4, 8);

        // Told when the input switches between a mouse and touch or pen, while it's in a window.
        Loaded([this](auto&&, auto&&)
            {
                manager->TrackSplitter(*this, [this](bool touch) { ApplyHitWidth(touch); });
                ApplyHitWidth(manager->TouchInput());
            });

        ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(orientation == Orientation::Horizontal ?
            winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast :
            winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeNorthSouth));
    }

    _Use_decl_annotations_
    void DockSplitter::SetGap(double gapWidth, double hitWidth)
    {
        gap = gapWidth;
        densityHitWidth = hitWidth;

        // In a gap the backdrop shows through; with no gap a divider keeps the panes apart.
        line.Style(DockStyle(gap > 0 ? L"DockSplitterLine" : L"DockSplitterDivider"));
        line.Opacity(gap > 0 ? 0.0 : 1.0);
        ApplyHitWidth(manager && manager->TouchInput());
    }

    _Use_decl_annotations_
    void DockSplitter::ApplyHitWidth(bool touch)
    {
        double visible = std::max(gap, 1.0);
        double extra = (SplitterHitWidth(gap, densityHitWidth, touch) - visible) / 2;
        bool across = orientation == Orientation::Horizontal;

        line.Margin(across ? xaml::ThicknessHelper::FromLengths(extra, 0, extra, 0) : xaml::ThicknessHelper::FromLengths(0, extra, 0, extra));
        Margin(across ? xaml::ThicknessHelper::FromLengths(-extra, 0, -extra, 0) : xaml::ThicknessHelper::FromLengths(0, -extra, 0, -extra));

        if (across)
        {
            Width(visible + 2 * extra);
        }
        else
        {
            Height(visible + 2 * extra);
        }
    }

    peers::AutomationPeer DockSplitter::OnCreateAutomationPeer()
    {
        return winrt::make<DockSplitterPeer>(get_strong().as<xaml::FrameworkElement>(), this);
    }

    double DockSplitter::Percent() const
    {
        auto node = manager->Current().FindNode(split);

        if (!node || node->isGroup || index == 0 || index >= node->weights.size())
        {
            return 50;
        }

        double a = node->weights[index - 1];
        double b = node->weights[index];
        return a + b > 0 ? 100.0 * a / (a + b) : 50;
    }

    _Use_decl_annotations_
    bool DockSplitter::SetPercent(double percent)
    {
        auto node = manager->Current().FindNode(split);

        if (!node || node->isGroup)
        {
            return false;
        }

        double total = 0;

        for (double w : node->weights)
        {
            total += w;
        }

        double pair = (node->weights[index - 1] + node->weights[index]) / total;
        double target = std::clamp(percent, 0.0, 100.0) / 100.0 * pair;
        double current = node->weights[index - 1] / total;
        return manager->OnSplitterKey(split, index, target - current);
    }

    _Use_decl_annotations_
    void DockSplitter::RaiseValueChanged(double oldValue)
    {
        if (auto peer = peers::FrameworkElementAutomationPeer::FromElement(*this))
        {
            peer.RaisePropertyChangedEvent(automation::RangeValuePatternIdentifiers::ValueProperty(), winrt::box_value(std::round(oldValue)), winrt::box_value(std::round(Percent())));
        }
    }

    _Use_decl_annotations_
    void DockSplitter::OnPointerPressed(input::PointerRoutedEventArgs const& args)
    {
        if (!args.GetCurrentPoint(*this).Properties().IsLeftButtonPressed())
        {
            return;
        }

        args.Handled(true);
        CapturePointer(args.Pointer());
        dragging = true;
        auto pos = args.GetCurrentPoint(nullptr).Position();
        lastPos = orientation == Orientation::Horizontal ? pos.X : pos.Y;

        auto parent = media::VisualTreeHelper::GetParent(*this).try_as<xaml::FrameworkElement>();
        sizeDips = parent ? (orientation == Orientation::Horizontal ? parent.ActualWidth() : parent.ActualHeight()) : 0;
        manager->OnSplitterDrag(split, index, 0, sizeDips, true);
    }

    _Use_decl_annotations_
    void DockSplitter::OnPointerMoved(input::PointerRoutedEventArgs const& args)
    {
        if (!dragging)
        {
            return;
        }

        args.Handled(true);
        auto pos = args.GetCurrentPoint(nullptr).Position();
        double now = orientation == Orientation::Horizontal ? pos.X : pos.Y;
        double delta = now - lastPos;

        if (std::abs(delta) >= 1)
        {
            lastPos = now;
            manager->OnSplitterDrag(split, index, delta, sizeDips, false);
        }
    }

    _Use_decl_annotations_
    void DockSplitter::OnPointerReleased(input::PointerRoutedEventArgs const& args)
    {
        if (dragging)
        {
            dragging = false;
            ReleasePointerCapture(args.Pointer());
            args.Handled(true);
            Guarded(L"splitter release", [&] { manager->OnSplitterReleased(split, index); });
        }
    }

    _Use_decl_annotations_
    void DockSplitter::OnKeyDown(input::KeyRoutedEventArgs const& args)
    {
        auto parent = media::VisualTreeHelper::GetParent(*this).try_as<xaml::FrameworkElement>();
        double size = parent ? (orientation == Orientation::Horizontal ? parent.ActualWidth() : parent.ActualHeight()) : 0;

        if (size <= 0)
        {
            return;
        }

        double step = (KeyIsDown(VK_CONTROL) ? 1.0 : 16.0) / size;
        double delta = 0;
        bool horizontal = orientation == Orientation::Horizontal;

        switch (args.Key())
        {
        case VirtualKey::Left:
            delta = horizontal ? -step : 0;
            break;
        case VirtualKey::Right:
            delta = horizontal ? step : 0;
            break;
        case VirtualKey::Up:
            delta = horizontal ? 0 : -step;
            break;
        case VirtualKey::Down:
            delta = horizontal ? 0 : step;
            break;
        case VirtualKey::Home:
            delta = -1;
            break;
        case VirtualKey::End:
            delta = 1;
            break;
        default:
            return;
        }

        args.Handled(true);

        if (delta == 0)
        {
            return;
        }

        double old = Percent();

        if (manager->OnSplitterKey(split, index, delta))
        {
            RaiseValueChanged(old);
        }
    }

    _Use_decl_annotations_
    void DockSplitter::OnGotFocus(xaml::RoutedEventArgs const&)
    {
        line.Style(DockStyle(L"DockAccent"));
    }

    _Use_decl_annotations_
    void DockSplitter::OnLostFocus(xaml::RoutedEventArgs const&)
    {
        line.Style(DockStyle(L"DockSplitterLine"));
    }

    // -------------------------------------------------------------------- GroupView

    _Use_decl_annotations_
    void GroupView::SetFocused(bool value)
    {
        focused = value;
        header.Style(DockStyle(value ? L"DockHeaderFocused" : L"DockHeader"));

        // No accent line across the top of the focused group: a bar above the tabs makes them
        // harder to read. The selected tab's underline and the header's look still show focus.
        focusLine.Visibility(xaml::Visibility::Collapsed);
    }

    // -------------------------------------------------------------------- DockSlideGrip

    _Use_decl_annotations_
    DockSlideGrip::DockSlideGrip(DockManager* m, NodeId g, Side e, xaml::FrameworkElement p, double s, std::wstring n) :
        manager(m), group(g), edge(e), panel(std::move(p)), size(s), name(std::move(n))
    {
        IsTabStop(true);
        UseSystemFocusVisuals(true);
        HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
        VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
        Padding(xaml::ThicknessHelper::FromUniformLength(0));
        bool across = edge == Side::Left || edge == Side::Right;

        xshapes::Rectangle line;
        line.Style(DockStyle(L"DockSlideGripLine"));

        if (across)
        {
            Width(5);
            line.Width(2);
            HorizontalAlignment(edge == Side::Left ? xaml::HorizontalAlignment::Right : xaml::HorizontalAlignment::Left);
        }
        else
        {
            Height(5);
            line.Height(2);
            VerticalAlignment(edge == Side::Top ? xaml::VerticalAlignment::Bottom : xaml::VerticalAlignment::Top);
        }

        Content(line);
        ProtectedCursor(winrt::Microsoft::UI::Input::InputSystemCursor::Create(across ?
            winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeWestEast : winrt::Microsoft::UI::Input::InputSystemCursorShape::SizeNorthSouth));
        automation::AutomationProperties::SetName(*this, name);
    }

    peers::AutomationPeer DockSlideGrip::OnCreateAutomationPeer()
    {
        return winrt::make<DockSlideGripPeer>(get_strong().as<xaml::FrameworkElement>(), this);
    }

    _Use_decl_annotations_
    void DockSlideGrip::Resize(double dips, bool done, bool fromPointer)
    {
        if (auto parent = media::VisualTreeHelper::GetParent(panel).try_as<xaml::FrameworkElement>())
        {
            double room = (edge == Side::Left || edge == Side::Right) ? parent.ActualWidth() : parent.ActualHeight();

            if (room > 0)
            {
                maxSize = std::max(120.0, room * 0.95);
            }
        }

        size = std::clamp(dips, 120.0, maxSize);

        if (edge == Side::Left || edge == Side::Right)
        {
            panel.Width(size);
        }
        else
        {
            panel.Height(size);
        }

        if (done)
        {
            manager->OnSlideOutResized(group, size, fromPointer);
        }
    }

    _Use_decl_annotations_
    void DockSlideGrip::OnPointerPressed(input::PointerRoutedEventArgs const& args)
    {
        if (!args.GetCurrentPoint(*this).Properties().IsLeftButtonPressed())
        {
            return;
        }

        args.Handled(true);
        auto pos = args.GetCurrentPoint(nullptr).Position();
        startPos = (edge == Side::Left || edge == Side::Right) ? pos.X : pos.Y;
        startSize = size;
        dragging = CapturePointer(args.Pointer());
    }

    _Use_decl_annotations_
    void DockSlideGrip::OnPointerMoved(input::PointerRoutedEventArgs const& args)
    {
        if (!dragging)
        {
            return;
        }

        auto pos = args.GetCurrentPoint(nullptr).Position();
        double now = (edge == Side::Left || edge == Side::Right) ? pos.X : pos.Y;
        double delta = (edge == Side::Left || edge == Side::Top) ? now - startPos : startPos - now;
        Resize(startSize + delta, false);
    }

    _Use_decl_annotations_
    void DockSlideGrip::OnPointerReleased(input::PointerRoutedEventArgs const& args)
    {
        if (!dragging)
        {
            return;
        }

        dragging = false;
        ReleasePointerCaptures();
        args.Handled(true);

        if (std::abs(size - startSize) >= 1)
        {
            Resize(size, true, true);
        }
    }

    _Use_decl_annotations_
    void DockSlideGrip::OnKeyDown(input::KeyRoutedEventArgs const& args)
    {
        auto key = args.Key();
        Side grows = edge == Side::Left ? Side::Right : edge == Side::Right ? Side::Left : edge == Side::Top ? Side::Bottom : Side::Top;
        auto sideOf = [](VirtualKey k) -> std::optional<Side>
        {
            switch (k)
            {
            case VirtualKey::Left: return Side::Left;
            case VirtualKey::Right: return Side::Right;
            case VirtualKey::Up: return Side::Top;
            case VirtualKey::Down: return Side::Bottom;
            default: return std::nullopt;
            }
        };

        auto side = sideOf(key);
        bool across = edge == Side::Left || edge == Side::Right;

        if (!side || ((*side == Side::Left || *side == Side::Right) != across))
        {
            return;
        }

        args.Handled(true);
        double step = KeyIsDown(VK_CONTROL) ? 1.0 : 16.0;
        Resize(size + (*side == grows ? step : -step), true);
    }

    _Use_decl_annotations_
    wchar_t const* EdgeName(Side edge)
    {
        switch (edge)
        {
        case Side::Left: return L"Left";
        case Side::Right: return L"Right";
        case Side::Top: return L"Top";
        default: return L"Bottom";
        }
    }

    _Use_decl_annotations_
    std::wstring EdgeLabel(Side edge)
    {
        switch (edge)
        {
        case Side::Left: return text::Get(L"EdgeStripLeft");
        case Side::Right: return text::Get(L"EdgeStripRight");
        case Side::Top: return text::Get(L"EdgeStripTop");
        default: return text::Get(L"EdgeStripBottom");
        }
    }

    _Use_decl_annotations_
    std::wstring EdgeText(Side edge)
    {
        switch (edge)
        {
        case Side::Left: return text::Get(L"EdgeLeft");
        case Side::Right: return text::Get(L"EdgeRight");
        case Side::Top: return text::Get(L"EdgeTop");
        default: return text::Get(L"EdgeBottom");
        }
    }

    _Use_decl_annotations_
    std::wstring WhereBeside(Side side, std::wstring const& group, std::wstring const& window)
    {
        switch (side)
        {
        case Side::Left: return text::Format(L"WhereLeftOf", { group, window });
        case Side::Right: return text::Format(L"WhereRightOf", { group, window });
        case Side::Top: return text::Format(L"WhereAbove", { group, window });
        case Side::Bottom: return text::Format(L"WhereBelow", { group, window });
        default: return text::Format(L"WhereAsTabWith", { group, window });
        }
    }

    _Use_decl_annotations_
    std::wstring WhereAlongEdge(Side edge, std::wstring const& window)
    {
        switch (edge)
        {
        case Side::Left: return text::Format(L"WhereAlongLeftEdge", { window });
        case Side::Right: return text::Format(L"WhereAlongRightEdge", { window });
        case Side::Top: return text::Format(L"WhereAlongTop", { window });
        default: return text::Format(L"WhereAlongBottom", { window });
        }
    }

    _Use_decl_annotations_
    std::optional<foundation::Point> ContextPoint(xaml::UIElement const& element, input::ContextRequestedEventArgs const& args)
    {
        foundation::Point point{};

        if (element && args.TryGetPosition(element, point))
        {
            return point;
        }

        return std::nullopt;
    }
}
