// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The Chords window's controls and what it shows, shared by MainWindowChords*.cpp only, plus the
// small pieces each of them builds with: a box with a caption, a line of text that keeps its
// height, and segmented choices.

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ChordWheel.h"
#include "ChordWords.h"
#include "ChordsWindow.h"
#include "PreviewVoices.h"
#include "ThemePalette.h"

namespace winrt::midisequencer::implementation
{
    // The views under the top of the window. The value is saved (ChordsView), so only add.
    enum class ChordsView : uint32_t
    {
        Map = 0,
        Builder = 1,
        Progressions = 2,
    };

    // The picture in Builder's Notes box. The value is saved (ChordsNotesPicture), so only add.
    enum class ChordsPicture : uint32_t
    {
        Keys = 0,
        Guitar,
        Ukulele,
    };

    // Names the window's choices are saved under, with the app's other settings.
    inline constexpr wchar_t ChordsViewSetting[] = L"ChordsView";
    inline constexpr wchar_t ChordsSeventhsSetting[] = L"ChordsSevenths";
    inline constexpr wchar_t ChordsInContextSetting[] = L"ChordsInContext";
    inline constexpr wchar_t ChordsPictureSetting[] = L"ChordsNotesPicture";
    inline constexpr wchar_t ChordsFollowSetting[] = L"ChordsFollowPlayback";

    inline constexpr wchar_t ChordsPaneId[] = L"pane.chords";
    inline constexpr wchar_t KeyPaneId[] = L"pane.key";

    // The wheel never gets smaller than this, however small the window is.
    inline constexpr double ChordsWheelSmallest = 250.0;

    // The wheel only grows when there's at least this much more room, so a size that rounding
    // moves by a pixel can't make it flip back and forth (FitChordsWheel).
    inline constexpr double ChordsWheelGrowStep = 2.0;

    struct ChordsPad
    {
        controls::Button Button{ nullptr };
        controls::Border Face{ nullptr };
        controls::Border Ring{ nullptr };
        controls::TextBlock Name{ nullptr };
        controls::TextBlock Numeral{ nullptr };
        controls::TextBlock Function{ nullptr };
        std::optional<seq::ChordEvent> Chord{};
    };

    // The Chords window, or the Key window: the Key window uses the card, the view, the wheel and
    // the overlay, and leaves the rest empty.
    struct ChordsPane
    {
        ChordsPaneKind Kind{ ChordsPaneKind::Chords };

        // Each time the window is made again (docked, floated, opened after closing). Handlers
        // from an older one do nothing.
        uint64_t Generation{ 0 };

        controls::Grid Root{ nullptr };

        // Everything under the overlay, turned off while it shows, and the top of the window in it.
        controls::ScrollViewer Body{ nullptr };
        controls::StackPanel Top{ nullptr };

        // ---- the card: a chord in the Chords window, a key change in the Key window ----
        controls::Button Previous{ nullptr };
        controls::Button Next{ nullptr };
        controls::TextBlock Count{ nullptr };
        controls::TextBlock Name{ nullptr };
        controls::TextBlock Numeral{ nullptr };
        // Function, Position, Notes and Key for a chord; Position and Signature for a key change.
        std::array<controls::TextBlock, 4> Labels{};
        controls::Border FunctionBadge{ nullptr };
        controls::TextBlock FunctionText{ nullptr };
        controls::TextBlock PositionText{ nullptr };
        controls::TextBlock NotesText{ nullptr };
        controls::HyperlinkButton KeyLink{ nullptr };
        controls::TextBlock KeyLinkText{ nullptr };
        controls::TextBlock KeyPositionText{ nullptr };
        controls::TextBlock SignatureText{ nullptr };
        controls::Button More{ nullptr };

        // ---- Entry and Preview ----
        controls::Grid Groups{ nullptr };
        controls::TextBox TypeBox{ nullptr };
        controls::FontIcon ReadingIcon{ nullptr };
        controls::TextBlock Reading{ nullptr };
        controls::HyperlinkButton UseNearest{ nullptr };
        std::optional<seq::ParsedChord> Nearest{};
        primitives::ToggleButton MidiInput{ nullptr };
        primitives::ToggleButton StepEntry{ nullptr };

        // The other names MIDI input found for the keys played, and the name it put in the type
        // box: typing anything else takes them away.
        controls::StackPanel Offers{ nullptr };
        std::wstring OfferedFor{};
        controls::Button Play{ nullptr };
        primitives::ToggleButton OnHover{ nullptr };
        primitives::ToggleButton InContext{ nullptr };
        controls::TextBlock PlaysOn{ nullptr };

        // ---- the chords in the key ----
        controls::Grid PadsSection{ nullptr };
        controls::TextBlock PadsHeading{ nullptr };
        controls::RadioButton Triads{ nullptr };
        controls::RadioButton Sevenths{ nullptr };
        controls::ToggleSwitch TheoryTerms{ nullptr };
        controls::Grid PadGrid{ nullptr };
        controls::StackPanel NoKey{ nullptr };
        std::array<ChordsPad, 7> Pads{};

