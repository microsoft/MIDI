// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include <source_location>

#include "MainWindow.g.h"
#include "ClipEditorController.h"

#include "AppCommandBindings.h"
#include "ScriptPane.h"
#include "WrapRow.h"
#include "AppEditCommand.h"
#include "AppDocument.h"
#include "DeviceMasterVolume.h"
#include "AppSelection.h"
#include "AppSettings.h"
#include "AppearanceSettings.h"
#include "ShellSettingsJournal.h"
#include "PageSettingsJournal.h"
#include "SequencerSettingsCatalog.h"
#include "SequencerSettingsPages.h"
#include "ArrangeLayout.h"
#include "ArrangeRenderer.h"
#include "BeatDetect.h"
#include "TapTempo.h"
#include "DeviceProperties.h"
#include "MidiCiAppPresence.h"
#include "MidiCiProgramListQuery.h"
#include "ControllerNames.h"
#include "RecentSequences.h"
#include "Setlist.h"
#include "SongSwitch.h"
#include "StudioSetup.h"
#include "TrackSound.h"
#include "EndpointDirectory.h"
#include "FrameTicker.h"
#include "DawProject.h"
#include "MusicXmlImport.h"
#include "GeneratorKinds.h"
#include "GeneratorView.h"
#include "HarmonySong.h"
#include "ChordsWindow.h"
#include "ChordSuggest.h"
#include "FocusRouting.h"
#include "MuteGroups.h"
#include "PerformanceStates.h"
#include "Lyrics.h"
#include "PianoRoll.h"
#include "ClipEditorTabs.h"
#include "PreviewVoices.h"
#include "NoteTools.h"
#include "NoteExpression.h"
#include "ClipLaneStrip.h"
#include "PatternEditor.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"
#include "SequenceGenerator.h"
#include "PlaybackEngine.h"
#include "RecordingTake.h"
#include "RemoteControl.h"
#include "RemoteEndpoint.h"
#include "SequenceEdits.h"
#include "SequenceModel.h"
#include "SequenceSerializer.h"
#include "SequenceUndo.h"
#include "SessionEngineOutput.h"
#include "ShellCommandTargets.h"
#include "ShellInformationCommands.h"
#include "NativeTextCommands.h"
#include "SourceMonitor.h"
#include "SequencerMidiScript.h"
#include "NoteField.h"
#include "NoteFieldText.h"
#include "ThemePalette.h"
#include "ThemeXaml.h"
#include "TimelineBar.h"
#include "ThemePlates.h"
#include "ThemeCanvas.h"
#include "HostAppearance.h"
#include "ActionHintAttach.h"
#include "DockTransition.h"
#include "SequencerControlRow.h"
#include "PaneContentHost.h"

namespace docking
{
    class LayoutStore;
}

namespace docking::ui
{
    class DockManager;
    struct DockOptions;
    struct PaneSpec;
}

namespace commandkit::ui
{
    class ShortcutsView;
}

namespace settingskit::ui
{
    class SettingsWindow;
    class SettingsPage;
    class CustomTab;
}

namespace midiapp
{
    struct ChordWheelColors;
}

namespace midisequencer
{
    class SequencerShortcutStore;
    class SettingsStatePage;
    class SettingsStateContent;
    struct McpState;
}

namespace winrt::midisequencer::implementation
{
    namespace seq = ::midisequencer;

    // What the Sound dialog shows (MainWindowSound.cpp).
    struct SoundDialogState;

    // The event list window and what it was built from (MainWindowEventList.cpp).
    struct EventListState;
    struct StagePanePresentation;

    // The Chords window's controls and what it shows (MainWindowChordsParts.h). The Key window is
    // another one, with only the card and the key view.
    struct ChordsPane;
    enum class ChordsPaneKind : uint8_t { Chords, Key };
    struct ShellClipEditorSlot;
    struct ShellLayoutApplyReceipt;

    enum class ShellLayoutSaveReason { Change, FinalClose };

    // The file a performance is written to as it's recorded (MainWindowPerformance.cpp).
    struct PerformanceWorkingFile;

    struct MainWindow : MainWindowT<MainWindow>, ClipEditorController
    {
        friend class ClipEditorController;
        friend class ClipEditorWeak;
        friend struct ClipEditorWidgets;
        MainWindow();

        void RestoreWindowPlacement() noexcept;
        void ReleaseShellAtTeardown() noexcept;

