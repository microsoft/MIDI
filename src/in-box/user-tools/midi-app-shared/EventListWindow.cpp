// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "pch.h"
#include "EventListWindow.h"
#include "ChoiceList.h"
#include "WindowChrome.h"

#include <winrt/Windows.Globalization.NumberFormatting.h>

#include <atomic>
#include <format>

namespace midiapp
{
    namespace
    {
        namespace ui = ::winrt::Microsoft::UI::Xaml;
        namespace uic = ::winrt::Microsoft::UI::Xaml::Controls;
        namespace uip = ::winrt::Microsoft::UI::Xaml::Controls::Primitives;
        namespace uii = ::winrt::Microsoft::UI::Xaml::Input;
        namespace uim = ::winrt::Microsoft::UI::Xaml::Media;
        namespace uia = ::winrt::Microsoft::UI::Xaml::Automation;
        namespace wf = ::winrt::Windows::Foundation;
        namespace wfc = ::winrt::Windows::Foundation::Collections;

        constexpr int32_t DefaultWidth = 900;
        constexpr int32_t DefaultHeight = 560;

        // Follow playback this often. Fast enough to keep up with the music, slow enough that a
        // long list isn't redrawn on every frame.
        constexpr std::chrono::milliseconds TickInterval{ 100 };

        // Find waits for typing to stop.
        constexpr std::chrono::milliseconds FindDelay{ 250 };

        // Playback moving further than this between two looks is a jump, not playing.
        constexpr int64_t JumpQuarterNotes = 8;

        // Children of a row, in the order the template lays them out.
        constexpr uint32_t CellMarker = 0;
        constexpr uint32_t CellTime = 1;
        constexpr uint32_t CellTrack = 2;
        constexpr uint32_t CellGroup = 3;
        constexpr uint32_t CellChannel = 4;
        constexpr uint32_t CellType = 5;
        constexpr uint32_t CellDetails = 6;
        constexpr uint32_t CellLength = 7;
        constexpr uint32_t CellCount = 8;

        // The window's layout. It holds no words: every word shown is set from the app's resources.
        constexpr wchar_t ChromeXaml[] = LR"xaml(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.RowDefinitions>
    <RowDefinition Height="32" />
    <RowDefinition Height="*" />
  </Grid.RowDefinitions>

  <Border x:Name="Fill" Grid.RowSpan="2" Background="{ThemeResource ApplicationPageBackgroundThemeBrush}" />
  <Border x:Name="Tint" Grid.RowSpan="2" Visibility="Collapsed" IsHitTestVisible="False" />

  <Grid x:Name="TitleBar" Grid.Row="0" Height="32" Background="Transparent">
    <Grid.ColumnDefinitions>
      <ColumnDefinition x:Name="LeftInset" Width="0" />
      <ColumnDefinition Width="*" />
      <ColumnDefinition x:Name="RightInset" Width="0" />
    </Grid.ColumnDefinitions>
    <TextBlock x:Name="Caption" Grid.Column="1" Margin="12,0,0,0" VerticalAlignment="Center" TextTrimming="CharacterEllipsis"
               IsHitTestVisible="False" Style="{ThemeResource CaptionTextBlockStyle}" />
  </Grid>
</Grid>
)xaml";

        constexpr wchar_t LayoutXaml[] = LR"xaml(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.RowDefinitions>
    <RowDefinition Height="Auto" />
    <RowDefinition Height="Auto" />
    <RowDefinition Height="*" />
    <RowDefinition Height="Auto" />
    <RowDefinition Height="Auto" />
  </Grid.RowDefinitions>
  <Border x:Name="ValueBrushSource" Width="0" Height="0" Background="{ThemeResource AccentTextFillColorPrimaryBrush}" />
  <Border x:Name="QuietBrushSource" Width="0" Height="0" Background="{ThemeResource TextFillColorTertiaryBrush}" />
  <Border x:Name="CurrentBrushSource" Width="0" Height="0" Background="{ThemeResource SubtleFillColorSecondaryBrush}" />
  <Border x:Name="ErrorBrushSource" Width="0" Height="0" Background="{ThemeResource SystemFillColorCriticalBrush}" />

  <Grid Grid.Row="0" Margin="10,0,10,8" ColumnSpacing="6">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="*" />
      <ColumnDefinition Width="Auto" />
      <ColumnDefinition Width="Auto" />
    </Grid.ColumnDefinitions>
    <ComboBox x:Name="ScopeBox" Grid.Column="0" MinWidth="130" Visibility="Collapsed" />
    <ComboBox x:Name="TrackBox" Grid.Column="1" MinWidth="130" MaxWidth="220" />
    <ComboBox x:Name="ChannelBox" Grid.Column="2" MinWidth="100" />
    <DropDownButton x:Name="KindsButton" Grid.Column="3">
      <DropDownButton.Flyout>
        <Flyout Placement="BottomEdgeAlignedLeft">
          <StackPanel x:Name="KindsPanel" Spacing="2" MinWidth="200" />
        </Flyout>
      </DropDownButton.Flyout>
    </DropDownButton>
    <TextBox x:Name="FindBox" Grid.Column="4" MinWidth="90" />
    <ToggleButton x:Name="TimeToggle" Grid.Column="5" MinWidth="64" />
    <ToggleButton x:Name="FollowToggle" Grid.Column="6">
      <StackPanel Orientation="Horizontal" Spacing="6">
        <FontIcon Glyph="&#xE8B0;" FontSize="14" />
        <TextBlock x:Name="FollowText" />
      </StackPanel>
    </ToggleButton>
  </Grid>

  <Grid Grid.Row="1" Margin="12,0,12,6" ColumnSpacing="12">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="*" />
      <ColumnDefinition Width="Auto" />
    </Grid.ColumnDefinitions>
    <TextBlock x:Name="NoteText" FontSize="12" TextWrapping="Wrap" Foreground="{ThemeResource TextFillColorSecondaryBrush}" />
    <TextBlock x:Name="CountText" Grid.Column="1" FontSize="12" VerticalAlignment="Bottom" Foreground="{ThemeResource TextFillColorSecondaryBrush}" />
  </Grid>

  <Border Grid.Row="2" Margin="10,0,10,8" CornerRadius="6" BorderThickness="1"
          Background="{ThemeResource CardBackgroundFillColorDefaultBrush}"
          BorderBrush="{ThemeResource CardStrokeColorDefaultBrush}">
    <Grid>
      <Grid.RowDefinitions>
        <RowDefinition Height="Auto" />
        <RowDefinition Height="*" />
      </Grid.RowDefinitions>
      <Grid x:Name="Header" Padding="12,8,12,6" ColumnSpacing="8">
        <Grid.ColumnDefinitions>
          <ColumnDefinition Width="4" />
          <ColumnDefinition Width="92" />
          <ColumnDefinition Width="120" />
          <ColumnDefinition Width="44" />
          <ColumnDefinition Width="56" />
          <ColumnDefinition Width="150" />
          <ColumnDefinition Width="*" />
          <ColumnDefinition Width="84" />
        </Grid.ColumnDefinitions>
        <TextBlock x:Name="HeaderTime" Grid.Column="1" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderTrack" Grid.Column="2" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderGroup" Grid.Column="3" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderChannel" Grid.Column="4" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderType" Grid.Column="5" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderDetails" Grid.Column="6" FontSize="12" FontWeight="SemiBold" />
        <TextBlock x:Name="HeaderLength" Grid.Column="7" FontSize="12" FontWeight="SemiBold" TextAlignment="Right" />
      </Grid>
      <ListView x:Name="Events" Grid.Row="1" SelectionMode="Extended" IsItemClickEnabled="False">
        <ListView.ItemContainerStyle>
          <Style TargetType="ListViewItem">
            <Setter Property="Padding" Value="8,0,8,0" />
            <Setter Property="MinHeight" Value="28" />
            <Setter Property="Height" Value="28" />
            <Setter Property="HorizontalContentAlignment" Value="Stretch" />
          </Style>
        </ListView.ItemContainerStyle>
        <ListView.ItemTemplate>
          <DataTemplate>
            <Grid ColumnSpacing="8" Background="Transparent">
              <Grid.ColumnDefinitions>
                <ColumnDefinition Width="4" />
                <ColumnDefinition Width="92" />
                <ColumnDefinition Width="120" />
                <ColumnDefinition Width="44" />
                <ColumnDefinition Width="56" />
                <ColumnDefinition Width="150" />
                <ColumnDefinition Width="*" />
                <ColumnDefinition Width="84" />
              </Grid.ColumnDefinitions>
              <Rectangle Grid.Column="0" Width="3" Height="18" RadiusX="1.5" RadiusY="1.5" VerticalAlignment="Center"
                         Fill="{ThemeResource AccentFillColorDefaultBrush}" Visibility="Collapsed" />
              <TextBlock Grid.Column="1" FontSize="12" FontFamily="Consolas" VerticalAlignment="Center" />
              <TextBlock Grid.Column="2" FontSize="12" VerticalAlignment="Center" TextTrimming="CharacterEllipsis" />
              <TextBlock Grid.Column="3" FontSize="12" FontFamily="Consolas" VerticalAlignment="Center" />
              <TextBlock Grid.Column="4" FontSize="12" FontFamily="Consolas" VerticalAlignment="Center" />
              <TextBlock Grid.Column="5" FontSize="12" FontWeight="SemiBold" VerticalAlignment="Center" TextTrimming="CharacterEllipsis" />
              <TextBlock Grid.Column="6" FontSize="12" VerticalAlignment="Center" TextTrimming="CharacterEllipsis" />
              <TextBlock Grid.Column="7" FontSize="12" FontFamily="Consolas" VerticalAlignment="Center" TextAlignment="Right" />
            </Grid>
          </DataTemplate>
        </ListView.ItemTemplate>
      </ListView>
      <TextBlock x:Name="EmptyText" Grid.Row="1" Margin="24" FontSize="13" TextWrapping="Wrap" TextAlignment="Center"
                 HorizontalAlignment="Center" VerticalAlignment="Center" Visibility="Collapsed"
                 Foreground="{ThemeResource TextFillColorSecondaryBrush}" />
    </Grid>
  </Border>

