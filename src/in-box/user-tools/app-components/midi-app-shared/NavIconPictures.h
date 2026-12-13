// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The pictures for the left menus of the user tools, used with NavIcons. Each is the inside of an
// SVG on a 32 by 32 grid, in Windows blues and grays only, the way Windows Settings keeps its menu
// icons to a small range of tones. The words in braces are colors NavIcons picks for the light or
// dark theme. The "M" in Midi2Group is the MIDI logo.

namespace midiapp::navpictures
{
    inline constexpr char const* Midi2Group =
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
        R"svg(</g>)svg";

    inline constexpr char const* Midi2Values =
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
        R"svg(<path d="M16 16 L19.6 10.4" stroke="#FFFFFF" stroke-width="2.2" stroke-linecap="round"/>)svg";

    // Two words of a message split into their bit fields, with bit marks above them.
    inline constexpr char const* UmpFields =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="f" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0078D4"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M3 4.5 V6.5 M10 4.5 V6.5 M17 4.5 V6.5 M24 4.5 V6.5 M30 4.5 V6.5" stroke="{arrow}" stroke-width="1.2" stroke-linecap="round"/>)svg"
        R"svg(<rect x="2" y="8.5" width="6.5" height="9" rx="2" fill="#0063B1"/>)svg"
        R"svg(<rect x="9.5" y="8.5" width="6.5" height="9" rx="2" fill="#5F6B76"/>)svg"
        R"svg(<rect x="17" y="8.5" width="13" height="9" rx="2" fill="url(#f)"/>)svg"
        R"svg(<rect x="2" y="19.5" width="17" height="9" rx="2" fill="url(#f)"/>)svg"
        R"svg(<rect x="20" y="19.5" width="10" height="9" rx="2" fill="{track}"/>)svg";

    inline constexpr char const* Translate =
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
        R"svg(<path d="M21.5 6.2 L18.7 9 L21.5 11.8" fill="none" stroke="{arrow}" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>)svg";

    inline constexpr char const* NotesGroup =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="n" x1="0" y1="0" x2="1" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M11 24 V8.5 L27 4.5 V21" fill="none" stroke="url(#n)" stroke-width="2.6" stroke-linejoin="round"/>)svg"
        R"svg(<path d="M11 8.5 L27 4.5 V9.5 L11 13.5 Z" fill="url(#n)"/>)svg"
        R"svg(<ellipse cx="7.3" cy="24.6" rx="4.6" ry="3.5" transform="rotate(-22 7.3 24.6)" fill="url(#n)"/>)svg"
        R"svg(<ellipse cx="23.3" cy="21.6" rx="4.6" ry="3.5" transform="rotate(-22 23.3 21.6)" fill="url(#n)"/>)svg";

    inline constexpr char const* Pitch =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="s" gradientUnits="userSpaceOnUse" x1="5" y1="0" x2="21" y2="0">)svg"
        R"svg(<stop offset="0" stop-color="#C9D3DA"/>)svg"
        R"svg(<stop offset="1" stop-color="#6B7F8C"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M7 3 V12 Q7 18.5 13 18.5 Q19 18.5 19 12 V3" fill="none" stroke="url(#s)" stroke-width="3.4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M13 18.5 V29" stroke="url(#s)" stroke-width="3.4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M23.5 6 Q25.8 9 23.5 12" fill="none" stroke="#0078D4" stroke-width="2" stroke-linecap="round"/>)svg"
        R"svg(<path d="M27 3.5 Q31 9 27 14.5" fill="none" stroke="#0078D4" stroke-width="2" stroke-linecap="round"/>)svg";

    inline constexpr char const* Chords =
        R"svg(<path d="M3 8 H29 M3 13.5 H29 M3 19 H29 M3 24.5 H29" stroke="{track}" stroke-width="1.2"/>)svg"
        R"svg(<path d="M19.6 26 V4" stroke="{arrow}" stroke-width="2" stroke-linecap="round"/>)svg"
        R"svg(<ellipse cx="15.6" cy="24.5" rx="4.4" ry="3.1" transform="rotate(-20 15.6 24.5)" fill="#0063B1"/>)svg"
        R"svg(<ellipse cx="15.6" cy="19" rx="4.4" ry="3.1" transform="rotate(-20 15.6 19)" fill="#0078D4"/>)svg"
        R"svg(<ellipse cx="15.6" cy="13.5" rx="4.4" ry="3.1" transform="rotate(-20 15.6 13.5)" fill="#47A9F5"/>)svg";

    inline constexpr char const* Fifths =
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
        R"svg(<circle cx="16" cy="16" r="3" fill="{arrow}"/>)svg";

    inline constexpr char const* ChordChart =
        R"svg(<rect x="3" y="4" width="26" height="24" rx="3.5" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M6.5 4 H25.5 A3.5 3.5 0 0 1 29 7.5 V11 H3 V7.5 A3.5 3.5 0 0 1 6.5 4 Z" fill="#0078D4"/>)svg"
        R"svg(<path d="M11.7 11 V28 M20.3 11 V28 M3 19.5 H29" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<circle cx="7.4" cy="15.3" r="2" fill="#0078D4"/>)svg"
        R"svg(<circle cx="16" cy="23.8" r="2" fill="#0078D4"/>)svg"
        R"svg(<circle cx="24.6" cy="15.3" r="2" fill="#0078D4"/>)svg";

    inline constexpr char const* Strings =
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
        R"svg(<path d="M6.4 23.4 L8.6 25.6" stroke="#00406F" stroke-width="1.8" stroke-linecap="round"/>)svg";

    inline constexpr char const* TimeGroup =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="c" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<circle cx="16" cy="16" r="14" fill="url(#c)"/>)svg"
        R"svg(<circle cx="16" cy="16" r="10.6" fill="{paper}"/>)svg"
        R"svg(<path d="M16 16 V9.2 M16 16 L20.6 18.6" stroke="{ink}" stroke-width="2.2" stroke-linecap="round"/>)svg"
        R"svg(<circle cx="16" cy="16" r="1.5" fill="{ink}"/>)svg";

    inline constexpr char const* Tempo =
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
        R"svg(<rect x="18.3" y="12" width="4.4" height="3.2" rx="0.8" transform="rotate(23 20.5 13.6)" fill="#0078D4"/>)svg";

    inline constexpr char const* Timecode =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="v" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#5A7894"/>)svg"
        R"svg(<stop offset="1" stop-color="#2F4357"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M3.3 9.8 L27.2 3.5 L28.4 8 L4.5 14.3 Z" fill="#2F4357"/>)svg"
        R"svg(<path d="M8 8.6 L11.4 7.7 L13.8 11.6 L10.4 12.5 Z M15.4 6.6 L18.8 5.7 L21.2 9.6 L17.8 10.5 Z M22.8 4.7 L26.2 3.8 L28.4 7.7 L25.2 8.5 Z" fill="#FFFFFF"/>)svg"
        R"svg(<rect x="3" y="14" width="26" height="15" rx="2.4" fill="url(#v)"/>)svg"
        R"svg(<path d="M6 21.5 L9 21.5 L10.8 17.5 L13.6 25.5 L16.4 18.5 L19 24 L21 20 L23 21.5 L26 21.5" fill="none" stroke="#47A9F5" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>)svg";

    inline constexpr char const* WindowsTime =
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
        R"svg(<circle cx="16" cy="18" r="1.5" fill="{ink}"/>)svg";

    inline constexpr char const* History =
        R"svg(<path d="M5.6 11 A11.6 11.6 0 1 1 4.4 16.2" fill="none" stroke="#0078D4" stroke-width="2.6" stroke-linecap="round"/>)svg"
        R"svg(<path d="M4.2 4.6 L4.6 11.6 L11.4 10.6" fill="none" stroke="#0078D4" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/>)svg"
        R"svg(<circle cx="16" cy="16" r="8.4" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M16 16 V11 M16 16 L19.6 18" stroke="{ink}" stroke-width="2" stroke-linecap="round"/>)svg";

    inline constexpr char const* Overview =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="3" y="3" width="12" height="12" rx="3" fill="url(#B)"/>)svg"
        R"svg(<rect x="17" y="3" width="12" height="12" rx="3" fill="#9BD0F8"/>)svg"
        R"svg(<rect x="3" y="17" width="12" height="12" rx="3" fill="url(#G)"/>)svg"
        R"svg(<rect x="17" y="17" width="12" height="12" rx="3" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg";

    inline constexpr char const* ApiMode =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="2" y="9" width="28" height="14" rx="7" fill="url(#B)"/>)svg"
        R"svg(<circle cx="23" cy="16" r="4.6" fill="#FFFFFF"/>)svg";

    inline constexpr char const* Diagnostics =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="5" y="4" width="22" height="26" rx="3" fill="url(#G)"/>)svg"
        R"svg(<rect x="8" y="8" width="16" height="19" rx="1.5" fill="{paper}"/>)svg"
        R"svg(<rect x="11" y="2" width="10" height="5" rx="1.6" fill="#3E474F"/>)svg"
        R"svg(<path d="M9.5 18 H12.5 L14.5 13 L17.5 23 L19.5 18 H22.5" fill="none" stroke="#0078D4" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/>)svg";

    inline constexpr char const* Capture =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M7 2.5 H19 L25.5 9 V27.5 A2 2 0 0 1 23.5 29.5 H7 A2 2 0 0 1 5 27.5 V4.5 A2 2 0 0 1 7 2.5 Z" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M19 2.5 V7 A2 2 0 0 0 21 9 H25.5" fill="none" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M9 13 H21 M9 17 H18 M9 21 H14" stroke="{track}" stroke-width="1.8" stroke-linecap="round"/>)svg"
        R"svg(<circle cx="23" cy="23" r="7" fill="url(#B)"/>)svg"
        R"svg(<circle cx="23" cy="23" r="2.8" fill="#FFFFFF"/>)svg";

    inline constexpr char const* CrashDumps =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M7 2.5 H19 L25.5 9 V27.5 A2 2 0 0 1 23.5 29.5 H7 A2 2 0 0 1 5 27.5 V4.5 A2 2 0 0 1 7 2.5 Z" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M19 2.5 V7 A2 2 0 0 0 21 9 H25.5" fill="none" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M9 13 H21 M9 17 H15" stroke="{track}" stroke-width="1.8" stroke-linecap="round"/>)svg"
        R"svg(<path d="M22.5 14 L16.5 23 H21 L19 30.5 L27.5 20 H23 L25.5 14 Z" fill="url(#B)" stroke="url(#B)" stroke-width="1" stroke-linejoin="round"/>)svg";

    inline constexpr char const* Registry =
        R"svg(<path d="M16 2.5 L22.93 6.50 L16 10.50 L9.07 6.50 Z" fill="#9BD0F8"/>)svg"
        R"svg(<path d="M9.07 6.50 L16 10.50 L16 18.50 L9.07 14.50 Z" fill="#0078D4"/>)svg"
        R"svg(<path d="M22.93 6.50 L16 10.50 L16 18.50 L22.93 14.50 Z" fill="#0063B1"/>)svg"
        R"svg(<path d="M9 14.5 L15.93 18.50 L9 22.50 L2.07 18.50 Z" fill="#9BD0F8"/>)svg"
        R"svg(<path d="M2.07 18.50 L9 22.50 L9 30.50 L2.07 26.50 Z" fill="#0078D4"/>)svg"
        R"svg(<path d="M15.93 18.50 L9 22.50 L9 30.50 L15.93 26.50 Z" fill="#0063B1"/>)svg"
        R"svg(<path d="M23 14.5 L29.93 18.50 L23 22.50 L16.07 18.50 Z" fill="#9BD0F8"/>)svg"
        R"svg(<path d="M16.07 18.50 L23 22.50 L23 30.50 L16.07 26.50 Z" fill="#0078D4"/>)svg"
        R"svg(<path d="M29.93 18.50 L23 22.50 L23 30.50 L29.93 26.50 Z" fill="#0063B1"/>)svg";

    inline constexpr char const* Drivers =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M11 3 V7 M16 3 V7 M21 3 V7 M11 25 V29 M16 25 V29 M21 25 V29 M3 11 H7 M3 16 H7 M3 21 H7 M25 11 H29 M25 16 H29 M25 21 H29" stroke="{arrow}" stroke-width="2" stroke-linecap="round"/>)svg"
        R"svg(<rect x="6" y="6" width="20" height="20" rx="3" fill="url(#G)"/>)svg"
        R"svg(<rect x="11" y="11" width="10" height="10" rx="1.6" fill="url(#B)"/>)svg";

    inline constexpr char const* SystemSettings =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M26.45 14.97 L29.93 17.37 L29.40 20.06 L25.26 20.95 L24.12 22.66 L24.88 26.82 L22.60 28.35 L19.05 26.05 L17.03 26.45 L14.63 29.93 L11.94 29.40 L11.05 25.26 L9.34 24.12 L5.18 24.88 L3.65 22.60 L5.95 19.05 L5.55 17.03 L2.07 14.63 L2.60 11.94 L6.74 11.05 L7.88 9.34 L7.12 5.18 L9.40 3.65 L12.95 5.95 L14.97 5.55 L17.37 2.07 L20.06 2.60 L20.95 6.74 L22.66 7.88 L26.82 7.12 L28.35 9.40 L26.05 12.95 Z" fill="url(#G)" stroke="url(#G)" stroke-width="1.2" stroke-linejoin="round"/>)svg"
        R"svg(<circle cx="16" cy="16" r="6" fill="url(#B)"/>)svg"
        R"svg(<circle cx="16" cy="16" r="2.6" fill="{paper}"/>)svg";

    inline constexpr char const* DpcLatency =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M4 22 A12 12 0 0 1 28 22" fill="none" stroke="{track}" stroke-width="4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M4 22 A12 12 0 0 1 21.6 11.4" fill="none" stroke="url(#B)" stroke-width="4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M16 22 L22 13.5" stroke="{arrow}" stroke-width="2.4" stroke-linecap="round"/>)svg"
        R"svg(<circle cx="16" cy="22" r="3" fill="{arrow}"/>)svg";

    inline constexpr char const* UsbTest =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="10.5" y="2.5" width="11" height="10" rx="1.2" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<rect x="13" y="5.5" width="2.4" height="2.4" fill="{ink}"/>)svg"
        R"svg(<rect x="16.6" y="5.5" width="2.4" height="2.4" fill="{ink}"/>)svg"
        R"svg(<rect x="8" y="11" width="16" height="12" rx="2.4" fill="url(#B)"/>)svg"
        R"svg(<path d="M16 23 V29.5" stroke="#0063B1" stroke-width="3.2" stroke-linecap="round"/>)svg";

    inline constexpr char const* Sessions =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="2" y="4" width="19" height="15" rx="2.4" fill="url(#G)"/>)svg"
        R"svg(<rect x="11" y="13" width="19" height="15" rx="2.4" fill="{paper}" stroke="{edge}" stroke-width="1"/>)svg"
        R"svg(<path d="M13.4 13 H27.6 A2.4 2.4 0 0 1 30 15.4 V18 H11 V15.4 A2.4 2.4 0 0 1 13.4 13 Z" fill="#0078D4"/>)svg";

    inline constexpr char const* Transports =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M16 16 L16 5 M16 16 L6.5 22.5 M16 16 L25.5 22.5" stroke="{arrow}" stroke-width="2"/>)svg"
        R"svg(<circle cx="16" cy="5" r="3.6" fill="#9AA4AE"/>)svg"
        R"svg(<circle cx="6" cy="23" r="3.6" fill="#9AA4AE"/>)svg"
        R"svg(<circle cx="26" cy="23" r="3.6" fill="#9AA4AE"/>)svg"
        R"svg(<circle cx="16" cy="16" r="6" fill="url(#B)"/>)svg";

    inline constexpr char const* Service =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="4" y="3" width="24" height="11" rx="2.4" fill="url(#G)"/>)svg"
        R"svg(<rect x="4" y="17" width="24" height="11" rx="2.4" fill="url(#G)"/>)svg"
        R"svg(<path d="M8.5 8.5 H17 M8.5 22.5 H17" stroke="{paper}" stroke-width="2" stroke-linecap="round"/>)svg"
        R"svg(<circle cx="23" cy="8.5" r="2.2" fill="#47A9F5"/>)svg"
        R"svg(<circle cx="23" cy="22.5" r="2.2" fill="#47A9F5"/>)svg";

    inline constexpr char const* NetworkDevices =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<circle cx="16" cy="16" r="13.5" fill="url(#B)"/>)svg"
        R"svg(<ellipse cx="16" cy="16" rx="5.6" ry="13.5" fill="none" stroke="#FFFFFF" stroke-width="1.6"/>)svg"
        R"svg(<path d="M2.5 16 H29.5 M4.6 9 H27.4 M4.6 23 H27.4" stroke="#FFFFFF" stroke-width="1.6"/>)svg";

    inline constexpr char const* ThisPc =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(<linearGradient id="G" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#9AA4AE"/>)svg"
        R"svg(<stop offset="1" stop-color="#5F6B76"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="2" y="4" width="28" height="19" rx="2.6" fill="url(#G)"/>)svg"
        R"svg(<rect x="4.5" y="6.5" width="23" height="14" rx="1" fill="url(#B)"/>)svg"
        R"svg(<path d="M13 23 L12 27.5 H20 L19 23 Z" fill="#5F6B76"/>)svg"
        R"svg(<rect x="9" y="27" width="14" height="2.6" rx="1.3" fill="#3E474F"/>)svg";

    inline constexpr char const* TransportSettings =
        R"svg(<path d="M4 8 H28 M4 16 H28 M4 24 H28" stroke="{track}" stroke-width="2.6" stroke-linecap="round"/>)svg"
        R"svg(<path d="M4 8 H20 M4 16 H11 M4 24 H24" stroke="#0078D4" stroke-width="2.6" stroke-linecap="round"/>)svg"
        R"svg(<circle cx="20" cy="8" r="3.6" fill="{paper}" stroke="#0063B1" stroke-width="1.6"/>)svg"
        R"svg(<circle cx="11" cy="16" r="3.6" fill="{paper}" stroke="#0063B1" stroke-width="1.6"/>)svg"
        R"svg(<circle cx="24" cy="24" r="3.6" fill="{paper}" stroke="#0063B1" stroke-width="1.6"/>)svg";

    inline constexpr char const* Firewall =
        R"svg(<rect x="2" y="4" width="13" height="7" rx="1.2" fill="#0078D4"/>)svg"
        R"svg(<rect x="17" y="4" width="13" height="7" rx="1.2" fill="#47A9F5"/>)svg"
        R"svg(<rect x="2" y="13" width="6" height="7" rx="1.2" fill="#9AA4AE"/>)svg"
        R"svg(<rect x="10" y="13" width="13" height="7" rx="1.2" fill="#0063B1"/>)svg"
        R"svg(<rect x="25" y="13" width="5" height="7" rx="1.2" fill="#9AA4AE"/>)svg"
        R"svg(<rect x="2" y="22" width="13" height="7" rx="1.2" fill="#47A9F5"/>)svg"
        R"svg(<rect x="17" y="22" width="13" height="7" rx="1.2" fill="#0078D4"/>)svg";

    inline constexpr char const* Bluetooth =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<rect x="6.5" y="1.5" width="19" height="29" rx="9.5" fill="url(#B)"/>)svg"
        R"svg(<path d="M10.5 11 L21 20.5 L16 25.5 V6.5 L21 11.5 L10.5 21" fill="none" stroke="#FFFFFF" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>)svg";

    inline constexpr char const* BasicLoopback =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M26.2 11.5 A11 11 0 1 0 27 16" fill="none" stroke="url(#B)" stroke-width="3.4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M27.5 4.5 L27 11.8 L19.8 11" fill="none" stroke="#0063B1" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>)svg"
        R"svg(<circle cx="16" cy="16" r="3.6" fill="{arrow}"/>)svg";

    inline constexpr char const* Midi2Loopback =
        R"svg(<defs>)svg"
        R"svg(<linearGradient id="B" x1="0" y1="0" x2="0" y2="1">)svg"
        R"svg(<stop offset="0" stop-color="#47A9F5"/>)svg"
        R"svg(<stop offset="1" stop-color="#0063B1"/>)svg"
        R"svg(</linearGradient>)svg"
        R"svg(</defs>)svg"
        R"svg(<path d="M5.4 13 A11 11 0 0 1 25.4 9.6" fill="none" stroke="url(#B)" stroke-width="3.4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M26.6 19 A11 11 0 0 1 6.6 22.4" fill="none" stroke="url(#B)" stroke-width="3.4" stroke-linecap="round"/>)svg"
        R"svg(<path d="M26.5 3.5 L25.8 10 L19.4 9.2" fill="none" stroke="#0063B1" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>)svg"
        R"svg(<path d="M5.5 28.5 L6.2 22 L12.6 22.8" fill="none" stroke="#0063B1" stroke-width="3.4" stroke-linecap="round" stroke-linejoin="round"/>)svg"
        R"svg(<circle cx="16" cy="16" r="3.6" fill="{arrow}"/>)svg";
}