        // ---- XAML events ----
        void OnRootLoaded(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRootDragOver(_In_ foundation::IInspectable const& sender, _In_ xaml::DragEventArgs const& args);
        winrt::fire_and_forget OnRootDrop(_In_ foundation::IInspectable sender, _In_ xaml::DragEventArgs args);

        void OnSettingsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnAlwaysOnTopToggled(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // The setlist (MainWindowSetlist.cpp, design section 79).
        void OnSetlistPreviousClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSetlistNextClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTransportSizeChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::SizeChangedEventArgs const& args);
        void OnSetlistBarClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnExportLyricsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // The event list window (MainWindowEventList.cpp).
        void ShowEventList() noexcept;
        void RefreshEventList() noexcept;
        void CloseEventList() noexcept;
        std::shared_ptr<EventListState> m_eventList{};
        void OnStudioSetupClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnGoToStartClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnPlayClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnStopClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRecordClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLoopClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnMetronomeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnMetronomeMenuClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLiveTransposeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLiveTransposeMenuClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // A live transpose amount as people read it: "+5", "−3", or by scale steps "+2 steps"
        // (design section 70).
        static std::wstring LiveTransposeAmountLabel(_In_ int32_t amount, _In_ bool steps);
        void OnPerformanceClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnOpenPerformanceFolderClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnOpenPerformanceClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnDismissPerformanceSavedClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnStageViewClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Performance effects (MainWindowEffects.cpp, design section 74): the transport's Effects
        // flyout, and an effect's name for a performance recording's marker ("Repeat 1/8").
        void OnEffectsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        static winrt::hstring PerformanceEffectName(_In_ int32_t effect);
        void OnTempoDisplayClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTapTempoClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSpeedClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnPreviousBarClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnNextBarClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnGoToEndClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnPositionDisplayClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLaunchQuantizeChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnSnapChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnCaptureClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnBackToTimelineClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSilenceClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnUndoClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRedoClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnAddTrackClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnAddFolderClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLauncherToggleClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRazorClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnMixerToggleClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnMixerCloseClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnVerticalScrollChanged(_In_ foundation::IInspectable const& sender, _In_ primitives::RangeBaseValueChangedEventArgs const& args);

        void OnInspectorCloseClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTrackNameCommitted(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTrackNameKeyDown(_In_ foundation::IInspectable const& sender, _In_ input::KeyRoutedEventArgs const& args);
        void OnTrackPinClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSourceChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnSourceDetailsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnEchoToggled(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnKeepNotesChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnPlaybackOffsetChanged(_In_ controls::NumberBox const& sender, _In_ controls::NumberBoxValueChangedEventArgs const& args);
        void OnRecordFromKeyboardClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnDestinationChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnDestinationDetailsClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnSoundClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTrySoundClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnFollowsIntensityToggled(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTrackEffectsToggled(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // Performance states by the mixer (MainWindowPerformanceStates.cpp, design section 80).
        void OnMixerStatesClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        // The track's mute group in Track setup (MainWindowMuteGroups.cpp, design section 76).
        void OnMuteGroupChanged(_In_ foundation::IInspectable const& sender, _In_ controls::SelectionChangedEventArgs const& args);
        void OnSplitterPressed(_In_ foundation::IInspectable const& sender, _In_ input::PointerRoutedEventArgs const& args);
        void OnSplitterMoved(_In_ foundation::IInspectable const& sender, _In_ input::PointerRoutedEventArgs const& args);
        void OnSplitterReleased(_In_ foundation::IInspectable const& sender, _In_ input::PointerRoutedEventArgs const& args);
        void OnSplitterCaptureLost(_In_ foundation::IInspectable const& sender, _In_ input::PointerRoutedEventArgs const& args);

    private:
        // ---- window (MainWindow.xaml.cpp) ----
        void InitializeStaticText() noexcept;
        HRESULT InitializeWindowChrome() noexcept;
        void InitializeKeyboard() noexcept;
        void ApplyPalette() noexcept;
        // After the window's theme changes, on a turn of its own (see InitializeWindowChrome).
        void ApplyThemeChange() noexcept;
        bool m_themeChangeQueued{ false };
        void UpdateTitle() noexcept;

        // ---- the style: the theme the window takes its look from (MainWindowStyle.cpp) ----
        void LoadStyles() noexcept;
        void ApplyStyle() noexcept;
        void ApplyStyleChecked();
        void RefreshStyle() noexcept;
        void RefreshStyleChecked();
        void RefreshStyleCore(_In_ bool checked);
        xaml::UIElement MakeStylePicker();
        xaml::UIElement MakeTimelineBarSettings();
        xaml::UIElement MakeAutoSaveSetting();
        xaml::UIElement MakeRomanNumeralsSetting();
        xaml::UIElement MakeNoteNamesSetting();
        void RefreshNoteNames();
        xaml::UIElement MakeStylePreview(_In_ themeengine::ThemeDefinition const& definition, _In_ bool dark, _In_ std::optional<themeengine::Color> tint);
        void ApplyStrips() noexcept;
        void ColorDialogs() noexcept;
        void ColorMetronome() noexcept;

        // A style's plates behind the transport, the track list's toolbar and the editor's
        // header, and behind the track headers and scene headers (MainWindowPlates.cpp).
        void SetUpPlates() noexcept;
        void ApplyPlates() noexcept;
        void RefreshPlates() noexcept;
        bool HeadersPlated() const noexcept;
        bool HeaderLedsPlated() const noexcept;
        void PlateHeaderRow(
            _In_ seq::ArrangeRow const& row,
            _In_opt_ seq::Track const* track,
            _In_ controls::Grid const& grid,
            _In_ shapes::Rectangle const& strip,
            _In_ std::vector<std::pair<primitives::ToggleButton, std::wstring_view>> const& toggles,
            _In_opt_ shapes::Ellipse const& led) noexcept;
        void PlateScene(
            _In_ controls::Button const& button,
            _In_ controls::TextBlock const& label,
            _In_ ::winrt::Microsoft::UI::Xaml::Documents::Run const& number,
            _In_ controls::FontIcon const& play) noexcept;
        void UpdateStatusBar() noexcept;
        void UpdateClockStatus() noexcept;
        void ShowMessage(_In_ winrt::hstring const& text,
            _In_ std::source_location source = std::source_location::current()) noexcept;
        void OnFrame() noexcept;
        void OnServiceTimer() noexcept;

        // Whether the window can close now, for the close button and File > Close alike. A take
        // being recorded goes into the sequence first. Unsaved changes are saved, or asked about;
        // the save or the answer then closes the window itself.
        bool ReadyToClose() noexcept;
        winrt::fire_and_forget AskAboutUnsavedChanges();

        // A close asked for while a save was writing goes ahead once it's done.
        void CloseIfAsked() noexcept;
        void CloseApprovedWindow(_In_ bool discard = false) noexcept;
        void RequestWindowClose(_In_ seq::CommandCompletion complete) noexcept;
        void CompleteWindowCloseRequest(_In_ seq::CommandResult result) noexcept;
        void ReportWindowCloseFailure() noexcept;
        void Shutdown() noexcept;
        void CreateShellDockManager(_In_ docking::ui::DockOptions options);
        docking::Layout PrepareShellDocking(_In_ controls::Panel const& contentHost);
        seq::CommandResult StartShellDocking() noexcept;
        void TakeShellFixedPanesOutOfRootGrid();
        void RegisterShellFixedPanes();
        docking::Placement FirstChordsPlacement() const noexcept;
        void InitializeShellAppearance();
        void ConfigureShellAppearanceHistory(_Inout_ docking::ui::DockOptions& options);
        xaml::UIElement CreateShellFixedPane(_In_ std::wstring const& id);
        xaml::UIElement CreateShellToolbarHost();
        // The toolbar on one row, for a first floating window that fits it (PaneSpec::floatContentSize).
        std::optional<foundation::Size> ShellToolbarFloatSize();
        void SetUpShellToolbarRows();
        void QueueShellToolbarRows(_In_ bool force = false) noexcept;
        void BeginShellShutdown() noexcept;
        void ContinueShellShutdown() noexcept;
        bool IsShellManager(_In_ std::weak_ptr<docking::ui::DockManager> const& expected) const noexcept;
        void FinishShellManagerRelease() noexcept;
        void CloseShellCommandUi() noexcept;
        // What the control under the pointer does, in the status bar (MainWindowShellStatusHints.cpp).
        void InitializeStatusHints() noexcept;
        void AttachStatusHints(_In_ xaml::UIElement const& element, _In_ docking::ui::ActionHintAttachment::ContextProvider provider);
        void BindNativeStatusHints(_In_ xaml::UIElement const& element);
        void ObserveStatusHintPopups(_In_ xaml::XamlRoot const& root);
        void BindMixerStatusHints(_In_ controls::Slider const& slider, _In_ bool reset);
        std::vector<commandkit::ActionHint> LaneStatusHints(_In_ bool pinned, _In_ docking::ui::ActionHintContext const& context);
        std::vector<commandkit::ActionHint> LauncherStatusHints(_In_ bool pinned, _In_ docking::ui::ActionHintContext const& context);
        std::vector<commandkit::ActionHint> RulerStatusHints(_In_ docking::ui::ActionHintContext const& context);
        void BindArrangementStatusHints();
        void CloseStatusHints() noexcept;
        // The command palette (MainWindowShellPalette.cpp). It lists and runs commands in the
        // context they were opened from, not the palette's own search box.
        seq::CommandResult ShowCommandPalette(_In_ seq::CommandContext const& context);
        void ShowScriptEditor(_In_ seq::CommandContext context, _In_ seq::CommandCompletion complete);
        xaml::UIElement CreateScriptPane();
        ::midiapp::ScriptConsole& Script();
        void CloseScriptUi() noexcept;
        void CloseShellCommandFacilities() noexcept;
        HWND WindowHandle() noexcept;
        void OnKeyboardAccelerator(_In_ input::KeyboardAccelerator const& sender, _In_ input::KeyboardAcceleratorInvokedEventArgs const& args);
        bool RunWindowShortcut(_In_ winrt::Windows::System::VirtualKey key, _In_ bool control);
        void ConfigureShellInput(_Inout_ docking::ui::DockOptions& options);
        void ConfigureShellPaneEscape(_Inout_ docking::ui::PaneSpec& pane);
        void RetireLegacyAccelerators();
        docking::ui::HostAppearanceCleanup AttachShellHostInput(_In_ controls::Grid const& root, _In_ xaml::Window const& host);
        void HandleShellEscape(_In_ xaml::XamlRoot const& root, _In_ input::KeyRoutedEventArgs const& args);
        xaml::XamlRoot ShellWindowRoot(_In_ docking::WindowId id) const;
        std::shared_ptr<ClipEditorController> FocusedClipEditor(_In_ xaml::XamlRoot const& root) const;

        // ---- application commands (MainWindowCommands.cpp) ----
        void InitializeApplicationCommands(_Inout_ commandkit::CommandRegistry& registry, _In_ std::function<seq::CommandContext()> readContext);
        seq::CommandContext CaptureApplicationCommandContext() const;
        seq::CommandContext ReadApplicationCommandContext();
        seq::CommandContext ReadApplicationCommandContext(_In_ xaml::XamlRoot const& root);
        bool IsShellCommandTargetCurrent(_In_ seq::CommandContext const& context, _In_ xaml::XamlRoot const& root) const noexcept;
        bool ShellPanesReady() const noexcept;
        seq::CommandResult OpenShellPane(_In_ std::wstring const& id) noexcept;

        // Opens two closed panes in one step (one undo), each where it would open on its own, with
        // active in front and focused.
        seq::CommandResult OpenShellPanesTogether(_In_ std::wstring const& first, _In_ std::wstring const& second, _In_ std::wstring const& active) noexcept;

        // Puts pane in front of its tab group, without focusing it, when partner is a tab in the same
        // group. Nothing otherwise.
        void BringShellTabForward(_In_ std::wstring const& pane, _In_ std::wstring const& partner) noexcept;
        seq::CommandResult HideShellPane(_In_ std::wstring const& id) noexcept;
        bool IsShellPaneOpen(_In_ std::wstring const& id) const noexcept;
        void QueueRequiredShellPanes() noexcept;
        void RestoreRequiredShellPanes() noexcept;
        seq::CommandResult FloatShellPane(_In_ std::wstring const& id) noexcept;
        xaml::Window ShellPaneWindow(_In_ std::wstring const& id) const noexcept;
        docking::ui::HostAppearanceCleanup AttachShellHostAppearance(_In_ docking::ui::HostAppearanceTarget const& target);
        void RequestCloseClipEditorPane(_In_ xaml::FrameworkElement const& content) noexcept;
        void InitializeShellEditorCallbacks();
        bool ShellClipEditorCurrent(_In_ std::shared_ptr<ShellClipEditorSlot> const& slot) const noexcept;
        void RememberShellClipEditorOpening(_In_ std::shared_ptr<ShellClipEditorSlot> const& slot);
        void PublishShellClipEditor(_In_ seq::ClipEditorTarget const& target) noexcept;
        void ReconcileShellClipEditor(_In_ xaml::FrameworkElement const& child, _In_ seq::ClipEditorTarget const& oldTarget,
            _In_ std::optional<seq::ClipEditorTarget> const& replacement) noexcept;
        xaml::UIElement CreateShellClipEditorContainer(_In_ std::shared_ptr<ShellClipEditorSlot> slot);
        void AttachShellClipEditor(_In_ std::shared_ptr<ShellClipEditorSlot> slot) noexcept;
        void AttachShellClipEditorNow(_In_ std::shared_ptr<ShellClipEditorSlot> slot, _In_ uint64_t navigation,
            _In_ std::wstring const& focusedPane, _In_ docking::WindowId focusedWindow) noexcept;
        seq::CommandResult PrepareShellClipEditorClose(_In_ std::shared_ptr<ShellClipEditorSlot> slot) noexcept;
        void RequestCloseShellClipEditor(_In_ xaml::FrameworkElement const& child) noexcept;
        void StageShellClipEditorRetirement(_In_ std::shared_ptr<ShellClipEditorSlot> const& slot);
        seq::CommandResult RetireShellClipEditor(_In_ std::shared_ptr<ShellClipEditorSlot> slot) noexcept;
        seq::CommandResult RetryShellClipEditorRetirement(_In_ std::shared_ptr<ShellClipEditorSlot> slot) noexcept;
        seq::CommandResult FinishShellClipEditor(_In_ std::wstring const& id, _In_ docking::DockTransition const& transition);
        seq::CommandResult RememberShellClipEditorOpenings() noexcept;
        void FinishShellClipEditorTransition(_In_ docking::DockTransition const& transition, _In_ docking::DockTransitionOutcome outcome) noexcept;
        seq::CommandResult RetireShellClipEditors() noexcept;
        void ReportShellEditorFailure(_In_ std::source_location source = std::source_location::current()) noexcept;
        void ConfigureShellTransitions(_Inout_ docking::ui::DockOptions& options);
        struct ShellTransitionOperation
        {
            explicit ShellTransitionOperation(_In_ MainWindow& owner) noexcept;
            ~ShellTransitionOperation() noexcept;
            ShellTransitionOperation(_In_ ShellTransitionOperation const&) = delete;
            ShellTransitionOperation& operator=(_In_ ShellTransitionOperation const&) = delete;

            MainWindow& Owner;
            seq::CommandResult Previous;
            bool Collecting;
        };
        void RecordShellTransitionResult(_In_ seq::CommandResult result) noexcept;
        seq::CommandResult PrepareShellTransition(_In_ docking::DockTransition const& transition);
        void FinishShellTransition(_In_ docking::DockTransition const& transition, _In_ docking::DockTransitionOutcome outcome) noexcept;
        docking::Layout PrepareShellLayout(_Inout_ docking::ui::DockOptions& options,
            _In_ std::shared_ptr<docking::LayoutStore> store, _In_ docking::Layout const& fallback);
        seq::CommandResult SaveShellLayout(_In_ ShellLayoutSaveReason reason = ShellLayoutSaveReason::Change) noexcept;
        void RegisterShellLayoutSlots(_In_ docking::Layout const& layout);
        seq::CommandResult ApplyShellLayout(_In_ docking::Layout const& layout, _Out_ std::vector<std::wstring>& warnings) noexcept;
        seq::CommandResult RunShellLayoutTransition(_In_ docking::Layout const& layout,
            _Out_ std::vector<std::wstring>& warnings, _In_ docking::DockTransitionKind kind) noexcept;
        seq::CommandResult RunShellLayoutCommand(_In_ seq::ApplicationCommandRequest const& request) noexcept;
        void BeginShellLayoutApplyTransition(_In_ docking::DockTransition const& transition);
        void FinishShellLayoutApplyTransition(_In_ docking::DockTransition const& transition,
            _In_ docking::DockTransitionOutcome outcome) noexcept;
        xaml::FrameworkElement CreateEventListPane();
        void InitializeEventList(_In_ bool standalone);
        bool TryFinishEventListEdits() noexcept;
        xaml::FrameworkElement CreateMixerPane();
        void SetMixerPaneShown(_In_ bool show) noexcept;
        xaml::FrameworkElement CreateStagePane();
        void SetStagePaneShown(_In_ bool show) noexcept;
        void ReleaseStageControls() noexcept;
        seq::CommandResult RunStageF11(_In_ bool stageFocused) noexcept;
        seq::CommandResult RunStageEscape() noexcept;
        seq::CommandResult RestoreStagePresentation() noexcept;
        seq::CommandResult PrepareStageHostChange(_In_ bool rememberFullScreen) noexcept;
        bool StagePresentationOwnsBounds() const noexcept;
        void FocusStagePane() noexcept;
        seq::CommandResult PrepareSongTransition() noexcept;
        void InitializeShellCommands();
        controls::MenuBar CreateShellMenu();
        xaml::UIElement CreateShellTitleContent();
        // View menu: opens a pane that's closed, closes one that's open, and focuses one that can't
        // be closed (MainWindowShellMenu.cpp). `command`, when given, is the command that opens it.
        void ToggleShellPaneFromMenu(_In_ std::wstring const& pane, _In_ std::wstring const& command,
            _In_ seq::CommandContext const& context) noexcept;
        void InitializeShellSettings();
        std::shared_ptr<seq::AppearanceSettingsAdapter> AcquireShellSettingsAdapter();
        void InitializeShellSettingsWindow();
        void InitializeMcp();
        void StartMcp() noexcept;
        void SetMcpEnabled(_In_ bool enabled, _In_ bool persist = true);
        void TickMcp() noexcept;
        void ShowNextMcpPrompt() noexcept;
        void CloseMcp() noexcept;
        void ReportMcpProblem(_In_ std::wstring_view key) noexcept;
        std::shared_ptr<settingskit::ui::CustomTab> MakeMcpSettingsPage(_Inout_ settingskit::ui::SettingsPage& page);
        void InitializeShellShortcuts();
        xaml::UIElement CreateShellShortcutsPane();
        void ReportShellShortcutProblem() noexcept;
        void RefreshShellSetting(_In_ seq::AppearanceSetting setting);
        bool ChangeShellSetting(_In_ std::wstring_view key, _In_ std::wstring_view value) noexcept;
        seq::CommandEnablement ShellCommandEnablement(_In_ seq::ApplicationCommand operation, _In_ seq::CommandContext const& context);
        void RunShellCommand(_In_ seq::ApplicationCommandRequest request, _In_ seq::CommandCompletion complete) noexcept;
        // settings.open: opens the Settings window, or brings it forward with its tree focused; while
        // the window already has the keys, closes it (SettingsWindow::Open with nothing given).
        seq::CommandResult ToggleShellSettings() noexcept;
        xaml::UIElement CreateShellSettingsButton();
        seq::CommandResult ShowShellSettings() noexcept;
        // Opens the Settings window at one of its tabs, or brings it forward there with the tab's
        // pane focused (MainWindowSettingsStatePages.cpp).
        seq::CommandResult OpenShellSettingsTab(_In_z_ wchar_t const* tab) noexcept;
        // Studio setup, Clock and sync, and Remote control: Settings pages drawn from the window's
        // own state. Null for any other tab.
        std::shared_ptr<settingskit::ui::CustomTab> MakeSettingsStatePage(_Inout_ settingskit::ui::SettingsPage& page);
        // What those pages show may have changed: the devices, the sequence or the colors.
        void CheckSettingsStatePages() noexcept;
        // Keeps what those pages hold and haven't kept yet, before Undo or Redo.
        void SettleSettingsStatePages() noexcept;
        // Whether they hold something Settle would keep. Changes nothing, for Undo and Redo's
        // enablement.
        bool SettingsStatePagesHaveUnkept() const noexcept;
        // Their choices, as steps Edit > Undo can take back (MainWindowPageSettings.cpp).
        void InitializePageSettings();
        // Keeps one of their choices, and says so when it can't.
        bool ChangePageSetting(_In_ std::wstring_view key, _In_ std::wstring_view value) noexcept;
        std::shared_ptr<seq::EditCommandContext const> CaptureEditing() const;
        seq::CommandContext CaptureEditCommandContext(_In_ seq::CommandContext context) const;
        winrt::fire_and_forget PrepareClipboardCommandContextAsync(_In_ seq::CommandContext context, _In_ std::function<void(seq::CommandContext)> complete);
        seq::CommandResult CheckEditCommandContext(_In_ seq::CommandContext const& context, _In_ bool needsEditor, _In_ bool checkClipboard) noexcept;
        seq::CommandResult CheckDialogCommandContext(_In_ seq::CommandContext const& context, _In_ xaml::XamlRoot const& root, _In_ seq::DialogContextScope scope);
        seq::CommandEnablement ApplicationCommandEnablement(_In_ seq::ApplicationCommand operation, _In_ seq::CommandContext const& context);
        void RunApplicationCommand(_In_ seq::ApplicationCommandRequest request, _In_ seq::CommandCompletion complete) noexcept;
        void RunEditCommand(_In_ seq::ApplicationCommandRequest request, _In_ seq::CommandCompletion complete) noexcept;
        void RunFileCommand(_In_ seq::ApplicationCommandRequest request, _In_ seq::CommandCompletion complete) noexcept;
        std::shared_ptr<seq::ApplicationCommandInvocation> InvokeApplicationCommand(
            _In_ std::wstring_view id, _In_ commandkit::Source source, _In_ seq::ApplicationCommandArguments arguments = {});
        std::shared_ptr<seq::ApplicationCommandInvocation> InvokeApplicationCommandInContext(
            _In_ std::wstring_view id, _In_ commandkit::Source source, _In_ seq::CommandContext context, _In_ seq::ApplicationCommandArguments arguments = {});

        // ---- the document (MainWindowDocument.cpp) ----
        seq::CommandResult NewDocument() noexcept;
        seq::CommandResult OpenSample() noexcept;

        // The one way the song is replaced (SongSwitch.h). Whoever calls it has already asked
        // about unsaved changes. path and result are for a song from a file; New and Sample pass
        // them empty.
        seq::CommandResult SwitchSong(_In_ seq::SongSource source, _In_ seq::Sequence doc, _In_ std::wstring const& path, _In_ seq::SequenceReadResult const& result) noexcept;
        void EnsureSongReplacementSubscriptions();
        void OpenFirstClipInEditor() noexcept;
        winrt::fire_and_forget OpenFileAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {}, _In_ bool chosen = false);
        winrt::Windows::Foundation::IAsyncOperation<bool> ConfirmPackRecoveryAsync(_In_ xaml::XamlRoot root, _In_ std::wstring name);

        // The Open command, a recent sequence and a drop (MainWindowDocument.cpp). A file from a
        // newer version is refused before the open song is touched.
        winrt::fire_and_forget OpenChosenSequenceAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});
        winrt::fire_and_forget ImportStandardMidiFileAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});
        winrt::fire_and_forget ImportClipFileAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});

        // A file that isn't a sequence, by its extension: a clip file, a DAWproject file, a
        // MusicXML score, a capture from MIDI Monitor or the console, or a Standard MIDI File.
        void ImportFile(_In_ std::wstring const& path, _In_ seq::CommandCompletion complete = {}) noexcept;
        void PlayOnSynth(_Inout_ seq::Track& track) noexcept;
        winrt::fire_and_forget ImportDawProjectAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});
        seq::CommandResult AddDawProject(_In_ seq::ImportedDawProject imported, _In_ std::wstring const& path) noexcept;

        // MusicXML scores, compressed or not (MainWindowMusicXml.cpp). Adding one returns the
        // lines that say what it changed or left out.
        winrt::fire_and_forget ImportMusicXmlAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});
        std::vector<winrt::hstring> AddMusicXml(_In_ seq::ImportedMusicXml imported, _In_ std::wstring const& path, _Out_ seq::CommandResult& commandResult) noexcept;
        winrt::fire_and_forget ExportMusicXmlAsync(_In_ std::wstring path, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete, _In_ bool allLyricStreams = false);

        // A Standard MIDI File, LRC or MusicXML export of a song with more than one set of words
        // asks which words to write before the file picker (MainWindowLyrics.cpp).
        winrt::fire_and_forget ExportWithLyricChoiceAsync(_In_ seq::ApplicationCommandRequest request, _In_ seq::CommandCompletion complete);
        winrt::fire_and_forget ImportCaptureAsync(_In_ std::wstring path, _In_ seq::CommandCompletion complete = {});

        // Messages copied in MIDI Monitor, as a new clip on the selected track at the playhead.
        winrt::fire_and_forget PasteMessagesAsync(_In_ seq::CommandCompletion complete = {}, _In_ std::optional<seq::CommandContext> captured = std::nullopt, _In_ std::optional<std::wstring> sourceText = std::nullopt);
        seq::CommandResult ExportStandardMidiFile(_In_ std::wstring const& path, _In_ seq::CommandContext const& context, _In_ size_t lyricStream = 0) noexcept;
        seq::CommandResult ExportClipFiles(_In_ std::wstring const& folder, _In_ seq::CommandContext const& context) noexcept;
        seq::CommandResult ExportDawProject(_In_ std::wstring const& path, _In_ seq::CommandContext const& context) noexcept;
        seq::CommandResult ExportLyrics(_In_ std::wstring const& path, _In_ seq::CommandContext const& context, _In_ size_t lyricStream = 0) noexcept;

        // What a Standard MIDI File or LRC export of one set of words says it left out. Empty
        // when the song has one set.
        winrt::hstring LyricStreamsLeftOutText(_In_ size_t lyricStream) const;
        winrt::fire_and_forget SaveAsync(_In_ bool chooseName, _In_ seq::CommandCompletion complete = {}, _In_ seq::DocumentId document = seq::NoDocument);
        winrt::fire_and_forget AutosaveAsync();
        void RunPendingSave() noexcept;
        void CompletePendingSave(_In_ seq::CommandResult result) noexcept;
        bool FinishPendingSaveAfterWrite(_In_ seq::DocumentId writtenDocument, _In_ bool saved) noexcept;

        // One sequence per window: a window can take another sequence only while it holds an
        // untouched new one. Otherwise the other sequence opens in a window of its own.
        bool CanReplaceDocument() const noexcept;
        seq::CommandResult OpenInNewWindow(_In_ std::wstring const& path, _In_ bool sample = false) noexcept;

        // ---- the recent sequences and the pinned ones (MainWindowRecent.cpp) ----

        // Reads the list as it is now, changes it and writes it back, one window at a time. A
        // null edit just reads it.
        std::vector<seq::RecentSequence> EditRecentSequences(_In_ std::function<void(std::vector<seq::RecentSequence>&)> const& edit) noexcept;
        void RememberRecentSequence(_In_ std::wstring const& path) noexcept;
        void OpenRecentSequence(_In_ std::wstring const& path, _In_ seq::CommandCompletion complete = {}) noexcept;
        void ShowRecentSequences(_In_ seq::CommandCompletion complete = {});
        std::wstring ShowFileDialog(_In_ bool save, _In_ std::wstring const& defaultName, _In_ std::vector<std::pair<std::wstring, std::wstring>> const& filters, _In_ bool folders = false, _In_ std::wstring const& startFolder = {}) noexcept;
        seq::CommandResult ShowFileDialogInRoot(_In_ xaml::XamlRoot const& root, _In_ bool save, _In_ std::wstring const& defaultName, _In_ std::vector<std::pair<std::wstring, std::wstring>> const& filters, _Out_ std::wstring& selectedPath, _In_ bool folders = false, _In_ std::wstring const& startFolder = {}) noexcept;
        void ReportShellDialogResult(_Inout_ seq::CommandResult& result,
            _In_ std::source_location source = std::source_location::current()) noexcept;
        std::wstring DocumentsFolder(_In_ std::wstring const& subfolder) noexcept;

        // Records the changes for undo, marks the sequence changed, and redraws. False on refusal.
        bool Commit(_In_ std::wstring const& name, _In_ seq::ChangeList changes);
        // Capture selection before any mutation, with the tracks used by the existing undo step.
        std::vector<seq::Track> TracksBeforeEdit();
        seq::CommandResult EditTracks(_In_ std::wstring const& name, _In_ std::function<void(seq::Sequence&)> const& edit);

        // The undo change for an edit to the tracks, from how they were before it to how they are
        // now. Placements the edit added get their ids first, so undo and redo keep them
        // (PlacementIdentity.h). Every edit that adds a placement uses this.
        std::unique_ptr<seq::SequenceChange> TracksChange(_In_ std::vector<seq::Track> before);

        // Shows that an edit was refused (AppDocument::TakeRefusal) and puts the views back to the
        // song as it is. Returns whether there was one.
        bool ShowRefusedEdit() noexcept;

        // Work that waited for something (a dialog, a file, the clipboard) calls this right before
        // it changes the song, with no wait between the two. When what it started with no longer
        // holds, it logs and shows why nothing changed and returns false (contracts.md section 3.3).
        bool StillApplies(_In_ std::wstring_view commandId, _In_ seq::EditPreconditions const& preconditions, _Out_opt_ seq::CommandResult* result = nullptr) noexcept;
        void DocumentChanged() noexcept;

        // Event lanes of a pattern that send the very same message from one track, once the track's
        // destination has set the channel (SequencePatternEvents.h), are only a warning: both play.
        // TakeNewEventCollisions remembers the ones the song has now and returns those it didn't
        // have before, or all of them for a song that was just opened. ShowEventCollisions says so,
        // naming the clip, the track and the message.
        std::vector<seq::PatternEventCollision> TakeNewEventCollisions(_In_ bool opened) noexcept;
        void ShowEventCollisions(_In_ std::vector<seq::PatternEventCollision> const& collisions) noexcept;
        void Publish() noexcept;
        seq::CommandResult Undo() noexcept;
        seq::CommandResult Redo() noexcept;

        // A drag keeps what changed between its press and its release as one edit, so undo and
        // redo wait until it's let go.
        bool GestureActive() const noexcept;
        void UpdateUndoButtons() noexcept;
        void UpdateSavedState() noexcept;

        // ---- the arrangement (MainWindowArrange.cpp) ----
        void CreateCanvases();

        // The arrangement's Win2D canvases. Each is made with all its handlers, so it can be made
        // again when it stops drawing (ThemeCanvas.h).
        enum class ArrangeCanvas { Ruler, PinnedLanes, ScrollLanes, PinnedLauncher, ScrollLauncher };
        void AttachArrangeStatusHints(_In_ xaml::UIElement const& element, _In_ ArrangeCanvas kind);
        bool IsSlotLaunchHit(_In_ size_t scene, _In_ foundation::Point position) const noexcept;
        canvasXaml::CanvasControl MakeArrangeCanvas(_In_ ArrangeCanvas kind);
        canvasXaml::CanvasControl& ArrangeCanvasSlot(_In_ ArrangeCanvas kind) noexcept;
        void HookArrangeCanvasKeyboard(_In_ canvasXaml::CanvasControl const& canvas, _In_ bool launcher);
        void HookLauncherDrag(_In_ canvasXaml::CanvasControl const& launcher, _In_ bool pinned);
        void HookTimelinePinch(_In_ canvasXaml::CanvasControl const& canvas);

        void RebuildLayout() noexcept;
        void RebuildHeaders() noexcept;
        void RebuildSceneHeaders() noexcept;

        // ---- a scene's Then (MainWindowSceneThen.cpp, design section 71) ----
        // The next scene's name and a progress bar on each scene header, the editor the header's
        // menu opens, and the words for one.
        void AddSceneThenParts(_In_ controls::Grid const& content, _In_ controls::FontIcon const& play, _In_ controls::Button const& header, _In_ winrt::hstring const& label);
        void UpdateSceneThen() noexcept;
        winrt::hstring SceneLabel(_In_ size_t scene) const;
        winrt::hstring SceneThenSummary(_In_ size_t scene) const noexcept;
        winrt::fire_and_forget ShowSceneThenEditor(_In_ size_t scene);

        // The scene header's menu (Rename, Then, Recall a state, Add, Delete). It opens on a
        // right-click, a long press, Shift+F10 and the Menu key, at the point when there is one.
        void ShowSceneMenu(_In_ size_t scene, _In_ xaml::UIElement const& anchor, _In_ std::optional<foundation::Point> const& point);
        void SetSceneThen(_In_ size_t scene, _In_ seq::SceneThen const& then) noexcept;
        void PositionHeaders() noexcept;
        void UpdateScrollBars() noexcept;
        void InvalidateArrange() noexcept;
        void InvalidateLaunchers() noexcept;
        seq::ArrangeDrawContext DrawContext();
        double LaneWidth() noexcept;
        double ScrollViewportHeight() noexcept;
        void SetZoom(_In_ double barWidth, _In_ double anchorX) noexcept;

        // The timeline's scroll bar and zoom (MainWindowTimelineBar.cpp, design section 31).
        void SetUpTimelineBar() noexcept;
        void PlaceTimelineBar() noexcept;
        void SetTimelineOverview(_In_ bool overview) noexcept;
        void SetTimelineBarAtTop(_In_ bool atTop) noexcept;
        seq::TimelineSpan TimelineView() noexcept;
        seq::TimelineLimits TimelineLimits() noexcept;
        seq::TimelineBarModel TimelineBarState();
        void SetTimelineView(_In_ seq::TimelineSpan const& view) noexcept;
        void ZoomTimelineStep(_In_ double factor) noexcept;
        void ZoomTimelineToFit() noexcept;
        void ZoomTimelineToSelection() noexcept;
        void OnTimelinePinch(_In_ input::ManipulationDeltaRoutedEventArgs const& args, _In_ xaml::UIElement const& canvas);
        void ScrollToTick(_In_ int64_t tick) noexcept;
        void UpdatePlayhead() noexcept;
        void MovePlayheadLine() noexcept;
        xaml::UIElement MakeHeaderRow(_In_ seq::ArrangeRow const& row);
        xaml::UIElement MakeLaneHeader(_In_ seq::ArrangeRow const& row);
        void SelectTrack(_In_ std::wstring const& trackId) noexcept;
        void ToggleFolder(_In_ std::wstring const& trackId) noexcept;
        void ToggleTrackFlag(_In_ std::wstring const& trackId, _In_ wchar_t flag, _In_ bool value) noexcept;
        void ShowTrackMenu(_In_ std::wstring const& trackId, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);

        // Any color for a track, with the Appearance settings' color picker (MainWindowTrackColor.cpp).
        void ShowTrackColorPicker(_In_ std::wstring const& trackId, _In_ xaml::UIElement const& anchor, _In_ std::optional<foundation::Point> point) noexcept;
        seq::CommandResult AddTrack(_In_ bool folder, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void DeleteTrack(_In_ std::wstring const& trackId) noexcept;
        void BeginRenameTrack(_In_ std::wstring const& trackId) noexcept;

        void OnLanePressed(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLaneMoved(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLaneReleased(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLaneCaptureLost(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLaneWheel(_In_ input::PointerRoutedEventArgs const& args);
        void OnLauncherWheel(_In_ input::PointerRoutedEventArgs const& args, _In_ bool sceneNames);

        // The launcher scrolled sideways to x, kept between its first scene and its last, or just
        // far enough to show a scene.
        void ScrollScenes(_In_ double x) noexcept;
        void ShowScene(_In_ size_t scene) noexcept;
        void OnLaneDoubleTapped(_In_ bool pinned, _In_ input::DoubleTappedRoutedEventArgs const& args);
        void OnLaneRightTapped(_In_ bool pinned, _In_ input::RightTappedRoutedEventArgs const& args);
        void OnRulerPressed(_In_ input::PointerRoutedEventArgs const& args);
        void OnRulerMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnRulerReleased(_In_ input::PointerRoutedEventArgs const& args);
        void OnLauncherPressed(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLauncherDoubleTapped(_In_ bool pinned, _In_ input::DoubleTappedRoutedEventArgs const& args);
        void OnLauncherRightTapped(_In_ bool pinned, _In_ input::RightTappedRoutedEventArgs const& args);

        struct LaneHit
        {
            seq::ArrangeRow const* Row{ nullptr };
            size_t Placement{ SIZE_MAX };
            bool OnRightEdge{ false };
            bool OnBackButton{ false };
            int64_t Tick{ 0 };
        };

        LaneHit HitTestLane(_In_ bool pinned, _In_ foundation::Point point) noexcept;
        void ShowPlacementMenu(_In_ std::wstring const& trackId, _In_ size_t placement, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point, _In_ int64_t tick = -1);

        // Merging and splitting clips and tracks (MainWindowClipEdits.cpp, SequenceMerge.h).
        std::vector<size_t> MorePlacements() const;
        void TogglePlacementInSelection(_In_ std::wstring const& trackId, _In_ size_t placement) noexcept;
        void MergeSelectedPlacements() noexcept;
        void SplitPlacementAt(_In_ std::wstring const& trackId, _In_ size_t placement, _In_ int64_t tick) noexcept;
        void SetRazor(_In_ bool on) noexcept;
        void UpdateRazor(_In_ bool pinned, _In_ foundation::Point point) noexcept;
        bool RazorPressed(_In_ bool pinned, _In_ foundation::Point point) noexcept;
        void MergeTrackInto(_In_ std::wstring const& sourceId, _In_ std::wstring const& destinationId) noexcept;
        void AddMergeTrackMenu(_In_ controls::MenuFlyout const& menu, _In_ std::wstring const& trackId);

        // Duplicate track, in the track header's menu (MainWindowClipEdits.cpp).
        void DuplicateTrack(_In_ std::wstring const& trackId) noexcept;

        // Several clips selected at once (MainWindowClipSelection.cpp, ClipSelection.h, #1375).
        // m_selectedPlacement stays the one the inspector and the editor follow; the rest are in
        // m_morePlacements while it's still the selected one.
        std::vector<seq::ClipRow> ClipRows() const;
        std::vector<seq::ClipRef> SelectedClips() const;
        void SetClipSelection(_In_ std::vector<seq::ClipRef> const& clips, _In_ seq::ClipRef const& primary) noexcept;
        void SelectClipRange(_In_ std::wstring const& trackId, _In_ size_t placement) noexcept;
        seq::CommandResult SelectAllClips(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void ClearClipSelection() noexcept;

        // After undo or redo: selects the placements again wherever they are now, and says how many
        // aren't there any more.
        void RestoreClipSelection(_In_ seq::RememberedSelection const& remembered) noexcept;
        bool CommitClipChange(_In_ std::wstring const& undoName, _In_ std::vector<seq::Track> before, _In_ std::vector<seq::ClipRef> const& selected, _In_ seq::ChangeList extra = {}) noexcept;
        void NudgeSelectedClips(_In_ bool later) noexcept;
        seq::CommandResult DeleteSelectedClips(_In_ std::wstring const& undoName, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        seq::CommandResult DuplicateSelectedClips(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        bool TimelineTakesClipboard(_In_ winrt::Windows::System::VirtualKey key) const noexcept;
        bool OnClipClipboardKey(_In_ winrt::Windows::System::VirtualKey key) noexcept;
        seq::CommandResult CopySelectedClips(_In_ bool cut, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        seq::CommandResult PasteCopiedClips(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void FitClipDragGroup() noexcept;
        void MoveKeyboardClipRow(_In_ bool down) noexcept;
        void BeginClipBox(_In_ bool pinned, _In_ foundation::Point point, _In_ bool add) noexcept;
        bool UpdateClipBox(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args) noexcept;
        bool FinishClipBox() noexcept;
        void DrawClipBox(_In_ canvas::CanvasDrawingSession const& ds, _In_ bool pinned);

        // What's selected, and the clip open in the editor (AppSelection.h). The window owns it, not
        // a pane. The members below and further down are its fields under their old names, and
        // come after it so they're made after it.
        seq::AppSelection m_selection{};
        std::optional<seq::SelectionBeforeEdit> m_selectionBeforeEdit{};

        // Placements picked besides the selected one, on any track; they hold only while that
        // placement is still the selected one.
        std::vector<seq::ClipRef>& m_morePlacements{ m_selection.More };
        size_t& m_moreAnchor{ m_selection.MoreAnchor };
        std::wstring& m_moreTrackId{ m_selection.MoreTrackId };

        // A box being dragged over empty timeline to pick the clips it touches. Points are from the
        // top left of everything the canvas scrolls over.
        struct ClipBox
        {
            bool Pressed{ false };
            bool Active{ false };
            bool Pinned{ false };
            bool Add{ false };
            foundation::Point Start{};
            foundation::Point End{};
            std::vector<seq::ClipRef> Before{};
            seq::ClipRef BeforePrimary{};
        };

        ClipBox m_clipBox{};

        // Clips copied with Ctrl+C or Ctrl+X, kept in the app. They paste only while nothing newer
        // was put on the clipboard (m_copiedClipsSequence).
        std::vector<seq::CopiedClip> m_copiedClips{};
        std::vector<seq::Clip> m_copiedClipBodies{};
        uint32_t m_copiedClipsSequence{ 0 };
        uint64_t m_copiedClipsRevision{ 0 };

        // Where Up and Down look for a clip on the next track, kept while they pass tracks with none.
        int64_t m_keyboardClipTick{ -1 };

        bool m_razor{ false };
        std::wstring m_razorTrackId{};
        int64_t m_razorTick{ -1 };
        void ShowLaneMenu(_In_ seq::ArrangeRow const& row, _In_ int64_t tick, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        // The track id is a copy: making the clip rebuilds the layout a caller's id may live in.
        void CreateClipAt(_In_ std::wstring trackId, _In_ int64_t tick, _In_ std::optional<seq::PatternMode> pattern = std::nullopt, _In_ std::optional<seq::GeneratorType> generator = std::nullopt) noexcept;
        void DeleteSelectedPlacement() noexcept;
        void DuplicateSelectedPlacement() noexcept;
        void MakePlacementUnique(_In_ std::wstring const& trackId, _In_ size_t placement) noexcept;

        // A clip's own length and whether it loops (MainWindowClipLength.cpp, #1326). Dragging the
        // end of a clip that doesn't loop changes the clip; when it plays elsewhere too, the person
        // is asked whether to change only this one, as its own copy, or all of them.
        bool FinishClipResize(_In_ std::vector<seq::Track> before) noexcept;
        winrt::fire_and_forget AskHowToResizeClip(_In_ seq::EditPreconditions target, _In_ int64_t length);
        void ApplyClipResize(_In_ seq::EditPreconditions const& target, _In_ int64_t length, _In_ bool onlyHere) noexcept;
        void SetEditorClipLength(_In_ std::wstring const& clipId, _In_ int64_t length) noexcept;
        void SetClipLoop(_In_ std::wstring const& clipId, _In_ bool loop) noexcept;
        void AddTagAt(_In_ std::wstring const& trackId, _In_ int64_t tick) noexcept;
        void RenameClip(_In_ std::wstring const& clipId) noexcept;
        void AddScene() noexcept;
        void DeleteScene(_In_ size_t scene) noexcept;
        void LaunchScene(_In_ size_t scene) noexcept;
        void LaunchSlot(_In_ std::wstring const& trackId, _In_ size_t scene) noexcept;
        void CreateClipInSlot(_In_ std::wstring const& trackId, _In_ size_t scene, _In_ std::optional<seq::PatternMode> pattern = std::nullopt, _In_ std::optional<seq::GeneratorType> generator = std::nullopt) noexcept;
        void PlaceSlotClipOnTimeline(_In_ std::wstring const& trackId, _In_ size_t scene) noexcept;
        void DeleteSlotClip(_In_ std::wstring const& trackId, _In_ size_t scene) noexcept;
        void ShowSlotMenu(_In_ std::wstring const& trackId, _In_ size_t scene, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        std::optional<std::pair<std::wstring, size_t>> HitTestSlot(_In_ bool pinned, _In_ foundation::Point point) noexcept;

        // The scene under a point on a launcher canvas, by its distance from the canvas's left edge.
        std::optional<size_t> SceneAtLauncherX(_In_ double x) const noexcept;
        void ShowTextPrompt(_In_ winrt::hstring const& title, _In_ winrt::hstring const& initial, _In_ std::function<void(std::wstring const&)> done);
        void ShowTextPromptInRoot(_In_ xaml::XamlRoot root, _In_ winrt::hstring const& title, _In_ winrt::hstring const& initial, _In_ std::function<void(std::wstring const&)> done);
        void OnArrangeSizeChanged() noexcept;
        // The toolbar button's check is the launcher's state; View > Launcher and arrange.launcher read it.
        seq::CommandResult SetLauncherVisible(_In_ bool visible) noexcept;
        bool LauncherShown() noexcept;

        // ---- sizing, selecting and dragging in the arrangement (MainWindowArrangeDrag.cpp) ----
        void InitializeArrangeSplitters();
        void ApplyArrangeColumns() noexcept;
        void OnColumnSplitterPressed(_In_ controls::Grid const& splitter, _In_ input::PointerRoutedEventArgs const& args);
        void OnColumnSplitterMoved(_In_ controls::Grid const& splitter, _In_ input::PointerRoutedEventArgs const& args);
        void OnColumnSplitterReleased(_In_ controls::Grid const& splitter);
        void SetColumnWidth(_In_ bool header, _In_ double width, _In_ bool save) noexcept;

        // A row's height: a grip along the bottom of its header, and what it changes.
        void AddRowGrip(_In_ controls::Grid const& header, _In_ seq::ArrangeRow const& row);
        void OnHeaderCanvasMoved(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnHeaderCanvasReleased(_In_ bool pinned, _In_ bool canceled);
        void RelayoutRows() noexcept;
        void SetTracksHeight(_In_ std::vector<std::wstring> const& trackIds, _In_ uint16_t height) noexcept;
        void KeepViewChange() noexcept;

        // Several tracks can be selected: Ctrl+click adds or takes one away, Shift+click adds a run.
        bool IsTrackSelected(_In_ std::wstring_view trackId) const noexcept;
        std::vector<std::wstring> SelectedTrackIds() const;
        void ClickTrack(_In_ std::wstring const& trackId, _In_ bool control, _In_ bool shift) noexcept;
        void RefreshHeaderBackgrounds() noexcept;

        // Dragging a track's header moves it, and the selected tracks with it.
        void OnHeaderPressed(_In_ std::wstring const& trackId, _In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnHeaderMoved(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void UpdateTrackDrop(_In_ foundation::Point inArrange) noexcept;
        void FinishTrackDrag(_In_ bool drop) noexcept;

        // Dragging clips: on the timeline, between tracks, between launcher slots, and from one to
        // the other. Ctrl copies.
        struct ArrangeSpot
        {
            enum class Area : uint8_t { None, Timeline, Launcher };

            Area Where{ Area::None };
            bool Pinned{ false };
            foundation::Point Position{};
        };

        ArrangeSpot ArrangeSpotAt(_In_ foundation::Point inArrange) noexcept;
        void BeginSlotDrag(_In_ bool pinned, _In_ std::wstring const& trackId, _In_ size_t scene, _In_ input::PointerRoutedEventArgs const& args);
        void OnLauncherMoved(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnLauncherReleased(_In_ bool pinned, _In_ bool canceled);

        // With keepTrack (Shift held while dragging), the clip stays on the track it came from and
        // only the pointer's left and right movement counts.
        void UpdateClipDrop(_In_ foundation::Point inArrange, _In_ bool copy, _In_ bool keepTrack) noexcept;
        void FinishClipDrag(_In_ bool drop) noexcept;
        void StartDragScroll() noexcept;
        void OnDragScrollTick() noexcept;

        // Tags: dragged along their row, renamed, colored and deleted.
        struct TagHit
        {
            std::wstring TrackId{};
            size_t Index{ SIZE_MAX };
            bool Valid() const noexcept { return Index != SIZE_MAX; }
        };

        TagHit HitTestTag(_In_ seq::ArrangeRow const& row, _In_ float rowTop, _In_ foundation::Point point) noexcept;
        void BeginTagDrag(_In_ bool pinned, _In_ TagHit const& hit, _In_ input::PointerRoutedEventArgs const& args);
        void OnTagDragMoved(_In_ input::PointerRoutedEventArgs const& args);
        void FinishTagDrag() noexcept;
        void ShowTagMenu(_In_ TagHit const& hit, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        void EditTag(_In_ TagHit const& hit, _In_ std::wstring const& undoName, _In_ std::function<void(std::vector<seq::Tag>&, size_t)> const& edit);
        void RenameTag(_In_ TagHit const& hit);

        // The loop on the ruler: its ends and its middle can be dragged.
        enum class LoopGrab : uint8_t { None, Start, End, Whole };
        LoopGrab HitTestLoop(_In_ foundation::Point point) const noexcept;

        // ---- the mixer (MainWindowMixer.cpp) ----
        bool MixerShown() noexcept;
        void ShowMixer(_In_ bool show) noexcept;
        void RebuildMixer() noexcept;
        void RefreshMixer() noexcept;
        void RefreshDeviceMasters();
        std::vector<seq::DeviceMasterTarget> CurrentDeviceMasterTargets();
        void UpdateMixer(_In_ int64_t tick) noexcept;
        xaml::UIElement MakeMixerStrip(_In_ seq::Track const& track);
        std::optional<uint32_t> MixerValue(_In_ seq::Track const& track, _In_ uint8_t controller, _In_ int64_t tick, _Out_ bool& followsLane) const;
        void OnMixerValueChanged(_In_ std::wstring const& trackId, _In_ uint8_t controller, _In_ uint32_t value) noexcept;

        // A move goes to the device no more often than its automation interval from MIDI
        // Settings. One that comes sooner waits, and the newest one waiting is always sent.
        void SendMixerValue(_In_ seq::Track const& track, _In_ uint8_t controller, _In_ uint32_t value) noexcept;
        void SendWaitingMixerValues() noexcept;
        void ScheduleMixerSend(_In_ std::chrono::steady_clock::time_point due) noexcept;

        // A mixer change waits for its control to rest before it's kept. Anything else that
        // changes the sequence, undoes or saves puts it on the history first (RecordMixerEdit),
        // so the history stays in the order things were done. CommitMixerEdit also shows it.
        bool RecordMixerEdit() noexcept;
        void CommitMixerEdit() noexcept;

        // Undo and redo show what they bring back, even on a control that was just moved.
        void ReleaseMixerControls(_In_ bool cancelPhysical = true) noexcept;
        bool TryFinishMixerEdits() noexcept;
        void UpdateLeds() noexcept;
        int64_t SnapGrid() const noexcept;

        // The Snap grid for dragging clips and chords, or 0 (free) while Alt is held.
        int64_t DragSnapGrid() const noexcept;
        std::wstring NextClipName(_In_ wchar_t const* stemKey = L"DefaultClipName") const;
        media::SolidColorBrush BrushFor(_In_ seq::Color color) const;
        media::SolidColorBrush HeaderBackground(_In_ seq::ArrangeRow const& row) const;
        media::Brush ThemeBrush(_In_ wchar_t const* key);

        // ---- the clip editor (MainWindowEditor.cpp) ----
        // Copies of the ids: words still being typed are kept first, which builds the layout again.
        seq::ClipEditorTabs m_clipEditors{};
        void ReconcileClipEditors();
        void ReconcileClipEditorPanes();
        void ResetClipEditors();
        void ActivateClipEditor(_In_ std::wstring const& clipId);
        xaml::FrameworkElement CreateClipEditorPane(_In_ seq::ClipEditorTarget const& target);
        seq::CommandResult FinishClipEditorPaneEdit(_In_ xaml::FrameworkElement const& content);
        void RetireClipEditorPane(_In_ xaml::FrameworkElement const& content) noexcept;
        bool ClipEditorPaneGestureActive() const noexcept;
        void ForEachClipEditorPane(_In_ std::function<void(ClipEditorController&)> const& update);
        seq::CommandResult TryFinishClipEditorEdits();
        bool ClipEditorHasPendingWords(_In_ bool changedOnly = false) const;
        void RefreshEditor() noexcept;
        void InvalidateEditor() noexcept;
        // The High-resolution values setting changed: this window's editor and every pane show it.
        void RedrawValuesEverywhere() noexcept;
        bool SelectEditedNotes(_In_ std::wstring const& clipId, _In_ std::vector<seq::Note> notes, _In_opt_ seq::EditCommandContext const* editing);
        void SelectNoteInOpenEditors(_In_ std::wstring clipId, _In_ seq::Note note);
        std::optional<seq::CommandContext> ReadClipEditorPaneContext(_In_ xaml::FrameworkElement const& content) const;
        bool ClipEditorPaneTakesKey(_In_ xaml::FrameworkElement const& content, _In_ winrt::Windows::System::VirtualKey key, _In_ bool control) const noexcept;
        std::vector<std::shared_ptr<ClipEditorController>> m_editorPanes{};
        // Advances when Open publishes a validated target or Close clears it, never for an aborted Open.
        uint64_t m_editorNavigation{};
        // Replacements the shell is still installing. The legacy editor must not save over their views.
        std::vector<seq::ClipEditorTarget> m_replacingClipEditorPanes{};
        void OpenClipInEditor(_In_ std::wstring clipId, _In_ std::wstring trackId, _In_ seq::PlacementId placement = seq::NoPlacementId) noexcept;
        void CloseEditor() noexcept;
        seq::CommandResult ApplyRollEdit(_In_ std::optional<seq::RollEdit> edit, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;

        // Glide and vibrato change the clip's events, not its notes (NoteExpression.h).

        seq::CommandResult TapTempoNow() noexcept;
        void FinishTapTempo() noexcept;
        seq::BeatTempoSettings m_beatTempo{};
        midiapp::TapTempo m_tapTempo{ seq::MinimumBeatsPerMinute, seq::MaximumBeatsPerMinute, 0.01 };
        std::optional<double> m_tappedTempo{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_tapTempoTimer{ nullptr };

        // ---- notes on the clipboard (MainWindowNoteClipboard.cpp, design section 41) ----
        // Ctrl+C, Ctrl+X and Ctrl+V. False leaves the key to the focused control.
        bool OnClipboardKey(_In_ winrt::Windows::System::VirtualKey key) noexcept;
        winrt::fire_and_forget CopySelectedNotesAsync(_In_ bool cut, _In_ seq::CommandCompletion complete = {}, _In_ std::optional<seq::CommandContext> captured = std::nullopt);

        // Into the open clip at a tick from its start, or with none as a new clip on the selected
        // track at the playhead.
        winrt::fire_and_forget PasteNotesAsync(_In_ std::optional<int64_t> clipTick, _In_ seq::CommandCompletion complete = {}, _In_ std::optional<seq::CommandContext> captured = std::nullopt, _In_ seq::PasteFormat format = seq::PasteFormat::Automatic);
        seq::CommandResult PasteNotesIntoRoll(_In_ std::vector<seq::Note> notes, _In_ int64_t clipTick, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        seq::CommandResult PasteNotesAsNewClip(_In_ std::vector<seq::Note> notes, _In_ int64_t length, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;

        // Hooktheory's JSON text (MainWindowHooktheory.cpp, design section 43): the melody into
        // the open clip at clipTick or as a new clip at songTick, the chords and keys on the Key
        // and chords row at songTick, as one undo step. False when the text isn't Hooktheory's.
        bool PasteHooktheoryText(_In_ std::wstring_view text, _In_ std::optional<int64_t> clipTick, _In_ int64_t songTick, _Out_opt_ seq::CommandResult* result = nullptr, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        int64_t EditorClipSongTick() const noexcept;

        // The last notes this app copied, with Chance and Strum offset, and the clip file made
        // from them: a paste of the same clip file uses these.
        std::vector<seq::Note> m_copiedNotes{};
        std::vector<uint8_t> m_copiedClipFile{};

        // ---- the timeline and launcher from the keyboard (MainWindowKeyboard.cpp) ----
        void HookArrangeKeyboard();
        std::vector<seq::ArrangeRow const*> KeyboardRows(_In_ bool tracksOnly) const;
        void ShowRowForKeyboard(_In_ seq::ArrangeRow const& row);
        foundation::Point RowPoint(_In_ seq::ArrangeRow const& row, _In_ double x) const noexcept;
        void OnTimelineKeyDown(_In_ input::KeyRoutedEventArgs const& args);
        void OnLauncherKeyDown(_In_ input::KeyRoutedEventArgs const& args);
        void ShowKeyboardMenu(_In_ bool launcher);
        void AnnounceKeyboardCursor(_In_ bool launcher);
        void DrawKeyboardFocus(_In_ canvas::CanvasDrawingSession const& ds, _In_ canvasXaml::CanvasControl const& canvas);

        seq::CommandResult ApplyPatternEdit(_In_ std::optional<seq::PatternEdit> edit, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        seq::CommandResult EditPattern(_In_ std::wstring const& name, _In_ std::function<void(seq::PatternSettings&)> const& edit, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;

        xaml::UIElement MakeChordTonesSwitch(_In_ seq::GeneratorSettings const& generator, _In_ GeneratorEdit const& edit);

        // The song's key where a clip is first placed, if the row has one.
        std::optional<seq::KeyChange> SongKeyForClip(_In_ std::wstring const& clipId) const;

        // Follow key on a notes clip or a melodic pattern: turning it on records the key the
        // notes are written in, the song's key where the clip is first placed.
        void SetClipFollowsKey(_In_ std::wstring const& clipId, _In_ bool on) noexcept;

        // Find key on a clip's menu: puts the picked key on the Key and chords row where the clip
        // starts, showing the row if needed. One undo step.
        void UseFoundKey(_In_ int64_t tick, _In_ seq::KeyChange key) noexcept;

        // ---- the Arpeggiator's cards (MainWindowArpeggiatorCards.cpp, comp 12) ----
        // What the preview plays from: the keys held, the chord at the playhead, or an example.
    public:

    private:

        std::vector<seq::DrumName> const& DrumNames();

        // Listen: the next note-on from the editor track's source, or from any source when it has
        // none. One at a time; starting another ends the one before.
        uint64_t StartNoteListen(_In_ std::wstring const& trackId, _In_ std::function<void(uint8_t)> heard, _In_ std::function<void()> ended) noexcept;
        void StopNoteListen() noexcept;
        void NoteListenHeard(_In_ uint64_t token, _In_ uint8_t note) noexcept;
        void HearNoteListen(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        std::vector<std::wstring> NoteListenSources();

        winrt::fire_and_forget CopyPatternLaneSteps(_In_ size_t lane, _In_ std::optional<seq::CommandContext> context = std::nullopt, _In_ seq::CommandCompletion complete = {});
        seq::CommandResult PastePatternLaneSteps(_In_ size_t lane, _In_ bool asNewLane, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        std::optional<seq::PatternLaneCopy> m_patternLaneClipboard{};

        // An event lane copied inside the app. It never pastes into a note lane, or the other way.
        std::optional<seq::PatternEventLaneCopy> m_patternEventLaneClipboard{};

        // Copy and paste of an event lane, for the lane the captured context names
        // (MainWindowPatternEvents.cpp). The shared edit commands and an event lane's menu both use these.
        seq::CommandResult CopyPatternEventLaneSteps(_In_ seq::CommandContext const& context) noexcept;
        seq::CommandResult PastePatternEventLaneSteps(_In_ bool asNewLane, _In_ seq::CommandContext const& context) noexcept;

        void UpdateArpeggiatorRoutes() noexcept;
        std::vector<std::wstring> FeedArpeggiators(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_opt_ seq::PlayedHarmony const* harmony, _In_ seq::ScriptTrackSelection tracks) noexcept;
        void RecordArpeggiatedNotes() noexcept;

        // The launcher's state from the engine, and what waits for MIDI to start
        // (MainWindowLaunchState.cpp). WaitForMidi is true when it kept the action for later.
        void RefreshLaunchViews() noexcept;
        void ForgetPlaybackState() noexcept;
        bool WaitForMidi(_In_ std::function<void()> action) noexcept;
        void RunWaitingForMidi() noexcept;
        std::vector<std::function<void()>> m_waitingForMidi{};

        // What armed tracks play from launched clips, into their takes (MainWindowRecordPlayed.cpp).
        void SetRecordedTracks(_In_ bool recording) noexcept;
        void RecordPlayedNotes(_In_ int64_t until = std::numeric_limits<int64_t>::max()) noexcept;

        // ---- automation and the tempo map (MainWindowAutomation.cpp) ----
        // The lane functions take the id of the track or the clip the lanes belong to.
        std::vector<seq::AutomationLane>* LanesOwnedBy(_In_ std::wstring const& ownerId) noexcept;
        seq::Track const* LanePlayer(_In_ std::wstring const& ownerId) const;
        std::wstring LaneName(_In_ seq::AutomationLane const& lane, _In_opt_ seq::Track const* player) const;
        std::wstring LaneDescription(_In_ seq::Track const& track, _In_ seq::AutomationLane const& lane) const;
        std::wstring LaneValueText(_In_ seq::AutomationLane const& lane, _In_ uint32_t value) const;
        std::optional<uint32_t> PlayingLaneValue(_In_ seq::Track const& track, _In_ seq::AutomationLane const& lane, _In_ int64_t tick) const;
        void UpdateLaneChips(_In_ int64_t tick) noexcept;
        void ToggleLanes(_In_ std::wstring const& trackId) noexcept;
        // A lane someone picked in the dialog, for a pattern's event lane rather than a lane of
        // automation: the target, its number, the channel and the name.
        struct PickedLane
        {
            seq::LaneTarget Target{ seq::LaneTarget::Controller };
            uint16_t Number{ 0 };
            uint8_t Channel{ 0 };
            std::wstring Name{};
        };

        // With picked set, the dialog for a clip hands the choice to it instead of adding a lane of
        // automation. A clip editor that asks passes its own context: its track, not whichever
        // editor was used last, decides whether the dialog asks for a channel.
        void ShowAddLaneDialog(_In_ std::wstring const& trackId, _In_ std::function<void(PickedLane const&)> picked = {}, _In_ std::optional<seq::EditorContext> invoking = std::nullopt);
        seq::CommandResult EditLanes(_In_ std::wstring const& trackId, _In_ std::wstring const& name, _In_ std::function<void(std::vector<seq::AutomationLane>&)> const& edit);
        void RenameLane(_In_ std::wstring const& trackId, _In_ std::wstring const& laneId);
        void ShowLaneRowMenu(_In_ std::wstring const& trackId, _In_ std::wstring const& laneId, _In_ std::optional<seq::LanePoint> addAt, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        void ShowLanePointMenu(_In_ std::wstring const& trackId, _In_ std::wstring const& laneId, _In_ size_t index, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        void ShowTempoPointMenu(_In_ size_t index, _In_ xaml::UIElement const& anchor, _In_ foundation::Point point);
        void AddTempoMenuItems(_In_ controls::MenuFlyout const& menu, _In_ int64_t tick);

        // Lines, curves and LFO shapes on a lane (MainWindowLaneShapes.cpp). A track's lane is
        // shaped over the loop range, and a clip's own lane over the whole clip.
        struct LaneShapeSpan
        {
            int64_t From{ 0 };
            int64_t To{ 0 };

            // How far apart the device takes ramp steps at the fastest tempo, or 0 when unknown.
            int64_t DeviceStepTicks{ 0 };
            bool WholeClip{ false };
        };

        std::optional<LaneShapeSpan> LaneShapeSpanFor(_In_ std::wstring const& ownerId) const;
        std::optional<std::pair<std::wstring, std::wstring>> ShapeCommandLane(_In_ xaml::XamlRoot const& root) const;
        void AddLaneShapeItems(_In_ controls::MenuFlyout const& menu, _In_ std::wstring const& ownerId, _In_ std::wstring const& laneId);
        void RunLaneShapeCommand(_In_ bool fill, _In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        void ShowLaneShapeDialog(_In_ bool fill, _In_ std::wstring const& ownerId, _In_ std::wstring const& laneId, _In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;

        // The lyrics track (MainWindowLyrics.cpp).
        xaml::UIElement MakeLyricsHeader(_In_ seq::ArrangeRow const& row);
        void AddLyricsMenuItems(_In_ controls::MenuFlyout const& menu);

        // ---- the Key and chords row (MainWindowHarmony.cpp) ----

        struct HarmonyHit
        {
            bool KeyBand{ false };
            size_t Index{ SIZE_MAX };       // the key or chord under the pointer
            bool OnRightEdge{ false };      // a chord's end, to change its length
            bool OnAddChord{ false };
        };

        enum class HarmonyDragKind : uint8_t { None, MoveChord, ResizeChord, MoveKey, SweepChords };

        struct HarmonyDrag
        {
            HarmonyDragKind Kind{ HarmonyDragKind::None };
            bool Pinned{ true };
            bool Moved{ false };
            size_t Index{ SIZE_MAX };
            double StartX{ 0 };
            int64_t OriginalTick{ 0 };
            int64_t OriginalLength{ 0 };
            std::optional<seq::HarmonyTrack> Before{};

            // Several selected chords moving together, and how far.
            std::vector<size_t> Group{};
            int64_t GroupTicks{ 0 };

            // A drag along empty space picks the chords it touches.
            int64_t SweepFrom{ 0 };
            int64_t SweepTo{ 0 };
            std::optional<uint32_t> AddChordPointer{};
        };

        // ---- several chords, and chords on the clipboard (MainWindowChordClipboard.cpp, design section 42) ----
        // The selection is m_selectedChord plus the chords starting at m_chordSelectionTicks, while
        // m_selectedChord is still the chord at m_chordSelectionAnchorTick. Anything that picks
        // one chord or none by setting m_selectedChord leaves the rest behind that way.
        std::vector<size_t> SelectedChordIndices() const;
        bool IsChordSelected(_In_ size_t index) const;
        void SetChordSelection(_In_ std::vector<size_t> const& indices, _In_ size_t primary) noexcept;
        void ClearChordSelection() noexcept;
        bool OnChordRowPressed(_In_ bool pinned, _In_ HarmonyHit const& hit, _In_ foundation::Point position, _In_ input::PointerRoutedEventArgs const& args);
        std::vector<size_t> ChordDragGroup(_In_ HarmonyHit const& hit);
        void DragChordRow(_Inout_ HarmonyDrag& drag, _In_ int64_t ticks, _In_ int64_t grid);
        bool FinishChordRowDrag(_Inout_ HarmonyDrag& drag);
        void SelectChordForMenu(_In_ size_t index);
        bool ChordRowTakesClipboard() const noexcept;
        bool OnChordClipboardKey(_In_ winrt::Windows::System::VirtualKey key) noexcept;
        bool OnChordRowKey(_In_ winrt::Windows::System::VirtualKey key) noexcept;
        seq::CommandResult SelectAllChords(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        seq::CommandResult DeleteSelectedChords(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        winrt::fire_and_forget CopySelectedChordsAsync(_In_ bool cut, _In_ seq::CommandCompletion complete = {}, _In_ std::optional<seq::CommandContext> captured = std::nullopt);
        winrt::fire_and_forget PasteChordsAsync(_In_ int64_t tick, _In_ seq::CommandCompletion complete = {}, _In_ std::optional<seq::CommandContext> captured = std::nullopt, _In_ seq::PasteFormat format = seq::PasteFormat::Automatic);
        void AddChordClipboardMenuItems(_In_ controls::MenuFlyout const& menu, _In_ int64_t tick);

        std::vector<int64_t> m_chordSelectionTicks{};
        int64_t m_chordSelectionAnchorTick{ -1 };

        // The Key and chords row was clicked last, so Ctrl+A, Ctrl+C, Ctrl+X and Ctrl+V are for it.
        bool m_harmonyRowActive{ false };

        std::optional<seq::AddChordBlock> ChordPlaceholder() const;
        HarmonyHit HitTestHarmony(_In_ seq::ArrangeRow const& row, _In_ float top, _In_ foundation::Point point) const;

        // Whether a press here would drag a chord's end, so the pointer can say so before the press.
        bool IsOverChordEnd(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ foundation::Point point, _In_ winrt::Windows::System::VirtualKeyModifiers modifiers) const;
        xaml::UIElement MakeHarmonyHeader(_In_ seq::ArrangeRow const& row);
        seq::CommandResult ShowHarmonyRow() noexcept;
        seq::CommandResult HideHarmonyRow() noexcept;
        bool KeyAndChordsShown() const noexcept { return m_doc.Harmony && !m_doc.Harmony->Hidden; }
        seq::CommandResult EditHarmony(_In_ winrt::hstring const& undoName, _In_ std::function<void(seq::HarmonyTrack&)> const& edit, _In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void OnHarmonyPressed(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ input::PointerRoutedEventArgs const& args);
        void OnHarmonyDragMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnHarmonyDragReleased();
        void OnHarmonyDoubleTapped(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ foundation::Point point, _In_ int64_t tick);
        void AddHarmonyMenuItems(_In_ controls::MenuFlyout const& menu, _In_ seq::ArrangeRow const& row, _In_ bool pinned, _In_ foundation::Point point, _In_ int64_t tick);
        // Adds a chord in the bar a tick is in, a bar long, and selects it: the key's tonic chord, or
        // the root, type and bass of use. It never covers a chord that ends at or before the tick:
        // after one that ends partway through the bar, it starts there and runs to the bar line.
        // With a length, it's exactly at the tick and that long instead (Step entry). Either way it
        // stops at the next chord. One undo step either way.
        void AddChordAt(_In_ int64_t tick, _In_ std::optional<seq::ChordEvent> const& use = std::nullopt, _In_ std::optional<int64_t> length = std::nullopt) noexcept;
        void AddKeyAt(_In_ int64_t tick) noexcept;
        seq::CommandResult DeleteSelectedHarmony(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        std::vector<winrt::hstring> const& KeyScaleNames();

        // ---- the Chords and Key windows (MainWindowChords*.cpp, chord-editor-proposal.md) ----
        // Two floating panes that open together as tabs: Chords edits the chord selected on the Key
        // and chords row, and Key the key change. MainWindowChords.cpp: both windows' frames, and
        // Chords' top and the chords in the key. Builder is in MainWindowChordsBuilder.cpp, the Map in
        // MainWindowChordsMap.cpp, Progressions in MainWindowChordsProgressions.cpp, the Key window
        // in MainWindowChordsKey.cpp, hearing chords in MainWindowChordsHearing.cpp, and MIDI input
        // in MainWindowChordsMidiInput.cpp.
        xaml::UIElement CreateChordsPane();
        xaml::UIElement CreateKeyPane();
        seq::CommandResult OpenChordsPane() noexcept;
        seq::CommandResult OpenKeyPane() noexcept;

        // Opens one of the two, focused. With neither open, both open together, this one in front.
        seq::CommandResult OpenHarmonyPane(_In_ ChordsPaneKind kind) noexcept;
        std::shared_ptr<ChordsPane> const& ChordsPaneOf(_In_ ChordsPaneKind kind) const noexcept;
        void BuildChordsContent();
        void BuildKeyContent();
        void RestyleChordsPane() noexcept;

        // A handler for one of the window's controls: runs action only while the window it was made
        // for is still the one shown, and logs anything it throws.
        std::function<void()> ChordsHandler(_In_ std::function<void(MainWindow&)> action, _In_ ChordsPaneKind kind = ChordsPaneKind::Chords);

        // Updates both windows after the row, the selection, a setting or the theme changes. Queued
        // at low priority and coalesced, so the many calls while dragging cost one update. rebuild
        // draws the views again even when what they show hasn't changed.
        void QueueChordsPaneUpdate(_In_ bool rebuild = false) noexcept;
        void UpdateChordsPane(_In_ bool rebuild) noexcept;
        void UpdateKeyPane(_In_ bool rebuild) noexcept;

        // When the row's selection moves to another chord or key change, the window that edits it
        // comes to the front, if the two are tabs in the same place.
        void BringHarmonyPaneForward() noexcept;

        // What the Chords window shows: the row's selection, or the chord at the playhead while the
        // song plays with Follow playback on. A key change alone shows no chord, at the key change.
        seq::ChordsTarget ChordsPaneTarget() const;

        // What the Key window shows: the key change selected, or the one at the Chords window's chord.
        seq::ChordsTarget KeyPaneTarget() const;

        // Where the Chords window adds a chord when none is selected: at the key change when only
        // that's selected, or right after the last chord.
        int64_t ChordsPanePlace() const;

        // The key at the window's chord or place, if any.
        std::optional<seq::KeyChange> ChordsPaneKey() const;

        // The window's chord, or the chord a pick would add when no chord is selected.
        std::optional<seq::ChordEvent> ChordsPaneChord() const;

        // Puts a chord's root, type and bass in the window's chord, or adds it after the last chord
        // when no chord is selected. "N.C." (noChord) removes the chord. One undo step. With Step
        // entry on, a whole chord (not Builder's root, type or bass alone) then moves the window on
        // to the next chord (MoveChordsPaneOn).
        void UseChordFromPane(_In_ seq::ChordEvent const& chord, _In_ bool noChord = false, _In_ bool wholeChord = true) noexcept;

        // Step entry: the next chord, or, after the last one, no chord, so the next pick adds one
        // the same length after it.
        void MoveChordsPaneOn() noexcept;

        // What fits' Use: puts a chord in the place after the window's chord, in the chord there or
        // a new one the same length, and moves the window to it. With no chord selected, it's added
        // as a pick would be.
        void UseNextChordFromPane(_In_ seq::ChordEvent const& chord) noexcept;
        void UseKeyFromPane(_In_ uint8_t root, _In_ seq::ScaleKind scale) noexcept;
        void StepChordsPane(_In_ bool forward) noexcept;
        void StepKeyPane(_In_ bool forward) noexcept;
        void SplitChordFromPane() noexcept;
        void DeleteFromChordsPane() noexcept;
        void DeleteKeyFromPane() noexcept;
        void UseChordsPad(_In_ size_t pad) noexcept;
        void ReadChordsTypeBox() noexcept;
        void UseChordsTypeBox() noexcept;
        void BuildChordsTop();
        void BuildChordsCard(_In_ ChordsPane& pane);
        void BuildChordsOverlay(_In_ ChordsPane& pane);
        void BuildChordsPads();
        void UpdateChordsCard(_In_ ChordsPane& pane, _In_ seq::ChordsTarget const& target);
        void UpdateChordsPads();
        void UpdateChordsOverlay(_In_ ChordsPane& pane, _In_ seq::ChordsTarget const& target);
        void ShowChordsView(_In_ ChordsPaneKind kind);
        void FitChordsWheel(_In_ ChordsPaneKind kind) noexcept;
        static winrt::hstring KeySignatureWords(_In_ midiapp::MusicKey const& key);
        xaml::FrameworkElement BuildChordsBuilder();
        xaml::FrameworkElement BuildChordsKeyView();
        xaml::FrameworkElement BuildNoKeyView();

        // The Map view (MainWindowChordsMap.cpp): the wheel in Chords mode, and the chords that
        // could go at the window's place, from safe to adventurous, each with why it fits.
        xaml::FrameworkElement BuildChordsMap();

        // Where the Chords window's chord goes, for the suggestions: the key, the chords either
        // side, the chord there now, and its bar.
        midiapp::ChordPlace ChordsMapPlace() const;

        // The ring on the Map's wheel around the chord the song is playing.
        void ShowChordsMapPlaying() noexcept;

        // The Progressions view (MainWindowChordsProgressions.cpp): the progression the chords so
        // far start, the known progressions drawn in the key, and Fill and Suggest.
        xaml::FrameworkElement BuildChordsProgressions();
        void SaveSelectedProgression(_In_ xaml::XamlRoot const& root) noexcept;

        // The song's chords up to the window's chord, or before where a pick would add one, the
        // last 12 at most: what What fits reads.
        std::vector<seq::ChordEvent> ChordsSoFar() const;

        // The colors both windows' wheels use, from the window's own theme.
        midiapp::ChordWheelColors ChordsWheelColors();

        void FindKeysForChordsPane() noexcept;
        media::Brush ChordsBrush(_In_ wchar_t const* key) const;
        winrt::hstring ChordFunctionText(_In_ midiapp::ChordFunction function) const;
        winrt::hstring ChordOutsideKeyText() const;

        // Hearing chords in the window (section 7 of the proposal), on Default output, softer than
        // the tracks. Nothing plays while the song plays or records.
        bool ChordsMayPlay() const noexcept;
        void SoundChord(_In_ std::vector<uint8_t> const& notes) noexcept;
        void HearChord(_In_ seq::ChordEvent const& chord) noexcept;
        void PlayChordSteps(_In_ std::vector<seq::ChordEvent> steps, _In_ std::chrono::milliseconds length, _In_ bool fromPointing = false) noexcept;

        // A progression, one chord a beat at the song's tempo.
        void HearProgression(_In_ std::vector<seq::ChordEvent> const& chords, _In_ bool fromPointing = false) noexcept;
        void HoldChord(_In_ std::optional<seq::ChordEvent> const& chord) noexcept;
        void PointAtChord(_In_ std::optional<seq::ChordEvent> const& chord) noexcept;
        void PointAtProgression(_In_ std::vector<seq::ChordEvent> const& chords) noexcept;
        void StopChordsPreview() noexcept;
        void WireChordHearing(_In_ controls::Control const& control, _In_ std::function<std::optional<seq::ChordEvent>()> const& chordOf);
        void ShowChordsPlaying(_In_ int64_t tick) noexcept;

        // "A minor", spelled the way the key is.
        winrt::hstring KeyDisplayName(_In_ seq::KeyChange const& key);

        // Suggest: fills the empty bars from a tick (after the chord there, if any) with the first
        // suggestion each time. One undo step. SuggestStartTick is the selected chord, or the
        // playhead.
        void SuggestChords(_In_ int64_t from) noexcept;
        int64_t SuggestStartTick() const noexcept;

        // Fill uses the same steps as the selected card's preview. One undo step.
        void FillProgression(_In_ int64_t tick, _In_ std::vector<midiapp::ChordSuggestion> const& steps, _In_ size_t rate) noexcept;

        // MIDI input in the Chords window (MainWindowChordsMidiInput.cpp): while it's on and the
        // window is open, the keys held on any MIDI source are named in the type box.
        void StartChordListen() noexcept;
        void StopChordListen() noexcept;
        std::vector<std::wstring> ChordListenSources();
        void HearChordListen(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        void ChordListenHeard(_In_ uint64_t token, _In_ std::vector<uint8_t> const& keys) noexcept;

        // Default output in Settings: the device the Key and chords row plays on. Its own setting,
        // or the General MIDI Synth when there's none. Empty when neither is there.
        seq::EndpointRef DefaultOutput() const;

        // Whether a device is the General MIDI Synth. It plays the notes it's sent and doesn't use
        // clock, start and stop, song position or tempo, so the sequencer never sends it those:
        // clock to it made playback lag (#1324; Pete, November 1 2026).
        bool IsSynthEndpoint(_In_ seq::EndpointRef const& endpoint) const;

        // Where the row's chords go while Play chords is on and there are chords; empty otherwise.
        seq::EndpointRef ChordsDestination() const;

        // The sequence as the engine plays it: the document, plus a track for the row's chords
        // when Play chords is on.
        std::shared_ptr<seq::Sequence const> PlayableSequence() const;
        xaml::UIElement MakeDefaultOutputSetting();

        // Copy chords to new track on the row's menu: every chord as one notes clip on a new
        // track on Default output. One undo step.
        void CopyChordsToNewTrack() noexcept;

        // Ask an AI assistant on the Key and chords row (MainWindowChordAssistant.cpp): the
        // prompt, the dialog that reads the answer back, and putting the song on the row and the
        // tags, in place of what's there or from the playhead. One undo step.
        winrt::hstring BuildSongPrompt();
        winrt::hstring DescribeSongProblem(_In_ seq::SongReadResult const& result);
        // Ask an AI assistant (harmony.askAssistant), in the window or floating host the command
        // came from.
        void ShowSongAssistant(_In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        seq::CommandResult ApplySongPlan(_In_ seq::SongPlan const& plan, _In_ int64_t start, _In_ bool replace) noexcept;
        xaml::UIElement MakeAssistantSetting();
        void ShowLyricsEditor();
        void ShowLyricsEditor(_In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        seq::CommandResult ApplyLyrics(_In_ std::optional<seq::LyricsTrack> lyrics, _In_ std::wstring const& undoName);
        void UpdateLyricsBar() noexcept;
        // The sets of words the lyrics row and bar show, top to bottom: the main words, then each
        // other set turned on in the lyrics menu. Just the main words when there are no lyrics.
        std::vector<size_t> LyricBandsShown();
        std::vector<winrt::hstring> LyricBandLabels(_In_ std::vector<size_t> const& bands);

        // About this sequence (MainWindowProvenance.cpp).
        // ---- the Meter row (MainWindowMeterRow.cpp) ----

        struct MeterDrag
        {
            bool Active{ false };
            bool Pinned{ true };
            bool Moved{ false };
            size_t Index{ SIZE_MAX };
            double StartX{ 0 };
            int64_t ToBar{ 0 };
            int64_t ToTick{ 0 };
        };

        void ShowMeterRow(_In_ bool show) noexcept;
        xaml::UIElement MakeMeterHeader(_In_ seq::ArrangeRow const& row);
        size_t HitTestMeter(_In_ foundation::Point point) const noexcept;
        void OnMeterPressed(_In_ bool pinned, _In_ input::PointerRoutedEventArgs const& args);
        void OnMeterDragMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnMeterDragReleased() noexcept;
        void OnMeterDoubleTapped(_In_ foundation::Point point, _In_ int64_t tick);
        seq::CommandResult DeleteSelectedMeter(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void AddMeterMenuItems(_In_ controls::MenuFlyout const& menu, _In_ foundation::Point point, _In_ int64_t tick);

        void ShowSequenceInfo(_In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        void ShowSequenceInfoImpl(_In_ xaml::XamlRoot const& root, _In_ std::optional<seq::CommandContext> context, _In_ seq::CommandCompletion complete);
        void StampProvenance() noexcept;
        void PromptForTempo(_In_ int64_t tick, _In_ std::optional<size_t> index);
        void PromptForMeter(_In_ int64_t bar);
        void ShowTempoFlyout(_In_ xaml::FrameworkElement const& anchor);
        seq::CommandResult DeleteSelectedAutomationPoint(_In_ std::optional<seq::CommandContext> context = std::nullopt) noexcept;
        void ClearAutomationSelection() noexcept;
        int64_t TickAtLaneX(_In_ double x) const noexcept;
        size_t HitTestLanePoint(_In_ seq::AutomationLane const& lane, _In_ float rowTop, _In_ float rowHeight, _In_ foundation::Point point) const noexcept;
        size_t HitTestTempoPoint(_In_ float rowTop, _In_ float rowHeight, _In_ foundation::Point point) const noexcept;
        bool OnAutomationPressed(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ input::PointerRoutedEventArgs const& args);
        bool OnTempoPressed(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ input::PointerRoutedEventArgs const& args);
        void OnPointDragMoved(_In_ input::PointerRoutedEventArgs const& args);
        void OnPointDragReleased();
        bool OnAutomationRightTapped(_In_ bool pinned, _In_ seq::ArrangeRow const& row, _In_ input::RightTappedRoutedEventArgs const& args);

        // ---- playback, devices and recording (MainWindowPlayback.cpp) ----
        winrt::fire_and_forget StartMidiAsync();
        void RefreshEndpoints() noexcept;
        winrt::fire_and_forget PrepareConnectionsAsync();
        seq::CommandResult ApplyEngineSettings() noexcept;
        seq::CommandResult SetLoop(_In_ bool on) noexcept;
        void Play(_In_ int64_t fromTick, _In_ seq::CommandCompletion complete = {}) noexcept;

        // Play, Space and the Stage view's Play: from the playhead, or from the start when Stop at
        // the end of the song is on and the playhead is at or past the end (#1390).
        void PlayFromPlayhead(_In_ seq::CommandCompletion complete = {}) noexcept;
        seq::CommandResult Stop() noexcept;
        void Silence() noexcept;
        seq::CommandResult SetPosition(_In_ int64_t tick) noexcept;

        // End, Page Up and Page Down (MainWindowTransportKeys.cpp).
        seq::CommandResult GoToTick(_In_ int64_t tick) noexcept;
        seq::CommandResult GoToSongEnd() noexcept;
        seq::CommandResult StepBar(_In_ bool forward) noexcept;

        // Which part of the window has the focus, and whether it takes a key the window's own
        // shortcuts would use (MainWindowKeyRouting.cpp, KeyRouting.h).
        seq::FocusedPart FocusedWindowPart() noexcept;
        seq::FocusedPart FocusedWindowPart(_In_ xaml::XamlRoot const& root) noexcept;
        bool FocusTakesWindowKey(_In_ winrt::Windows::System::VirtualKey key, _In_ bool control) noexcept;

        // Dragging the playhead, stepping it by the grid, typing where it goes, and stopping at
        // the end of the song (MainWindowPlayheadPosition.cpp).
        bool HitTestPlayheadHandle(_In_ foundation::Point point) const noexcept;
        void DragPlayhead(_In_ double x) noexcept;
        void FinishPlayheadDrag() noexcept;
        void StepPlayhead(_In_ bool forward) noexcept;
        void ShowPositionEntry() noexcept;
        void ShowPositionEntry(_In_ winrt::Microsoft::UI::Xaml::XamlRoot root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        void ShowPositionEntryImpl(_In_ winrt::Microsoft::UI::Xaml::XamlRoot const& root, _In_ std::optional<seq::CommandContext> context, _In_ seq::CommandCompletion complete);
        void StopAtSongEndIfDue(_In_ int64_t previous) noexcept;
        void UpdateTransport() noexcept;
        void UpdateDisplays(_In_ int64_t tick) noexcept;
        seq::CommandResult StartRecording() noexcept;
        seq::CommandResult StopRecording() noexcept;
        seq::CommandResult CapturePlayed() noexcept;

        // Recording into a launcher slot: from the next launch point for the record length, then
        // the take loops straight away.
        enum class SlotTakeEnd : uint8_t { ReachedEnd, Early, Stopped };
        void StartSlotRecording(_In_ std::wstring const& trackId, _In_ size_t scene) noexcept;
        void UpdateSlotRecording() noexcept;
        void FinishSlotRecording(_In_ SlotTakeEnd how) noexcept;
        std::optional<seq::SlotRecording> SlotRecordingView() const;
        void OnSourceMessage(_In_ std::wstring const& endpointId, _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        void OnInputForward(_In_ std::wstring const& endpointId, _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_ seq::ScriptValues const& run, _In_ bool scripted) noexcept;
        void OnTrackForward(_In_ std::wstring const& endpointId, _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_ seq::ScriptTrackSelection tracks) noexcept;
        std::shared_ptr<seq::SequencerMidiScript> EnsureMidiScript(_In_ seq::ScriptPlacement placement, _In_ std::wstring const& id,
            _In_ bool replace = false, _In_ midiscript::OnError onError = midiscript::OnError::Drop);
        void PrepareTrackScripts();
        void RemoveMidiScript(_In_ seq::ScriptPlacement placement, _In_ std::wstring const& id);
        void StopSongScripts() noexcept;
        void ServiceMidiScripts() noexcept;
        winrt::fire_and_forget RefreshRunningScriptsAsync();
        void PrepareInputScripts(_Inout_ std::vector<std::wstring>& sources, _Inout_ std::map<std::wstring, uint16_t>& listensTo);
        winrt::fire_and_forget CheckInputScriptsAsync();
        winrt::fire_and_forget ChooseInputScriptAsync(_In_ xaml::XamlRoot root);
        winrt::Windows::Foundation::IAsyncAction CheckScriptDraftAsync(_In_ xaml::XamlRoot root, _In_ std::wstring name,
            _In_ seq::MidiScriptSource source, _In_ seq::ScriptPlacement placement);
        void AddTrackScriptPicker(_In_ controls::StackPanel const& panel);
        winrt::fire_and_forget EditTrackScriptAsync(_In_ xaml::XamlRoot root, _In_ std::wstring id);
        winrt::fire_and_forget ShowMidiScriptConsoleAsync(_In_ xaml::XamlRoot root);
        void ApproveAuthoredScript(_In_ seq::MidiScriptSource const& source);
        void OnFollowedClock(_In_ uint64_t timestamp, _In_ uint32_t word0) noexcept;
        void OnFollowedTransport() noexcept;
        void UpdateEchoRoutes() noexcept;
        // Sends in the protocol the destination group speaks. A timestamp of 0 sends at once; a
        // later one is held by the service until then.
        void SendNow(_In_ seq::TrackDestination const& destination, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount, _In_ uint64_t timestamp = 0) noexcept;
        void AuditionNote(_In_ uint8_t note, _In_ bool on) noexcept;

        void StartSongPreview(_In_ double x) noexcept;
        void MoveSongPreview(_In_ double x) noexcept;
        void StopSongPreview() noexcept;
        void StopAllPreviews() noexcept;
        void SendPreviewVoice(_In_ seq::PreviewVoice const& voice, _In_ bool on) noexcept;
        void LaunchKeyboard(_In_ std::wstring const& endpointId, _In_ uint8_t group, _In_ int8_t channel, _In_ std::wstring const& programsFromId = {}, _In_ uint8_t programsGroup = 0) noexcept;
        void ShowMetronomeFlyout();

        // ---- live transpose (MainWindowTranspose.cpp, design section 66) ----
        void UpdateLiveTransposeButton() noexcept;
        void ShowLiveTransposeMenu();
        void SetLiveTransposeOn(_In_ bool on) noexcept;
        void SetTransposeTakesEffect(_In_ seq::TransposeTakesEffect when) noexcept;
        void BackToNoTranspose() noexcept;
        void SetTrackTranspose(_In_ std::wstring const& trackId, _In_ bool on) noexcept;

        // By scale steps (design section 70): the PC's choice, whether the keyboard moves the music
        // that way now, and an amount as it reads at the playhead, counted in the scale there.
        void SetTransposeMode(_In_ seq::TransposeMode mode) noexcept;
        bool TransposesByScaleSteps() const;
        std::wstring LiveTransposeAmountNow(_In_ int32_t amount) const;

        // What a track's T says: its name, and the amount while it's moving notes.
        winrt::hstring TransposeFlagName(_In_ seq::Track const& track) const;

        // The Key and chords row header's key: as written, or "Playing in F major (+5)" while
        // playback moves the music.
        winrt::hstring HarmonyHeaderKeyText(_In_ seq::KeyChange const& key);

        // ---- chords from the keyboard (MainWindowLiveChords.cpp, design section 69) ----
        // Rebuilds the headers when the chord from the keyboard, or whether it plays, changes.
        void UpdateLiveChordShown() noexcept;
        void BackToRowChords() noexcept;

        // "Playing C/E from the keyboard" for the Key and chords row header, or empty.
        winrt::hstring LiveChordHeaderText() const;

        // ---- record performance (MainWindowPerformance.cpp, design section 68) ----
        // On while stopped, it starts at the next Play; on while playing, it starts now. Off
        // while recording saves what was recorded.
        seq::CommandResult SetRecordPerformance(_In_ bool on) noexcept;

        // What the engine and the input threads put in the tap, into the recording; at Stop,
        // the file. Then the status bar, and about every second, the working file.
        void DrainPerformance() noexcept;
        void UpdatePerformanceStatus() noexcept;
        void BeginPerformance(_In_ uint64_t startTimestamp);
        void EndPerformance(_In_ uint64_t stopTimestamp) noexcept;
        void FlushPerformance() noexcept;

        // Echo and mixer moves go out from the window, so they go in from here. Any thread.
        void TapPerformance(_In_ std::wstring const& trackId, _In_ seq::TrackDestination const& destination, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

        // Where recordings go: the folder in Settings, or Documents\Windows MIDI Sequencer\Performances.
        std::wstring PerformanceFolderPath() noexcept;
        std::wstring UsualPerformanceFolder();
        // Shows the folder picker in root. nullopt: nothing was picked, or the picker reported why.
        std::optional<std::wstring> PickPerformanceFolder(_In_ xaml::XamlRoot const& root, _In_ std::wstring const& chosen);

        // A recording the app didn't finish, such as when the PC stopped: finish it or discard it.
        winrt::fire_and_forget OfferUnfinishedPerformancesAsync();

        // The window is closing: the recording is saved now, while there's time.
        void FinishPerformanceAtClose() noexcept;

        // ---- the stage view (MainWindowStage.cpp, design section 73) ----
        // A full-window view for playing live, over the rest of the window. Esc or F11 leaves.
        void ShowStageView(_In_ bool show) noexcept;
        void BuildStageView();
        void RebuildStagePads() noexcept;
        void LayOutStagePads() noexcept;
        void StyleStagePad(_In_ size_t scene, _In_ int32_t state);

        // What it shows, from the engine and the window. Cheap and does nothing while it's hidden,
        // so it's called from wherever those change. Rebuild makes the pads again, for new scenes
        // or colors.
        void UpdateStageView(_In_ bool rebuild = false) noexcept;
        void OnStagePreviewKeyDown(_In_ input::KeyRoutedEventArgs const& args) noexcept;

        // The window's shortcuts that still work in the stage view: the transport's, not editing.
        static bool StageKeepsShortcut(_In_ winrt::Windows::System::VirtualKey key, _In_ bool control) noexcept;

        // Places for later parts of the stage view to add their buttons (design section 73): a
        // strip under the pads, and a panel beside them. Each is hidden while it's empty; call
        // UpdateStageSlots after adding to or removing from one. They're made on first use, so
        // they can be filled before the stage view is first shown.
        controls::StackPanel StageEffectsStrip();
        controls::StackPanel StageSidePanel();
        void UpdateStageSlots() noexcept;

        // ---- performance effects (MainWindowEffects.cpp, design section 74) ----
        // The buttons, in the stage view's strip and the effects pane. Each is held by the
        // pointer, or by Space or Enter (byKey); a screen reader's Invoke turns it on until it's
        // invoked again. HoldEffect is what every place that holds one calls.
        void FillStageEffectsStrip();
        xaml::UIElement CreateEffectsPane();
        controls::Button MakeEffectButton(_In_ seq::PerformanceEffect effect, _In_ seq::EffectSource source, _In_ bool forStage);
        void HoldEffectButton(_In_ size_t index, _In_ controls::Button const& expected, _In_ bool held, _In_ bool byKey) noexcept;
        void InvokeEffectButton(_In_ size_t index, _In_ controls::Button const& expected) noexcept;
        void HoldEffect(_In_ seq::PerformanceEffect effect, _In_ seq::EffectSource source, _In_ bool held) noexcept;
        void ReleaseEffects(_In_ seq::EffectSource source) noexcept;
        void UpdateEffectButtons() noexcept;

        // A track's Effects switch: whether Repeat, Half time and Fill act on it. One undo step.
        void SetTrackEffects(_In_ std::wstring const& trackId, _In_ bool on) noexcept;

        // ---- momentary mute and solo, and mute groups (MainWindowMuteGroups.cpp, design section 76) ----
        // AttachMomentaryFlag makes an M or S button click as before when pressed briefly, and hold
        // the switch the other way round while pressed longer, by pointer, finger, Space or Enter.
        // HoldTrackFlag is what every place that holds one calls. Holds are never saved or undone.
        void AttachMomentaryFlag(_In_ primitives::ToggleButton const& toggle, _In_ std::wstring const& trackId, _In_ wchar_t flag, _In_ seq::MomentarySource source);
        void HoldTrackFlag(_In_ std::wstring const& trackId, _In_ wchar_t flag, _In_ seq::MomentarySource source, _In_ bool held) noexcept;
        void ReleaseHeldMuteSolo(_In_ seq::MomentarySource source) noexcept;
        void ClickTrackFlag(_In_ std::wstring const& trackId, _In_ wchar_t flag) noexcept;
        void ShowHeldMuteSolo() noexcept;

        // Space on a focused track switch (M, S, R, T, I, E or W) plays and stops, as it does
        // everywhere else, instead of clicking the switch. Enter still clicks it.
        void PassSpaceToTransport(_In_ primitives::ToggleButton const& toggle);

        // Hides the words on Capture, Stage and MIDI Mixer, in that order, when the transport is
        // too narrow for everything (the setlist bar takes room too). Their names stay for UIA.
        void FitTransport() noexcept;

        // The track's mute group, in Track setup and on its mixer strip. Each change is an undo step.
        void FillMuteGroupChoices(_In_ controls::ComboBox const& combo, _In_ uint8_t selected);

        // Keep played notes in (design section 78, MainWindowKeepNotes.cpp).
        void FillKeepNotesChoices(_In_ seq::KeepNotesIn selected);

        // On the input thread: the key and chord a note played now lands in, when any track
        // keeps its notes in one. Takes the engine's lock, so never under m_inputLock.
        std::optional<seq::PlayedHarmony> PlayedHarmonyFor(_In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) const noexcept;
        void UpdateKeepingNotes() noexcept;
        void SetTrackMuteGroup(_In_ std::wstring const& trackId, _In_ uint8_t group) noexcept;

        // ---- Intensity and Variation (MainWindowIntensity.cpp, design section 75) ----
        // A slider for each: upright in the mixer's strip at the end, big in the stage view's side
        // panel. Setting one changes the sequence without an undo step; the engine hears
        // Intensity at once and Variation a few times a second at most.
        xaml::FrameworkElement MakeIntensityControl(_In_ bool variation, _In_ bool forStage);
        xaml::UIElement MakeMixerIntensityStrip();
        xaml::UIElement MakeIntensityStrip(_In_ bool forStage);
        xaml::FrameworkElement MakeStartupLevelRow(
            _In_ winrt::hstring const& name,
            _In_ winrt::hstring const& value,
            _In_ double level,
            _In_ bool fromCenter,
            _In_ winrt::hstring const& spoken);
        void FillStageIntensity();
        void SetIntensity(_In_ int32_t percent) noexcept;
        void SetVariation(_In_ int32_t percent) noexcept;

        // Intensity or Variation by its controller target id. False for any other target.
        bool SetSequenceControl(_In_ std::wstring_view target, _In_ int32_t value) noexcept;
        void SequenceControlsChanged() noexcept;
        void CatchUpVariation() noexcept;
        void UpdateIntensityControls() noexcept;

        // A track's I, in the mixer and in Track setup, and a generator's Variation switch.
        void SetTrackFollowsIntensity(_In_ std::wstring const& trackId, _In_ bool on) noexcept;

        // ---- live tempo (MainWindowLiveTempo.cpp, design section 77) ----
        // Tempo to…, Back to song tempo, Half tempo and Double tempo, in the tempo display's
        // flyout and in the stage view's side panel. Only Tempo to… with Write it into the song
        // changes the sequence (one undo step); the rest is a live change the engine plays.
        void AppendLiveTempoControls(_In_ controls::StackPanel const& panel, _In_ controls::Flyout const& flyout);
        void FillStageLiveTempo();
        winrt::fire_and_forget PromptForTempoRamp(_In_ xaml::FrameworkElement origin);
        void SetTempoScale(_In_ seq::TempoScale scale) noexcept;
        void BackToSongTempo() noexcept;
        void WriteTempoRampIntoSong(_In_ double beatsPerMinute, _In_ int32_t bars) noexcept;

        // The tempo heard at a tick: the engine's while playing, the song's with Half tempo or
        // Double tempo while stopped.
        double TempoNow(_In_ int64_t tick) noexcept;
        void UpdateLiveTempoDisplay() noexcept;

        // ---- playback speed and the transport buttons (MainWindowTransportSpeed.cpp, MainWindowTransportKeys.cpp) ----
        // The speed is the live tempo's scale, a percent of the song's tempo. The Speed button's
        // flyout, and the Slower, Faster and Normal speed commands, change it from the next beat.
        // None of it is saved. Previous bar, Next bar and Go to end go through the same commands as
        // their keys and menu items, and their tips show the keys in use. Their click handlers,
        // and the Speed button's, are with the other transport handlers above.
        seq::CommandResult StepPlaybackSpeed(_In_ int32_t steps) noexcept;
        seq::CommandResult SetPlaybackSpeed(_In_ seq::TempoScale scale) noexcept;
        void UpdateSpeedDisplay() noexcept;
        void ShowSpeedFlyout(_In_ xaml::FrameworkElement const& anchor);
        void RefreshTransportShortcutTips() noexcept;
        winrt::weak_ref<controls::Slider> m_speedSlider{};
        winrt::weak_ref<controls::TextBlock> m_speedFlyoutText{};
        bool m_speedSliderSyncing{ false };

        // ---- setlists (MainWindowSetlist.cpp, design section 79) ----
        // File > Setlist…, the transport's setlist bar and the stage view's card. Next and
        // Previous load a song only once the music stops; the next one is read ahead of time.
        struct SetlistWindowState;
        struct SetlistSwitchTarget;
        struct SetlistDialogState;
        SetlistWindowState& SetlistState();
        winrt::fire_and_forget ShowSetlistDialog(_In_ std::shared_ptr<SetlistDialogState> origin);
        void ShowSetlist(_In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ seq::CommandCompletion complete) noexcept;
        void StepSetlist(_In_ bool forward) noexcept;
        void StepSetlistInRoot(_In_ bool forward, _In_ xaml::XamlRoot const& root) noexcept;
        void GoToSetlistEntry(_In_ std::shared_ptr<SetlistSwitchTarget const> const& target) noexcept;
        winrt::fire_and_forget SwitchToSetlistEntryAsync(_In_ std::shared_ptr<SetlistSwitchTarget const> target);
        winrt::Windows::Foundation::IAsyncOperation<bool> KeepWorkBeforeSwitchAsync(_In_ std::shared_ptr<SetlistSwitchTarget const> target);
        winrt::Windows::Foundation::IAsyncOperation<bool> WriteSequenceForSwitchAsync(_In_ std::wstring path);
        winrt::Windows::Foundation::IAsyncOperation<bool> OpenSetlistFileAsync(_In_ std::wstring path, _In_ std::shared_ptr<SetlistDialogState> origin);
        winrt::Windows::Foundation::IAsyncOperation<bool> SaveSetlistAsync(_In_ std::wstring path, _In_opt_ std::shared_ptr<seq::CommandResult> failure = {});
        winrt::fire_and_forget PreloadSetlistEntryAsync();
        std::optional<size_t> SetlistPlace() const noexcept;
        bool PlaysSetlistSong() const noexcept;
        void ApplySetlistTranspose() noexcept;
        void SetlistTransportChanged() noexcept;
        void SetlistStopAtSongEndIfDue(_In_ int64_t previous) noexcept;
        void UpdateSetlistViews() noexcept;
        void FillStageSetlist();
        std::vector<seq::RecentSequence> EditRecentSetlists(_In_ std::function<void(std::vector<seq::RecentSequence>&)> const& edit) noexcept;

        // ---- performance states (MainWindowPerformanceStates.cpp, design section 80) ----
        // Save state… and the list of states, in a flyout by the mixer and a card in the stage
        // view; a scene's state; remote control notes 110 to 117. A recall changes the tracks as
        // one undo step and sets the live values (transpose, Intensity, Variation) straight away,
        // at the next bar while playing or now. WatchStateRecalls runs with each frame and after a
        // launch: it recalls a launched scene's state where the scene takes over.
        controls::StackPanel MakeStatesPanel(_In_ bool forStage);
        void PromptToSaveState(_In_ xaml::XamlRoot const& root) noexcept;
        void SaveState(_In_ std::wstring const& name) noexcept;
        void UpdateStateToNow(_In_ std::wstring const& id) noexcept;
        void RenameState(_In_ std::wstring const& id, _In_ xaml::XamlRoot const& root) noexcept;
        void DeleteState(_In_ std::wstring const& id) noexcept;
        void RecallState(_In_ std::wstring const& id, _In_ bool now) noexcept;
        void RecallStateByNumber(_In_ size_t index) noexcept;
        void ApplyState(_In_ std::wstring const& id) noexcept;
        void WatchStateRecalls() noexcept;
        void ForgetStateRecalls() noexcept;
        void SetSceneState(_In_ size_t scene, _In_ std::wstring const& id) noexcept;
        controls::MenuFlyoutSubItem MakeSceneStateMenu(_In_ size_t scene);
        void FillStageStates();
        void UpdateStateViews() noexcept;
        std::wstring StateDisplayName(_In_ seq::PerformanceState const& state) const;

        // ---- the transpose source (MainWindowTransposeSource.cpp, design section 67) ----
        // Set transpose source…; back to Studio setup afterward when opened from there.
        void ShowSetTransposeSource(_In_ bool backToStudio);
        void ShowSetTransposeSource(_In_ xaml::XamlRoot const& root, _In_ seq::CommandContext context, _In_ bool backToStudio, _In_ seq::CommandCompletion complete) noexcept;

        // The choices in use: Set transpose source's while it's open, the PC's otherwise.
        seq::TransposeSourceSettings TransposeSourceInUse() const;

        // Tells the input thread which device's keys set the transpose. After the sources open.
        void UpdateTransposeRoute() noexcept;

        // On the input thread: true when the message was a transpose key, or Learn's key, and
        // goes no further.
        bool HearTransposeSource(_In_ std::wstring const& endpointId, _In_ uint64_t timestamp, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        bool HearTransposeLearn(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

        // Learn: waits for the first key on one device (on its group and channel, -1 any) or, with
        // an empty id, on any device that sends. Stops by itself after a while.
        void StartTransposeLearn(_In_ std::wstring const& endpointId, _In_ int8_t group, _In_ int8_t channel,
            _In_ std::function<void(std::wstring const&, seq::HeardNote const&)> heard, _In_ std::function<void()> ended) noexcept;
        void StopTransposeLearn() noexcept;
        void TransposeLearnHeard(_In_ uint64_t token, _In_ std::wstring const& endpointId, _In_ seq::HeardNote note) noexcept;
        std::vector<std::wstring> TransposeLearnSources();

        // Set transpose source's choices while it's open, and what shows a key tried on them, or
        // nothing once it closes.
        void TryTransposeSource(_In_ std::optional<seq::TransposeSourceSettings> const& trying, _In_ std::function<void(uint8_t)> tried) noexcept;

        // Studio setup's Transpose source cell: the channel, the no-transpose key, and a button
        // that calls open.
        xaml::FrameworkElement TransposeSourceCell(_In_ std::function<void()> open);

        // ---- live controllers, Freeze and New seed (MainWindowLiveControls.cpp, design section 72) ----
        void InitializeLiveControls() noexcept;

        // Right-click (or Shift+F10) on a setting: Learn controller and Forget controller, for the
        // clip the editor shows. Target is a GeneratorControls.h id, or an Intensity.h id for the
        // sequence's Intensity and Variation, whose clip id is empty.
        void AttachControllerMenu(_In_ xaml::UIElement const& element, _In_ std::wstring const& target, _In_ std::optional<ClipEditorWeak> pane = std::nullopt);
        void StartControllerLearn(_In_ std::wstring const& clipId, _In_ std::wstring const& target, _In_ std::optional<ClipEditorWeak> pane) noexcept;
        void StopControllerLearn(_In_ bool sayWhy) noexcept;
        void ForgetController(_In_ std::wstring const& clipId, _In_ std::wstring const& target) noexcept;
        void ControllerLearned(_In_ uint64_t token, _In_ std::wstring const& endpointId, _In_ bool remote, _In_ seq::HeardController heard) noexcept;

        // On the input thread: true when the message was Learn's or moved a setting, and
        // goes no further.
        bool HearControllerLearn(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        bool HearLiveControls(_In_ std::wstring const& endpointId, _In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

        // The remote control's messages, on the UI thread, before its own map.
        bool HearRemoteControls(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;

        // Tells the input thread which controllers move which settings. After each edit.
        void UpdateLiveControlRoutes() noexcept;
        std::vector<std::wstring> ControllerLearnSources();
        std::vector<std::pair<std::wstring, uint8_t>> LiveControlSources();

        // The moves the input thread kept, put into the sequence without an undo step; then the
        // engine, the panel and the timeline catch up, a few times a second at most.
        void ApplyLiveControls() noexcept;
        void CatchUpLiveControls() noexcept;

        // All the moves since the last step become one step, "Controller moves". The undo history
        // calls Record before any other edit, Undo or Redo. Commit records and shows it, for Stop
        // and for a rest while stopped.
        bool RecordLiveControlEdit() noexcept;
        void CommitLiveControlEdit() noexcept;

        // A new or opened sequence: nothing waits, nothing listens, nothing's frozen.
        void ForgetLiveControls() noexcept;

        std::vector<std::wstring> TrackGeneratorClips(_In_ std::wstring const& trackId) const;
        void FreezeTrack(_In_ std::wstring const& trackId, _In_ bool frozen) noexcept;
        bool TrackFrozen(_In_ std::wstring const& trackId) const;

        // ---- clock and sync: a Settings page (MainWindowClock.cpp) ----
        void ShowClockSettings();

        // draft is what the page's last build couldn't keep before it was drawn again, or null.
        std::shared_ptr<seq::SettingsStateContent> BuildClockSettingsPage(_In_ controls::StackPanel const& panel, _In_ std::shared_ptr<void> const& draft, _In_ std::function<void()> saved);
        std::wstring ClockSettingsShows();

        // ---- what Windows MIDI Services says about each device (MainWindowDevices.cpp) ----
        void ShowDeviceDetails(_In_ seq::EndpointRef const& endpoint, _In_ xaml::FrameworkElement const& anchor) noexcept;
        void AddDeviceProperties(_In_ controls::StackPanel const& host, _In_ controls::TextBlock const& kind, _In_ seq::DeviceProperties const& properties);
        std::vector<std::wstring> DeviceUses(_In_ seq::EndpointRef const& endpoint) const;
        controls::Image DevicePictureFor(_In_ seq::EndpointRef const& endpoint, _In_ double size) const;
        void SetDeviceToolTip(_In_ xaml::DependencyObject const& element, _In_ seq::EndpointRef const& endpoint) const;
        winrt::hstring DestinationToolTip(_In_ seq::Track const& track) const;

        // How often a lane's ramps go to the track's device, and why.
        winrt::hstring LaneIntervalToolTip(_In_ seq::Track const& track) const;
        void UpdateDeviceDescriptions() noexcept;
        void OpenMidiSettings() noexcept;

        // MIDI Monitor on a device, or on one of its groups. -1 is all of them.
        void LaunchMonitor(_In_ std::wstring const& endpointId, _In_ int32_t group) noexcept;

        // The same for two saved endpoints that mean the same device here.
        std::wstring EndpointKeyOf(_In_ seq::EndpointRef const& endpoint) const;

        // ---- what each device gets besides its notes: a Settings page (MainWindowStudio.cpp) ----
        void ShowStudioSetup();
        std::shared_ptr<seq::SettingsStateContent> BuildStudioSettingsPage(_In_ controls::StackPanel const& panel, _In_ std::function<void()> saved);
        std::wstring StudioSettingsShows();
        seq::StudioInputs StudioInputsNow();
        std::vector<seq::StudioRow> StudioRowsNow();

        // ---- groups turned off in Studio setup (MainWindowPorts.cpp) ----
        std::vector<seq::PortSwitch> SavedPortSwitches() const;

        // The groups of a device the sequencer doesn't play to, or doesn't record from, one bit each.
        uint16_t GroupsTurnedOff(_In_ seq::EndpointRef const& endpoint, _In_ bool playTo) const;

        // The groups a device sends on, one bit each: 0 when it isn't here for SourceGroupMask,
        // the first group for AnySourceGroups.
        uint16_t SourceGroupMask(_In_ seq::EndpointRef const& endpoint) const;
        uint16_t AnySourceGroups(_In_ seq::EndpointRef const& endpoint) const;
        bool DestinationTurnedOff(_In_ seq::TrackDestination const& destination) const;

        // True only when every group the track records from is turned off.
        bool SourceTurnedOff(_In_ seq::TrackSource const& source) const;

        // Leaves out the devices whose every group in use is turned off, and tells the output and
        // the sources which groups to drop. The maps say which groups each one is used on.
        void LeaveOutGroupsOff(
            _Inout_ std::vector<seq::EndpointRef>& destinations,
            _In_ std::map<std::pair<std::wstring, std::wstring>, uint16_t> const& sendsTo,
            _Inout_ std::vector<std::wstring>& sources,
            _In_ std::map<std::wstring, uint16_t> const& listensTo);

        // ---- the sound a track picks before it plays (MainWindowSound.cpp) ----
        bool IsGeneralMidiDevice(_In_ seq::EndpointRef const& endpoint) const;

        // The track's sound by name, or empty when it doesn't choose one.
        std::wstring SoundDisplayName(_In_ seq::Track const& track) const;

        // The track header's second line when it isn't armed: where it plays, then its sound
        // when it picks one. Its tooltip and name say the same in full.
        std::wstring HeaderDestinationText(_In_ seq::Track const& track) const;
        void SetHeaderSubToolTip(_In_ xaml::DependencyObject const& sub, _In_ seq::Track const& track, _In_ bool armed) const;

        // How many clips and events a track plays and a clip holds (MainWindowCounts.cpp).
        void SetTrackCountsToolTip(_In_ xaml::DependencyObject const& element, _In_ std::wstring const& trackId);
        winrt::hstring ClipCountsText(_In_ seq::Clip const& clip) const;
        void UpdateSoundSection() noexcept;
        void ShowSoundDialog();
        void FillSoundList(_Inout_ SoundDialogState& state);
        void ShowSoundCategories(_Inout_ SoundDialogState& state);
        void ShowSoundNumbers(_Inout_ SoundDialogState& state);
        void TrySound(_Inout_ SoundDialogState& state);
        winrt::fire_and_forget AskDeviceForSounds(_In_ std::shared_ptr<SoundDialogState> state);
        winrt::fire_and_forget AskDeviceForControllerNames(_In_ std::wstring trackId);
        void RefreshControllerNames();
        void OnDeviceSounds(_In_ std::wstring const& key, _In_ midiapp::ProgramListResult result, _In_ std::vector<midiapp::ProgramListEntry> entries) noexcept;

        // This app's MIDI-CI presence on a device, made the first time it's asked anything. Blocks
        // on the service: never call it on the UI thread.
        winrt::Windows::Devices::Midi2::CapabilityInquiry::MidiCapabilityInquirySession CiSessionFor(
            _In_ midi2::MidiSession const& midiSession, _In_ std::wstring const& endpointId, _In_ uint8_t group);
        void CloseCiLinks() noexcept;

        // ---- remote control and MIDI Glass (MainWindowRemote.cpp) ----
        winrt::fire_and_forget StartRemoteControlAsync();
        // Closing waits on the MIDI service: in the background when it's turned off, and right away
        // when the window closes, so it's gone before the process is.
        void StopRemoteControl(_In_ bool inBackground = false) noexcept;
        void OnRemoteMessage(_In_reads_(wordCount) uint32_t const* words, _In_ uint8_t wordCount) noexcept;
        seq::RemoteState CurrentRemoteState();
        void UpdateRemoteFeedback() noexcept;

        // Remote control, a page in Settings: the switch, a MIDI Glass layout, and what each note
        // and controller does.
        std::shared_ptr<seq::SettingsStateContent> BuildRemoteSettingsPage(_In_ controls::StackPanel const& panel, _In_ std::function<void()> saved);
        std::wstring RemoteSettingsShows();
        winrt::fire_and_forget MakeGlassLayoutAsync();

        // Another tool installed beside this one, or empty when it isn't.
        std::filesystem::path SiblingToolPath(_In_ std::wstring const& executable) const;
        seq::LaunchQuantize LaunchQuantize() const noexcept;
        std::wstring DescribeDestination(_In_ seq::Track const& track) const;
        std::wstring DescribeSource(_In_ seq::Track const& track) const;

        // ---- the track inspector (MainWindowTrack.cpp) ----
        void ShowInspector(_In_ std::wstring const& trackId) noexcept;
        void FollowSelectionInInspector() noexcept;
        void HideInspector() noexcept;
        void RefreshInspector() noexcept;
        void FillEndpointCombo(_In_ controls::ComboBox const& combo, _In_ bool sources, _In_ seq::EndpointRef const& selected);
        void ShowDeviceDescriptions(_In_ controls::ComboBox const& combo) noexcept;
        void FillGroupCombo(_In_ controls::ComboBox const& combo, _In_ bool sources, _In_ seq::EndpointRef const& endpoint, _In_ int32_t selected, _In_ bool allowAny);
        void FillChannelCombo(_In_ controls::ComboBox const& combo, _In_ int32_t selected, _In_ bool allowAny);
        void UpdateProtocolNote() noexcept;

        // Each device's description from MIDI Settings, by endpoint device id, as the device
        // lists last saw it. A device list shows it as the device's tooltip.
        std::unordered_map<std::wstring, std::wstring> m_deviceDescriptions{};

        // ---- state ----
        midiapp::WindowChrome m_chrome{};
        bool m_loaded{ false };
        bool m_closing{ false };
        bool m_shutdownStarted{ false };
        bool m_shutdownFinished{ false };
        bool m_closeConfirmed{ false };
        std::optional<seq::SongCloseApproval> m_shellCloseApproval{};

        // A save closing the window couldn't write, so closing asks rather than trying again.
        bool m_closeSaveFailed{ false };

        // The window was asked to close while a save was writing.
        bool m_closeRequested{ false };
        bool m_askingToClose{ false };

        // The registry outlives its bindings and any queued completion.
        commandkit::CommandRegistry m_commandRegistry{};
        std::shared_ptr<seq::McpState> m_mcp{};
        // After the registry, so they go first: the attachments, then the hints, then the registry.
        std::shared_ptr<commandkit::ActionHints> m_actionHints{};
        std::vector<docking::ui::ActionHintAttachment> m_actionHintAttachments{};
        std::vector<winrt::weak_ref<xaml::UIElement>> m_nativeHintRoots{};
        winrt::event_token m_actionHintFocus{};
        std::shared_ptr<seq::SequencerShortcutStore> m_shortcutStore{};
        std::vector<std::shared_ptr<commandkit::ui::ShortcutsView>> m_shortcutViews{};
        std::function<void()> m_refreshShellMenu{};
        std::map<docking::WindowId, winrt::weak_ref<xaml::Window>> m_shellHostWindows{};
        bool m_shellInputReady{};
        // Set only while a key pressed in the status bar is being routed (MainWindowShellKeys.cpp).
        bool m_routingStatusBarKey{};
        winrt::weak_ref<xaml::FrameworkElement> m_shellEventListRoot{};
        seq::CommandResult m_shellTransitionResult{};
        bool m_collectShellTransitionResults{ false };
        std::shared_ptr<docking::LayoutStore> m_shellLayoutStore{};
        std::shared_ptr<docking::Layout const> m_defaultShellLayout{};
        bool m_shellStarted{ false };
        // A return of the toolbar or the arrangement is queued (MainWindowShellPanes.cpp).
        bool m_requiredShellPanesQueued{ false };
        bool m_saveLastShellLayout{ false };
        bool m_shellLayoutFinalized{ false };
        std::set<std::wstring> m_shellLayoutSlots{};
        std::shared_ptr<ShellLayoutApplyReceipt> m_shellLayoutApply{};
        bool m_shellShutdownRequested{ false };
        bool m_shellSettingsShutdownStarted{ false };
        bool m_shellReleaseRequested{ false };
        bool m_shellTeardownReleased{ false };
        bool m_shellTerminalTeardown{ false };
        bool m_shellChromeDetached{ false };
        size_t m_shellSettingsLeases{ 0 };
        std::function<void(xaml::FrameworkElement const&)> m_requestClipEditorPaneClose{};
        std::function<void(xaml::FrameworkElement const&, seq::ClipEditorTarget const&, std::optional<seq::ClipEditorTarget> const&)> m_reconcileClipEditorPane{};
        std::function<void(seq::ClipEditorTarget const&)> m_publishClipEditorPane{};
        std::map<std::wstring, std::shared_ptr<ShellClipEditorSlot>> m_shellClipEditors{};
        std::map<std::wstring, std::shared_ptr<ShellClipEditorSlot>> m_retiringShellClipEditors{};

        // One save at a time: a save asked for while another writes waits for it. 1 saves, 2 asks
        // for a name.
        bool m_saving{ false };
        uint8_t m_savePending{ 0 };
        seq::CommandCompletion m_pendingSaveCompletion{};
        seq::DocumentId m_pendingSaveDocument{ seq::NoDocument };

        std::unique_ptr<seq::AppCommandBindings> m_applicationCommands{};
        seq::ShellCommandTargets m_shellCommandTargets{};
        std::unique_ptr<seq::NativeTextCommands> m_nativeTextCommands{};
        std::unique_ptr<seq::ShellInformationCommands> m_shellInformationCommands{};
        // The script pane and the script running in it, made the first time they're needed.
        std::unique_ptr<::midiapp::ScriptConsole> m_script{};
        std::vector<seq::CommandCompletion> m_pendingWindowCloseCompletions{};

        // The open song, its file, its saved state and its undo history (AppDocument.h). It lives as
        // long as the window, and a song switch replaces what's in it. The names below are the
        // ones the window's code has always used for those parts, so they're kept as references.
        seq::AppDocument m_document{};
        std::shared_ptr<seq::AppearanceSettingsAdapter> m_appearanceSettings{};
        // Studio setup and Clock and sync's choices. Passes other settings to the adapter above,
        // and the shell's appearance journal below passes it everything else.
        std::unique_ptr<seq::PageSettingsJournal> m_pageSettings{};
        std::unique_ptr<seq::ShellSettingsJournal> m_shellSettingsJournal{};
        settingskit::Catalog m_settingsCatalog{};
        settingskit::Store m_settingsStore{ m_settingsCatalog };
        std::shared_ptr<settingskit::ui::SettingsWindow> m_settingsWindow{};
        std::unique_ptr<seq::SequencerSettingsPages> m_sequencerSettingsPages{};
        int m_settingsWindowListener{};
        // Studio setup, Clock and sync, and Remote control, once Settings has drawn them.
        std::weak_ptr<seq::SettingsStatePage> m_studioSettingsPage{};
        std::weak_ptr<seq::SettingsStatePage> m_clockSettingsPage{};
        std::weak_ptr<seq::SettingsStatePage> m_remoteSettingsPage{};
        bool m_syncingAlwaysOnTop{ false };
        seq::Sequence& m_doc{ m_document.Song };
        std::wstring& m_path{ m_document.Path };
        bool& m_dirty{ m_document.Dirty };
        bool& m_readOnly{ m_document.ReadOnly };
        std::optional<std::chrono::system_clock::time_point>& m_savedAt{ m_document.SavedAt };
        bool& m_autosaved{ m_document.Autosaved };
        seq::UndoStack& m_undo{ m_document.Undo };
        uint64_t& m_version{ m_document.Version };

        // The event lane collisions the song had when they were last checked, so a change only
        // warns about the ones it made.
        std::vector<seq::PatternEventCollision> m_eventCollisions{};
        // Opens still reading their file, so the one that finishes can tell whether it may still
        // replace the song, and who's told once it has (SongSwitch.h).
        seq::SongSwitchRequests m_songOpens{};
        seq::SongReplacedNotifier m_songReplaced{};
        bool m_songReplacementSubscribed{ false };

        // A new sequence's first track plays to the General MIDI Synth once it's been found.
        bool m_wantsDefaultDestination{ false };

        // Imported tracks waiting for the synth, when an import came before the list of devices.
        std::vector<std::wstring> m_awaitingSynth{};

        seq::ArrangeLayout m_layout{};
        double m_scrollY{ 0 };
        double m_scrollX{ 0 };
        double m_sceneScrollX{ 0 };
        double m_barWidth{ 34 };
        bool m_updatingScrollBars{ false };

        // The timeline loop, set by dragging on the ruler. Not part of the sequence.
        int64_t m_loopStart{ 0 };
        int64_t m_loopEnd{ 4 * 3840 };
        double m_rulerPressX{ 0 };
        bool m_rulerMoved{ false };

        // A take as it grows, for drawing.
        std::vector<seq::Note> m_recordingPreview{};
        std::wstring m_recordingPreviewTrackId{};
        int64_t m_recordingPreviewStart{ 0 };

        // Drawn rather than shown in XAML, so loaded once.
        winrt::hstring m_textPlayingLaunchedClip{};
        winrt::hstring m_textStoppedFromLauncher{};
        winrt::hstring m_textBackToTimeline{};
        winrt::hstring m_textBarFormat{};
        winrt::hstring m_textRecording{};
        winrt::hstring m_textGenerated{};

        std::unordered_map<std::wstring, shapes::Ellipse> m_leds{};
        controls::StackPanel m_sceneHeaderPanel{ nullptr };

        // Each scene header's Then parts, in scene order, and what they show now.
        struct SceneThenParts
        {
            controls::Button Header{ nullptr };
            controls::ProgressBar Progress{ nullptr };
            controls::TextBlock Next{ nullptr };
            controls::TextBlock Title{ nullptr };
            winrt::hstring Label{};
        };

        std::vector<SceneThenParts> m_sceneThenParts{};
        std::optional<seq::SceneThenView> m_sceneThenShown{};

        std::wstring& m_selectedTrackId{ m_selection.TrackId };
        size_t& m_selectedPlacement{ m_selection.Placement };
        std::wstring& m_selectedSlotTrackId{ m_selection.SlotTrackId };
        size_t& m_selectedSlot{ m_selection.Slot };
        std::wstring& m_editorClipId{ m_selection.EditorClipId };
        std::wstring& m_editorTrackId{ m_selection.EditorTrackId };
        std::wstring m_inspectorTrackId{};
        bool m_inspectorUpdating{ false };

        // The track's Playback Offset in the inspector (MainWindowPlaybackOffset.cpp).
        void UpdatePlaybackOffset(_In_ seq::Track const& track) noexcept;
        bool m_playbackOffsetReady{ false };

        // A typed Playback Offset, from Track setup or the mixer, kept as one undo step. Returns
        // false when the typed value isn't a number, so the box can go back to the track's value.
        bool SetPlaybackOffset(_In_ std::wstring const& trackId, _In_ double typed);

        // A clip's end, dragged on the timeline to change its length.
        enum class LaneDrag : uint8_t { None, Resize };
        LaneDrag m_laneDrag{ LaneDrag::None };
        bool m_lanePinned{ false };
        foundation::Point m_dragStart{};
        int64_t m_dragOriginalLength{ 0 };
        int64_t m_dragLength{ 0 };
        std::vector<seq::Track> m_dragTracksBefore{};
        int64_t m_loopDragStart{ 0 };
        bool m_rulerDragging{ false };

        // The playhead's handle on the ruler is being dragged. While playing, the music moves
        // there when it's let go.
        bool m_playheadDragging{ false };
        bool m_positionEntryOpen{ false };

        bool m_splitterDragging{ false };
        double m_splitterStartY{ 0 };
        double m_splitterStartHeight{ 0 };

        // How wide the track list and the clip launcher are, and dragging the bars between them.
        double m_headerWidth{ seq::AppSettings::DefaultHeaderWidth };
        double m_launcherWidth{ seq::AppSettings::DefaultLauncherWidth };
        bool m_columnDragging{ false };
        bool m_columnDragHeader{ true };
        double m_columnDragStartX{ 0 };
        double m_columnDragStartWidth{ 0 };

        // Dragging a row's grip. Tempo is the Tempo and meter row; otherwise TrackId's row.
        struct RowResize
        {
            bool Active{ false };
            bool Moved{ false };
            bool Tempo{ false };
            std::wstring TrackId{};
            double StartY{ 0 };
            double StartHeight{ 0 };
        };

        RowResize m_rowResize{};

        // Every selected track, m_selectedTrackId among them, and where Shift+click runs from.
        std::vector<std::wstring>& m_selectedTrackIds{ m_selection.TrackIds };
        std::wstring& m_selectionAnchorId{ m_selection.AnchorTrackId };

        // A track header being dragged, and where its tracks would go: into FolderId (the top level
        // when empty), before BeforeId (the end when empty). IntoFolderId is the folder whose own
        // row it's over, drawn with a box rather than a line.
        struct TrackDrag
        {
            bool Pressed{ false };
            bool Active{ false };
            bool Pinned{ false };
            foundation::Point Start{};
            std::vector<std::wstring> TrackIds{};

            bool Valid{ false };
            std::wstring FolderId{};
            std::wstring BeforeId{};
            std::wstring IntoFolderId{};
        };

        TrackDrag m_trackDrag{};
        shapes::Rectangle m_dropLine{ nullptr };
        shapes::Rectangle m_dropBox{ nullptr };

        // A clip being dragged from the timeline or from a launcher slot.
        struct ClipDrag
        {
            bool Pressed{ false };
            bool Active{ false };
            bool FromLauncher{ false };
            bool Pinned{ false };
            foundation::Point Start{};
            std::wstring ClipId{};
            std::wstring FromTrackId{};
            size_t FromPlacement{ SIZE_MAX };
            size_t FromSlot{ SIZE_MAX };

            // Ticks from the clip's start to where it was picked up, and how long it plays.
            int64_t GrabOffset{ 0 };

            // Pressed with Ctrl: let go without moving, it's added to or taken from the selection.
            bool ToggleOnClick{ false };

            // Pressed with Shift: let go without moving, the clips from the selected one to this
            // one are selected. Pressed on one of several selected: only it stays selected.
            bool RangeOnClick{ false };
            bool CollapseOnClick{ false };
            int64_t Length{ 0 };

            seq::ClipDragView View{};

            // The other selected clips, which move or copy with it on the timeline (#1375).
            std::vector<seq::ClipRef> Group{};
            std::vector<seq::ClipDragView> GroupViews{};
        };

        ClipDrag m_clipDrag{};
        bool DropClipDragGroup(_In_ ClipDrag const& drag) noexcept;
        bool FinishClipClick(_In_ ClipDrag const& drag) noexcept;
        xaml::DispatcherTimer m_dragScrollTimer{ nullptr };
        foundation::Point m_dragPoint{};
        bool m_dragCopy{ false };
        bool m_dragKeepTrack{ false };

        // A tag being dragged along its row.
        struct TagDrag
        {
            bool Active{ false };
            bool Moved{ false };
            bool Pinned{ false };
            TagHit Tag{};
            foundation::Point Start{};
            int64_t OriginalTick{ 0 };
            int64_t Tick{ 0 };
        };

        TagDrag m_tagDrag{};

        // Dragging the loop's ends or its middle on the ruler.
        LoopGrab m_loopGrab{ LoopGrab::None };
        int64_t m_loopGrabStart{ 0 };
        int64_t m_loopGrabEnd{ 0 };

        // When a press last added an automation point or a tempo change, so the second press of a
        // double click doesn't take it away again.
        std::chrono::steady_clock::time_point m_pointAddedAt{};

        // Which cursor each lane canvas shows: -1 not set yet, 0 the arrow, 1 for a clip's end.
        std::array<int8_t, 2> m_laneCursorSizing{ -1, -1 };

        // The mixer: a strip for each track, and each control on it.
        struct MixerControl
        {
            std::wstring TrackId{};
            uint8_t Controller{ 0 };
            controls::Slider Slider{ nullptr };
            controls::TextBlock Value{ nullptr };
            xaml::UIElement LaneMark{ nullptr };

            // When it was last moved by hand, so its lane doesn't move it back meanwhile.
            std::chrono::steady_clock::time_point TouchedAt{};
        };

        struct MixerStripView
        {
            std::wstring TrackId{};
            controls::TextBlock Name{ nullptr };
            controls::TextBlock Destination{ nullptr };
            shapes::Rectangle Bar{ nullptr };
            primitives::ToggleButton Mute{ nullptr };
            primitives::ToggleButton Solo{ nullptr };
            primitives::ToggleButton Transpose{ nullptr };
            primitives::ToggleButton Write{ nullptr };

            // Whether the track follows Intensity (design section 75).
            primitives::ToggleButton Follows{ nullptr };

            // Whether the performance effects act on the track (design section 74).
            primitives::ToggleButton Effects{ nullptr };

            // The track's Playback Offset in milliseconds.
            controls::NumberBox Offset{ nullptr };

            // The track's mute group (design section 76).
            controls::ComboBox MuteGroup{ nullptr };

            // The outline that shows the track is selected.
            controls::Border Frame{ nullptr };
            bool Selected{ false };
            bool SelectionShown{ false };

            // The meter's segments, from the bottom, and how many are lit.
            std::vector<shapes::Rectangle> Meter{};
            int32_t MeterLit{ -1 };
        };

        std::vector<MixerControl> m_mixerControls{};
        std::vector<MixerStripView> m_mixerStrips{};
        seq::DeviceMasterVolume m_deviceMasters{};
        controls::Grid m_deviceMastersPanel{ nullptr };
        uint64_t m_deviceMastersGeneration{};
        std::vector<std::wstring> m_mixerTrackIds{};
        bool m_mixerUpdating{ false };

        // The strips' look, from MainWindowMixerStrip.cpp: one template for every knob and fader,
        // and when the meters last looked at the engine.
        controls::ControlTemplate m_mixerSliderTemplate{ nullptr };
        uint64_t m_meterFrom{ 0 };

        // The name plate's color, with black or white text, whichever reads better on it.
        void ColorMixerPlate(_In_ MixerStripView const& view, _In_ uint32_t rgb);
        void UpdateMixerSelection() noexcept;

        // The track's Playback Offset on its strip, kept in step with Track setup (MainWindowMixerOffset.cpp).
        xaml::FrameworkElement MakeMixerOffset(_In_ seq::Track const& track, _Inout_ MixerStripView& view);
        void ShowMixerOffset(_In_ MixerStripView const& view, _In_ seq::Track const& track) noexcept;

        // The track's mute group on its strip (MainWindowMuteGroups.cpp).
        xaml::FrameworkElement MakeMixerMuteGroup(_In_ seq::Track const& track, _Inout_ MixerStripView& view);
        void ShowMixerMuteGroup(_In_ MixerStripView const& view, _In_ seq::Track const& track) noexcept;

        // Each meter shows how hard its track's notes play, from the engine's note ons and offs.
        void UpdateMixerMeters() noexcept;

        // Tracks whose mixer moves are written into lanes while the sequence plays. Not saved.
        std::unordered_set<std::wstring> m_automationArmed{};

        // Live transpose (MainWindowTranspose.cpp): the amount the transport button last showed, so
        // the headers are rebuilt only when it changes. How the keyboard is played is the PC's
        // setting (AppSettings::TransposeSource).
        int32_t m_shownTransposeAmount{ 0 };
        bool m_shownTransposePlaying{ false };
        std::wstring m_shownTransposeText{};
        std::optional<seq::KeyboardChord> m_shownLiveChord{};
        bool m_shownLiveChordPlaying{ false };

        // Record performance (MainWindowPerformance.cpp). Not saved: off each time a window opens.
        // The tap is swapped from the window's thread and read from the input threads.
        struct PerformanceTrackInfo
        {
            seq::PerformanceTrack Track{};
            seq::EndpointRef Endpoint{};
            uint16_t GroupsOff{ 0 };
        };

        bool m_performanceOn{ false };
        std::atomic<std::shared_ptr<seq::PerformanceTap>> m_performanceTap{};
        seq::PerformanceRecorder m_performance{};
        std::unordered_map<std::wstring, PerformanceTrackInfo> m_performanceTracks{};
        std::shared_ptr<PerformanceWorkingFile> m_performanceWorking{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_performanceTimer{ nullptr };
        std::chrono::steady_clock::time_point m_performanceFlushedAt{};
        std::wstring m_performanceSavedPath{};
        bool m_offeredUnfinishedPerformances{ false };

        // The stage view (MainWindowStage.cpp, design section 73). Made the first time it's shown.
        struct StagePad
        {
            controls::Button Button{ nullptr };
            controls::Border Face{ nullptr };
            controls::TextBlock Number{ nullptr };
            controls::TextBlock Name{ nullptr };
            controls::TextBlock State{ nullptr };
            controls::ProgressBar Progress{ nullptr };

            // The state it was last drawn in, so it's styled only when that changes.
            int32_t Shown{ -1 };
        };

        controls::Grid m_stage{ nullptr };
        bool m_stageShown{ false };
        std::shared_ptr<StagePanePresentation> m_stagePresentation{};
        bool m_stageHighContrast{ false };
        std::vector<StagePad> m_stagePads{};
        std::vector<std::wstring> m_stagePadLabels{};
        size_t m_stageColumns{ 1 };
        int32_t m_stageNowScene{ -1 };
        std::array<winrt::Windows::UI::Color, 4> m_stageColors{};
        controls::ScrollViewer m_stagePadScroller{ nullptr };
        controls::Grid m_stagePadGrid{ nullptr };
        controls::TextBlock m_stageEmpty{ nullptr };
        controls::TextBlock m_stageNow{ nullptr };
        controls::TextBlock m_stageThen{ nullptr };
        controls::ProgressBar m_stageThenProgress{ nullptr };
        controls::StackPanel m_stageChordPanel{ nullptr };
        controls::TextBlock m_stageChordCaption{ nullptr };
        controls::TextBlock m_stageChord{ nullptr };
        controls::TextBlock m_stageTempo{ nullptr };
        controls::TextBlock m_stagePosition{ nullptr };
        controls::Button m_stageLeave{ nullptr };
        primitives::ToggleButton m_stagePlay{ nullptr };
        primitives::ToggleButton m_stageTranspose{ nullptr };
        controls::TextBlock m_stageTransposeText{ nullptr };
        primitives::ToggleButton m_stagePerformance{ nullptr };
        controls::TextBlock m_stagePerformanceText{ nullptr };
        controls::StackPanel m_stageEffects{ nullptr };
        controls::StackPanel m_stageSide{ nullptr };

        // Performance effects (MainWindowEffects.cpp): which are held and from where, and each
        // button, by index, with how it's held now and when the pointer last let go of it.
        struct EffectButton
        {
            controls::Button Button{ nullptr };
            seq::PerformanceEffect Effect{ seq::PerformanceEffect::Repeat4 };
            seq::EffectSource Source{ seq::EffectSource::Stage };
            bool PointerHeld{ false };
            bool KeyHeld{ false };
            bool ShownOn{ false };
            uint64_t ReleasedAt{ 0 };
        };

        seq::EffectsHeld m_effectsHeld{};

        // Momentary mutes and solos (MainWindowMuteGroups.cpp): which are held and from where, and
        // every M and S button that can hold one, so each shows the switch as it plays now.
        struct MomentaryButton
        {
            winrt::weak_ref<primitives::ToggleButton> Button{};
            std::wstring TrackId{};
            wchar_t Flag{ L'M' };
            seq::MomentarySource Source{ seq::MomentarySource::Header };
            std::function<void()> CancelPress{};
        };

        seq::HeldSwitches m_heldMutes{};
        seq::HeldSwitches m_heldSolos{};
        std::vector<MomentaryButton> m_momentaryButtons{};
        std::vector<EffectButton> m_effectButtons{};
        std::shared_ptr<commandkit::ui::WrapRow> m_effectsWrap{};
        uint64_t m_effectsViewGeneration{};

        // The transpose source (MainWindowTransposeSource.cpp, design section 67). The route and
        // Learn's sources and token are read on the input thread under m_inputLock; the rest is
        // the UI thread's. While Set transpose source is open, m_transposeTrying holds its choices,
        // and keys from that device show in its Try it line instead of moving the music.
        std::wstring m_transposeSourceId{};
        seq::TransposeSourceSettings m_transposeRoute{};
        bool m_transposeTryOnly{ false };
        seq::TransposeInput m_transposeInput{};
        std::vector<std::wstring> m_transposeLearnIds{};
        int8_t m_transposeLearnGroup{ -1 };
        int8_t m_transposeLearnChannel{ -1 };
        uint64_t m_transposeLearnToken{ 0 };
        std::optional<seq::TransposeSourceSettings> m_transposeTrying{};
        std::function<void(uint8_t)> m_transposeTried{};
        std::function<void(std::wstring const&, seq::HeardNote const&)> m_transposeLearnHeard{};
        std::function<void()> m_transposeLearnEnded{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_transposeLearnTimer{ nullptr };

        // Live controllers (MainWindowLiveControls.cpp, design section 72). The routes, Learn's
        // sources and token, and the moves waiting for the UI thread are read and written on the
        // input thread under m_inputLock; the rest is the UI thread's.
        struct LiveControlRoute
        {
            std::wstring ClipId{};
            seq::ControllerMapping Mapping{};
            std::wstring SourceId{};
        };

        struct LiveControlMove
        {
            std::wstring ClipId{};
            std::wstring Target{};
            seq::HeardController Heard{};
        };

        std::vector<LiveControlRoute> m_controlRoutes{};
        std::vector<LiveControlMove> m_controlMoves{};
        bool m_controlMovesQueued{ false };
        std::vector<std::wstring> m_controlLearnIds{};
        bool m_controlLearnRemote{ false };
        uint64_t m_controlLearnToken{ 0 };
        std::wstring m_controlLearnClip{};
        std::wstring m_controlLearnTarget{};
        std::optional<ClipEditorWeak> m_controlLearnPane{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_controlLearnTimer{ nullptr };

        // Each clip's generator before the first move since the last step, and as the last move
        // left it; when the last move was; and whether the engine and the panel have caught up.
        std::map<std::wstring, std::pair<seq::GeneratorSettings, seq::GeneratorSettings>> m_controlEdits{};
        std::chrono::steady_clock::time_point m_controlMovedAt{};
        std::chrono::steady_clock::time_point m_controlCaughtUpAt{};
        bool m_controlBehind{ false };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_controlTimer{ nullptr };

        // Intensity and Variation (MainWindowIntensity.cpp): every slider showing one, whether
        // the window is setting them (so it isn't taken for a move), and the engine catching up
        // with Variation.
        struct IntensityControlView
        {
            controls::Slider Slider{ nullptr };
            controls::TextBlock Value{ nullptr };
            bool Variation{ false };
            bool Stage{ false };
        };

        std::vector<IntensityControlView> m_intensityViews{};
        bool m_showingIntensity{ false };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_variationTimer{ nullptr };

        // Live tempo (MainWindowLiveTempo.cpp): the bars Tempo to… last used, and the stage view's
        // card.
        int32_t m_tempoRampBars{ 4 };
        controls::TextBlock m_stageLiveTempoText{ nullptr };
        primitives::ToggleButton m_stageHalfTempo{ nullptr };
        primitives::ToggleButton m_stageDoubleTempo{ nullptr };
        controls::Button m_stageTempoTo{ nullptr };
        controls::Button m_stageSongTempo{ nullptr };

        // Performance states (MainWindowPerformanceStates.cpp): recalls waiting for their place,
        // the scene launches watched, the state recalled last, and the lists showing them, with
        // what each showed so they're made again only when that changes.
        std::vector<seq::PendingStateRecall> m_stateRecalls{};
        seq::SceneStateWatcher m_sceneStates{};
        std::wstring m_stateRecalledLast{};
        controls::StackPanel m_stageStates{ nullptr };
        std::wstring m_stageStatesShown{};
        controls::Flyout m_statesFlyout{ nullptr };

        // The setlist (MainWindowSetlist.cpp): made the first time it's needed. The tempo the song
        // opened from it plays at, or 0 for the song's own; PlayableSequence and TempoNow use it.
        std::shared_ptr<SetlistWindowState> m_setlist{};
        double m_setlistTempo{ 0 };

        // A mixer change being made: kept as one edit once the control rests.
        struct MixerEdit
        {
            enum class Kind : uint8_t { None, Startup, Point, Write };

            Kind What{ Kind::None };
            std::wstring TrackId{};
            uint8_t Controller{ 0 };
            std::vector<seq::Track> TracksBefore{};

            // The track as the last move left it. A change only ever touches its own track, so
            // this and TracksBefore are the whole edit, whatever else changed the tracks since.
            std::optional<seq::Track> TrackAfter{};

            // Writing: the lane, its points before, and what's been written, by tick, and when the
            // last point was written.
            std::wstring LaneId{};
            std::vector<seq::LanePoint> PointsBefore{};
            std::map<int64_t, uint32_t> Drawn{};
            std::chrono::steady_clock::time_point WrittenAt{};
            std::chrono::steady_clock::time_point PublishedAt{};
        };

        MixerEdit m_mixerEdit{};
        xaml::DispatcherTimer m_mixerCommitTimer{ nullptr };

        // What each track's controller last sent, and the newest move waiting for its turn. Kept
        // apart from the controls, so building the strips again doesn't lose a waiting move.
        struct MixerSend
        {
            std::chrono::steady_clock::time_point SentAt{};
            std::optional<uint32_t> Waiting{};
        };

        std::map<std::pair<std::wstring, uint8_t>, MixerSend> m_mixerSends{};
        xaml::DispatcherTimer m_mixerSendTimer{ nullptr };
        std::chrono::steady_clock::time_point m_mixerSendDue{};

        // Dragging a point on an automation lane or a tempo change, or drawing on a lane.
        struct PointDrag
        {
            enum class Kind : uint8_t { None, LanePoint, Pencil, TempoPoint, Line };

            Kind What{ Kind::None };
            bool Pinned{ false };
            bool Moved{ false };
            std::wstring TrackId{};
            std::wstring LaneId{};
            size_t Point{ SIZE_MAX };
            foundation::Point Start{};
            float RowTop{ 0 };
            float RowHeight{ 0 };

            // The tempo row's scale when the drag began.
            seq::TempoRange Range{};

            // The point's value when the drag began, which Shift keeps while it moves.
            double StartBeatsPerMinute{ 0 };
            uint32_t StartValue{ 0 };

            std::vector<seq::AutomationLane> LanesBefore{};
            std::vector<seq::TempoPoint> TempoBefore{};

            // What the pencil has drawn so far, by tick, and where it last was.
            std::map<int64_t, uint32_t> Drawn{};
            int64_t LastTick{ -1 };
            uint32_t LastValue{ 0 };

            // Where a line or a curve began, and the spacing of its points.
            int64_t LineTick{ 0 };
            uint32_t LineValue{ 0 };
            int64_t LineDeviceStep{ 0 };
        };

        PointDrag m_pointDrag{};

        // The shape Ctrl+Shift+drag draws on a lane, picked on the lane's menu (MainWindowLaneShapes.cpp).
        seq::LaneLineShape m_laneLineShape{ seq::LaneLineShape::Straight };

        // The selected automation point or tempo change, which Delete removes.
        std::wstring m_selectedLaneTrackId{};
        std::wstring m_selectedLaneId{};
        size_t m_selectedLanePoint{ SIZE_MAX };
        size_t m_selectedTempoPoint{ SIZE_MAX };

        // Each automation header's value chip, by track and lane.
        struct LaneChip
        {
            std::wstring TrackId{};
            std::wstring LaneId{};
            controls::TextBlock Text{ nullptr };
        };

        std::vector<LaneChip> m_laneChips{};
        winrt::hstring m_textEmptyLane{};
        winrt::hstring m_textClipLane{};
        winrt::hstring m_textEmptyLyrics{};
        winrt::hstring m_textHarmonyEmpty{};
        winrt::hstring m_textAddChordBlock{};
        winrt::hstring m_textHarmonyNoKey{};

        // The words over the timeline as they're sung, and the lines they fall into, worked out
        // again only when the sequence changes.
        controls::Grid m_lyricsBar{ nullptr };
        shapes::Rectangle m_lyricsBarPlate{ nullptr };
        controls::TextBlock m_lyricsBarNext{ nullptr };
        struct LyricsBarPart
        {
            controls::TextBlock Label{ nullptr };    // which set of words, when there's more than one
            controls::TextBlock Words{ nullptr };
            controls::StackPanel Cells{ nullptr };   // words with ruby
            std::vector<seq::LyricLine> Lines{};
            seq::Lyric const* Data{ nullptr };
            seq::LyricDisplayPosition Showing{};
        };
        std::vector<LyricsBarPart> m_lyricsBarParts{};
        controls::StackPanel m_lyricsBarLines{ nullptr };
        void DrawLyricsBarPart(_Inout_ LyricsBarPart& part, _In_ std::vector<seq::Lyric> const& syllables,
            _In_ seq::LyricDisplayPosition position);
        bool m_lyricsBarShown{ true };

        // The IDs of the other sets of words shown on the lyrics row and bar, besides the main
        // words. A view choice for this window only: not saved, not undone.
        std::vector<std::wstring> m_lyricStreamsShown{};

        // The Key and chords row: what's selected on it, a drag on it, and the scales' names as
        // its key band writes them ("minor", not "Minor").
        size_t m_selectedChord{ SIZE_MAX };
        size_t m_selectedKey{ SIZE_MAX };
        HarmonyDrag m_harmonyDrag{};
        // The row needs this before the Chords pane has ever opened.
        static constexpr wchar_t ChordsFollowSetting[] = L"ChordsFollowPlayback";
        bool m_chordsFollowPlayback{ seq::AppSettings::Current().ReadNamedValue(ChordsFollowSetting, 0) != 0 };
        size_t m_selectedMeter{ SIZE_MAX };
        MeterDrag m_meterDrag{};
        std::vector<winrt::hstring> m_keyScaleNames{};

        // The chord picker's last progression and rate, so Fill can be used again quickly.
        size_t m_lastProgression{ 0 };
        size_t m_lastProgressionRate{ 1 };      // one chord per bar

        // The Chords window, while it's been made. Kept across docking and floating, so its
        // choices last for the session. The Key window the same way.
        std::shared_ptr<ChordsPane> m_chords{};
        std::shared_ptr<ChordsPane> m_keyPane{};

        // The one chord or key change last selected on the row, and where it starts, so the window
        // that edits it comes to the front only when that changes (BringHarmonyPaneForward).
        std::pair<seq::ChordsShows, int64_t> m_harmonyFront{ seq::ChordsShows::NoRow, -1 };
        uint64_t m_lyricLinesVersion{ UINT64_MAX };

        seq::Palette m_palette{};

        // The themes the app carries, the one in use, and it worked out for light and dark with
        // the window color. Set by ApplyStyle; the palette is the half the window shows.
        std::vector<std::shared_ptr<themeengine::ThemeDefinition const>> m_styles{};
        std::shared_ptr<themeengine::ThemeDefinition const> m_style{};
        std::shared_ptr<themeengine::ResolvedTheme const> m_styleLight{};
        std::shared_ptr<themeengine::ResolvedTheme const> m_styleDark{};
        themeengine::XamlThemeResources m_styleResources{};

        // The window color the style was last worked out with (0xAARRGGBB), or none.
        std::optional<uint32_t> m_styleTint{};

        seq::ArrangeRenderer m_renderer{};

        // Each canvas drawn while a sequence plays draws through a picture of its own, so its text
        // stays put (ThemeCanvas.h).
        themeengine::SteadyCanvas m_steadyRuler{};
        themeengine::SteadyCanvas m_steadyLanes[2]{};
        themeengine::SteadyCanvas m_steadyLaunchers[2]{};
        seq::TimelineBar m_timelineBar{};
        themeengine::PlateLayer m_transportPlates{};
        canvasXaml::CanvasControl::Draw_revoker m_transportPlateDraw;
        bool m_traceToolbarPlateFrame{ true };
        themeengine::PlateLayer m_toolbarPlates{};

        // Behind the track headers ("rows") and the scene headers ("scenes").
        themeengine::PlateLayer m_headerPlates{};
        double m_defaultTransportHeight{ 52 };

        // The transport's colors: the window's, or the dark look's on a style's dark strip.
        seq::Palette m_stripPalette{};
        double m_defaultTransportSpacing{ 6 };
        std::unique_ptr<seq::SequencerControlRow> m_transportRow;
        std::vector<controls::StackPanel> m_transportGroups;
        bool m_transportFitQueued{};
        bool m_transportFitForce{};
        bool m_transportFitting{};

        seq::PreviewVoices m_songPreview{};
        bool m_songPreviewing{ false };

        canvasXaml::CanvasControl m_rulerCanvas{ nullptr };
        canvasXaml::CanvasControl m_pinnedLaneCanvas{ nullptr };
        canvasXaml::CanvasControl m_scrollLaneCanvas{ nullptr };
        canvasXaml::CanvasControl m_pinnedLauncherCanvas{ nullptr };
        canvasXaml::CanvasControl m_scrollLauncherCanvas{ nullptr };

        std::vector<std::pair<seq::ArrangeRow, xaml::UIElement>> m_pinnedHeaders{};
        std::vector<std::pair<seq::ArrangeRow, xaml::UIElement>> m_scrollHeaders{};

        // MIDI
        midi2::MidiSession m_session{ nullptr };
        std::unique_ptr<seq::SessionEngineOutput> m_output{};
        std::unique_ptr<seq::PlaybackEngine> m_engine{};
        std::shared_ptr<seq::SourceMonitor> m_sources{};
        std::atomic<std::shared_ptr<seq::MidiScriptRoutes const>> m_midiScriptRoutes{};
        std::shared_ptr<seq::SongScriptValues> m_songScriptValues;
        struct LocalInputScript
        {
            seq::InputScriptAssignment Assignment;
            std::wstring Device;
            std::string SeenHash;
            DWORD ReadError{};
        };
        std::map<std::wstring, LocalInputScript> m_inputScriptFiles;
        struct LocalTrackScript
        {
            std::shared_ptr<std::string const> Bytes;
            bool PassThrough{};
            bool Reviewed{};
        };
        std::map<std::wstring, LocalTrackScript> m_trackScriptFiles;
        bool m_checkingInputScripts{};
        bool m_refreshingRunningScripts{};
        bool m_choosingInputScript{};
        std::shared_ptr<seq::EndpointDirectory> m_directory{ std::make_shared<seq::EndpointDirectory>() };
        std::atomic<bool> m_preparing{ false };
        std::atomic<bool> m_preparePending{ false };
        std::atomic<bool> m_endpointRefreshPending{ false };

        // A refresh asked for while one runs: that one runs again when it's done, since the
        // change may have come after it looked.
        std::atomic<bool> m_endpointRefreshAgain{ false };
        bool m_serviceRunning{ false };
        int64_t m_position{ 0 };
        std::unordered_map<std::wstring, seq::TrackLaunchView> m_launchViews{};

        // Armed tracks and what's recording. Echo routes are read on the input thread.
        std::unordered_set<std::wstring> m_armed{};
        std::atomic<bool> m_recording{ false };

        struct EchoRoute
        {
            bool NeedsScript{};
            std::wstring TrackId{};
            std::wstring SourceId{};
            seq::RecordFilter Filter{};
            seq::TrackDestination Destination{};
            bool Echo{ true };

            // Keep played notes in (design section 78), and whether the track has T on, so its
            // notes are kept in the key as live transpose moves it.
            seq::KeepNotesIn Keep{ seq::KeepNotesIn::Off };
            bool Transposes{ false };
        };

        std::mutex m_inputLock{};
        std::vector<EchoRoute> m_echoRoutes{};

        // Keep played notes in: what each key played on an armed track's source was moved to, for
        // echo, recording and Capture, and for the arpeggiators, under m_inputLock. Set when any
        // track keeps its notes in the key or a chord, so other notes don't ask the engine.
        seq::PlayedNoteKeepers m_echoKeepers{};
        seq::PlayedNoteKeepers m_arpeggiatorKeepers{};
        std::atomic<bool> m_keepingNotes{ false };

        // The note field's Listen (MainWindowNoteField.cpp). The sources it waits on and its
        // token are read on the input thread under m_inputLock; the rest is the UI thread's.
        std::vector<std::wstring> m_noteListenIds{};
        int8_t m_noteListenGroup{ -1 };
        uint16_t m_noteListenChannels{ 0xFFFF };
        uint64_t m_noteListenToken{ 0 };
        std::function<void(uint8_t)> m_noteListenHeard{};
        std::function<void()> m_noteListenEnded{};
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_noteListenTimer{ nullptr };

        // The Chords window's MIDI input (MainWindowChordsMidiInput.cpp): the sources it names
        // chords from, the keys held on them, and its token, all under m_inputLock.
        std::vector<std::wstring> m_chordListenIds{};
        std::vector<uint8_t> m_chordListenHeld{};
        uint64_t m_chordListenToken{ 0 };
        std::vector<seq::DrumName> m_drumNames{};

        // Notes echoed and not let go yet, under m_inputLock: by track, then by group, channel and
        // note, each with the note-off that ends it. When a track stops echoing a key that's held,
        // or echoes it somewhere else, UpdateEchoRoutes sends the note-off it would have had.
        struct EchoedNotes
        {
            std::wstring SourceId{};
            seq::TrackDestination Destination{};
            std::map<uint32_t, std::array<uint32_t, 2>> Offs{};
        };

        std::map<std::wstring, EchoedNotes> m_echoedNotes{};

        // Tracks with an arpeggiator that plays the keys held on their source, read on the
        // input thread under m_inputLock. The UI thread keeps the ids, to tell the engine to
        // forget the keys of a track that stops listening.
        struct ArpeggiatorRoute
        {
            bool NeedsScript{};
            std::wstring TrackId{};
            std::wstring SourceId{};
            seq::RecordFilter Filter{};
            seq::KeepNotesIn Keep{ seq::KeepNotesIn::Off };
            bool Transposes{ false };
        };

        std::vector<ArpeggiatorRoute> m_arpeggiatorRoutes{};
        std::unordered_set<std::wstring> m_arpeggiatorTracks{};
        std::map<std::wstring, seq::RecordingTake> m_takes{};

        // A take being recorded into a launcher slot. m_slotTake belongs to the UI thread; the take
        // itself is fed on the input thread, under m_inputLock. Places are unwrapped ticks.
        struct SlotTake
        {
            std::wstring TrackId{};
            size_t Scene{ 0 };
            std::wstring ClipId{};
            int64_t Start{ 0 };
            int64_t Length{ 0 };
            int64_t BarTicks{ 3840 };
            int64_t LastSeen{ 0 };
            std::chrono::steady_clock::time_point StartedAt{};
            bool LaunchQueued{ false };
            bool Published{ false };
        };

        struct SlotInput
        {
            std::wstring TrackId{};
            int64_t Start{ 0 };
            int64_t Length{ 0 };
            seq::RecordingTake Take{ 0 };
        };

        std::optional<SlotTake> m_slotTake{};
        std::optional<SlotInput> m_slotInput{};
        std::atomic<bool> m_slotRecording{ false };

        // The last few minutes each armed track heard, for Capture.
        struct HeardMessage
        {
            uint64_t Timestamp{ 0 };
            std::array<uint32_t, 4> Words{};
            uint8_t WordCount{ 0 };
        };

        std::map<std::wstring, std::deque<HeardMessage>> m_heard{};

        // The device whose clock the sequence follows, read on the input thread under
        // m_inputLock. Its Start and Stop reach the window through the queue.
        std::wstring m_followSourceId{};
        uint8_t m_followGroup{ 0 };
        winrt::Microsoft::UI::Dispatching::DispatcherQueue m_uiQueue{ nullptr };
        std::chrono::steady_clock::time_point m_clockStatusAt{};

        // Remote control: the sequencer's own endpoint, and what a surface was last told.
        std::shared_ptr<seq::RemoteEndpoint> m_remote{};

        // The endpoint turned off last, still closing in the background. Turned on again, the new
        // one waits for it: the service won't make a second endpoint with the same id.
        winrt::Windows::Foundation::IAsyncAction m_remoteClosing{ nullptr };
        bool m_remoteStarting{ false };
        std::optional<seq::RemoteState> m_remoteShown{};
        xaml::DispatcherTimer m_remoteTimer{ nullptr };
        uint32_t m_remoteTicks{ 0 };

        // MIDI-CI: a connection and presence for each device asked for names, kept until
        // the window closes so the device sees one identifier. The lists it shared are kept by
        // device, group and channel, on the UI thread.
        struct CiLink
        {
            midi2::MidiEndpointConnection Connection{ nullptr };
            std::unique_ptr<midiapp::MidiCiPresence> Presence{};
        };

        std::mutex m_ciLock{};
        std::map<std::wstring, CiLink> m_ciLinks{};
        std::atomic<bool> m_ciClosing{};
        bool m_ciAsking{};
        std::map<std::pair<std::wstring, uint8_t>, seq::ControllerNames> m_controllerNames{};
        std::shared_ptr<midiapp::MidiCiProgramListQuery> m_soundQuery{};
        std::map<std::wstring, std::vector<midiapp::ProgramListEntry>> m_deviceSounds{};
        std::weak_ptr<SoundDialogState> m_soundDialog{};

        // Frames while the sequence plays, at an even pace (FrameTicker.h, #1324). StartFrames and
        // StopFrames start and stop it.
        std::unique_ptr<midiapp::FrameTicker> m_frames{};
        void StartFrames() noexcept;
        void StopFrames() noexcept;

        // The playhead line moves on every refresh of the display, in step with it, while frames
        // run. A fixed 30 ms beat against a 120 Hz or 144 Hz display holds each position for 3 or 4
        // refreshes by turns, which stutters; at 60 Hz it nearly matches, so it didn't (#1324).
        winrt::event_token m_renderingToken{};
        void OnDisplayFrame() noexcept;
        xaml::DispatcherTimer m_serviceTimer{ nullptr };
        xaml::DispatcherTimer m_autosaveTimer{ nullptr };

        // Release hosts and their content before the views, command registry and document.
        // Sole strong owner. Consumer calls borrow; callbacks and receipts keep weak identities.
        std::shared_ptr<docking::ui::DockManager> m_dockManager{};

        static constexpr uint32_t SampleSeed = 20266;
    };
}

namespace winrt::midisequencer::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