  <Border x:Name="EditStrip" Grid.Row="3" Margin="10,0,10,8" Padding="10,8" CornerRadius="6" BorderThickness="1"
          Visibility="Collapsed"
          Background="{ThemeResource CardBackgroundFillColorDefaultBrush}"
          BorderBrush="{ThemeResource CardStrokeColorDefaultBrush}">
    <Grid ColumnSpacing="12">
      <Grid.ColumnDefinitions>
        <ColumnDefinition Width="Auto" />
        <ColumnDefinition Width="*" />
        <ColumnDefinition Width="Auto" />
      </Grid.ColumnDefinitions>
      <TextBlock x:Name="EditHeading" FontSize="12" FontWeight="SemiBold" VerticalAlignment="Center" />
      <ScrollViewer Grid.Column="1" HorizontalScrollBarVisibility="Auto" VerticalScrollBarVisibility="Disabled"
                    HorizontalScrollMode="Auto" VerticalScrollMode="Disabled">
        <StackPanel x:Name="EditFields" Orientation="Horizontal" Spacing="8" />
      </ScrollViewer>
      <TextBlock x:Name="EditHint" Grid.Column="1" FontSize="12" TextWrapping="Wrap" VerticalAlignment="Center"
                 Foreground="{ThemeResource TextFillColorSecondaryBrush}" />
      <Button x:Name="ApplyButton" Grid.Column="2" VerticalAlignment="Bottom" Style="{ThemeResource AccentButtonStyle}" />
    </Grid>
  </Border>

