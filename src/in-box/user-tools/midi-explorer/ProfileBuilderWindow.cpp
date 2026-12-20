// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "ProfileBuilderWindow.h"

#include "AppSettings.h"
#include "resource.h"

namespace windowing = ::winrt::Microsoft::UI::Windowing;

namespace midiexplorer
{
    namespace
    {
        constexpr double DefaultWidth = 1000.0;
        constexpr double DefaultHeight = 720.0;

        // The window's frame. The pane goes in Body. It holds no words: the title is set in code.
        constexpr wchar_t FrameXaml[] = LR"xaml(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.RowDefinitions>
    <RowDefinition Height="40" />
    <RowDefinition Height="*" />
  </Grid.RowDefinitions>

  <Border x:Name="Fill" Grid.RowSpan="2" Background="{ThemeResource ApplicationPageBackgroundThemeBrush}" />
  <Border x:Name="Tint" Grid.RowSpan="2" Visibility="Collapsed" IsHitTestVisible="False" />

  <Grid x:Name="TitleBar" Grid.Row="0" Height="40" Background="Transparent">
    <Grid.ColumnDefinitions>
      <ColumnDefinition x:Name="LeftInset" Width="0" />
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="*" />
      <ColumnDefinition x:Name="RightInset" Width="0" />
    </Grid.ColumnDefinitions>
    <Image x:Name="Icon" Grid.Column="1" Width="16" Height="16" Margin="12,0,0,0" VerticalAlignment="Center" />
    <TextBlock x:Name="Caption" Grid.Column="2" Margin="12,0,0,0" VerticalAlignment="Center"
               TextTrimming="CharacterEllipsis" Style="{ThemeResource CaptionTextBlockStyle}" />
  </Grid>

  <Border x:Name="Body" Grid.Row="1" />
</Grid>
)xaml";