        // ---- the views ----
        controls::Grid ViewBar{ nullptr };
        controls::StackPanel Legend{ nullptr };
        controls::Border ViewHost{ nullptr };

        // The controls a view can give focus back to after it's built again, by automation id.
        std::vector<std::pair<std::wstring, winrt::weak_ref<controls::Control>>> Focusable{};
        std::shared_ptr<midiapp::ChordWheel> KeyWheel{};

        // The wheel's frame, which scales the wheel to the room the window has, and what sits
        // beside it (FitChordsWheel).
        controls::Viewbox WheelHost{ nullptr };
        xaml::FrameworkElement WheelSide{ nullptr };
        double WheelRoom{ 0 };
        controls::StackPanel FoundKeys{ nullptr };

        // The Map's line under the wheel, which says why the chord pointed at fits.
        controls::TextBlock MapExplain{ nullptr };

        // What Find key found, and for which key change, so it's still there after a pick.
        std::optional<std::vector<seq::KeyChange>> Found{};
        int64_t FoundFor{ -1 };

        // ---- several things selected, or no row ----
        controls::Grid Overlay{ nullptr };
        controls::TextBlock OverlayTitle{ nullptr };
        controls::TextBlock OverlayText{ nullptr };
        controls::TextBlock OverlayMore{ nullptr };
        controls::Button OverlayAction{ nullptr };

        // ---- what's shown ----
        seq::ChordsTarget Target{};
        std::wstring Signature{};
        bool UpdateQueued{ false };
        bool RebuildQueued{ false };
        std::wstring Announced{};

        // Choices, kept while the app runs; the saved ones are read when the window is first made.
        ChordsView View{ ChordsView::Map };
        bool UseSevenths{ false };
        bool PlayInContext{ false };
        ChordsPicture Picture{ ChordsPicture::Keys };
        bool FollowPlayback{ false };
        bool TransposeChords{ false };

        // Step entry and MIDI input, kept while the app runs but not saved: MIDI input opens every
        // MIDI source, so it's turned on each time it's wanted.
        bool StepEntryOn{ false };
        bool MidiInputOn{ false };

        // The kind of progression the Progressions view shows. Nothing shows them all.
        std::optional<midiapp::ProgressionGroup> ProgressionFilter{};

        // The family Builder shows, and the chord it was picked for: another chord opens on its own.
        std::optional<size_t> Family{};
        int64_t FamilyTick{ -1 };

        // ---- hearing ----
        seq::PreviewVoices Voices{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer HoverTimer{ nullptr };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer StepTimer{ nullptr };
        std::optional<seq::ChordEvent> Pointed{};
        std::vector<seq::ChordEvent> PointedSteps{};
        std::vector<seq::ChordEvent> Steps{};
        size_t Step{ 0 };
        bool Holding{ false };

        // A progression pointed at plays once, and stops when the pointer leaves it.
        bool StepsFromPointing{ false };

        // The chord the song is playing, for the ring on the pads, and where the playhead was.
        std::optional<size_t> PlayingIndex{};
        int64_t PlayingTick{ 0 };
    };

    namespace chordsparts
    {
        // The shapes beside each function's name, so color is never the only mark, and the star on
        // a chord from outside the key: the shared ones, so Windows MIDI Multitool uses the same.
        inline constexpr auto& FunctionShapes = midiapp::ChordFunctionShapes;
        inline constexpr auto& OutsideStar = midiapp::ChordOutsideStar;

        inline seq::Color FunctionColor(_In_ midiapp::ChordFunction function, _In_ bool light) noexcept
        {
            return seq::FromRgb(midiapp::ChordFunctionColor(function, light));
        }

        // A box: the comp's light card with a thin edge, holding one job.
        inline controls::Border Box(_In_ seq::Palette const& palette, _In_ xaml::UIElement const& child)
        {
            controls::Border box{};
            box.Background(media::SolidColorBrush{ seq::WithAlpha(palette.Text, palette.Light ? 0.03 : 0.04) });
            box.BorderBrush(media::SolidColorBrush{ palette.StrokeStrong });
            box.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
            box.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
            box.Padding(xaml::Thickness{ 10, 8, 10, 8 });
            box.Child(child);
            return box;
        }

        inline controls::TextBlock Caption(_In_ seq::Palette const& palette, _In_ winrt::hstring const& text)
        {
            controls::TextBlock caption{};
            caption.Text(text);
            caption.FontSize(11);
            caption.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
            caption.Foreground(media::SolidColorBrush{ palette.Text3 });
            caption.VerticalAlignment(xaml::VerticalAlignment::Center);
            return caption;
        }

