// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The circle of fifths as a wheel, shared by Windows MIDI Multitool and Windows MIDI Sequencer.
//
// Keys mode: the twelve major keys round the outside, their relative minors inside, the chosen
// key lit, and the keys next to it (its IV and V, and its relative) lit more softly. Click a key,
// or use the arrow keys: left and right go round the circle, up chooses the major ring and down
// the minor one.
//
// Chords mode: three rings of triads, major outside, minor in the middle and diminished inside,
// each a fifth from the ones beside it, so a short step on the wheel shares the most notes. The
// key's own chords are tinted with the color of their job, the chord being edited is filled in,
// and the app numbers some chords and stars others. Pointing at a chord, or moving to it with the
// arrow keys, tells the app, which plays it. Clicking it, or Enter, picks it. Pressing and holding,
// or holding Space, tells the app when it starts and stops, so it can hold the chord.
//
// The words come from each app's Resources.resw: FifthsWheelKeysHelp, FifthsWheelStatus,
// FifthsKeyMajor, FifthsKeyMinor, FifthsNoAccidentals, FifthsOneSharp, FifthsSharps,
// FifthsOneFlat, FifthsFlats, FifthsSixEither and ChordWheelChordsHelp.

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ChordSuggest.h"

namespace midiapp
{
    enum class ChordWheelMode : uint8_t
    {
        Keys = 0,
        Chords,
    };

    // The app's colors for Chords mode. Keys mode uses theme brushes only.
    struct ChordWheelColors
    {
        // A brush from the app's theme by its key, such as AccentFillColorDefaultBrush.
        std::function<winrt::Microsoft::UI::Xaml::Media::Brush(wchar_t const*)> Brush{};

        // Tonic, predominant and dominant, in that order. The key's own chords are tinted with them.
        std::array<winrt::Windows::UI::Color, 3> Functions{};

        // The star on a chord from outside the key.
        winrt::Windows::UI::Color Star{};

        // The ring around the chord the song is playing.
        winrt::Windows::UI::Color Playing{};
    };

    // A chord the app wants to show something about, in Chords mode. A place with no mark shows
    // its triad, named in the key.
    struct ChordWheelMark
    {
        CirclePlace Place{};

        // The chord picked from this place, when it isn't the triad: Dm7 rather than Dm. Its name
        // is shown in place of the triad's.
        std::optional<ChordSymbol> Chord{};

        // The key's own chords, tinted with their job's color.
        std::optional<ChordFunction> Function{};

        // A number in the corner, 1 for the first suggestion. 0 for none.
        uint8_t Rank{ 0 };

        // A star, for a chord from outside the key.
        bool Star{ false };

        // What a screen reader says for the place: "G7, five seven, dominant, third suggestion".
        // The chord's name when empty.
        std::wstring Description{};
    };

    class ChordWheel : public std::enable_shared_from_this<ChordWheel>
    {
    public:
        static constexpr double DefaultSize = 440.0;

        // name is read by screen readers. size is the width and height. The wheel's handlers hold
        // it weakly, so it's always made shared.
        static std::shared_ptr<ChordWheel> Create(
            _In_ winrt::hstring const& name,
            _In_ ChordWheelColors const& colors,
            _In_ ChordWheelMode mode,
            _In_ double size = DefaultSize);

        ChordWheel(ChordWheel const&) = delete;
        ChordWheel& operator=(ChordWheel const&) = delete;

        winrt::Microsoft::UI::Xaml::FrameworkElement Root() const noexcept { return m_host; }
        ChordWheelMode Mode() const noexcept { return m_mode; }

        // Draws the other rings. A Keys wheel keeps its key, and a Chords wheel its chords.
        void SetMode(_In_ ChordWheelMode mode);

        // After the theme changes, or with other colors.
        void SetColors(_In_ ChordWheelColors const& colors);
        void Paint();

        // ---- Keys mode ----

        // A key was clicked, or chosen with the arrow keys.
        std::function<void(MusicKey const&)> KeyChosen{};