        HWND HandleOf(_In_ xaml::Window const& window) noexcept
        {
            HWND handle{ nullptr };

            if (window != nullptr)
            {
                if (auto const native = window.try_as<::IWindowNative>())
                {
                    LOG_IF_FAILED(native->get_WindowHandle(&handle));
                }
            }

            return handle;
        }
    }

    ProfileBuilderWindow::~ProfileBuilderWindow() noexcept
    {
        Close();
    }

    _Use_decl_annotations_
    bool ProfileBuilderWindow::Show(HWND owner, winrt::hstring const& title, midiapp::ci::builder::BuilderHost host) noexcept
    {
        try
        {
            if (m_closing)
            {
                return false;
            }

            if (m_window == nullptr && !Create(owner, title, std::move(host)))
            {
                return false;
            }

            BringForward();
            return true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to open the MIDI-CI Profile Builder.")

        return false;
    }

    _Use_decl_annotations_
    bool ProfileBuilderWindow::Create(HWND owner, winrt::hstring const& title, midiapp::ci::builder::BuilderHost host)
    {
        m_pane = midiapp::ci::builder::BuilderPane::Create(std::move(host));

        if (!m_pane)
        {
            return false;
        }

        m_window = xaml::Window{};
        m_root = xaml::Markup::XamlReader::Load(FrameXaml).as<controls::Grid>();
        m_root.FindName(L"Body").as<controls::Border>().Child(m_pane.Root());
        m_root.FindName(L"Caption").as<controls::TextBlock>().Text(title);
        m_root.FindName(L"Icon").as<controls::Image>().Source(midiapp::WindowChrome::LoadIconImageSource(IDI_APPICON, 32));
        m_window.Content(m_root);
        m_window.Title(title);

        auto const weak = weak_from_this();

        m_root.Loaded([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->InitializeChrome();
                }
            });

        m_window.Closed([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->OnClosed();
                }
            });

        m_appWindow = m_window.AppWindow();

        if (m_appWindow != nullptr)
        {
            m_closingToken = m_appWindow.Closing([weak](windowing::AppWindow const&, windowing::AppWindowClosingEventArgs const& args)
                {
                    if (auto const self = weak.lock())
                    {
                        self->OnClosing(args);
                    }
                });
        }

        // Owned by MIDI Explorer's window: never in the taskbar on its own, and always above it.
        if (auto const handle = HandleOf(m_window); handle != nullptr && owner != nullptr)
        {
            ::SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
        }

        PlaceOver(owner);

        return true;
    }

    void ProfileBuilderWindow::InitializeChrome() noexcept
    {
        try
        {
            // Loaded comes again if the window's content is ever put back in the tree.
            if (m_chromeReady || m_closing || m_window == nullptr)
            {
                return;
            }

            midiapp::WindowChromeElements elements{};

            elements.Window = m_window;
            elements.Root = m_root;
            elements.Fill = m_root.FindName(L"Fill").as<xaml::UIElement>();
            elements.Tint = m_root.FindName(L"Tint").as<controls::Border>();
            elements.TitleBar = m_root.FindName(L"TitleBar").as<xaml::UIElement>();
            elements.LeftInset = m_root.FindName(L"LeftInset").as<controls::ColumnDefinition>();
            elements.RightInset = m_root.FindName(L"RightInset").as<controls::ColumnDefinition>();

            m_chrome.Initialize(elements, AppSettings::Current());
            m_chrome.SetWindowIconFromResource(IDI_APPICON);
            m_chromeReady = true;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set up the MIDI-CI Profile Builder's window chrome.")
    }

    _Use_decl_annotations_
    void ProfileBuilderWindow::PlaceOver(HWND owner) noexcept
    {
        try
        {
            if (m_appWindow == nullptr)
            {
                return;
            }

            auto const handle = HandleOf(m_window);

            // The owner's scale, not this window's: it opens on the main monitor and is then moved
            // over the owner, which can be on a monitor with a different scale.
            auto const dpi = ::GetDpiForWindow(owner != nullptr ? owner : handle);
            auto const scale = dpi == 0 ? 1.0 : dpi / 96.0;

            auto width = static_cast<int32_t>(DefaultWidth * scale);
            auto height = static_cast<int32_t>(DefaultHeight * scale);

            RECT ownerBounds{};
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);

            if (owner == nullptr || !::GetWindowRect(owner, &ownerBounds) ||
                !::GetMonitorInfoW(::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor))
            {
                m_appWindow.Resize({ width, height });
                return;
            }

            auto const& work = monitor.rcWork;

            width = (std::min)(width, static_cast<int32_t>(work.right - work.left));
            height = (std::min)(height, static_cast<int32_t>(work.bottom - work.top));

            auto x = static_cast<int32_t>(ownerBounds.left + ((ownerBounds.right - ownerBounds.left) - width) / 2);
            auto y = static_cast<int32_t>(ownerBounds.top + ((ownerBounds.bottom - ownerBounds.top) - height) / 2);

            x = std::clamp(x, static_cast<int32_t>(work.left), (std::max)(static_cast<int32_t>(work.left), static_cast<int32_t>(work.right) - width));
            y = std::clamp(y, static_cast<int32_t>(work.top), (std::max)(static_cast<int32_t>(work.top), static_cast<int32_t>(work.bottom) - height));

            midiapp::WindowChrome::MoveAndResizeOnMonitor(m_appWindow, { x, y, width, height });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to place the MIDI-CI Profile Builder's window.")
    }

    void ProfileBuilderWindow::BringForward() noexcept
    {
        try
        {
            if (m_window == nullptr || m_closing)
            {
                return;
            }

            if (m_appWindow != nullptr)
            {
                if (!m_appWindow.IsVisible())
                {
                    m_appWindow.Show();
                }

                if (auto const presenter = m_appWindow.Presenter().try_as<windowing::OverlappedPresenter>();
                    presenter != nullptr && presenter.State() == windowing::OverlappedPresenterState::Minimized)
                {
                    presenter.Restore();
                }
            }

            m_window.Activate();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to bring the MIDI-CI Profile Builder forward.")
    }

    _Use_decl_annotations_
    void ProfileBuilderWindow::OnClosing(windowing::AppWindowClosingEventArgs const& args) noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            // Hidden rather than closed, so the draft is still there the next time it opens.
            args.Cancel(true);
            m_pane.StopLearning();

            if (m_appWindow != nullptr)
            {
                m_appWindow.Hide();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to hide the MIDI-CI Profile Builder.")
    }

    void ProfileBuilderWindow::OnClosed() noexcept
    {
        if (m_closing && m_window == nullptr)
        {
            return;
        }

        m_closing = true;

        try
        {
            m_pane.StopLearning();

            if (m_appWindow != nullptr)
            {
                m_appWindow.Closing(m_closingToken);
                m_closingToken = {};
            }

            m_chrome.Shutdown();
            m_chromeReady = false;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the MIDI-CI Profile Builder.")

        m_appWindow = nullptr;
        m_window = nullptr;
    }

    void ProfileBuilderWindow::Close() noexcept
    {
        if (m_window == nullptr)
        {
            m_closing = true;
            return;
        }

        m_closing = true;

        try
        {
            m_window.Close();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to close the MIDI-CI Profile Builder.")

        // In case closing raised nothing.
        OnClosed();
    }

    void ProfileBuilderWindow::ApplyAppearance() noexcept
    {
        if (!m_chromeReady || m_closing)
        {
            return;
        }

        m_chrome.ApplyTheme();
        m_chrome.ApplyAlwaysOnTop();
    }

    HWND ProfileBuilderWindow::WindowHandle() const noexcept
    {
        return m_closing ? nullptr : HandleOf(m_window);
    }
}
