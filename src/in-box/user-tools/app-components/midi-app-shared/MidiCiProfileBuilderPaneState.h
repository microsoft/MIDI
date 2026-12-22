// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The Profile Builder pane's own state, shared by its source files and by nothing else.

#include "MidiCiProfileBuilderPane.h"

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>

namespace midiapp::ci::builder
{
    enum class LearnMode : uint8_t
    {
        Off,

        // The header's MIDI Learn: each control heard gets a row, or selects the one it has.
        NewRows,

        // Learn on the selected row: what's heard becomes that row's instrument number.
        OneRow,
    };

    enum class PaneTab : uint8_t
    {
        Controls,
        Check,
        Preview,
    };

    struct BuilderState : std::enable_shared_from_this<BuilderState>
    {
        BuilderHost Host{};
        TextSource Text{};

        Draft Work{};
        CheckResult Checked{};

        // The file the draft came from, kept so saving doesn't lose its other parts.
        CiDocument Existing{};
        std::wstring FilePath{};
        bool Dirty{ false };

        std::vector<BuilderEndpoint> Endpoints{};
        std::wstring InstrumentKey{};

        Direction Way{ Direction::FromInstrument };
        uint32_t SelectedRowId{ 0 };
        std::wstring Filter{};

        LearnMatcher Matcher{};
        LearnMode Learning{ LearnMode::Off };
        uint32_t LearnRowId{ 0 };

        // The row Try a value sent a message for, waiting for Yes or No.
        uint32_t TriedRowId{ 0 };

        PaneTab Tab{ PaneTab::Controls };

        // true while the code itself sets a control, so its handler does nothing
        bool Updating{ false };

