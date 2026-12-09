// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "AppSettings.h"
#include "SequencerHostAppearance.h"

namespace midisequencer
{
    namespace
    {
        namespace view = winrt::Windows::UI::ViewManagement;

        // A floating root is not a descendant of the main grid. Give it its own dictionary
        // containers but the same brushes, styles and templates that the main window uses.
        xaml::ResourceDictionary HostResources(_In_ xaml::ResourceDictionary const& source)
        {
            xaml::ResourceDictionary resources;
            for (auto const& entry : source)
            {
                resources.Insert(entry.Key(), entry.Value());
            }
            for (auto const& theme : source.ThemeDictionaries())
            {
                xaml::ResourceDictionary colors;
                for (auto const& entry : theme.Value().as<xaml::ResourceDictionary>())
                {
                    colors.Insert(entry.Key(), entry.Value());
                }
                resources.ThemeDictionaries().Insert(theme.Key(), colors);
            }
            return resources;
        }

        void FollowProperty(_In_ xaml::FrameworkElement const& target, _In_ xaml::DependencyProperty const& property,
            _In_ xaml::FrameworkElement const& source, _In_ wchar_t const* name)
        {
            xaml::Data::Binding binding;
            binding.Source(source);
            binding.Path(xaml::PropertyPath{ name });
            binding.Mode(xaml::Data::BindingMode::OneWay);
            target.SetBinding(property, binding);
        }

        struct HostAppearance : std::enable_shared_from_this<HostAppearance>
        {
            SequencerAppearanceSource Source;
            controls::Grid Root{ nullptr };
            controls::Grid Title{ nullptr };
            controls::Grid Backdrop{ nullptr };
            controls::Grid Layers{ nullptr };
            controls::Border Contrast{ nullptr };
            xaml::ResourceDictionary Resources{ nullptr };
            midiapp::WindowChrome Chrome;
            view::AccessibilitySettings Accessibility;
            view::IUISettings3 Colors{ nullptr };
            std::optional<winrt::event_token> ContrastChanged;
            xaml::FrameworkElement::ActualThemeChanged_revoker ThemeChanged;
            winrt::event_token SettingsChanged{};
            bool Attached{ true };
            bool Floating{};
            std::optional<bool> HighContrast;

            ~HostAppearance() { Detach(); }

