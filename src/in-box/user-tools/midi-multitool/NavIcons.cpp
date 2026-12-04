// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "NavIcons.h"

#include <shcore.h>

namespace imaging = ::winrt::Microsoft::UI::Xaml::Media::Imaging;
namespace streams = ::winrt::Windows::Storage::Streams;

namespace midimultitool::ui
{
    namespace
    {
        // The pictures, in NavIcon order, on a 32 by 32 grid. The words in braces are colors that
        // change with the theme; see Palette. The "M" in the MIDI 2.0 picture is the MIDI logo.
        constexpr char const* Pictures[] =
        {
            // Midi2Group
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="t" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<rect x="1.5" y="1.5" width="29" height="29" rx="7" fill="url(#t)"/>)svg"
                R"svg(<g transform="translate(4.91 -2.58) scale(0.43)" fill="none" stroke="#FFFFFF" stroke-width="5.6" stroke-linejoin="round">)svg"
                R"svg(<path d="M5.8 60 L4.4 37 C4.4 30 7 26.5 11 26.5 C15 26.5 18 29 21 33.5 S30.5 50 34.3 60"/>)svg"
                R"svg(<path d="M5.8 60 L4.4 37 C4.4 30 7 26.5 11 26.5 C15 26.5 18 29 21 33.5 S30.5 50 34.3 60" transform="translate(51.6 0) scale(-1 1)"/>)svg"
                R"svg(</g>)svg"
            },
            // Midi2Values
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="k" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#6A6A6A"/>)svg"
                R"svg(<stop offset="1" stop-color="#2E2E2E"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(<linearGradient id="a" x1="0" y1="1" x2="1" y2="0">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M8.22 23.78 A11 11 0 1 1 23.78 23.78" fill="none" stroke="{track}" stroke-width="3" stroke-linecap="round"/>)svg"
                R"svg(<path d="M8.22 23.78 A11 11 0 0 1 22.36 6.99" fill="none" stroke="url(#a)" stroke-width="3" stroke-linecap="round"/>)svg"
                R"svg(<circle cx="16" cy="16" r="7.5" fill="url(#k)"/>)svg"
                R"svg(<path d="M16 16 L19.6 10.4" stroke="#FFFFFF" stroke-width="2.2" stroke-linecap="round"/>)svg"
            },
            // Translate
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="b" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(<linearGradient id="p" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
                R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<rect x="2" y="3" width="15" height="12" rx="3" fill="url(#b)"/>)svg"
                R"svg(<path d="M6 7.5 H13 M6 10.5 H11" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round"/>)svg"
                R"svg(<rect x="15" y="17" width="15" height="12" rx="3" fill="url(#p)"/>)svg"
                R"svg(<path d="M19 21.5 H26 M19 24.5 H24" stroke="#FFFFFF" stroke-width="1.8" stroke-linecap="round"/>)svg"
                R"svg(<path d="M7 18 V21 Q7 23 9 23 H11.5" fill="none" stroke="{arrow}" stroke-width="2" stroke-linecap="round"/>)svg"
                R"svg(<path d="M10.5 20.2 L13.3 23 L10.5 25.8" fill="none" stroke="{arrow}" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>)svg"
                R"svg(<path d="M25 14 V11 Q25 9 23 9 H20.5" fill="none" stroke="{arrow}" stroke-width="2" stroke-linecap="round"/>)svg"
                R"svg(<path d="M21.5 6.2 L18.7 9 L21.5 11.8" fill="none" stroke="{arrow}" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>)svg"
            },
            // NotesGroup
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="n" x1="0" y1="0" x2="1" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M11 24 V8.5 L27 4.5 V21" fill="none" stroke="url(#n)" stroke-width="2.6" stroke-linejoin="round"/>)svg"
                R"svg(<path d="M11 8.5 L27 4.5 V9.5 L11 13.5 Z" fill="url(#n)"/>)svg"
                R"svg(<ellipse cx="7.3" cy="24.6" rx="4.6" ry="3.5" transform="rotate(-22 7.3 24.6)" fill="url(#n)"/>)svg"
                R"svg(<ellipse cx="23.3" cy="21.6" rx="4.6" ry="3.5" transform="rotate(-22 23.3 21.6)" fill="url(#n)"/>)svg"
            },
            // Pitch
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="s" gradientUnits="userSpaceOnUse" x1="5" y1="0" x2="21" y2="0">)svg"
                R"svg(<stop offset="0" stop-color="#C9D3DA"/>)svg"
                R"svg(<stop offset="1" stop-color="#6B7F8C"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M7 3 V12 Q7 18.5 13 18.5 Q19 18.5 19 12 V3" fill="none" stroke="url(#s)" stroke-width="3.4" stroke-linecap="round"/>)svg"
                R"svg(<path d="M13 18.5 V29" stroke="url(#s)" stroke-width="3.4" stroke-linecap="round"/>)svg"
                R"svg(<path d="M23.5 6 Q25.8 9 23.5 12" fill="none" stroke="#0078D4" stroke-width="2" stroke-linecap="round"/>)svg"
                R"svg(<path d="M27 3.5 Q31 9 27 14.5" fill="none" stroke="#0078D4" stroke-width="2" stroke-linecap="round"/>)svg"
            },
            // Chords
            {
                R"svg(<path d="M3 8 H29 M3 13.5 H29 M3 19 H29 M3 24.5 H29" stroke="{track}" stroke-width="1.2"/>)svg"
                R"svg(<path d="M19.6 26 V4" stroke="{arrow}" stroke-width="2" stroke-linecap="round"/>)svg"
                R"svg(<ellipse cx="15.6" cy="24.5" rx="4.4" ry="3.1" transform="rotate(-20 15.6 24.5)" fill="#0063B1"/>)svg"
                R"svg(<ellipse cx="15.6" cy="19" rx="4.4" ry="3.1" transform="rotate(-20 15.6 19)" fill="#0078D4"/>)svg"
                R"svg(<ellipse cx="15.6" cy="13.5" rx="4.4" ry="3.1" transform="rotate(-20 15.6 13.5)" fill="#47A9F5"/>)svg"
            },
            // Fifths
            {
                R"svg(<path d="M12.54 1.92 A14.5 14.5 0 0 1 19.46 1.92 L17.91 8.23 A8.0 8.0 0 0 0 14.09 8.23 Z" fill="#6FB9F6"/>)svg"
                R"svg(<path d="M20.05 2.08 A14.5 14.5 0 0 1 26.04 5.53 L21.54 10.23 A8.0 8.0 0 0 0 18.23 8.32 Z" fill="#5EB1F5"/>)svg"
                R"svg(<path d="M26.47 5.96 A14.5 14.5 0 0 1 29.92 11.95 L23.68 13.77 A8.0 8.0 0 0 0 21.77 10.46 Z" fill="#4EA9F4"/>)svg"
                R"svg(<path d="M30.08 12.54 A14.5 14.5 0 0 1 30.08 19.46 L23.77 17.91 A8.0 8.0 0 0 0 23.77 14.09 Z" fill="#3DA1F3"/>)svg"
                R"svg(<path d="M29.92 20.05 A14.5 14.5 0 0 1 26.47 26.04 L21.77 21.54 A8.0 8.0 0 0 0 23.68 18.23 Z" fill="#2C99F2"/>)svg"
                R"svg(<path d="M26.04 26.47 A14.5 14.5 0 0 1 20.05 29.92 L18.23 23.68 A8.0 8.0 0 0 0 21.54 21.77 Z" fill="#1B91F0"/>)svg"
                R"svg(<path d="M19.46 30.08 A14.5 14.5 0 0 1 12.54 30.08 L14.09 23.77 A8.0 8.0 0 0 0 17.91 23.77 Z" fill="#0F88EB"/>)svg"
                R"svg(<path d="M11.95 29.92 A14.5 14.5 0 0 1 5.96 26.47 L10.46 21.77 A8.0 8.0 0 0 0 13.77 23.68 Z" fill="#0E7EDA"/>)svg"
                R"svg(<path d="M5.53 26.04 A14.5 14.5 0 0 1 2.08 20.05 L8.32 18.23 A8.0 8.0 0 0 0 10.23 21.54 Z" fill="#0D75C9"/>)svg"
                R"svg(<path d="M1.92 19.46 A14.5 14.5 0 0 1 1.92 12.54 L8.23 14.09 A8.0 8.0 0 0 0 8.23 17.91 Z" fill="#0C6BB9"/>)svg"
                R"svg(<path d="M2.08 11.95 A14.5 14.5 0 0 1 5.53 5.96 L10.23 10.46 A8.0 8.0 0 0 0 8.32 13.77 Z" fill="#0B61A8"/>)svg"
                R"svg(<path d="M5.96 5.53 A14.5 14.5 0 0 1 11.95 2.08 L13.77 8.32 A8.0 8.0 0 0 0 10.46 10.23 Z" fill="#0A5797"/>)svg"
                R"svg(<circle cx="16" cy="16" r="3" fill="{arrow}"/>)svg"
            },
            // ChordChart
            {
                R"svg(<rect x="3" y="4" width="26" height="24" rx="3.5" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
                R"svg(<path d="M6.5 4 H25.5 A3.5 3.5 0 0 1 29 7.5 V11 H3 V7.5 A3.5 3.5 0 0 1 6.5 4 Z" fill="#0078D4"/>)svg"
                R"svg(<path d="M11.7 11 V28 M20.3 11 V28 M3 19.5 H29" stroke="{edge}" stroke-width="1"/>)svg"
                R"svg(<circle cx="7.4" cy="15.3" r="2" fill="#0078D4"/>)svg"
                R"svg(<circle cx="16" cy="23.8" r="2" fill="#0078D4"/>)svg"
                R"svg(<circle cx="24.6" cy="15.3" r="2" fill="#0078D4"/>)svg"
            },
            // Strings
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="w" x1="0" y1="0" x2="1" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M15 17 L27.2 4.8" stroke="#5F6B76" stroke-width="3.4" stroke-linecap="round"/>)svg"
                R"svg(<path d="M25.2 6.8 L29.6 2.4" stroke="#3E474F" stroke-width="4.4" stroke-linecap="round"/>)svg"
                R"svg(<circle cx="9.6" cy="22.4" r="7.4" fill="url(#w)"/>)svg"
                R"svg(<circle cx="15" cy="17" r="5.2" fill="url(#w)"/>)svg"
                R"svg(<circle cx="12.4" cy="19.6" r="2.3" fill="#00406F"/>)svg"
                R"svg(<path d="M6.4 23.4 L8.6 25.6" stroke="#00406F" stroke-width="1.8" stroke-linecap="round"/>)svg"
            },
            // TimeGroup
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="c" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<circle cx="16" cy="16" r="14" fill="url(#c)"/>)svg"
                R"svg(<circle cx="16" cy="16" r="10.6" fill="{paper}"/>)svg"
                R"svg(<path d="M16 16 V9.2 M16 16 L20.6 18.6" stroke="{ink}" stroke-width="2.2" stroke-linecap="round"/>)svg"
                R"svg(<circle cx="16" cy="16" r="1.5" fill="{ink}"/>)svg"
            },
            // Tempo
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="m" x1="0" y1="0" x2="1" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
                R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M12.6 3 H19.4 L25.5 28 H6.5 Z" fill="url(#m)" stroke="url(#m)" stroke-width="2" stroke-linejoin="round"/>)svg"
                R"svg(<path d="M13.9 6.5 H18.1 L21.8 22 H10.2 Z" fill="{paper}"/>)svg"
                R"svg(<rect x="5.5" y="24" width="21" height="5" rx="1.5" fill="#3E474F"/>)svg"
                R"svg(<path d="M16 22 L22.2 7.6" stroke="{ink}" stroke-width="1.8" stroke-linecap="round"/>)svg"
                R"svg(<rect x="18.3" y="12" width="4.4" height="3.2" rx="0.8" transform="rotate(23 20.5 13.6)" fill="#0078D4"/>)svg"
            },
            // Timecode
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="v" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#5A7894"/>)svg"
                R"svg(<stop offset="1" stop-color="#2F4357"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<path d="M3.3 9.8 L27.2 3.5 L28.4 8 L4.5 14.3 Z" fill="#2F4357"/>)svg"
                R"svg(<path d="M8 8.6 L11.4 7.7 L13.8 11.6 L10.4 12.5 Z M15.4 6.6 L18.8 5.7 L21.2 9.6 L17.8 10.5 Z M22.8 4.7 L26.2 3.8 L28.4 7.7 L25.2 8.5 Z" fill="#FFFFFF"/>)svg"
                R"svg(<rect x="3" y="14" width="26" height="15" rx="2.4" fill="url(#v)"/>)svg"
                R"svg(<path d="M6 21.5 L9 21.5 L10.8 17.5 L13.6 25.5 L16.4 18.5 L19 24 L21 20 L23 21.5 L26 21.5" fill="none" stroke="#47A9F5" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>)svg"
            },
            // WindowsTime
            {
                R"svg(<defs>)svg"
                R"svg(<linearGradient id="q" x1="0" y1="0" x2="0" y2="1">)svg"
                R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
                R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
                R"svg(</linearGradient>)svg"
                R"svg(</defs>)svg"
                R"svg(<rect x="13" y="1.5" width="6" height="3.6" rx="1.2" fill="#0063B1"/>)svg"
                R"svg(<path d="M15 4.5 V7" stroke="#0063B1" stroke-width="2.4"/>)svg"
                R"svg(<path d="M24 7.6 L26.4 5.2" stroke="#0063B1" stroke-width="2.6" stroke-linecap="round"/>)svg"
                R"svg(<circle cx="16" cy="18" r="12.5" fill="url(#q)"/>)svg"
                R"svg(<circle cx="16" cy="18" r="9.4" fill="{paper}"/>)svg"
                R"svg(<path d="M16 18 L20.2 12.2" stroke="{ink}" stroke-width="2.2" stroke-linecap="round"/>)svg"
                R"svg(<path d="M16 10.6 V12.2 M23.4 18 H21.8 M16 25.4 V23.8 M8.6 18 H10.2" stroke="{ink}" stroke-width="1.6" stroke-linecap="round"/>)svg"
                R"svg(<circle cx="16" cy="18" r="1.5" fill="{ink}"/>)svg"
            },
            // History
            {
                R"svg(<path d="M5.6 11 A11.6 11.6 0 1 1 4.4 16.2" fill="none" stroke="#0078D4" stroke-width="2.6" stroke-linecap="round"/>)svg"
                R"svg(<path d="M4.2 4.6 L4.6 11.6 L11.4 10.6" fill="none" stroke="#0078D4" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/>)svg"
                R"svg(<circle cx="16" cy="16" r="8.4" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
                R"svg(<path d="M16 16 V11 M16 16 L19.6 18" stroke="{ink}" stroke-width="2" stroke-linecap="round"/>)svg"
            },
        };

        static_assert(std::size(Pictures) == static_cast<size_t>(NavIcon::History) + 1, "one picture for each NavIcon");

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

        // the icon box NavigationView gives an item, in view pixels
        constexpr double IconSize = 16.0;

        void ReplaceAll(_Inout_ std::string& text, _In_ std::string_view from, _In_ std::string_view to)
        {
            for (auto at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
            {
                text.replace(at, from.size(), to);
            }
        }

        std::string MakeSvg(_In_ NavIcon icon, _In_ Palette const& palette)
        {
            std::string svg{ R"(<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32" viewBox="0 0 32 32">)" };
            svg += Pictures[static_cast<size_t>(icon)];
            svg += "</svg>";

            ReplaceAll(svg, "{paper}", palette.Paper);
            ReplaceAll(svg, "{edge}", palette.Edge);
            ReplaceAll(svg, "{ink}", palette.Ink);
            ReplaceAll(svg, "{arrow}", palette.Arrow);
            ReplaceAll(svg, "{track}", palette.Track);

            return svg;
        }

        controls::IconElement MakeImageIcon(_In_ std::string const& svg, _In_ double scale)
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

            controls::ImageIcon image{};
            image.Source(source);
            return image;
        }
    }

    _Use_decl_annotations_
    void NavIcons::Add(controls::NavigationViewItem const& item, NavIcon icon)
    {
        m_entries.push_back({ item, item.Icon(), icon });
    }

    _Use_decl_annotations_
    void NavIcons::Apply(xaml::ElementTheme theme, double scale)
    {
        auto const highContrast = IsHighContrast();
        auto const& palette = theme == xaml::ElementTheme::Light ? LightPalette : DarkPalette;
        auto const rasterScale = scale > 0.0 ? scale : 1.0;

        for (auto const& entry : m_entries)
        {
            if (highContrast)
            {
                entry.Item.Icon(entry.HighContrastIcon);
            }
            else
            {
                entry.Item.Icon(MakeImageIcon(MakeSvg(entry.Icon, palette), rasterScale));
            }
        }
    }

    bool NavIcons::IsHighContrast() noexcept
    {
        HIGHCONTRASTW contrast{};
        contrast.cbSize = sizeof(contrast);

        return ::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
            (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }
}
