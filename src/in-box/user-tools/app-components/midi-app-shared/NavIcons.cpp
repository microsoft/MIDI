// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "NavIcons.h"

#include <shcore.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

namespace xaml = ::winrt::Microsoft::UI::Xaml;
namespace imaging = ::winrt::Microsoft::UI::Xaml::Media::Imaging;
namespace streams = ::winrt::Windows::Storage::Streams;

namespace midiapp
{
    namespace
    {
        // paper: light faces; edge: their outline; ink: hands and marks drawn on paper; arrow and
        // track: marks drawn straight on the window, which need to stand out from it
        struct Palette
        {
            char const* Paper;
            char const* Edge;
            char const* Ink;
            char const* Arrow;
            char const* Track;
        };

        constexpr Palette LightPalette{ "#FFFFFF", "#9A9A9A", "#2B2B2B", "#5C5C5C", "#C4C4C4" };
        constexpr Palette DarkPalette{ "#F3F3F3", "#B8B8B8", "#2B2B2B", "#C8C8C8", "#5A5A5A" };

        // The icon box, in view pixels. The tools raise NavigationViewItemOnLeftIconBoxHeight from
        // its default of 16 to this, the size Windows Settings draws its menu pictures.
        constexpr double IconSize = 20.0;

        void ReplaceAll(_Inout_ std::string& text, _In_ std::string_view from, _In_ std::string_view to)
        {
            for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            {
                text.replace(at, from.size(), to);
            }
        }

        std::string MakeSvg(_In_ char const* picture, _In_ Palette const& palette)
        {
            std::string svg{ R"(<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32" viewBox="0 0 32 32">)" };
            svg += picture;
            svg += "</svg>";

            ReplaceAll(svg, "{paper}", palette.Paper);
            ReplaceAll(svg, "{edge}", palette.Edge);
            ReplaceAll(svg, "{ink}", palette.Ink);
            ReplaceAll(svg, "{arrow}", palette.Arrow);
            ReplaceAll(svg, "{track}", palette.Track);

            return svg;
        }

        winrt::Microsoft::UI::Xaml::Controls::IconElement MakeImageIcon(_In_ std::string const& svg, _In_ double scale)
        {
            // SHCreateMemStream copies the bytes, so the stream doesn't depend on the string
            wil::com_ptr_nothrow<IStream> memory{ ::SHCreateMemStream(reinterpret_cast<BYTE const*>(svg.data()), static_cast<UINT>(svg.size())) };
            THROW_IF_NULL_ALLOC(memory);

            winrt::com_ptr<::IUnknown> unknown{};
            THROW_IF_FAILED(::CreateRandomAccessStreamOverStream(memory.get(), BSOS_DEFAULT, winrt::guid_of<streams::IRandomAccessStream>(), unknown.put_void()));

            imaging::SvgImageSource source{};
            source.RasterizePixelWidth(IconSize * scale);
            source.RasterizePixelHeight(IconSize * scale);

            // not awaited: the icon draws itself once the picture is read
            source.SetSourceAsync(unknown.as<streams::IRandomAccessStream>());

            winrt::Microsoft::UI::Xaml::Controls::ImageIcon image{};
            image.Source(source);
            return image;
        }

        bool IsHighContrast() noexcept
        {
            HIGHCONTRASTW contrast{};
            contrast.cbSize = sizeof(contrast);

            return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
                (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
        }
    }

    // Shared, so a change that arrives after the window has gone finds nothing to draw.
    struct NavIcons::State
    {
        struct Entry
        {
            winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem Item{ nullptr };
            winrt::Microsoft::UI::Xaml::Controls::IconElement HighContrastIcon{ nullptr };
            char const* Picture{ nullptr };
        };

        std::vector<Entry> Entries{};
        xaml::FrameworkElement Root{ nullptr };
        double Scale{ 0.0 };

        winrt::Microsoft::UI::Dispatching::DispatcherQueue Dispatcher{ nullptr };
        winrt::Windows::UI::ViewManagement::UISettings Colors{ nullptr };
        xaml::FrameworkElement::ActualThemeChanged_revoker ThemeRevoker{};
        xaml::XamlRoot::Changed_revoker ScaleRevoker{};
        winrt::Windows::UI::ViewManagement::UISettings::ColorValuesChanged_revoker ColorsRevoker{};

        void Apply() noexcept
        {
            try
            {
                if (!Root)
                {
                    return;
                }

                auto const xamlRoot = Root.XamlRoot();
                Scale = xamlRoot ? xamlRoot.RasterizationScale() : 1.0;

                auto const highContrast = IsHighContrast();
                auto const& palette = Root.ActualTheme() == xaml::ElementTheme::Light ? LightPalette : DarkPalette;

                for (auto const& entry : Entries)
                {
                    entry.Item.Icon(highContrast ? entry.HighContrastIcon : MakeImageIcon(MakeSvg(entry.Picture, palette), Scale > 0.0 ? Scale : 1.0));
                }
            }
            CATCH_LOG()
        }
    };

    NavIcons::NavIcons() :
        m_state(std::make_shared<State>())
    {
    }

    _Use_decl_annotations_
    void NavIcons::Add(winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem const& item, char const* picture)
    {
        m_state->Entries.push_back({ item, item.Icon(), picture });
    }

    _Use_decl_annotations_
    void NavIcons::Start(xaml::FrameworkElement const& root) noexcept
    {
        // Every part is caught by itself, so a change that can't be watched never stops the
        // pictures being drawn, and nothing here can stop the window loading.
        auto& state = *m_state;
        state.Root = root;
        std::weak_ptr<State> weak{ m_state };

        try
        {
            state.ThemeRevoker = root.ActualThemeChanged(winrt::auto_revoke, [weak](auto&&, auto&&)
                {
                    if (auto strong = weak.lock())
                    {
                        strong->Apply();
                    }
                });
        }
        CATCH_LOG()

        // moving to a display with another scale
        try
        {
            if (auto const xamlRoot = root.XamlRoot())
            {
                state.ScaleRevoker = xamlRoot.Changed(winrt::auto_revoke, [weak](xaml::XamlRoot const& sender, auto&&)
                    {
                        if (auto strong = weak.lock(); strong && sender.RasterizationScale() != strong->Scale)
                        {
                            strong->Apply();
                        }
                    });
            }
        }
        CATCH_LOG()

        // Turning high contrast on or off doesn't always change the light or dark theme, but it
        // always changes the system colors. The event comes on another thread.
        try
        {
            state.Dispatcher = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            state.Colors = winrt::Windows::UI::ViewManagement::UISettings{};
            state.ColorsRevoker = state.Colors.ColorValuesChanged(winrt::auto_revoke, [weak](auto&&, auto&&)
                {
                    if (auto strong = weak.lock(); strong && strong->Dispatcher)
                    {
                        strong->Dispatcher.TryEnqueue([weak]()
                            {
                                if (auto strong = weak.lock())
                                {
                                    strong->Apply();
                                }
                            });
                    }
                });
        }
        CATCH_LOG()

        state.Apply();
    }
}