  <TextBlock x:Name="MessageText" Grid.Row="4" Margin="12,0,12,8" FontSize="12" TextWrapping="Wrap" />
</Grid>
)xaml";

        // The filtered rows, given to the list without a boxed object for each: an item is made
        // only when the list asks for one, which is only for the rows it shows. An item is the
        // row's index in the snapshot.
        struct RowIndexIterator : winrt::implements<RowIndexIterator, wfc::IIterator<wf::IInspectable>>
        {
            explicit RowIndexIterator(_In_ std::shared_ptr<std::vector<uint32_t> const> indexes) :
                m_indexes(std::move(indexes))
            {
            }

            wf::IInspectable Current() const
            {
                if (m_position >= m_indexes->size())
                {
                    throw winrt::hresult_out_of_bounds();
                }

                return winrt::box_value((*m_indexes)[m_position]);
            }

            bool HasCurrent() const noexcept
            {
                return m_position < m_indexes->size();
            }

            bool MoveNext() noexcept
            {
                if (m_position < m_indexes->size())
                {
                    ++m_position;
                }

                return HasCurrent();
            }

            uint32_t GetMany(_In_ winrt::array_view<wf::IInspectable> items)
            {
                uint32_t written{ 0 };

                while (written < items.size() && m_position < m_indexes->size())
                {
                    items[written++] = winrt::box_value((*m_indexes)[m_position++]);
                }

                return written;
            }

        private:
            std::shared_ptr<std::vector<uint32_t> const> m_indexes{};
            size_t m_position{ 0 };
        };

        struct RowIndexList : winrt::implements<RowIndexList, wfc::IVector<wf::IInspectable>, wfc::IIterable<wf::IInspectable>>
        {
            explicit RowIndexList(_In_ std::shared_ptr<std::vector<uint32_t> const> indexes) :
                m_indexes(std::move(indexes))
            {
            }

            wf::IInspectable GetAt(_In_ uint32_t index) const
            {
                if (index >= m_indexes->size())
                {
                    throw winrt::hresult_out_of_bounds();
                }

                return winrt::box_value((*m_indexes)[index]);
            }

            uint32_t Size() const noexcept
            {
                return static_cast<uint32_t>(m_indexes->size());
            }

            wfc::IVectorView<wf::IInspectable> GetView() const
            {
                std::vector<wf::IInspectable> items{};
                items.reserve(m_indexes->size());

                for (auto const index : *m_indexes)
                {
                    items.push_back(winrt::box_value(index));
                }

                return winrt::single_threaded_vector(std::move(items)).GetView();
            }

            bool IndexOf(_In_ wf::IInspectable const& value, _Out_ uint32_t& index) const
            {
                index = 0;

                auto const row = winrt::unbox_value_or<uint32_t>(value, UINT32_MAX);
                auto const found = std::lower_bound(m_indexes->begin(), m_indexes->end(), row);

                if (found == m_indexes->end() || *found != row)
                {
                    return false;
                }

                index = static_cast<uint32_t>(std::distance(m_indexes->begin(), found));
                return true;
            }

            uint32_t GetMany(_In_ uint32_t startIndex, _In_ winrt::array_view<wf::IInspectable> items) const
            {
                uint32_t written{ 0 };

                for (auto i = static_cast<size_t>(startIndex); i < m_indexes->size() && written < items.size(); ++i)
                {
                    items[written++] = winrt::box_value((*m_indexes)[i]);
                }

                return written;
            }

            wfc::IIterator<wf::IInspectable> First() const
            {
                return winrt::make<RowIndexIterator>(m_indexes);
            }

            // The list is replaced whole when the filters change, never changed in place.
            void SetAt(_In_ uint32_t, _In_ wf::IInspectable const&) { throw winrt::hresult_illegal_method_call(); }
            void InsertAt(_In_ uint32_t, _In_ wf::IInspectable const&) { throw winrt::hresult_illegal_method_call(); }
            void RemoveAt(_In_ uint32_t) { throw winrt::hresult_illegal_method_call(); }
            void Append(_In_ wf::IInspectable const&) { throw winrt::hresult_illegal_method_call(); }
            void RemoveAtEnd() { throw winrt::hresult_illegal_method_call(); }
            void Clear() { throw winrt::hresult_illegal_method_call(); }
            void ReplaceAll(_In_ winrt::array_view<wf::IInspectable const>) { throw winrt::hresult_illegal_method_call(); }

        private:
            std::shared_ptr<std::vector<uint32_t> const> m_indexes{};
        };

        template <typename... TArgs>
        std::wstring Format(_In_ winrt::hstring const& format, TArgs&&... args)
        {
            try
            {
                return std::vformat(std::wstring_view{ format }, std::make_wformat_args(args...));
            }
            catch (...)
            {
                return std::wstring{ format };
            }
        }

        std::wstring FormatCount(_In_ uint64_t value)
        {
            try
            {
                winrt::Windows::Globalization::NumberFormatting::DecimalFormatter formatter{};
                formatter.IsGrouped(true);
                formatter.FractionDigits(0);

                return std::wstring{ formatter.FormatUInt(value) };
            }
            catch (...)
            {
                return std::to_wstring(value);
            }
        }

        HWND HandleOf(_In_ ui::Window const& window) noexcept
        {
            HWND handle{ nullptr };

            if (window != nullptr)
            {
                if (auto const native = window.try_as<::IWindowNative>())
                {
                    native->get_WindowHandle(&handle);
                }
            }

            return handle;
        }

        void SetNameAndTip(_In_ ui::DependencyObject const& target, _In_ winrt::hstring const& text)
        {
            uic::ToolTipService::SetToolTip(target, winrt::box_value(text));
            uia::AutomationProperties::SetName(target, text);
        }

        bool IsChecked(_In_ uip::ToggleButton const& button)
        {
            auto const checked = button.IsChecked();
            return checked != nullptr && checked.Value();
        }

        // Shared by the window and Find, which runs away from the window's thread, so these take
        // everything they read as arguments.
        std::wstring RowType(_In_ EventListSnapshot const& snapshot, _In_ EventListRow const& row)
        {
            if (row.WordCount > 0)
            {
                return std::wstring{ UmpDisplayName(row.Words[0]) };
            }

            return row.TypeText < snapshot.Texts.size() ? snapshot.Texts[row.TypeText] : std::wstring{};
        }

        std::wstring RowExtraText(_In_ EventListSnapshot const& snapshot, _In_ EventListRow const& row)
        {
            return row.Text < snapshot.Texts.size() ? snapshot.Texts[row.Text] : std::wstring{};
        }

        std::wstring RowDetails(
            _In_ EventListSnapshot const& snapshot,
            _In_ EventListRow const& row,
            _In_ UmpDescriptionLabels const& labels,
            _In_ winrt::hstring const& generated)
        {
            std::wstring text{};

            if (row.WordCount > 0)
            {
                text = std::wstring{ DescribeUmp(row.Words, row.WordCount, labels).ToDisplayString() };
            }

            if (auto const extra = RowExtraText(snapshot, row); !extra.empty())
            {
                text += text.empty() ? extra : L"   " + extra;
            }

            if ((row.Flags & EventListRowGenerated) != 0)
            {
                text += text.empty() ? std::wstring{ generated } : L"   " + std::wstring{ generated };
            }

            return text;
        }

        std::wstring RowTrack(_In_ EventListSnapshot const& snapshot, _In_ EventListRow const& row)
        {
            return row.Track < snapshot.TrackNames.size() ? snapshot.TrackNames[row.Track] : std::wstring{};
        }

        bool ContainsIgnoringCase(_In_ std::wstring const& text, _In_ std::wstring const& find) noexcept
        {
            if (find.empty())
            {
                return true;
            }

            if (text.empty())
            {
                return false;
            }

            return ::FindNLSStringEx(
                LOCALE_NAME_USER_DEFAULT,
                FIND_FROMSTART | LINGUISTIC_IGNORECASE,
                text.c_str(),
                static_cast<int>(text.size()),
                find.c_str(),
                static_cast<int>(find.size()),
                nullptr,
                nullptr,
                nullptr,
                0) >= 0;
        }

        bool IsInsideScrollBar(_In_ wf::IInspectable const& source, _In_ ui::DependencyObject const& stopAt)
        {
            auto current = source.try_as<ui::DependencyObject>();

            while (current != nullptr && current != stopAt)
            {
                if (current.try_as<uip::ScrollBar>() != nullptr)
                {
                    return true;
                }

                current = uim::VisualTreeHelper::GetParent(current);
            }

            return false;
        }
    }

    EventListWindow::~EventListWindow() noexcept
    {
        try
        {
            ++*m_findGenerationShared;
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    bool EventListWindow::Open(EventListOptions options, EventListStrings strings, EventListCallbacks callbacks) noexcept
    {
        try
        {
            auto const content = CreateContent(std::move(options), std::move(strings), std::move(callbacks));
            if (!content)
            {
                return false;
            }
            auto const chrome = ui::Markup::XamlReader::Load(ChromeXaml).as<uic::Grid>();
            chrome.FindName(L"Caption").as<uic::TextBlock>().Text(m_strings.Title);
            uic::Grid::SetRow(content, 1);
            chrome.Children().Append(content);
            m_window = ui::Window{};
            m_window.Content(chrome);
            m_window.Title(m_strings.Title);

            auto const weak = weak_from_this();

            chrome.Loaded([weak](wf::IInspectable const& sender, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr || self->m_closing || self->m_options.Settings == nullptr)
                {
                    return;
                }

                try
                {
                    WindowChromeElements elements{};

                    elements.Window = self->m_window;
                    auto const root = sender.as<uic::Grid>();
                    elements.Root = root;
                    elements.Fill = root.FindName(L"Fill").as<ui::UIElement>();
                    elements.Tint = root.FindName(L"Tint").as<uic::Border>();
                    elements.TitleBar = root.FindName(L"TitleBar").as<ui::UIElement>();
                    elements.LeftInset = root.FindName(L"LeftInset").as<uic::ColumnDefinition>();
                    elements.RightInset = root.FindName(L"RightInset").as<uic::ColumnDefinition>();

                    self->m_chrome.Initialize(elements, *self->m_options.Settings);

                    if (self->m_options.IconResourceId != 0)
                    {
                        self->m_chrome.SetWindowIconFromResource(self->m_options.IconResourceId);
                    }
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            m_window.Closed([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->OnClosed();
                }
            });

            // Owned by the app's window: above it, not on the taskbar on its own, and gone with it.
            if (auto const handle = HandleOf(m_window); handle != nullptr && m_options.Owner != nullptr)
            {
                ::SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(m_options.Owner));
            }

            PlaceWindow();
            m_window.Activate();
            return true;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            Close();
            return false;
        }
    }

    _Use_decl_annotations_
    ui::FrameworkElement EventListWindow::CreateContent(EventListOptions options, EventListStrings strings, EventListCallbacks callbacks) noexcept
    {
        if (m_root || m_closing || weak_from_this().expired())
        {
            LOG_HR(E_UNEXPECTED);
            return nullptr;
        }
        try
        {
            m_options = std::move(options);
            m_strings = std::move(strings);
            m_callbacks = std::move(callbacks);
            if (m_options.Settings != nullptr)
            {
                auto const& prefix = m_options.SettingsPrefix;
                m_follow = m_options.Settings->ReadNamedValue(prefix + L"Follow", 1) != 0;
                m_showBars = m_options.Settings->ReadNamedValue(prefix + L"ShowBars", 1) != 0;
                m_filter.Kinds = m_options.Settings->ReadNamedValue(prefix + L"Kinds", AllEventListKinds) & AllEventListKinds;
                if (m_filter.Kinds == 0)
                {
                    m_filter.Kinds = AllEventListKinds;
                }
            }

            m_root = ui::Markup::XamlReader::Load(LayoutXaml).as<uic::Grid>();
            winrt::check_hresult(Build());
            auto const weak = weak_from_this();
            auto const queue = m_root.DispatcherQueue();

            m_timer = queue.CreateTimer();
            m_timer.Interval(TickInterval);
            m_timer.Tick([weak](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr || self->m_closing || !self->m_root.IsLoaded())
                {
                    return;
                }

                if (self->m_callbacks.Heartbeat)
                {
                    try
                    {
                        self->m_callbacks.Heartbeat();
                    }
                    catch (...)
                    {
                        LOG_CAUGHT_EXCEPTION();
                    }
                }

                self->OnTick();
            });
            m_root.Loaded([weak](auto&&, auto&&)
            {
                if (auto self = weak.lock(); self && !self->m_closing)
                {
                    self->m_timer.Start();
                    self->TryPendingCell();
                }
            });
            m_root.Unloaded([weak](auto&&, auto&&)
            {
                if (auto self = weak.lock(); self && !self->m_closing)
                {
                    self->m_timer.Stop();
                    self->m_manipulationStarted.revoke();
                    self->m_viewChanged.revoke();
                    self->m_scroller = nullptr;
                }
            });

            m_findTimer = queue.CreateTimer();
            m_findTimer.Interval(FindDelay);
            m_findTimer.IsRepeating(false);
            m_findTimer.Tick([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock(); self != nullptr && !self->m_closing && self->m_findBox != nullptr)
                {
                    self->m_findText = std::wstring{ self->m_findBox.Text() };
                    self->ApplyFilters();
                }
            });

            return m_root;
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            OnClosed();
        }

        return nullptr;
    }

    HRESULT EventListWindow::Build() noexcept
    {
        try
        {
            auto const find = [this](wchar_t const* name) { return m_root.FindName(name); };
            auto const weak = weak_from_this();

            find(L"HeaderTime").as<uic::TextBlock>().Text(m_strings.ColumnTime);
            find(L"HeaderTrack").as<uic::TextBlock>().Text(m_strings.ColumnTrack);
            find(L"HeaderGroup").as<uic::TextBlock>().Text(m_strings.ColumnGroup);
            find(L"HeaderChannel").as<uic::TextBlock>().Text(m_strings.ColumnChannel);
            find(L"HeaderType").as<uic::TextBlock>().Text(m_strings.ColumnType);
            find(L"HeaderDetails").as<uic::TextBlock>().Text(m_strings.ColumnDetails);
            find(L"HeaderLength").as<uic::TextBlock>().Text(m_strings.ColumnLength);

            // The header is for the eye; each row's name says the same thing to a screen reader.
            uia::AutomationProperties::SetAccessibilityView(find(L"Header").as<ui::UIElement>(), uia::Peers::AccessibilityView::Raw);

            m_list = find(L"Events").as<uic::ListView>();
            m_noteText = find(L"NoteText").as<uic::TextBlock>();
            m_countText = find(L"CountText").as<uic::TextBlock>();
            m_emptyText = find(L"EmptyText").as<uic::TextBlock>();
            m_messageText = find(L"MessageText").as<uic::TextBlock>();
            m_editStrip = find(L"EditStrip").as<ui::FrameworkElement>();
            m_editFields = find(L"EditFields").as<uic::StackPanel>();
            m_editHint = find(L"EditHint").as<uic::TextBlock>();
            m_applyButton = find(L"ApplyButton").as<uic::Button>();
            m_valueBrushSource = find(L"ValueBrushSource").as<uic::Border>();
            m_quietBrushSource = find(L"QuietBrushSource").as<uic::Border>();
            m_currentBrushSource = find(L"CurrentBrushSource").as<uic::Border>();
            m_errorBrushSource = find(L"ErrorBrushSource").as<uic::Border>();

            m_emptyText.Text(m_strings.Empty);
            uia::AutomationProperties::SetName(m_list, m_strings.ListName);
            MakeLiveStatusRegion(m_messageText);
            MakeLiveStatusRegion(m_countText);

            // Scope
            m_scopeBox = find(L"ScopeBox").as<uic::ComboBox>();
            uia::AutomationProperties::SetName(m_scopeBox, m_strings.ScopeName);

            if (!m_options.Scopes.empty())
            {
                for (auto const& scope : m_options.Scopes)
                {
                    ::midiapp::AppendChoice(m_scopeBox.Items(), scope);
                }

                m_scopeBox.SelectedIndex(std::clamp<int32_t>(m_options.Scope, 0, static_cast<int32_t>(m_options.Scopes.size()) - 1));
                m_scopeBox.Visibility(ui::Visibility::Visible);
                m_scopeBox.SelectionChanged([weak](auto&&, auto&&)
                {
                    auto const self = weak.lock();

                    if (self != nullptr && !self->m_suppressEvents && self->m_callbacks.ScopeChanged)
                    {
                        try
                        {
                            self->m_callbacks.ScopeChanged(self->m_scopeBox.SelectedIndex());
                        }
                        catch (...)
                        {
                            LOG_CAUGHT_EXCEPTION();
                        }
                    }
                });
            }

            // Track and channel
            m_trackBox = find(L"TrackBox").as<uic::ComboBox>();
            uia::AutomationProperties::SetName(m_trackBox, m_strings.TrackFilterName);
            ::midiapp::AppendChoice(m_trackBox.Items(), m_strings.TrackAll, -1);
            m_trackBox.SelectedIndex(0);

            m_channelBox = find(L"ChannelBox").as<uic::ComboBox>();
            uia::AutomationProperties::SetName(m_channelBox, m_strings.ChannelFilterName);
            ::midiapp::AppendChoice(m_channelBox.Items(), m_strings.ChannelAll, -1);

            for (int32_t channel = 1; channel <= 16; ++channel)
            {
                ::midiapp::AppendChoice(m_channelBox.Items(), winrt::to_hstring(channel), channel - 1);
            }

            m_channelBox.SelectedIndex(0);

            auto const filtersChanged = [weak](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self != nullptr && !self->m_suppressEvents)
                {
                    self->ApplyFilters();
                }
            };

            m_trackBox.SelectionChanged(filtersChanged);
            m_channelBox.SelectionChanged(filtersChanged);

            // Types
            auto const kindsButton = find(L"KindsButton").as<uic::DropDownButton>();
            kindsButton.Content(winrt::box_value(m_strings.KindsButton));
            uia::AutomationProperties::SetName(kindsButton, m_strings.KindsButton);

            auto const kindsPanel = find(L"KindsPanel").as<uic::StackPanel>();

            uic::Button everything{};
            everything.Content(winrt::box_value(m_strings.KindsAll));
            everything.Margin(ui::Thickness{ 0, 0, 0, 6 });
            everything.Click([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->m_suppressEvents = true;

                    for (auto const& box : self->m_kindBoxes)
                    {
                        box.IsChecked(true);
                    }

                    self->m_suppressEvents = false;
                    self->ApplyFilters();
                }
            });
            kindsPanel.Children().Append(everything);

            for (size_t i = 0; i < EventListKindCount; ++i)
            {
                uic::CheckBox box{};
                box.Content(winrt::box_value(m_strings.KindNames[i]));
                box.IsChecked((m_filter.Kinds & (1u << i)) != 0);
                box.Checked(filtersChanged);
                box.Unchecked(filtersChanged);
                kindsPanel.Children().Append(box);
                m_kindBoxes.push_back(box);
            }

            // Find
            m_findBox = find(L"FindBox").as<uic::TextBox>();
            m_findBox.PlaceholderText(m_strings.FindPlaceholder);
            uia::AutomationProperties::SetName(m_findBox, m_strings.FindName);
            m_findBox.TextChanged([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock(); self != nullptr && !self->m_closing && self->m_findTimer != nullptr)
                {
                    self->m_findTimer.Stop();
                    self->m_findTimer.Start();
                }
            });

            // Time and follow
            m_timeToggle = find(L"TimeToggle").as<uip::ToggleButton>();
            m_timeToggle.IsChecked(!m_showBars);
            m_timeToggle.Content(winrt::box_value(m_showBars ? m_strings.TimeBars : m_strings.TimeClock));
            SetNameAndTip(m_timeToggle, m_strings.TimeTip);
            m_timeToggle.Click([weak](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr)
                {
                    return;
                }

                try
                {
                    self->m_showBars = !IsChecked(self->m_timeToggle);
                    self->m_timeToggle.Content(winrt::box_value(self->m_showBars ? self->m_strings.TimeBars : self->m_strings.TimeClock));

                    if (self->m_options.Settings != nullptr)
                    {
                        self->m_options.Settings->WriteNamedValue(self->m_options.SettingsPrefix + L"ShowBars", self->m_showBars ? 1u : 0u);
                    }

                    // Every row on screen shows its time again, with the list where it was.
                    self->SetSnapshot(self->m_snapshot);
                }
                catch (...)
                {
                    LOG_CAUGHT_EXCEPTION();
                }
            });

            m_followToggle = find(L"FollowToggle").as<uip::ToggleButton>();
            find(L"FollowText").as<uic::TextBlock>().Text(m_strings.Follow);
            m_followToggle.IsChecked(m_follow);
            SetNameAndTip(m_followToggle, m_strings.FollowTip);
            m_followToggle.Click([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->SetFollow(IsChecked(self->m_followToggle));
                }
            });

            // The list
            m_list.ContainerContentChanging([weak](auto&&, uic::ContainerContentChangingEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnContainerChanging(args);
                    self->ShowRow(args);
                }
            });

            m_list.SelectionChanged([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock(); self != nullptr && !self->m_suppressEvents)
                {
                    self->OnSelectionChanged();
                }
            });

            m_list.DoubleTapped([weak](auto&&, uii::DoubleTappedRoutedEventArgs const& args)
            {
                auto const self = weak.lock();

                if (self == nullptr)
                {
                    return;
                }

                // A double-click on a value that can be typed in edits it there; anywhere else on
                // the row jumps playback to it.
                if (self->EditsInRows())
                {
                    if (self->IsInsideCellEditor(args.OriginalSource()) || self->StartCellEditAt(args.OriginalSource()))
                    {
                        args.Handled(true);
                        return;
                    }
                }

                self->JumpToSelected();
            });

            m_list.PreviewKeyDown([weak](auto&&, uii::KeyRoutedEventArgs const& args)
            {
                if (auto const self = weak.lock())
                {
                    self->OnListKey(args);
                }
            });

            // Scrolling by hand pauses following. Wheel and scroll bar here, touch and touchpad
            // through the scroller once it's there, and keys in OnListKey.
            m_list.AddHandler(
                ui::UIElement::PointerWheelChangedEvent(),
                winrt::box_value(uii::PointerEventHandler([weak](auto&&, auto&&)
                {
                    if (auto const self = weak.lock())
                    {
                        self->PauseFollow();
                    }
                })),
                true);

            m_list.AddHandler(
                ui::UIElement::PointerPressedEvent(),
                winrt::box_value(uii::PointerEventHandler([weak](auto&&, uii::PointerRoutedEventArgs const& args)
                {
                    auto const self = weak.lock();

                    if (self != nullptr && IsInsideScrollBar(args.OriginalSource(), self->m_list))
                    {
                        self->PauseFollow();
                    }
                })),
                true);

            m_list.Loaded([weak](auto&&, auto&&)
            {
                auto const self = weak.lock();

                if (self == nullptr || self->m_closing)
                {
                    return;
                }

                if (auto const scroller = self->ListScroller())
                {
                    self->m_manipulationStarted = scroller.DirectManipulationStarted(winrt::auto_revoke, [weak](auto&&, auto&&)
                    {
                        if (auto const inner = weak.lock())
                        {
                            inner->PauseFollow();
                        }
                    });

                    // A row being typed in that scrolls out of view saves what was typed.
                    self->m_viewChanged = scroller.ViewChanged(winrt::auto_revoke, [weak](auto&&, uic::ScrollViewerViewChangedEventArgs const& args)
                    {
                        if (auto const inner = weak.lock(); inner != nullptr && !args.IsIntermediate())
                        {
                            inner->CheckCellInView();
                        }
                    });
                }
            });

            // Ctrl+F finds, anywhere in the window.
            m_root.KeyDown([weak](auto&&, uii::KeyRoutedEventArgs const& args)
            {
                auto const self = weak.lock();

                if (self == nullptr)
                {
                    return;
                }

                auto const control = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;

                if (control && args.Key() == winrt::Windows::System::VirtualKey::F && self->m_findBox != nullptr)
                {
                    self->m_findBox.Focus(ui::FocusState::Keyboard);
                    self->m_findBox.SelectAll();
                    args.Handled(true);
                }
            });

            // The edit strip, only when the app edits.
            find(L"EditHeading").as<uic::TextBlock>().Text(m_strings.EditHeading);
            m_applyButton.Content(winrt::box_value(m_strings.Apply));
            uic::ToolTipService::SetToolTip(m_applyButton, winrt::box_value(m_strings.ApplyTip));
            m_applyButton.Click([weak](auto&&, auto&&)
            {
                if (auto const self = weak.lock())
                {
                    self->ApplyEditStrip();
                }
            });

            m_editStrip.Visibility(m_callbacks.EditFields && m_callbacks.ApplyEdit ? ui::Visibility::Visible : ui::Visibility::Collapsed);
            ShowEditStrip();
            UpdateCount();
            if (m_callbacks.AttachActionHelp)
            {
                try
                {
                    m_callbacks.AttachActionHelp(m_list, [weak](wf::IInspectable const& source)
                    {
                        if (auto self = weak.lock()) { return self->InputActions(source); }
                        return EventListInputActions{};
                    });
                }
                catch (...) { LOG_CAUGHT_EXCEPTION(); }
            }
            return S_OK;
        }
        CATCH_RETURN();
    }

    void EventListWindow::PlaceWindow() noexcept
    {
        try
        {
            auto const handle = HandleOf(m_window);

            if (handle == nullptr)
            {
                return;
            }

            if (m_options.Settings != nullptr)
            {
                auto const saved = m_options.Settings->ReadNamedPlacement(m_options.SettingsPrefix);

                if (saved.Valid)
                {
                    WindowChrome::RestorePlacement(m_window, saved, DefaultWidth, DefaultHeight);
                    return;
                }
            }

            // The first time: over the lower right of the app's window, on its display. Sized with
            // the app's scale, because this window opens on the main display and then moves.
            auto const owner = m_options.Owner;
            auto const dpi = ::GetDpiForWindow(owner != nullptr ? owner : handle);
            auto const scale = dpi == 0 ? 1.0 : dpi / 96.0;

            auto const width = static_cast<int32_t>(DefaultWidth * scale);
            auto const height = static_cast<int32_t>(DefaultHeight * scale);

            RECT ownerRect{};

            if (owner == nullptr || !::GetWindowRect(owner, &ownerRect))
            {
                m_window.AppWindow().Resize({ width, height });
                return;
            }

            auto x = static_cast<int32_t>(ownerRect.right - width - static_cast<int32_t>(32 * scale));
            auto y = static_cast<int32_t>(ownerRect.bottom - height - static_cast<int32_t>(48 * scale));

            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);

            if (::GetMonitorInfoW(::MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor))
            {
                auto const& work = monitor.rcWork;

                x = std::clamp(x, static_cast<int32_t>(work.left), (std::max)(static_cast<int32_t>(work.left), static_cast<int32_t>(work.right) - width));
                y = std::clamp(y, static_cast<int32_t>(work.top), (std::max)(static_cast<int32_t>(work.top), static_cast<int32_t>(work.bottom) - height));
            }

            WindowChrome::MoveAndResizeOnMonitor(m_window.AppWindow(), { x, y, width, height });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::OnClosed() noexcept
    {
        if (m_closing)
        {
            return;
        }

        try
        {
            if (m_options.Settings != nullptr && m_window != nullptr)
            {
                m_options.Settings->WriteNamedPlacement(m_options.SettingsPrefix, WindowChrome::CapturePlacement(m_window));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        m_closing = true;
        ++*m_findGenerationShared;

        try
        {
            if (m_timer != nullptr)
            {
                m_timer.Stop();
            }

            if (m_findTimer != nullptr)
            {
                m_findTimer.Stop();
            }

            m_manipulationStarted.revoke();
            m_viewChanged.revoke();
            if (m_window)
            {
                m_chrome.Shutdown();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        auto closed = std::move(m_callbacks.Closed);
        m_callbacks = {};
        m_options.Settings = nullptr;
        if (closed)
        {
            try
            {
                closed();
            }
            catch (...)
            {
                LOG_CAUGHT_EXCEPTION();
            }
        }
    }

    bool EventListWindow::HasStripDraft() const
    {
        return std::any_of(m_editBoxes.begin(), m_editBoxes.end(), [](auto const& field)
        {
            return field.second.Text() != field.first.Value;
        });
    }

    bool EventListWindow::IsEditing() const noexcept
    {
        try
        {
            return m_cell.has_value() || m_pendingCell.has_value() || m_queuedCellCommits > 0 || HasStripDraft();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return true;
        }
    }

    bool EventListWindow::TryFinishEdits() noexcept
    {
        try
        {
            if (m_committingCell || m_queuedCellCommits != 0)
            {
                return false;
            }
            if (m_cell)
            {
                if (HasStripDraft())
                {
                    // Applying a cell rebuilds the strip. Don't replace another unsubmitted edit.
                    return false;
                }
                auto const& cell = *m_cell;
                CellCommit commit{ cell.Id, m_snapshot, cell.RowIndex, cell.Row, cell.Field, std::wstring{ cell.Box.Text() } };
                if (!RunCellCommit(std::move(commit), true))
                {
                    return false;
                }
            }
            // A navigation request has no typed value. It may resume after a non-destructive move.
            return !HasStripDraft() || ApplyEditStrip();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    void EventListWindow::Activate() noexcept
    {
        try
        {
            if (m_window == nullptr || m_closing)
            {
                return;
            }
            if (auto const presenter = m_window.AppWindow().Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
                presenter != nullptr && presenter.State() == winrt::Microsoft::UI::Windowing::OverlappedPresenterState::Minimized)
            {
                presenter.Restore();
            }

            m_window.Activate();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::Close() noexcept
    {
        try
        {
            if (m_window != nullptr && !m_closing)
            {
                // The placement is saved first, while the window is certainly still there.
                if (m_options.Settings != nullptr)
                {
                    m_options.Settings->WriteNamedPlacement(m_options.SettingsPrefix, WindowChrome::CapturePlacement(m_window));
                }

                m_window.Close();
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        // In case closing raised nothing.
        OnClosed();
    }

    _Use_decl_annotations_
    void EventListWindow::SetSnapshot(std::shared_ptr<EventListSnapshot const> snapshot) noexcept
    {
        try
        {
            if (m_closing || snapshot == nullptr)
            {
                return;
            }

            auto const scroller = ListScroller();
            auto const offset = scroller != nullptr ? scroller.VerticalOffset() : 0.0;

            m_snapshot = std::move(snapshot);

            auto note = m_snapshot->Note;

            if (m_snapshot->Truncated)
            {
                auto const truncated = Format(m_strings.TruncatedFormat, FormatCount(m_snapshot->Rows.size()));
                note = note.empty() ? truncated : note + L" " + truncated;
            }

            m_noteText.Text(note);
            m_noteText.Visibility(note.empty() ? ui::Visibility::Collapsed : ui::Visibility::Visible);

            FillTrackFilter();
            ApplyFilters();

            // Back to about where it was, once the list has its new rows. A value typed in a row
            // places the list itself, once it knows where that row went.
            if (scroller != nullptr && offset > 0 && !m_committingCell)
            {
                auto const weak = weak_from_this();

                m_root.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak, offset]()
                {
                    auto const self = weak.lock();

                    if (self != nullptr && !self->m_closing)
                    {
                        if (auto const inner = self->ListScroller())
                        {
                            inner.ChangeView(nullptr, wf::IReference<double>{ offset }, nullptr, true);
                        }
                    }
                });
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::FillTrackFilter() noexcept
    {
        try
        {
            auto const& names = m_snapshot->TrackNames;
            auto const items = m_trackBox.Items();

            // The same tracks: leave the choice alone.
            auto same = items.Size() == names.size() + 1;

            for (uint32_t i = 0; same && i < names.size(); ++i)
            {
                same = ::midiapp::ChoiceDisplayName(items.GetAt(i + 1)) == names[i];
            }

            if (same)
            {
                return;
            }

            m_suppressEvents = true;

            auto const previous = m_filter.Track;
            items.Clear();
            ::midiapp::AppendChoice(items, m_strings.TrackAll, -1);

            // Two tracks can share a name, so each is a choice object that carries its track number.
            for (size_t track = 0; track < names.size(); ++track)
            {
                ::midiapp::AppendChoice(items, names[track], static_cast<int32_t>(track));
            }

            m_trackBox.SelectedIndex(previous >= 0 && previous < static_cast<int32_t>(names.size()) ? previous + 1 : 0);
            m_suppressEvents = false;
        }
        catch (...)
        {
            m_suppressEvents = false;
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::ApplyFilters() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            EventListFilter filter{};
            filter.Track = m_trackBox.SelectedIndex() > 0 ? m_trackBox.SelectedIndex() - 1 : -1;
            filter.Channel = m_channelBox.SelectedIndex() > 0 ? m_channelBox.SelectedIndex() - 1 : -1;
            filter.Kinds = 0;

            for (size_t i = 0; i < EventListKindCount && i < m_kindBoxes.size(); ++i)
            {
                if (IsChecked(m_kindBoxes[i]))
                {
                    filter.Kinds |= 1u << i;
                }
            }

            if (filter.Kinds != m_filter.Kinds && m_options.Settings != nullptr)
            {
                m_options.Settings->WriteNamedValue(m_options.SettingsPrefix + L"Kinds", filter.Kinds);
            }

            m_filter = filter;

            auto const generation = ++*m_findGenerationShared;

            if (m_snapshot == nullptr)
            {
                ShowFiltered({});
                return;
            }

            auto filtered = FilterEventRows(m_snapshot->Rows, m_filter);

            if (m_findText.empty())
            {
                ShowFiltered(std::move(filtered));
                return;
            }

            m_countText.Text(m_strings.Searching);
            FindAsync(generation, m_findText, std::move(filtered));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget EventListWindow::FindAsync(uint64_t generation, std::wstring text, std::vector<uint32_t> candidates)
    {
        // Nothing here touches the window off its own thread: the snapshot and the words are
        // held by value, and the result goes back through the window's queue.
        auto const weak = weak_from_this();
        auto const snapshot = m_snapshot;
        auto const labels = m_strings.Labels;
        auto const generated = m_strings.Generated;
        auto const counter = m_findGenerationShared;
        auto const queue = m_root.DispatcherQueue();

        try
        {
            co_await winrt::resume_background();

            std::vector<uint32_t> found{};

            for (size_t i = 0; i < candidates.size(); ++i)
            {
                // Typing more, or a new snapshot, makes this search old.
                if ((i & 0x3FF) == 0 && counter->load() != generation)
                {
                    co_return;
                }

                auto const& row = snapshot->Rows[candidates[i]];

                if (ContainsIgnoringCase(RowType(*snapshot, row), text) ||
                    ContainsIgnoringCase(RowDetails(*snapshot, row, labels, generated), text) ||
                    ContainsIgnoringCase(RowTrack(*snapshot, row), text))
                {
                    found.push_back(candidates[i]);
                }
            }

            queue.TryEnqueue([weak, generation, counter, found = std::move(found)]() mutable
            {
                auto const self = weak.lock();

                if (self != nullptr && counter->load() == generation && !self->m_closing)
                {
                    self->ShowFiltered(std::move(found));
                }
            });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::ShowFiltered(std::vector<uint32_t> filtered) noexcept
    {
        try
        {
            // The rows are about to be new. Whatever was being typed in one goes with them;
            // anything to save was taken when the row lost focus.
            CloseCellEditor();
            m_pendingCell.reset();

            m_suppressEvents = true;

            m_filtered = std::make_shared<std::vector<uint32_t> const>(std::move(filtered));
            m_filteredFor = m_snapshot.get();
            m_currentFiltered = SIZE_MAX;
            m_list.ItemsSource(winrt::make<RowIndexList>(m_filtered));

            m_suppressEvents = false;

            m_emptyText.Visibility(m_filtered->empty() && m_snapshot != nullptr ? ui::Visibility::Visible : ui::Visibility::Collapsed);

            UpdateCount();

            // A row the app picked while Find was still searching.
            if (auto const pending = std::exchange(m_pendingSelect, std::nullopt); pending.has_value())
            {
                SelectRow(pending.value());
            }

            OnSelectionChanged();

            // Mark where playback is in the new list, without moving it: a new snapshot puts the
            // list back where it was itself.
            m_lastTick.reset();
            m_scrollToCurrent = false;
            m_holdScroll = true;
            OnTick();
            m_holdScroll = false;
        }
        catch (...)
        {
            m_suppressEvents = false;
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::UpdateCount() noexcept
    {
        try
        {
            if (m_snapshot == nullptr || m_filtered == nullptr)
            {
                m_countText.Text(L"");
                return;
            }

            auto const total = m_snapshot->Rows.size();
            auto const shown = m_filtered->size();

            m_countText.Text(shown == total
                ? Format(m_strings.CountFormat, FormatCount(total))
                : Format(m_strings.CountFilteredFormat, FormatCount(shown), FormatCount(total)));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    EventListRow const* EventListWindow::RowAt(size_t filteredIndex) const noexcept
    {
        if (m_snapshot == nullptr || m_filtered == nullptr || filteredIndex >= m_filtered->size() || m_filteredFor != m_snapshot.get())
        {
            return nullptr;
        }

        auto const index = (*m_filtered)[filteredIndex];
        return index < m_snapshot->Rows.size() ? &m_snapshot->Rows[index] : nullptr;
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::TimeText(EventListRow const& row) const
    {
        if (!m_showBars)
        {
            return FormatEventClock(row.Microseconds);
        }

        if (m_snapshot != nullptr && m_snapshot->BarsText)
        {
            return m_snapshot->BarsText(row.Tick);
        }

        return std::to_wstring(row.Tick);
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::TypeText(EventListRow const& row) const
    {
        return m_snapshot != nullptr ? RowType(*m_snapshot, row) : std::wstring{};
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::DetailsText(EventListRow const& row) const
    {
        return m_snapshot != nullptr ? RowDetails(*m_snapshot, row, m_strings.Labels, m_strings.Generated) : std::wstring{};
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::LengthText(EventListRow const& row) const
    {
        if (row.Length < 0)
        {
            return {};
        }

        if (m_snapshot != nullptr && m_snapshot->LengthText)
        {
            return m_snapshot->LengthText(row.Length);
        }

        return std::to_wstring(row.Length);
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::TrackText(EventListRow const& row) const
    {
        return m_snapshot != nullptr ? RowTrack(*m_snapshot, row) : std::wstring{};
    }

    _Use_decl_annotations_
    std::wstring EventListWindow::RowName(EventListRow const& row) const
    {
        std::wstring name{ TimeText(row) };

        auto const add = [&name](std::wstring const& part)
        {
            if (!part.empty())
            {
                name += L", ";
                name += part;
            }
        };

        add(TrackText(row));

        if (row.Group != EventListNoGroup)
        {
            add(Format(m_strings.GroupNameFormat, row.Group + 1));
        }

        if (row.Channel != EventListNoChannel)
        {
            add(Format(m_strings.ChannelNameFormat, row.Channel + 1));
        }

        add(TypeText(row));
        add(DetailsText(row));

        if (auto const length = LengthText(row); !length.empty())
        {
            add(Format(m_strings.LengthNameFormat, length));
        }

        return name;
    }

    _Use_decl_annotations_
    void EventListWindow::ShowRow(uic::ContainerContentChangingEventArgs const& args) noexcept
    {
        try
        {
            if (args.InRecycleQueue())
            {
                return;
            }

            args.Handled(true);

            auto const container = args.ItemContainer();
            auto const root = container.ContentTemplateRoot().try_as<uic::Grid>();
            auto const index = winrt::unbox_value_or<uint32_t>(args.Item(), UINT32_MAX);

            if (root == nullptr || m_snapshot == nullptr || index >= m_snapshot->Rows.size() || root.Children().Size() < CellCount)
            {
                return;
            }

            auto const& row = m_snapshot->Rows[index];
            auto const children = root.Children();

            auto const text = [&children](uint32_t cell, std::wstring const& value)
            {
                children.GetAt(cell).as<uic::TextBlock>().Text(value);
            };

            text(CellTime, TimeText(row));
            text(CellTrack, TrackText(row));
            text(CellGroup, row.Group == EventListNoGroup ? std::wstring{} : std::to_wstring(row.Group + 1));
            text(CellChannel, row.Channel == EventListNoChannel ? std::wstring{} : std::to_wstring(row.Channel + 1));
            text(CellType, TypeText(row));
            text(CellLength, LengthText(row));

            // Details, with the values in the accent color and the rest quieter.
            auto const details = children.GetAt(CellDetails).as<uic::TextBlock>();
            details.Inlines().Clear();

            auto const valueBrush = m_valueBrushSource != nullptr ? m_valueBrushSource.Background() : nullptr;
            auto const quietBrush = m_quietBrushSource != nullptr ? m_quietBrushSource.Background() : nullptr;
            auto first = true;

            auto const run = [&](std::wstring const& value, uim::Brush const& brush)
            {
                ui::Documents::Run part{};
                part.Text(value);

                if (brush != nullptr)
                {
                    part.Foreground(brush);
                }

                details.Inlines().Append(part);
            };

            if (row.WordCount > 0)
            {
                auto const description = DescribeUmp(row.Words, row.WordCount, m_strings.Labels);

                for (uint32_t i = 0; i < description.Count && i < description.Labels.size(); ++i)
                {
                    run((first ? std::wstring{} : std::wstring{ L"   " }) + std::wstring{ description.Labels[i] } + L" ", nullptr);
                    run(std::wstring{ description.Values[i] }, valueBrush);
                    first = false;
                }
            }

            if (auto const extra = RowExtraText(*m_snapshot, row); !extra.empty())
            {
                run((first ? std::wstring{} : std::wstring{ L"   " }) + extra, nullptr);
                first = false;
            }

            if ((row.Flags & EventListRowGenerated) != 0)
            {
                run((first ? std::wstring{} : std::wstring{ L"   " }) + std::wstring{ m_strings.Generated }, quietBrush);
            }

            MarkCurrent(container.try_as<uic::ListViewItem>(), static_cast<size_t>(args.ItemIndex()) == m_currentFiltered);

            uia::AutomationProperties::SetName(container, RowName(row));

            // Rows are all one height, which is what lets following work out where a row is.
            if (auto const height = container.ActualHeight(); height > 0)
            {
                auto const margin = container.Margin();
                m_rowHeight = height + margin.Top + margin.Bottom;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::MarkCurrent(uic::ListViewItem const& container, bool current) noexcept
    {
        try
        {
            if (container == nullptr)
            {
                return;
            }

            auto const root = container.ContentTemplateRoot().try_as<uic::Grid>();

            if (root == nullptr || root.Children().Size() < CellCount)
            {
                return;
            }

            root.Children().GetAt(CellMarker).Visibility(current ? ui::Visibility::Visible : ui::Visibility::Collapsed);

            uim::Brush background{ nullptr };

            if (current && m_currentBrushSource != nullptr)
            {
                background = m_currentBrushSource.Background();
            }

            root.Background(background != nullptr ? background : uim::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::SetCurrentRow(size_t filteredIndex) noexcept
    {
        try
        {
            if (filteredIndex == m_currentFiltered)
            {
                return;
            }

            auto const previous = m_currentFiltered;
            m_currentFiltered = filteredIndex;

            auto const size = m_filtered != nullptr ? m_filtered->size() : 0;

            if (previous < size)
            {
                MarkCurrent(m_list.ContainerFromIndex(static_cast<int32_t>(previous)).try_as<uic::ListViewItem>(), false);
            }

            if (filteredIndex < size)
            {
                MarkCurrent(m_list.ContainerFromIndex(static_cast<int32_t>(filteredIndex)).try_as<uic::ListViewItem>(), true);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::ScrollToFiltered(size_t filteredIndex) noexcept
    {
        try
        {
            if (m_filtered == nullptr || filteredIndex >= m_filtered->size())
            {
                return;
            }

            // The playing row a third of the way down, so what's next is in view.
            if (auto const scroller = ListScroller(); scroller != nullptr && m_rowHeight > 0)
            {
                auto const target = static_cast<double>(filteredIndex) * m_rowHeight - scroller.ViewportHeight() / 3.0;
                scroller.ChangeView(nullptr, wf::IReference<double>{ (std::max)(0.0, target) }, nullptr, true);
                return;
            }

            m_list.ScrollIntoView(winrt::box_value((*m_filtered)[filteredIndex]));
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::OnTick() noexcept
    {
        try
        {
            if (m_closing)
            {
                return;
            }

            if (!m_follow || !m_callbacks.CurrentTick || m_snapshot == nullptr || m_filtered == nullptr)
            {
                SetCurrentRow(SIZE_MAX);
                return;
            }

            auto const tick = m_callbacks.CurrentTick();

            if (!tick.has_value())
            {
                SetCurrentRow(SIZE_MAX);
                m_lastTick.reset();
                return;
            }

            // A jump in playback is a seek, which picks following back up.
            auto const jumpTicks = static_cast<int64_t>(m_snapshot->TicksPerQuarterNote) * JumpQuarterNotes;
            auto const jumped = m_lastTick.has_value() && (tick.value() < m_lastTick.value() || tick.value() - m_lastTick.value() > jumpTicks);
            m_lastTick = tick;

            if (jumped && m_followPaused)
            {
                m_followPaused = false;
                m_followToggle.IsChecked(true);
                m_scrollToCurrent = true;
            }

            auto const index = FilteredRowAtTick(m_snapshot->Rows, *m_filtered, tick.value());

            if (index == m_currentFiltered && !m_scrollToCurrent)
            {
                return;
            }

            m_scrollToCurrent = false;
            SetCurrentRow(index);

            // Not while a value is being typed in a row: that row would scroll away.
            if (!m_followPaused && !m_holdScroll && index != SIZE_MAX && !IsEditing())
            {
                ScrollToFiltered(index);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::PauseFollow() noexcept
    {
        try
        {
            if (m_follow && !m_followPaused)
            {
                m_followPaused = true;
                m_followToggle.IsChecked(false);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::SetFollow(bool on) noexcept
    {
        try
        {
            m_follow = on;
            m_followPaused = false;

            if (m_options.Settings != nullptr)
            {
                m_options.Settings->WriteNamedValue(m_options.SettingsPrefix + L"Follow", on ? 1u : 0u);
            }

            // Straight to where playback is.
            m_lastTick.reset();
            m_scrollToCurrent = on;
            OnTick();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::OnListKey(uii::KeyRoutedEventArgs const& args) noexcept
    {
        try
        {
            using winrt::Windows::System::VirtualKey;

            // Keys typed in a row's value are the value's.
            if (m_cell.has_value() && IsInsideCellEditor(args.OriginalSource()))
            {
                OnCellKey(args);
                return;
            }

            auto const control = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;

            switch (args.Key())
            {
            case VirtualKey::Enter:
                // With values typed in the rows, Enter edits the row and Ctrl+Enter jumps.
                if (!control && EditsInRows() && StartCellEditFromKey())
                {
                    args.Handled(true);
                    break;
                }

                JumpToSelected();
                args.Handled(true);
                break;

            case VirtualKey::Delete:
                DeleteSelected();
                args.Handled(true);
                break;

            case VirtualKey::F2:
                if (EditsInRows() && StartCellEditFromKey())
                {
                    args.Handled(true);
                }
                else if (!m_editBoxes.empty())
                {
                    m_editBoxes.front().second.Focus(ui::FocusState::Keyboard);
                    m_editBoxes.front().second.SelectAll();
                    args.Handled(true);
                }
                break;

            case VirtualKey::Up:
            case VirtualKey::Down:
            case VirtualKey::PageUp:
            case VirtualKey::PageDown:
            case VirtualKey::Home:
            case VirtualKey::End:
                PauseFollow();
                break;

            default:
                break;
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    std::vector<EventListRow> EventListWindow::SelectedRows() const
    {
        std::vector<EventListRow> rows{};

        if (m_list == nullptr)
        {
            return rows;
        }

        for (auto const& range : m_list.SelectedRanges())
        {
            for (auto i = range.FirstIndex(); i <= range.LastIndex(); ++i)
            {
                if (auto const row = RowAt(static_cast<size_t>(i)))
                {
                    rows.push_back(*row);
                }
            }
        }

        return rows;
    }

    size_t EventListWindow::SelectedCount() const
    {
        size_t count{ 0 };

        if (m_list != nullptr)
        {
            for (auto const& range : m_list.SelectedRanges())
            {
                count += range.Length();
            }
        }

        return count;
    }

    void EventListWindow::OnSelectionChanged() noexcept
    {
        try
        {
            ShowEditStrip();

            auto const selected = m_list.SelectedIndex();

            if (selected >= 0 && m_callbacks.Selected)
            {
                if (auto const row = RowAt(static_cast<size_t>(selected)))
                {
                    m_callbacks.Selected(*row);
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::JumpToSelected() noexcept
    {
        try
        {
            auto const selected = m_list.SelectedIndex();
            auto const row = selected >= 0 ? RowAt(static_cast<size_t>(selected)) : nullptr;

            if (row == nullptr || !m_callbacks.Jump)
            {
                return;
            }

            auto const copy = *row;
            m_callbacks.Jump(copy);

            // Jumping is a seek, so following picks up again.
            if (m_follow && m_followPaused)
            {
                m_followPaused = false;
                m_followToggle.IsChecked(true);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::DeleteSelected() noexcept
    {
        try
        {
            if (!m_callbacks.DeleteRows)
            {
                return;
            }

            auto const rows = SelectedRows();

            if (rows.empty())
            {
                return;
            }

            auto const message = m_callbacks.DeleteRows(rows);
            ShowMessage(winrt::hstring{ message });
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    void EventListWindow::ShowEditStrip() noexcept
    {
        try
        {
            if (!m_callbacks.EditFields || !m_callbacks.ApplyEdit || m_editFields == nullptr)
            {
                return;
            }

            m_editFields.Children().Clear();
            m_editBoxes.clear();
            m_editRow.reset();

            auto const selected = m_list != nullptr ? m_list.SelectedIndex() : -1;
            auto const row = selected >= 0 ? RowAt(static_cast<size_t>(selected)) : nullptr;
            auto const many = SelectedCount() > 1;

            EventListEditFields fields{};

            if (row != nullptr && !many)
            {
                fields = m_callbacks.EditFields(*row);
            }

            if (row == nullptr || many || fields.Fields.empty())
            {
                m_editHint.Text(row == nullptr ? m_strings.EditPickOne : many ? m_strings.EditPickedMany : fields.ReadOnlyReason);
                m_editHint.Visibility(ui::Visibility::Visible);
                m_applyButton.IsEnabled(false);
                return;
            }

            m_editRow = *row;
            m_editHint.Visibility(ui::Visibility::Collapsed);
            m_applyButton.IsEnabled(true);

            auto const weak = weak_from_this();

            for (auto const& field : fields.Fields)
            {
                uic::TextBox box{};
                box.Header(winrt::box_value(field.Label));
                box.Text(field.Value);
                box.MinWidth(84);
                box.FontFamily(uim::FontFamily{ L"Consolas" });
                uia::AutomationProperties::SetName(box, field.Label);

                box.KeyDown([weak](auto&&, uii::KeyRoutedEventArgs const& args)
                {
                    auto const self = weak.lock();

                    if (self == nullptr)
                    {
                        return;
                    }

                    if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
                    {
                        self->ApplyEditStrip();
                        args.Handled(true);
                    }
                    else if (args.Key() == winrt::Windows::System::VirtualKey::Escape)
                    {
                        // Puts the boxes back and goes back to the list.
                        self->ShowEditStrip();
                        self->m_list.Focus(ui::FocusState::Keyboard);
                        args.Handled(true);
                    }
                });

                m_editFields.Children().Append(box);
                m_editBoxes.emplace_back(field, box);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    bool EventListWindow::ApplyEditStrip() noexcept
    {
        try
        {
            if (!m_editRow.has_value() || !m_callbacks.ApplyEdit)
            {
                return false;
            }

            std::vector<EventListFieldValue> values{};

            for (auto const& [field, box] : m_editBoxes)
            {
                if (box.Text() != field.Value)
                {
                    values.push_back(EventListFieldValue{ field.Id, std::wstring{ box.Text() } });
                }
            }

            if (values.empty())
            {
                return true;
            }

            auto const row = m_editRow.value();
            auto const problem = m_callbacks.ApplyEdit(row, values);

            ShowMessage(winrt::hstring{ problem });
            return problem.empty();
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
            return false;
        }
    }

    _Use_decl_annotations_
    void EventListWindow::SelectRow(size_t rowIndex) noexcept
    {
        try
        {
            if (m_filtered == nullptr || rowIndex > UINT32_MAX)
            {
                return;
            }

            // Find is still working out the rows of a new snapshot: pick it once they're shown.
            if (m_filteredFor != m_snapshot.get())
            {
                m_pendingSelect = static_cast<uint32_t>(rowIndex);
                return;
            }

            auto const found = std::lower_bound(m_filtered->begin(), m_filtered->end(), static_cast<uint32_t>(rowIndex));

            if (found == m_filtered->end() || *found != rowIndex)
            {
                return;
            }

            auto const position = static_cast<int32_t>(std::distance(m_filtered->begin(), found));

            m_list.SelectedIndex(position);

            // While a typed value is saved, the window places the list itself afterward.
            if (!m_committingCell)
            {
                m_list.ScrollIntoView(winrt::box_value(static_cast<uint32_t>(rowIndex)));
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    _Use_decl_annotations_
    void EventListWindow::ShowMessage(winrt::hstring const& text) noexcept
    {
        try
        {
            if (m_messageText != nullptr)
            {
                m_messageText.Text(text);
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }
    }

    uic::ScrollViewer EventListWindow::ListScroller() noexcept
    {
        try
        {
            if (m_scroller != nullptr || m_list == nullptr)
            {
                return m_scroller;
            }

            // The list's own, inside its template.
            std::vector<ui::DependencyObject> pending{ m_list };

            while (!pending.empty())
            {
                auto const current = pending.back();
                pending.pop_back();

                if (auto const scroller = current.try_as<uic::ScrollViewer>())
                {
                    m_scroller = scroller;
                    break;
                }

                auto const count = uim::VisualTreeHelper::GetChildrenCount(current);

                for (int32_t i = 0; i < count; i++)
                {
                    pending.push_back(uim::VisualTreeHelper::GetChild(current, i));
                }
            }
        }
        catch (...)
        {
            LOG_CAUGHT_EXCEPTION();
        }

        return m_scroller;
    }

    _Use_decl_annotations_
    EventListStrings MakeEventListStrings(std::function<winrt::hstring(std::wstring_view)> const& getString)
    {
        EventListStrings strings{};

        auto const get = [&getString](wchar_t const* key)
        {
            return getString(key);
        };

        strings.Title = get(L"EventListTitle");
        strings.ListName = get(L"EventListListName");
        strings.ColumnTime = get(L"EventListColumnTime");
        strings.ColumnTrack = get(L"EventListColumnTrack");
        strings.ColumnGroup = get(L"EventListColumnGroup");
        strings.ColumnChannel = get(L"EventListColumnChannel");
        strings.ColumnType = get(L"EventListColumnType");
        strings.ColumnDetails = get(L"EventListColumnDetails");
        strings.ColumnLength = get(L"EventListColumnLength");
        strings.ScopeName = get(L"EventListScopeName");
        strings.TrackFilterName = get(L"EventListTrackFilterName");
        strings.TrackAll = get(L"EventListTrackAll");
        strings.ChannelFilterName = get(L"EventListChannelFilterName");
        strings.ChannelAll = get(L"EventListChannelAll");
        strings.KindsButton = get(L"EventListKindsButton");
        strings.KindsAll = get(L"EventListKindsAll");

        // In EventListKind order.
        strings.KindNames = {
            get(L"EventListKindNotes"),
            get(L"EventListKindControllers"),
            get(L"EventListKindPrograms"),
            get(L"EventListKindPitchBend"),
            get(L"EventListKindPressure"),
            get(L"EventListKindSystemExclusive"),
            get(L"EventListKindMeta"),
            get(L"EventListKindOther"),
        };

        strings.FindPlaceholder = get(L"EventListFindPlaceholder");
        strings.FindName = get(L"EventListFindName");
        strings.TimeBars = get(L"EventListTimeBars");
        strings.TimeClock = get(L"EventListTimeClock");
        strings.TimeTip = get(L"EventListTimeTip");
        strings.Follow = get(L"EventListFollow");
        strings.FollowTip = get(L"EventListFollowTip");
        strings.CountFormat = get(L"EventListCountFormat");
        strings.CountFilteredFormat = get(L"EventListCountFilteredFormat");
        strings.TruncatedFormat = get(L"EventListTruncatedFormat");
        strings.Searching = get(L"EventListSearching");
        strings.Empty = get(L"EventListEmpty");
        strings.ChannelNameFormat = get(L"EventListChannelNameFormat");
        strings.GroupNameFormat = get(L"EventListGroupNameFormat");
        strings.LengthNameFormat = get(L"EventListLengthNameFormat");
        strings.Generated = get(L"EventListGenerated");
        strings.EditHeading = get(L"EventListEditHeading");
        strings.Apply = get(L"EventListApply");
        strings.ApplyTip = get(L"EventListApplyTip");
        strings.EditPickOne = get(L"EventListEditPickOne");
        strings.EditPickedMany = get(L"EventListEditPickedMany");
        strings.CellNameFormat = get(L"EventListCellNameFormat");
        strings.EditStale = get(L"EventListEditStale");

        auto& labels = strings.Labels;
        labels.Note = get(L"DecodeLabelNote");
        labels.Velocity = get(L"DecodeLabelVelocity");
        labels.Pressure = get(L"DecodeLabelPressure");
        labels.Controller = get(L"DecodeLabelController");
        labels.Value = get(L"DecodeLabelValue");
        labels.Program = get(L"DecodeLabelProgram");
        labels.Bank = get(L"DecodeLabelBank");
        labels.Bend = get(L"DecodeLabelBend");
        labels.Index = get(L"DecodeLabelIndex");
        labels.Bytes = get(L"DecodeLabelBytes");
        labels.Status = get(L"DecodeLabelStatus");
        labels.Song = get(L"DecodeLabelSong");
        labels.Position = get(L"DecodeLabelPosition");
        labels.Frame = get(L"DecodeLabelFrame");
        labels.Attribute = get(L"DecodeLabelAttribute");
        labels.Text = get(L"DecodeLabelText");
        labels.Name = get(L"DecodeLabelName");
        labels.Ticks = get(L"DecodeLabelTicks");
        labels.Tempo = get(L"DecodeLabelTempo");
        labels.StreamId = get(L"DecodeLabelStreamId");
        labels.FunctionBlock = get(L"DecodeLabelFunctionBlock");
        labels.Form = get(L"DecodeLabelForm");
        labels.TimeSignature = get(L"DecodeLabelTimeSignature");
        labels.KeySignature = get(L"DecodeLabelKeySignature");
        labels.PerNote = get(L"DecodeLabelPerNote");
        labels.Options = get(L"DecodeLabelOptions");
        labels.NoteOffValue = get(L"DecodeLabelNoteOffValue");
        labels.TimeSignatureNonStandardFormat = get(L"DecodeTimeSignatureNonStandardFormat");

        return strings;
    }
}