            void ShowContrastAndTitle()
            {
                bool const contrast = Accessibility.HighContrast();
                if (contrast)
                {
                    Contrast.Background(media::SolidColorBrush{ view::UISettings{}.UIElementColor(view::UIElementType::Window) });
                }
                if (HighContrast == contrast) return;
                Contrast.Visibility(contrast ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                if (contrast)
                {
                    Title.Background(nullptr);
                    Title.RequestedTheme(xaml::ElementTheme::Default);
                }
                else
                {
                    FollowProperty(Title, controls::Panel::BackgroundProperty(), Source.Title, L"Background");
                    FollowProperty(Title, xaml::FrameworkElement::RequestedThemeProperty(), Source.Title, L"RequestedTheme");
                }
                HighContrast = contrast;
            }

            void Refresh(_In_ bool keysChanged)
            {
                if (!Attached) return;
                if (Floating)
                {
                    Chrome.ApplyTheme();
                    if (keysChanged)
                    {
                        auto const copies = Root.Resources().MergedDictionaries();
                        uint32_t index{};
                        if (!copies.IndexOf(Resources, index)) throw winrt::hresult_error(E_UNEXPECTED);
                        auto next = HostResources(Source.Root.Resources());
                        copies.SetAt(index, next);
                        Resources = std::move(next);

                        auto const requested = Root.RequestedTheme();
                        Root.RequestedTheme(Root.ActualTheme() == xaml::ElementTheme::Dark ? xaml::ElementTheme::Light : xaml::ElementTheme::Dark);
                        Root.RequestedTheme(requested);
                    }
                }
                ShowContrastAndTitle();
            }

            void Attach(_In_ xaml::Window const& window)
            {
                auto& settings = AppSettings::Current();
                Colors = view::UISettings{}.as<view::IUISettings3>();
                Layers = controls::Grid{};
                Layers.IsHitTestVisible(false);
                automation::AutomationProperties::SetAccessibilityView(Layers, xaml::Automation::Peers::AccessibilityView::Raw);
                Backdrop.Children().Append(Layers);

                if (Floating)
                {
                    Resources = HostResources(Source.Root.Resources());
                    Root.Resources().MergedDictionaries().Append(Resources);

                    midiapp::WindowChromeElements elements{};
                    elements.Window = window;
                    elements.Root = Root;
                    controls::Border fill;
                    controls::Border tint;
                    controls::Border surface;
                    FollowProperty(fill, controls::Border::BackgroundProperty(), Source.Fill, L"Background");
                    FollowProperty(surface, controls::Border::BackgroundProperty(), Source.Surface, L"Background");
                    Layers.Children().Append(fill);
                    Layers.Children().Append(tint);
                    Layers.Children().Append(surface);
                    elements.Fill = fill;
                    elements.Tint = tint;
                    winrt::check_hresult(Chrome.InitializeAppearance(elements, settings));
                }
                Contrast = controls::Border{};
                Layers.Children().Append(Contrast);
                ShowContrastAndTitle();

                auto weak = weak_from_this();
                SettingsChanged = settings.AppearanceApplied.add([weak](bool keysChanged)
                {
                    try
                    {
                        if (auto host = weak.lock()) host->Refresh(keysChanged);
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update a sequencer host's appearance.")
                });
                ThemeChanged = Root.ActualThemeChanged(winrt::auto_revoke, [weak](auto&&, auto&&)
                {
                    try
                    {
                        if (auto host = weak.lock(); host && host->Attached)
                        {
                            if (host->Floating) host->Chrome.ApplyBackdrop();
                            host->ShowContrastAndTitle();
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update a sequencer host's theme.")
                });
                ContrastChanged = Colors.ColorValuesChanged([queue = window.DispatcherQueue(), weak](auto&&, auto&&)
                {
                    try
                    {
                        LOG_HR_IF(RO_E_CLOSED, !queue.TryEnqueue([weak]()
                        {
                            try
                            {
                                if (auto host = weak.lock(); host && host->Attached) host->ShowContrastAndTitle();
                            }
                            MIDIAPP_CATCH_AND_LOG(L"Unable to update high contrast in a sequencer host.")
                        }));
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to queue a sequencer contrast update.")
                });
            }

            void Detach() noexcept
            {
                if (!std::exchange(Attached, false)) return;
                if (auto token = std::exchange(ContrastChanged, std::nullopt); token && Colors)
                {
                    // The projected remove overload discards the HRESULT.
                    auto const source = static_cast<winrt::impl::abi_t<view::IUISettings3>*>(winrt::get_abi(Colors));
                    LOG_IF_FAILED(static_cast<HRESULT>(source->remove_ColorValuesChanged(*token)));
                }
                Colors = nullptr;
                ThemeChanged.revoke();
                if (SettingsChanged) AppSettings::Current().AppearanceApplied.remove(SettingsChanged);
                Chrome.Shutdown();
                try
                {
                    uint32_t index{};
                    if (Resources && Root.Resources().MergedDictionaries().IndexOf(Resources, index))
                    {
                        Root.Resources().MergedDictionaries().RemoveAt(index);
                    }
                    if (Layers && Backdrop.Children().IndexOf(Layers, index))
                    {
                        Backdrop.Children().RemoveAt(index);
                    }
                    if (Title)
                    {
                        Title.ClearValue(controls::Panel::BackgroundProperty());
                        Title.ClearValue(xaml::FrameworkElement::RequestedThemeProperty());
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to detach a sequencer host's appearance.")
            }
        };
    }

    _Use_decl_annotations_
    std::function<void()> AttachSequencerAppearance(SequencerAppearanceSource const& source, bool isMain,
        xaml::Window const& window, controls::Grid const& root, controls::Grid const& title, controls::Grid const& backdrop)
    {
        if (!window || !root || !title || !backdrop || !source.Root || !source.Title || !source.Fill || !source.Surface)
            throw winrt::hresult_invalid_argument();
        auto host = std::make_shared<HostAppearance>();
        host->Source = source;
        host->Root = root;
        host->Title = title;
        host->Backdrop = backdrop;
        host->Floating = !isMain;
        host->Attach(window);
        return [host = std::move(host)]() mutable noexcept
        {
            if (auto attached = std::exchange(host, nullptr)) attached->Detach();
        };
    }
}
