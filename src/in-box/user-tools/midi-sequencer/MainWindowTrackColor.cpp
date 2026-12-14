// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Any color for a track (October 22, Pete), beside the palette's ten: the same color editor every
// tool shows (midi-app-shared AppearanceFlyout.h), with the screen eyedropper. The track changes as
// the color does, and the whole change is one undo step when the picker closes.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::ShowTrackColorPicker(std::wstring const& trackId, xaml::UIElement const& anchor, std::optional<foundation::Point> point) noexcept
    {
        try
        {
            auto const track = seq::FindTrack(m_doc, trackId);

            if (track == nullptr)
            {
                return;
            }

            auto const original = track->Color;

            // The shared editor. Its eyedropper sets the picker's color, so a pick arrives through
            // ColorChanged like any other change.
            auto const editor = midiapp::MakeColorEditor(0xFF000000u | original, res::FormatString(L"TrackColorPickerNameFormat", track->Name));
            auto const picker = editor.Picker;

            controls::TextBlock title{};
            title.Text(res::FormatString(L"TrackColorPickerTitleFormat", track->Name));
            title.Style(xaml::Application::Current().Resources().Lookup(winrt::box_value(L"BodyStrongTextBlockStyle")).as<xaml::Style>());

            controls::StackPanel panel{};
            panel.Spacing(12.0);
            panel.Children().Append(title);
            panel.Children().Append(editor.Root);

            controls::Flyout flyout{};
            flyout.Content(panel);
            midiapp::UseMenuBackdrop(flyout);

            // Wide enough for the whole editor, and toward the middle of the window from a button.
            midiapp::FitColorEditor(flyout, point.has_value() ? xaml::FrameworkElement{ nullptr } : anchor.try_as<xaml::FrameworkElement>());

            auto weak = get_weak();

            // While it's open the track shows the color, without an undo step for every move.
            picker.ColorChanged([weak, trackId](controls::ColorPicker const&, controls::ColorChangedEventArgs const& args)
            {
                if (auto strong = weak.get())
                {
                    if (auto t = seq::FindTrack(strong->m_doc, trackId); t != nullptr)
                    {
                        auto const c = args.NewColor();
                        t->Color = (static_cast<uint32_t>(c.R) << 16) | (static_cast<uint32_t>(c.G) << 8) | c.B;
                        strong->m_renderer.InvalidateCaches();
                        strong->InvalidateArrange();
                        strong->InvalidateLaunchers();
                    }
                }
            });

            flyout.Closed([weak, trackId, original](auto&&, auto&&)
            {
                auto strong = weak.get();

                if (!strong)
                {
                    return;
                }

                auto const t = seq::FindTrack(strong->m_doc, trackId);

                if (t == nullptr || t->Color == original)
                {
                    return;
                }

                // Back to where it was, then forward again as one undoable change.
                auto const chosen = t->Color;
                t->Color = original;

                strong->EditTracks(std::wstring{ res::GetString(L"UndoColor") }, [&](seq::Sequence& doc)
                {
                    if (auto edited = seq::FindTrack(doc, trackId); edited != nullptr)
                    {
                        edited->Color = chosen;
                    }
                });
            });

            if (point.has_value())
            {
                controls::Primitives::FlyoutShowOptions options{};
                options.Position(*point);
                flyout.ShowAt(anchor, options);
            }
            else
            {
                flyout.ShowAt(anchor.as<xaml::FrameworkElement>());
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show the track color picker.")
    }
}