        // The key's place on the wheel; a mode or other scale goes to the major or minor key it
        // sounds like. Doesn't call KeyChosen.
        void Select(_In_ MusicKey const& key);
        MusicKey Selected() const noexcept;

        // ---- Chords mode ----

        // The pointer or the arrow keys moved to a chord, or nothing when the pointer left the wheel.
        std::function<void(std::optional<ChordSymbol> const&)> ChordPointed{};

        // A chord was clicked, or Enter was pressed on it.
        std::function<void(ChordSymbol const&)> ChordPicked{};

        // A chord was pressed, or Space went down on it (true), and let go (false).
        std::function<void(ChordSymbol const&, bool)> ChordHeld{};

        // The chords for a key. current is the chord being edited, filled in; the arrow keys start
        // from there. center is one or two lines for the middle, such as "C major" and "key".
        void ShowChords(
            _In_ MusicKey const& key,
            _In_ std::vector<ChordWheelMark> const& marks,
            _In_ std::optional<CirclePlace> const& current,
            _In_ winrt::hstring const& centerName,
            _In_ winrt::hstring const& centerDetail);

        // The chord the song is playing, ringed. Nothing for none.
        void ShowPlaying(_In_ std::optional<CirclePlace> const& place);

    private:
        static constexpr size_t RingCount = 3;

        ChordWheel(_In_ ChordWheelColors const& colors, _In_ ChordWheelMode mode, _In_ double size);

        void Attach(_In_ winrt::hstring const& name);
        void Build();
        void Choose(_In_ int32_t position, _In_ bool minor);
        void KeyPressed(_In_ winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        void PaintKeys();
        void PaintChords();
        void PaintOutline();

        // Chords mode
        ChordWheelMark const* MarkAt(_In_ CirclePlace const& place) const noexcept;
        ChordSymbol ChordAt(_In_ CirclePlace const& place) const;
        std::wstring LabelAt(_In_ CirclePlace const& place) const;
        std::wstring DescriptionAt(_In_ CirclePlace const& place) const;
        void Point(_In_ std::optional<CirclePlace> const& place, _In_ bool fromKeyboard);
        void Hold(_In_ std::optional<CirclePlace> const& place);
        void Announce(_In_ winrt::hstring const& text) const noexcept;

        winrt::Microsoft::UI::Xaml::Media::Brush BrushFor(_In_ wchar_t const* key) const;
        double Scale() const noexcept { return m_size / DefaultSize; }

        winrt::Microsoft::UI::Xaml::Controls::ContentControl m_host{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_canvas{ nullptr };

        // [ring][position]: Keys mode uses the major and minor rings. Empty until Build.
        std::array<std::vector<winrt::Microsoft::UI::Xaml::Shapes::Path>, RingCount> m_sectors{};
        std::array<std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock>, RingCount> m_labels{};
        std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> m_signatures{};
        winrt::Microsoft::UI::Xaml::Controls::Canvas m_badges{ nullptr };
        winrt::Microsoft::UI::Xaml::Shapes::Path m_outline{ nullptr };
        winrt::Microsoft::UI::Xaml::Shapes::Path m_playingRing{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_centerName{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock m_centerDetail{ nullptr };

        ChordWheelMode m_mode{ ChordWheelMode::Keys };
        ChordWheelColors m_colors{};
        double m_size{ DefaultSize };

        // Keys mode: where on the circle, 0 at the top for C, going clockwise by fifths
        int32_t m_position{ 0 };
        bool m_minorRing{ false };

        // Chords mode
        MusicKey m_key{};
        std::vector<ChordWheelMark> m_marks{};
        std::optional<CirclePlace> m_current{};
        std::optional<CirclePlace> m_playing{};
        std::optional<CirclePlace> m_hover{};
        CirclePlace m_cursor{};
        std::optional<CirclePlace> m_held{};
        winrt::hstring m_centerNameText{};
        winrt::hstring m_centerDetailText{};
    };
}