        // A caption with a step number in a circle, the order Builder's boxes are worked in.
        inline controls::StackPanel StepCaption(_In_ seq::Palette const& palette, _In_ uint32_t step, _In_ winrt::hstring const& text)
        {
            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(6);

            controls::Border circle{};
            circle.Width(16);
            circle.Height(16);
            circle.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
            circle.Background(media::SolidColorBrush{ seq::WithAlpha(palette.Text, 0.1) });
            controls::TextBlock number{};
            number.Text(winrt::to_hstring(step));
            number.FontSize(10);
            number.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
            number.Foreground(media::SolidColorBrush{ palette.Text2 });
            number.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            number.VerticalAlignment(xaml::VerticalAlignment::Center);
            circle.Child(number);
            automation::AutomationProperties::SetAccessibilityView(circle, automation::Peers::AccessibilityView::Raw);
            row.Children().Append(circle);
            row.Children().Append(Caption(palette, text));
            return row;
        }

        // A line of small text that keeps its height when it's empty, so nothing under it moves.
        inline controls::TextBlock Line(_In_ seq::Palette const& palette)
        {
            controls::TextBlock line{};
            line.FontSize(11);
            line.Height(16);
            line.Foreground(media::SolidColorBrush{ palette.Text3 });
            line.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
            line.TextWrapping(xaml::TextWrapping::NoWrap);
            line.VerticalAlignment(xaml::VerticalAlignment::Center);
            return line;
        }

        inline controls::TextBlock Hint(_In_ seq::Palette const& palette, _In_ winrt::hstring const& text)
        {
            controls::TextBlock hint{};
            hint.Text(text);
            hint.FontSize(11);
            hint.TextWrapping(xaml::TextWrapping::Wrap);
            hint.Foreground(media::SolidColorBrush{ palette.Text3 });
            return hint;
        }

        inline controls::TextBlock SectionHead(_In_ seq::Palette const& palette, _In_ winrt::hstring const& text)
        {
            controls::TextBlock head{};
            head.Text(text);
            head.FontSize(12);
            head.FontWeight(winrt::Windows::UI::Text::FontWeight{ 600 });
            head.Foreground(media::SolidColorBrush{ palette.Text2 });
            head.VerticalAlignment(xaml::VerticalAlignment::Center);
            return head;
        }

        // A glyph from Segoe Fluent Icons and a word, for a button.
        inline controls::StackPanel GlyphAndText(_In_ wchar_t const* glyph, _In_ winrt::hstring const& text)
        {
            controls::StackPanel row{};
            row.Orientation(controls::Orientation::Horizontal);
            row.Spacing(6);
            controls::FontIcon icon{};
            icon.Glyph(glyph);
            icon.FontSize(12);
            row.Children().Append(icon);
            controls::TextBlock word{};
            word.Text(text);
            row.Children().Append(word);
            return row;
        }

        // Sets a text only when it's different, so a refresh that changes nothing lays out nothing.
        inline void SetText(_In_ controls::TextBlock const& block, _In_ winrt::hstring const& text)
        {
            if (block && block.Text() != text)
            {
                block.Text(text);
            }
        }

        inline void Show(_In_ xaml::UIElement const& element, _In_ bool shown)
        {
            if (element)
            {
                auto const wanted = shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

                if (element.Visibility() != wanted)
                {
                    element.Visibility(wanted);
                }
            }
        }

        // Said by a screen reader without moving the focus.
        inline void Announce(_In_ xaml::UIElement const& element, _In_ winrt::hstring const& text) noexcept
        {
            try
            {
                namespace peers = automation::Peers;
                auto peer = peers::FrameworkElementAutomationPeer::FromElement(element);

                if (peer == nullptr)
                {
                    peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(element);
                }

                if (peer != nullptr)
                {
                    peer.RaiseNotificationEvent(peers::AutomationNotificationKind::ActionCompleted,
                        peers::AutomationNotificationProcessing::ImportantMostRecent, text, L"ChordsWindow");
                }
            }
            catch (...)
            {
            }
        }

        // Grid columns of equal width.
        inline void EvenColumns(_In_ controls::Grid const& grid, _In_ size_t count)
        {
            for (size_t i = 0; i < count; ++i)
            {
                controls::ColumnDefinition column{};
                column.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
                grid.ColumnDefinitions().Append(column);
            }
        }

        inline void AddColumn(_In_ controls::Grid const& grid, _In_ double width)
        {
            controls::ColumnDefinition column{};
            column.Width(width > 0 ? xaml::GridLengthHelper::FromPixels(width) :
                width < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) :
                xaml::GridLengthHelper::Auto());
            grid.ColumnDefinitions().Append(column);
        }

        inline void AddRow(_In_ controls::Grid const& grid, _In_ double height)
        {
            controls::RowDefinition row{};
            row.Height(height > 0 ? xaml::GridLengthHelper::FromPixels(height) :
                height < 0 ? xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star) :
                xaml::GridLengthHelper::Auto());
            grid.RowDefinitions().Append(row);
        }

        inline void Place(_In_ controls::Grid const& grid, _In_ xaml::UIElement const& element, _In_ int32_t row, _In_ int32_t column)
        {
            controls::Grid::SetRow(element.as<xaml::FrameworkElement>(), row);
            controls::Grid::SetColumn(element.as<xaml::FrameworkElement>(), column);
            grid.Children().Append(element);
        }
    }
}
