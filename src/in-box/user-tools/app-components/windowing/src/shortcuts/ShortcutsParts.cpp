// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Small pieces the shortcuts view is built from, and the app's appearance settings (fonts,
// density) as the view reads them: by resource key, with a fallback, so the view works the same
// with or without the docking library's appearance dictionary. Only the key names come from the
// docking library (a header, no link).

#include "pch.h"
#include "ShortcutsParts.h"
#include "AppearanceKeys.h"

namespace commandkit::ui::parts
{
    namespace
    {
        constexpr wchar_t const* ThemeNames[] = { L"Default", L"Light", L"HighContrast" };

        foundation::IInspectable Find(_In_ xaml::ResourceDictionary const& d, _In_ foundation::IInspectable const& key)
        {
            if (d.HasKey(key))
            {
                return d.Lookup(key);
            }

            for (auto name : ThemeNames)
            {
                auto themeKey = winrt::box_value(name);

                if (d.ThemeDictionaries().HasKey(themeKey))
                {
                    if (auto theme = d.ThemeDictionaries().Lookup(themeKey).try_as<xaml::ResourceDictionary>(); theme && theme.HasKey(key))
                    {
                        return theme.Lookup(key);
                    }
                }
            }

            auto merged = d.MergedDictionaries();

            for (int32_t i = static_cast<int32_t>(merged.Size()) - 1; i >= 0; i--)
            {
                if (auto found = Find(merged.GetAt(static_cast<uint32_t>(i)), key))
                {
                    return found;
                }
            }

            return nullptr;
        }

        foundation::IInspectable FindInApp(_In_z_ wchar_t const* key)
        {
            auto app = xaml::Application::Current();
            return app ? Find(app.Resources(), winrt::box_value(key)) : nullptr;
        }

        // From an element up through its parents' resources (a pane with its own look keeps the
        // keys in its content root), then the app's. An element that isn't in the live tree yet has
        // no parents (VisualTreeHelper and Parent() both give null), so it finds the app's values.
        foundation::IInspectable FindFrom(_In_ xaml::DependencyObject const& from, _In_z_ wchar_t const* key)
        {
            auto boxed = winrt::box_value(key);

            for (auto o = from; o; o = media::VisualTreeHelper::GetParent(o))
            {
                if (auto element = o.try_as<xaml::FrameworkElement>())
                {
                    if (auto found = Find(element.Resources(), boxed))
                    {
                        return found;
                    }
                }
            }

            return FindInApp(key);
        }
    }

    _Use_decl_annotations_
    double LookNumber(xaml::DependencyObject const& from, wchar_t const* key, double fallback)
    {
        return winrt::unbox_value_or<double>(from ? FindFrom(from, key) : FindInApp(key), fallback);
    }

    _Use_decl_annotations_
    media::FontFamily LookFamily(xaml::DependencyObject const& from, wchar_t const* key, wchar_t const* fallback)
    {
        auto found = from ? FindFrom(from, key) : nullptr;

        if (!found)
        {
            found = FindInApp(key);
        }

        auto family = found.try_as<media::FontFamily>();
        return family ? family : media::FontFamily(fallback);
    }

    _Use_decl_annotations_
    void FollowLook(xaml::FrameworkElement const& element, std::function<void(xaml::FrameworkElement const&)> apply)
    {
        // Now with the app's values, again once it's in a pane (whose own look may differ), and
        // whenever the app re-resolves theme resources after an appearance change.
        apply(element);
        element.Loaded([apply](foundation::IInspectable const& sender, auto&&)
            {
                if (auto e = sender.try_as<xaml::FrameworkElement>())
                {
                    apply(e);
                }
            });
        element.ActualThemeChanged([apply](xaml::FrameworkElement const& sender, auto&&) { apply(sender); });
    }

    _Use_decl_annotations_
    void FollowCodeFont(controls::TextBlock const& block, double smaller)
    {
        FollowLook(block, [smaller](xaml::FrameworkElement const& e)
            {
                auto shown = e.as<controls::TextBlock>();
                shown.FontFamily(LookFamily(e, docking::keys::CodeFontFamily, L"Cascadia Mono, Consolas"));
                shown.FontSize(std::max(8.0, LookNumber(e, docking::keys::CodeFontSize, 13) - smaller));
            });
    }