        // ---- header
        winrt::Microsoft::UI::Xaml::Controls::ScrollViewer Root{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox InstrumentBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox GroupBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox ChannelBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::SelectorBar Tabs{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::SelectorBarItem PreviewTab{ nullptr };
        winrt::Microsoft::UI::Xaml::UIElement ControlsPage{ nullptr };
        winrt::Microsoft::UI::Xaml::UIElement CheckPage{ nullptr };
        winrt::Microsoft::UI::Xaml::UIElement PreviewPage{ nullptr };

        // ---- controls tab
        winrt::Microsoft::UI::Xaml::Controls::RadioButtons DirectionChoice{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock DirectionNote{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBox Search{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton LearnButton{ nullptr };
        bool CompactList{ false };
        std::array<winrt::Microsoft::UI::Xaml::Controls::TextBlock, 4> ColumnHeadings{ nullptr, nullptr, nullptr, nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ListView List{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock ListSummary{ nullptr };

        // ---- the selected row
        winrt::Microsoft::UI::Xaml::Controls::StackPanel Detail{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock DetailHeading{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock DetailEmpty{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel DetailBody{ nullptr };

        // The row the detail showed last, so Try a value starts again at the center for another.
        uint32_t DetailRowId{ 0 };

        winrt::Microsoft::UI::Xaml::Controls::TextBox TitleBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock OuterHeading{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox OuterKind{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox OuterBank{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox OuterIndex{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button RowLearnButton{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock ObservedText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock InnerHeading{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel InnerEditors{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox InnerKind{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox InnerBank{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox InnerIndex{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock InnerFixed{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock RangeNote{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock SourceText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel CapturedActions{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::ComboBox ResponseBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel TryPanel{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock TryContext{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox TryValue{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::StackPanel TryAnswer{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock TryQuestion{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button RemoveButton{ nullptr };

        // ---- profile check tab
        winrt::Microsoft::UI::Xaml::Controls::StackPanel CheckFindings{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox CheckedProgramBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::NumberBox CheckedProgramNumber{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::CheckBox OtherProgramsBox{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::InfoBar ProgramWarning{ nullptr };
        std::array<winrt::Microsoft::UI::Xaml::Controls::RadioButton, 3> SupportChoices{ nullptr, nullptr, nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock ToldText{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::TextBlock ToldReason{ nullptr };

        // ---- preview tab
        winrt::Microsoft::UI::Xaml::Controls::StackPanel PreviewLines{ nullptr };

        // ---- footer
        winrt::Microsoft::UI::Xaml::Controls::TextBlock Status{ nullptr };
        winrt::Microsoft::UI::Xaml::Controls::Button ApplyButton{ nullptr };
    };

    // Sets Updating for as long as it lives, and puts back what was there, so a refresh inside
    // another refresh, or one that throws, doesn't leave the pane's handlers switched off.
    class UpdateScope
    {
    public:
        explicit UpdateScope(_Inout_ BuilderState& state) noexcept : m_flag{ state.Updating }, m_was{ state.Updating }
        {
            m_flag = true;
        }

        ~UpdateScope() noexcept
        {
            m_flag = m_was;
        }

        UpdateScope(UpdateScope const&) = delete;
        UpdateScope& operator=(UpdateScope const&) = delete;

    private:
        bool& m_flag;
        bool const m_was;
    };

    // Shared by the pane's source files.
    namespace pane
    {
        inline constexpr double TextSize{ 12.0 };
        inline constexpr double HeadingSize{ 13.0 };

        winrt::hstring Text(_In_ std::wstring_view key) noexcept;
        winrt::hstring Fill(_In_ std::wstring_view key, _In_ std::wstring_view first, _In_ std::wstring_view second = {}) noexcept;

        void SetName(_In_ winrt::Microsoft::UI::Xaml::DependencyObject const& element, _In_ winrt::hstring const& name) noexcept;
        winrt::Microsoft::UI::Xaml::Controls::TextBlock MakeText(_In_ winrt::hstring const& text, _In_ bool wrap = true);
        winrt::Microsoft::UI::Xaml::Controls::TextBlock MakeHeading(_In_ winrt::hstring const& text);
        winrt::Microsoft::UI::Xaml::Controls::Button MakeButton(_In_ std::wstring_view key);
        winrt::Microsoft::UI::Xaml::Controls::NumberBox MakeNumberBox(_In_ std::wstring_view nameKey, _In_ double minimum, _In_ double maximum);
        void Show(_In_ winrt::Microsoft::UI::Xaml::UIElement const& element, _In_ bool visible) noexcept;

        // The name a person sees for a row: its own title, or the catalog's.
        std::wstring RowTitle(_In_ BuilderState const& state, _In_ ControlRow const& row);
        std::wstring Label(_In_ BuilderState const& state, _In_ Controller const& controller);

        BuilderEndpoint const* Instrument(_In_ BuilderState const& state) noexcept;
        void SetStatus(_In_ BuilderState& state, _In_ winrt::hstring const& text) noexcept;

        // After any change to the draft: runs the checks and refreshes what shows them.
        void Changed(_In_ BuilderState& state, _In_ bool rowsChanged) noexcept;

        void SetLearning(_In_ BuilderState& state, _In_ LearnMode mode, _In_ uint32_t rowId) noexcept;
        void ShowTab(_In_ BuilderState& state, _In_ PaneTab tab) noexcept;
        void SelectRow(_In_ BuilderState& state, _In_ Direction way, _In_ uint32_t rowId) noexcept;

        // MidiCiProfileBuilderPaneRows.cpp
        winrt::Microsoft::UI::Xaml::UIElement MakeControlsPage(_In_ std::shared_ptr<BuilderState> const& state);
        void RebuildList(_In_ BuilderState& state) noexcept;
        void RefreshDetail(_In_ BuilderState& state) noexcept;
        void RefreshSelectedItem(_In_ BuilderState& state) noexcept;
        void RefreshDirection(_In_ BuilderState& state) noexcept;

        // MidiCiProfileBuilderPaneCheck.cpp
        winrt::Microsoft::UI::Xaml::UIElement MakeCheckPage(_In_ std::shared_ptr<BuilderState> const& state);
        winrt::Microsoft::UI::Xaml::UIElement MakePreviewPage(_In_ std::shared_ptr<BuilderState> const& state);
        void RefreshCheck(_In_ BuilderState& state) noexcept;
        void RefreshPreview(_In_ BuilderState& state) noexcept;
        std::optional<ApplyPlan> PlanFor(_In_ BuilderState const& state);
    }
}