    void InstallAppearanceFallbacks()
    {
        static bool installed = false;
        auto app = xaml::Application::Current();

        if (installed || !app)
        {
            return;
        }

        installed = true;

        // Today's sizes, under everything else: the docking library's appearance dictionary, merged
        // later, wins whenever the app has one.
        xaml::ResourceDictionary d;
        auto put = [&](_In_z_ wchar_t const* key, _In_ foundation::IInspectable const& value) { d.Insert(winrt::box_value(key), value); };
        put(docking::keys::PaneTextFontSize, winrt::box_value(13.0));
        put(docking::keys::StatusBarFontSize, winrt::box_value(12.0));
        put(docking::keys::BarPadding, winrt::box_value(xaml::ThicknessHelper::FromLengths(8, 6, 8, 6)));
        put(docking::keys::ControlGap, winrt::box_value(8.0));
        put(docking::keys::RowHeight, winrt::box_value(28.0));
        put(docking::keys::CodeFontSize, winrt::box_value(13.0));
        put(docking::keys::CodeFontFamily, media::FontFamily(L"Cascadia Mono, Consolas"));
        app.Resources().MergedDictionaries().InsertAt(0, d);
    }

    _Use_decl_annotations_
    WrapRow::WrapRow(double columnSpacing, double rowSpacing) : m_spacing(columnSpacing)
    {
        m_root = controls::StackPanel();
        m_root.Spacing(rowSpacing);
    }

    _Use_decl_annotations_
    void WrapRow::Add(xaml::FrameworkElement const& element, double minWidth, bool stretch, bool end)
    {
        m_items.push_back({ element, minWidth, stretch, end });
        m_rowOf.clear();
        Arrange(m_width, true);
    }

    _Use_decl_annotations_
    void WrapRow::Arrange(double width, bool force)
    {
        if (!(width > 0))
        {
            width = std::numeric_limits<double>::infinity();
        }

        m_width = width;
        std::vector<size_t> rowOf;
        size_t row = 0;
        double x = 0;

        for (size_t i = 0; i < m_items.size(); i++)
        {
            auto const& item = m_items[i];
            double w = item.minWidth;

            if (!item.stretch && width < std::numeric_limits<double>::infinity())
            {
                item.element.Measure(foundation::Size{ std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity() });
                w = std::max(w, static_cast<double>(item.element.DesiredSize().Width));
            }

            if (i > 0 && x + m_spacing + w > width + 0.5)
            {
                row++;
                x = w;
            }
            else
            {
                x += (i > 0 ? m_spacing : 0) + w;
            }

            rowOf.push_back(row);
        }

        if (!force && rowOf == m_rowOf)
        {
            return;
        }

        m_rowOf = rowOf;

        for (auto const& old : m_root.Children())
        {
            if (auto grid = old.try_as<controls::Grid>())
            {
                grid.Children().Clear();
            }
        }

        m_root.Children().Clear();

        for (size_t start = 0; start < m_items.size();)
        {
            size_t stop = start;

            while (stop < m_items.size() && rowOf[stop] == rowOf[start])
            {
                stop++;
            }

            controls::Grid grid;
            grid.ColumnSpacing(m_spacing);
            bool anyStretch = std::any_of(m_items.begin() + static_cast<ptrdiff_t>(start), m_items.begin() + static_cast<ptrdiff_t>(stop), [](Item const& i) { return i.stretch; });
            int column = 0;

            for (size_t i = start; i < stop; i++)
            {
                auto const& item = m_items[i];

                if (item.end && !anyStretch)
                {
                    // Pushes this item to the right end of its row.
                    grid.ColumnDefinitions().Append(controls::ColumnDefinition());
                    anyStretch = true;
                    column++;
                }

                controls::ColumnDefinition definition;
                definition.Width(item.stretch ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) : xaml::GridLengthHelper::Auto());

                if (item.stretch)
                {
                    definition.MinWidth(item.minWidth);
                }

                grid.ColumnDefinitions().Append(definition);
                controls::Grid::SetColumn(item.element, column++);
                grid.Children().Append(item.element);
            }

            m_root.Children().Append(grid);
            start = stop;
        }
    }

    _Use_decl_annotations_
    controls::FontIcon Icon(wchar_t const* glyph, double size)
    {
        controls::FontIcon icon;
        icon.Glyph(glyph);
        icon.FontFamily(media::FontFamily(L"Segoe Fluent Icons"));
        icon.FontSize(size);
        icon.VerticalAlignment(xaml::VerticalAlignment::Center);
        automation::AutomationProperties::SetAccessibilityView(icon, peers::AccessibilityView::Raw);
        return icon;
    }

    _Use_decl_annotations_
    controls::TextBlock Text(std::wstring const& value, wchar_t const* style)
    {
        controls::TextBlock block;
        block.Style(PartStyle(style));
        block.Text(value);
        return block;
    }

    _Use_decl_annotations_
    controls::TextBlock Paragraph(std::wstring const& value, wchar_t const* style)
    {
        auto block = Text(value, style);
        block.TextWrapping(xaml::TextWrapping::Wrap);
        block.TextTrimming(xaml::TextTrimming::None);
        return block;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement Keycap(std::wstring const& key)
    {
        controls::Border cap;
        cap.Style(PartStyle(L"ShortcutsKeycap"));
        auto label = Text(key, L"ShortcutsKeycapText");
        FollowCodeFont(label);
        cap.Child(label);
        return cap;
    }

    _Use_decl_annotations_
    xaml::FrameworkElement Keycaps(std::wstring const& shortcutText)
    {
        controls::StackPanel row;
        row.Orientation(controls::Orientation::Horizontal);
        row.Spacing(4);
        row.VerticalAlignment(xaml::VerticalAlignment::Center);
        std::wstring_view rest = shortcutText;

        while (!rest.empty())
        {
            auto comma = rest.find(L", ");
            row.Children().Append(Keycap(std::wstring(rest.substr(0, comma))));
            rest = comma == std::wstring_view::npos ? std::wstring_view{} : rest.substr(comma + 2);
        }

        automation::AutomationProperties::SetName(row, shortcutText);
        return row;
    }

    _Use_decl_annotations_
    controls::Button IconButton(std::wstring const& label, wchar_t const* glyph)
    {
        controls::Button button;
        controls::StackPanel content;
        content.Orientation(controls::Orientation::Horizontal);
        content.Spacing(6);

        if (glyph)
        {
            content.Children().Append(Icon(glyph, 12));
        }

        controls::TextBlock words;
        words.Text(label);
        content.Children().Append(words);
        button.Content(content);
        automation::AutomationProperties::SetName(button, label);
        return button;
    }

    _Use_decl_annotations_
    primitives::ToggleButton Chip(std::wstring const& label, wchar_t const* glyph)
    {
        primitives::ToggleButton chip;
        chip.Style(PartStyle(L"ShortcutsChip"));
        controls::StackPanel content;
        content.Orientation(controls::Orientation::Horizontal);
        content.Spacing(5);

        if (glyph)
        {
            content.Children().Append(Icon(glyph, 11));
        }

        controls::TextBlock words;
        words.Text(label);
        content.Children().Append(words);
        chip.Content(content);
        automation::AutomationProperties::SetName(chip, label);
        return chip;
    }

    _Use_decl_annotations_
    void Announce(xaml::UIElement const& element, std::wstring const& message)
    {
        if (!element || message.empty())
        {
            return;
        }

        auto peer = peers::FrameworkElementAutomationPeer::FromElement(element);

        if (!peer)
        {
            peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(element);
        }

        if (peer)
        {
            peer.RaiseNotificationEvent(peers::AutomationNotificationKind::Other, peers::AutomationNotificationProcessing::ImportantMostRecent, message, L"ShortcutsNotice");
        }
    }

    _Use_decl_annotations_
    void RunLater(std::function<void()> work)
    {
        auto queue = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();

        if (!queue || !queue.TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [work] { work(); }))
        {
            work();
        }
    }

    _Use_decl_annotations_
    void RunLater(std::weak_ptr<void> alive, std::function<void()> work)
    {
        RunLater([alive = std::move(alive), work = std::move(work)]
            {
                if (alive.lock())
                {
                    work();
                }
            });
    }

    _Use_decl_annotations_
    std::wstring Lower(std::wstring value)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
        return value;
    }

    _Use_decl_annotations_
    bool ContainsText(std::wstring const& haystack, std::wstring const& lowerNeedle)
    {
        return lowerNeedle.empty() || Lower(haystack).find(lowerNeedle) != std::wstring::npos;
    }

    _Use_decl_annotations_
    std::wstring AutomationId(std::wstring_view head, std::initializer_list<std::wstring_view> items)
    {
        std::wstring id(head);

        for (auto item : items)
        {
            id += L':';
            id += item;
        }

        return id;
    }

    _Use_decl_annotations_
    void SetAutomationId(xaml::DependencyObject const& element, std::wstring const& id)
    {
        automation::AutomationProperties::SetAutomationId(element, id);
    }

    _Use_decl_annotations_
    std::wstring XmlEscaped(std::wstring_view value)
    {
        std::wstring out;
        out.reserve(value.size());

        for (wchar_t c : value)
        {
            switch (c)
            {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out += c; break;
            }
        }

        return out;
    }
}
