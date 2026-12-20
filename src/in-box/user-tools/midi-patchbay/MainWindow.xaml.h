// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "CommandRegistry.h"
#include "EndpointCatalog.h"
#include "PatchbayCommands.h"
#include "PatchbayAutomation.h"
#include "ScriptPane.h"
#include "MidiCiProfileBuilderPane.h"
#include "CiResponderProbe.h"
#include "PatchbayDocking.h"
#include "PatchCanvas.h"
#include "PatchGraph.h"
#include "PatchLibrary.h"
#include "PatchModel.h"
#include "PatchStore.h"
#include "PatchTrace.h"
#include "RouteEngine.h"
#include "ThemeBrushes.h"
#include "WatchWindow.h"

namespace midipatchbay
{
    class ResponseCurveEditor;
}

namespace docking
{
    class LayoutStore;
}

namespace docking::ui
{
    class DockManager;
    struct HostAppearanceTarget;
}

namespace winrt::midipatchbay::implementation
{
    // One patch, open for editing. Each patch gets a window of its own, opened from the library.
    // The library owns the patches, the routing and the notification area; this window shows
    // one patch and changes it.
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();

        // Called before Activate. False when there is no such patch.
        bool OpenPatch(_In_ std::wstring const& patchKey) noexcept;

        std::wstring const& PatchKey() const noexcept { return m_patchKey; }

        // Each editor is nudged down and across from the last, so a second one is seen to open.
        void RestoreWindowPlacement(_In_ int32_t cascade) noexcept;

        // The theme or the backdrop changed in Settings.
        void ApplyAppearance() noexcept;

        // The keyboard shortcuts changed in Settings: json is CommandRegistry::OverridesToJson.
        void ApplyShortcutOverrides(_In_ std::wstring const& json) noexcept;

        // Closes the window, and any of its panes that were torn off into windows of their own.
        // Use this rather than Close: Close alone leaves those windows behind.
        void CloseEditor() noexcept;

        void OnRootLoaded(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnRoutingToggleClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnAutoStartToggled(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnAutoStartBarCloseClick(_In_ controls::InfoBar const& sender, _In_ foundation::IInspectable const& args);
        void OnNotRoutingStartClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnShowEarlierVersionClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnUndoClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnRedoClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnCutClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnCopyClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnPasteClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnDeleteClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnAddEndpointClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnCreateLoopbackClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnAutoArrangeClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnZoomFitClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnZoomInClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnZoomOutClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnZoomApplyClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnZoomFlyoutOpening(_In_ foundation::IInspectable const& sender, _In_ foundation::IInspectable const& args);
        void OnZoomValueChanged(_In_ controls::NumberBox const& sender, _In_ controls::NumberBoxValueChangedEventArgs const& args);
        // Checked and Unchecked rather than Click: a screen reader toggles the button through UI
        // Automation, which raises no Click.
        void OnLiveRoutingToggleChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLogicNamesToggleChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnShowLoopClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnLibraryButtonClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnConversionBarCloseClick(_In_ controls::InfoBar const& sender, _In_ foundation::IInspectable const& args);

        void OnTraceBarCloseClick(_In_ controls::InfoBar const& sender, _In_ foundation::IInspectable const& args);
        void OnTracePreviousClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTraceNextClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);
        void OnTraceAgainClick(_In_ foundation::IInspectable const& sender, _In_ xaml::RoutedEventArgs const& args);

        void OnSavePatchNameChanged(_In_ foundation::IInspectable const& sender, _In_ controls::TextChangedEventArgs const& args);
        void OnLoopbackNameChanged(_In_ foundation::IInspectable const& sender, _In_ controls::TextChangedEventArgs const& args);

        void OnPaletteSearchChanged(_In_ foundation::IInspectable const& sender, _In_ controls::TextChangedEventArgs const& args);
        void OnPaletteContentSizeChanged(_In_ foundation::IInspectable const& sender, _In_ xaml::SizeChangedEventArgs const& args);

        // Which mapping list a row belongs to. Public only so the helpers in MainWindowMapSteps.cpp
        // can name it; nothing is projected from here.
        enum class TransformMap : int32_t
        {
            Note = 0,
            Control = 1,
            Channel = 2,
            Program = 3,
            BankMsb = 4,
            BankLsb = 5,
        };

        static constexpr size_t TransformMapCount = 6;

        // Which end of which range a value shape box edits. Public for the same reason.
        enum class ShapeField : int32_t
        {
            InputMinimum = 0,
            InputMaximum = 1,
            OutputMinimum = 2,
            OutputMaximum = 3,
        };

        // A shape editor names its shape by this, not by pointer, because the controller rows
        // are rebuilt whenever one is added or removed.
        static constexpr int32_t AftertouchShapeIndex = -1;

        // ---- for scripts and MCP clients, in MainWindowAutomation.cpp ----
        // The commands this window runs. Lives as long as the window object does.
        commandkit::CommandRegistry& Commands() noexcept { return m_commands; }
        bool IsClosing() const noexcept { return m_closing; }

        // What a request names to act on this window: the patch's key, or nothing while there's no
        // patch or the window is closing.
        std::wstring AutomationTarget() noexcept;
        ::midipatchbay::automation::WindowActivity AutomationActivity() noexcept;
        ::midipatchbay::automation::PatchInspection InspectPatch() noexcept;

        // Where a question from an MCP client shows over this window, and in which theme.
        xaml::XamlRoot AutomationDialogRoot() noexcept;
        xaml::ElementTheme AutomationDialogTheme() noexcept;

        // Restores the window if it's minimized, and activates it, so a question can be seen.
        void BringForward() noexcept;

    private:
        // ---- startup and chrome, in MainWindow.xaml.cpp ----
        void InitializeWindowChrome() noexcept;
        void InitializeStaticText() noexcept;
        void UpdateTitle() noexcept;
        void SaveEditorPlacement() noexcept;

        // ---- commands, in MainWindowCommands.cpp ----
        // Every action in this window is a command in PatchbayCommands.cpp. Its keys, its menu
        // item, its toolbar button and its context menu item all run it here.
        void InitializeCommands() noexcept;
        void ShutdownCommands() noexcept;

        // The anchor is where a command that opens a menu shows it. Without one, it uses its
        // toolbar button. False when the command can't run now.
        bool RunCommand(
            _In_ std::wstring const& id,
            _In_ commandkit::Source source,
            _In_opt_ xaml::FrameworkElement const& anchor = nullptr) noexcept;
        ::midipatchbay::commands::CommandAction CommandActionFor(_In_ std::wstring const& id);

        // Why a command can't run now, in plain words, or nothing when it can.
        std::wstring CommandWhyNot(_In_ std::wstring const& id) noexcept;

        // On or off, for a command with a check mark.
        bool CommandChecked(_In_ std::wstring const& id) noexcept;

        // The command's keys as a menu shows them, like "Ctrl+Y or Ctrl+Shift+Z". Empty for none.
        winrt::hstring ShortcutText(_In_ std::wstring const& id) noexcept;

        // The toolbar's tooltips and the menu bar, after the keys change.
        void RefreshCommandText() noexcept;


        void ToggleRouting() noexcept;
        void ToggleStartAutomatically() noexcept;
        void ToggleWaitForSendComplete() noexcept;
        void StepZoom(_In_ bool zoomIn) noexcept;
        void ZoomToFit() noexcept;
        void SelectEverything() noexcept;
        void ShowFirstLoop() noexcept;
        winrt::fire_and_forget OpenOnlineHelpAsync();
        winrt::fire_and_forget ShowAboutAsync();

        // ---- the menu bar, in MainWindowMenu.cpp ----
        void InitializeMenuBar() noexcept;

        // ---- the command palette, in MainWindowCommandPalette.cpp ----
        void ShowCommandPalette() noexcept;

        // Null once the patch is gone. Looked up every time, so nothing here holds a pointer
        // across a suspend or a library change.
        ::midipatchbay::PatchDocument* CurrentPatch() noexcept;
        ::midipatchbay::PatchAnalysis const& Analysis() noexcept;

        void OnLibraryChanged(_In_ ::midipatchbay::LibraryChange change, _In_ std::wstring const& key) noexcept;

        // Every change to the patch ends here: it becomes a step that Undo can take back, the
        // library saves it and rebuilds the routes, and the window shows the result. A change the
        // canvas already shows, such as a node moved, needs no redraw.
        void CommitChange(_In_ bool routingAffected = true, _In_ bool redraw = true) noexcept;

        // ---- undo, in MainWindow.xaml.cpp ----
        // Each state is the patch file text of the parts the canvas edits. That is far smaller
        // than a copy of every step's settings, and comparing two is a string compare.
        std::wstring CaptureState() noexcept;
        void RestoreState(_In_ std::wstring const& state) noexcept;
        void Undo() noexcept;
        void Redo() noexcept;
        void UpdateCommandStates() noexcept;

        // ---- clipboard, in MainWindow.xaml.cpp ----
        // The selected nodes and the links between them, as patch file text, so a copy can be
        // pasted into another patch, or read by a person.
        std::wstring SelectionAsText() noexcept;
        void CopySelection() noexcept;
        void CutSelection() noexcept;
        void DuplicateSelection() noexcept;
        winrt::fire_and_forget PasteAsync();

        // Endpoints already on this patch are reused rather than added twice. False when nothing
        // in the text could be pasted.
        bool PasteText(_In_ std::wstring const& text) noexcept;

        // ---- canvas, in MainWindow.xaml.cpp ----
        void RebuildCanvas() noexcept;
        void OnCanvasSelectionChanged() noexcept;
        void OnConnectionRequested(_In_ ::midipatchbay::PatchConnection connection) noexcept;
        void OnConnectionRetargetRequested(
            _In_ std::wstring const& connectionId,
            _In_ ::midipatchbay::PatchConnection updated) noexcept;
        void OnCanvasLayoutChanged() noexcept;

        // True when the link can be added. Says why when it can't. The link being moved, if any,
        // is left out of the checks.
        bool CanConnect(
            _In_ ::midipatchbay::PatchConnection const& candidate,
            _In_ std::wstring const& ignoreConnectionId) noexcept;

        // The part of the canvas in view, in canvas units.
        foundation::Rect VisibleCanvasRect() noexcept;

        void ApplyZoom(_In_ float zoom) noexcept;
        void UpdateZoomText(_In_ float zoom) noexcept;

        // ---- palette and steps, in MainWindow.xaml.cpp ----
        // Both lists: the steps, and the endpoints.
        void RebuildPalette() noexcept;
        void RebuildPaletteList(_In_ bool endpoints) noexcept;
        xaml::UIElement BuildBlockTile(_In_ ::midipatchbay::BlockKind kind, _In_ ::midipatchbay::StepsView view) noexcept;

        // A row of the Steps pane's list: a small icon, and the step's name with what it does beside it.
        xaml::UIElement BuildBlockListRow(_In_ ::midipatchbay::BlockKind kind);
        xaml::UIElement BuildEndpointTile(
            _In_ std::wstring const& endpointDeviceId,
            _In_ std::wstring const& name,
            _In_ std::wstring const& detail,
            _In_ std::wstring const& imagePath,
            _In_ bool onCanvas) noexcept;

        // ---- the details pane, in MainWindowInspector.cpp ----
        // The details pane's title and a line saying what to select.
        void ShowInspectorPlaceholder() noexcept;

        // ---- docking, in MainWindowDocking.cpp ----
        // The panes go into the docking library's windows. The window can't work without them, so
        // a failure here ends the app.
        void StartDocking() noexcept;
        void RegisterDockedPanes();
        xaml::FrameworkElement TakePaneContent(_In_ std::wstring const& paneId);
        void ShowDockedPane(_In_ std::wstring const& paneId) noexcept;
        void CloseDockedPane(_In_ std::wstring const& paneId) noexcept;
        bool IsDockedPaneOpen(_In_ std::wstring const& paneId) const noexcept;
        void TogglePane(_In_ std::wstring const& paneId) noexcept;
        void ResetLayout() noexcept;
        void OnLayoutChanged() noexcept;
        void SaveLayout(_In_ bool final) noexcept;
        void QueueLayoutSave() noexcept;
        void FinishDocking() noexcept;
        docking::ShortcutRoute RouteDockedKey(_In_ docking::ShortcutKeyEvent const& event) noexcept;
        docking::Layout DefaultLayout();

        // ---- a step's full settings in the details pane, in MainWindowStepEditor.cpp ----
        // The kinds whose settings take the larger editor rather than a few controls.
        static bool HasFullStepEditor(_In_ ::midipatchbay::BlockKind kind) noexcept;
        void BuildFullStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;

        // Changes go to the step a moment after the last one, so typing is one change for Undo.
        // Anything that needs the step as it is now flushes them first; a change from somewhere
        // else drops them.
        void ScheduleStepEdits() noexcept;
        void FlushStepEdits() noexcept;
        void DropStepEdits() noexcept;
        void EndStepEditing() noexcept;
        void DetachStepSections() noexcept;
        void ResetStepToDefaults(_In_ std::wstring const& blockId) noexcept;

        // Where a dialog asked from a pane shows: over that pane's window, even when it's torn off.
        xaml::XamlRoot DialogRootFor(_In_ std::wstring const& paneId) noexcept;

        // Where a dialog asked from a button, menu or key shows: over the torn-off window the
        // customer is using, or else over this window.
        xaml::XamlRoot AskingRoot() noexcept;

        // Shows a dialog declared in MainWindow.xaml over root. Over another window, its content
        // moves into a new dialog there for as long as it's shown, and then comes back.
        winrt::Windows::Foundation::IAsyncOperation<controls::ContentDialogResult> ShowDialogOnAsync(
            controls::ContentDialog declared, xaml::XamlRoot root);

        // ---- the trace pane, in MainWindowEditorPanes.cpp; its choices in MainWindowTrace.cpp ----
        xaml::UIElement MakeTracePane();
        void OpenTracePane() noexcept;

        // Makes the choices again when the endpoints with a link out have changed, or always with
        // orce. Only while the pane is open.
        void RefreshTracePane(_In_ bool force) noexcept;
        void RunTrace(
            _In_ std::wstring const& sourceId,
            _In_ uint8_t group,
            _In_ std::vector<::midipatchbay::TraceMessage> const& messages) noexcept;

        // Fills `content` with the trace's choices. Returns what runs the trace, or nothing when no
        // endpoint in the patch has a link out. `canRun` hears whether there's anything to trace.
        // `live` keeps each choice in this window as it's made, for the pane; the dialog keeps
        // them only when Trace is chosen.
        std::function<void()> BuildTraceChoices(
            _In_ controls::StackPanel const& content,
            _In_ std::function<void(bool)> canRun,
            _In_ bool live);

        // ---- the script pane, in MainWindowScript.cpp ----
        xaml::UIElement MakeScriptPane();
        void OpenScriptPane() noexcept;
        void StopScript() noexcept;
        bool ScriptRunning() const noexcept { return m_script != nullptr && m_script->Running(); }
        ::midiapp::ScriptConsole& Script();

        // ---- the MIDI-CI Profile Builder pane, in MainWindowProfileBuilder.cpp ----
        xaml::UIElement MakeProfileBuilderPane();
        void OpenProfileBuilderPane() noexcept;

        // Opens the pane on the instrument a MIDI-CI responder step answers for, with its file.
        void OpenProfileBuilderOn(_In_ std::wstring const& blockId) noexcept;

        // The patch or the panes changed. Stops Learn once the pane is closed.
        void RefreshProfileBuilderPane() noexcept;
        void StopBuilderLearning() noexcept;
        winrt::fire_and_forget StartBuilderLearningAsync(_In_ std::wstring endpointDeviceId);
        winrt::fire_and_forget SendBuilderMessageAsync(_In_ std::wstring endpointDeviceId, _In_ std::vector<uint32_t> words);
        std::vector<std::wstring> PreviewProfileBuilderPlan(
            _In_ ::midiapp::ci::builder::BuilderEndpoint const& instrument,
            _In_ ::midiapp::ci::builder::ApplyPlan const& plan) noexcept;
        ::midiapp::ci::builder::ApplyOutcome ApplyProfileBuilderPlan(
            _In_ ::midiapp::ci::builder::BuilderEndpoint const& instrument,
            _In_ ::midiapp::ci::builder::ApplyPlan const& plan) noexcept;

        // Where Apply puts a plan for the instrument and group.
        enum class BuilderTarget : uint8_t
        {
            // A MIDI-CI responder step on the line into the instrument.
            ResponderStep,

            // A MIDI-CI proxy that apps use in place of the instrument.
            Proxy,

            // The instrument hasn't been asked yet whether it answers MIDI-CI itself.
            Checking,

            // The instrument answers MIDI-CI itself, so only the file is saved.
            FileOnly,
        };

        BuilderTarget ChooseBuilderTarget(
            _In_ ::midiapp::ci::builder::BuilderEndpoint const& instrument,
            _In_ uint8_t group) noexcept;
        winrt::fire_and_forget ProbeBuilderInstrumentAsync(_In_ std::wstring endpointDeviceId, _In_ uint8_t group);
        void LowerBuilderPauseClaim() noexcept;

        // ---- floating windows' look, in MainWindowDockingHosts.cpp ----
        std::function<void()> AttachHostAppearance(_In_ docking::ui::HostAppearanceTarget const& target);
        void ApplyHostAppearance() noexcept;

        // Gives the Steps pane's tiles the size the Steps pane setting asks for. They keep that
        // size whatever width the pane is, and wrap to fill it.
        void SizePaletteTiles() noexcept;

        // The point is where the middle of the step goes. Returns the new step's id, or empty.
        std::wstring AddBlock(_In_ ::midipatchbay::BlockKind kind, _In_ foundation::Point const& center) noexcept;

        // Splits a link in two with a new step in the middle. The first half keeps the link's id
        // and its mute, so its counts carry on.
        void InsertBlockIntoConnection(
            _In_ ::midipatchbay::BlockKind kind,
            _In_ std::wstring const& connectionId,
            _In_ std::optional<foundation::Point> const& center) noexcept;

        void OnBlockDropped(
            _In_ ::midipatchbay::BlockKind kind,
            _In_ foundation::Point const& point,
            _In_ std::wstring const& connectionId) noexcept;
        void OnEndpointDropped(_In_ std::wstring const& endpointDeviceId, _In_ foundation::Point const& point) noexcept;

        void SetBlockBypassed(_In_ std::wstring const& blockId, _In_ bool bypassed) noexcept;

        // ---- step settings, in MainWindowFilters.cpp ----
        void OpenStepSettings(_In_ std::wstring const& blockId) noexcept;
        void BuildStepSections() noexcept;
        void StepSectionsChanged() noexcept;

        // What the sections hold right now, in the shape a step stores.
        ::midipatchbay::BlockSettings EditedSettings() noexcept;

        void BuildMessageTypeSections() noexcept;
        void RefreshMessageTypeSections() noexcept;
        void BuildValueSetSection() noexcept;
        void RefreshValueSetUi() noexcept;
        void OnValueKeyPressed(_In_ uint8_t value, _In_ bool shift) noexcept;
        void BuildMaskSection() noexcept;
        void RebuildMaskConditions() noexcept;

        // ---- the mask filter's bit picture, in MainWindowMaskBits.cpp ----
        controls::StackPanel BuildMaskBitsSection() noexcept;
        void RebuildMaskBits() noexcept;
        void RefreshMaskBits() noexcept;
        void OnMaskBitPressed(_In_ uint8_t word, _In_ uint8_t bit) noexcept;
        void OnMaskBitDragged(_In_ uint8_t bit) noexcept;
        void EndMaskBitDrag() noexcept;
        void PickMaskField(_In_ uint8_t word, _In_ uint8_t highBit, _In_ uint8_t lowBit) noexcept;
        void SetActiveMaskCondition(_In_ size_t position) noexcept;

        // Fills the value set from what a device plays, for as long as the step stays selected.
        winrt::fire_and_forget StartLearningAsync();
        void StopLearning() noexcept;
        void OnLearnedValue(_In_ uint8_t value) noexcept;
        std::vector<std::wstring> SourcesFeeding(_In_ std::wstring const& blockId) noexcept;

        // ---- step settings that change messages, in MainWindowTransforms.cpp ----
        void PrepareTransformRows() noexcept;
        void BuildTransformSections() noexcept;
        void BuildVelocitySection() noexcept;

        // ---- generators, in MainWindowGenerators.cpp ----
        void BuildLfoGeneratorSections() noexcept;
        void RefreshLfoMessageUi() noexcept;
        void RefreshGeneratorCaptions() noexcept;
        bool LfoFollowsClock(_In_ std::wstring const& blockId) noexcept;

        // ---- (N)RPN filter and transform, and the gate, in MainWindowParameterSteps.cpp ----
        void BuildParameterFilterSection() noexcept;
        void BuildParameterTransformSection() noexcept;
        void RebuildParameterRows() noexcept;
        void BuildGateSections() noexcept;
        void RebuildGateTrigger(_In_ bool open) noexcept;

        void ApplyValueScale() noexcept;
        void RefreshVelocityEnabledState() noexcept;
        void CommitTransformMaps() noexcept;
        void DrawVelocityCurve() noexcept;
        winrt::fire_and_forget PlayTestNoteAsync(_In_ uint8_t note);

        // The first endpoint a step's messages reach, for the buttons that play a note there.
        void FindTestDestination(_In_ std::wstring const& blockId) noexcept;

        // Controller values and aftertouch share one editor, found through EditingShape.
        xaml::UIElement BuildAftertouchSection() noexcept;
        controls::StackPanel BuildControlValueSection() noexcept;
        void RebuildControlValueRows() noexcept;
        void DrawShapePreviews() noexcept;
        ::midipatchbay::ValueShape* EditingShape(_In_ int32_t which) noexcept;
        controls::ComboBox ShapeCurveBox(_In_ int32_t which) noexcept;
        controls::CheckBox ShapeInvertBox(_In_ int32_t which) noexcept;
        controls::NumberBox ShapeRangeBox(_In_ int32_t which, _In_ ShapeField field) noexcept;

        // ---- inspector, in MainWindowInspector.cpp ----
        void RefreshInspector() noexcept;

        // Shows the inspector for what is selected, for a click or a menu item that asks for it.
        void OpenInspector() noexcept;
        void BuildEndpointInspector(_In_ ::midipatchbay::PatchEndpoint const& endpoint) noexcept;
        void BuildConnectionInspector(_In_ ::midipatchbay::PatchConnection const& connection) noexcept;
        void BuildBlockInspector(_In_ ::midipatchbay::PatchBlock const& block) noexcept;
        void BuildAnnotationInspector(_In_ ::midipatchbay::PatchBlock const& block) noexcept;
        void BuildSelectionInspector(_In_ size_t count) noexcept;

        // Selects the annotation and puts the cursor in its text, ready to type.
        void FocusAnnotationText(_In_ std::wstring const& blockId) noexcept;

        // ---- settings edited in the inspector, in MainWindowStepSettings.cpp ----
        void BuildStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void FocusStepSettings(_In_ std::wstring const& blockId) noexcept;

        // Kept and routed at once. Returns what was kept, or nothing when nothing changed.
        std::optional<::midipatchbay::BlockSettings> ChangeStepSettings(
            _In_ std::wstring const& blockId,
            _In_ std::function<void(::midipatchbay::BlockSettings&)> const& change) noexcept;

        // ---- mapping steps edited in the inspector, in MainWindowMapSteps.cpp ----
        // Channels and groups are a table of sixteen. Notes, programs, banks and controllers are
        // lists of rows.
        void BuildSixteenMapSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void BuildListMapSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void RebuildInlineMapRows(_In_ TransformMap which) noexcept;
        void SaveInlineMap(_In_ TransformMap which) noexcept;

        // ---- MIDI-CI steps, in MainWindowCapabilityInquiry.cpp ----
        void BuildCiResponderSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void BuildCiFilterSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;

        // What a responder's file says and what it has been answering, for the activity section.
        winrt::hstring CiStatusText(_In_ std::wstring const& blockId) noexcept;

        // A file from anywhere, copied into the patch folder when it isn't there already.
        void ChooseCiFile(_In_ std::wstring const& blockId, _In_ controls::TextBox const& nameBox) noexcept;

        // ---- logic steps, in MainWindowLogicSteps.cpp ----
        void BuildLogicStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;

        // Into a panel of their own, so a change that adds or takes away fields shows only them again.
        void FillLogicStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& host) noexcept;

        // The tag and memory names in this patch, one of each, for the name boxes.
        void CollectPatchLogicNames(_Out_ std::vector<std::wstring>& tags, _Out_ std::vector<std::wstring>& memories) noexcept;

        // What a Branch or a Switch tested last and the memories a step uses, for the activity section.
        winrt::hstring LogicStatusText(_In_ std::wstring const& blockId) noexcept;

        // ---- game controller steps, in MainWindowControllerSteps.cpp ----
        void BuildControllerStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void FillControllerStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& host) noexcept;

        // ---- the message converter, in MainWindowConverterSteps.cpp ----
        void BuildConverterStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;
        void FillConverterStepSettings(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& host) noexcept;

        // ---- the response curve step, in MainWindowResponseCurve.cpp ----
        // The whole editor, in the details pane. It listens to what feeds the step while it is shown.
        void BuildResponseCurveInspector(_In_ ::midipatchbay::PatchBlock const& block, _In_ controls::StackPanel const& body) noexcept;

        // Stops listening and lets go of the editor. It goes whenever the details pane is rebuilt.
        void StopCurveEditor() noexcept;

        // Learn: the next control pressed or moved on any controller becomes the step's.
        void StartControllerLearn(_In_ std::wstring const& blockId, _In_ bool forButton) noexcept;
        void StopControllerLearn() noexcept;
        void OnControllerLearned(_In_ std::wstring const& blockId, _In_ ::midipatchbay::LearnedControl const& learned) noexcept;

        // "Controller 1 is connected", for the refresh that keeps the activity current.
        winrt::hstring ControllerStatusText(_In_ std::wstring const& blockId) noexcept;

        // ---- OSC connections, in MainWindowOsc.cpp ----
        winrt::fire_and_forget ShowAddOscConnectionDialogAsync(_In_ foundation::Point point);
        void BuildOscInspector(_In_ ::midipatchbay::PatchEndpoint const& endpoint) noexcept;
        void BuildOscRowsAndTiming(_In_ ::midipatchbay::PatchEndpoint const& endpoint) noexcept;

        // A row added, taken away or moved to another group. Links on a group that goes follow it
        // or go with it.
        void ChangeOscRows(
            _In_ std::wstring const& endpointId,
            _In_ std::function<void(::midipatchbay::PatchDocument&, ::midipatchbay::PatchEndpoint&)> const& change) noexcept;

        // Kept and routed at once. False when nothing changed. A change that adds or takes away
        // settings builds the inspector again; any other leaves it, and the focus, where it is.
        bool ChangeOscConnection(
            _In_ std::wstring const& endpointId,
            _In_ std::function<void(::midipatchbay::OscConnectionSettings&)> const& change,
            _In_ bool rebuildInspector) noexcept;

        // The status, the counts and what was heard, for the refresh that keeps the activity current.
        void UpdateOscStatus() noexcept;

        // The bar that says Windows Firewall keeps other devices out, with the same choices
        // Network MIDI Setup's Firewall page offers.
        void UpdateOscFirewallBar() noexcept;
        winrt::fire_and_forget AllowOscThroughFirewallAsync(_In_ long networks);
        void RecheckOscFirewall() noexcept;

        // ---- tracing messages through the patch, in MainWindowTrace.cpp ----
        // The choices of what to trace, in a pane beside the patch.
        void ShowTraceChoices() noexcept;

        // The trace of the message the bar names, on the canvas and in the bar.
        void ShowTraceStep() noexcept;

        // Puts the canvas back. Any change to the patch does this, because the trace is of the
        // patch as it was.
        void ClearTrace() noexcept;

        // Lights up each link and step as messages go through it. Off until asked for, because
        // it redraws parts of the canvas many times a second.
        void ShowLiveRouting(_In_ bool shown) noexcept;
        void OnLiveRoutingTick() noexcept;

        // ---- memories and tags list, in MainWindowLogicNames.cpp ----
        void ShowLogicNames(_In_ bool shown) noexcept;

        // Builds the list again from the patch. Called after every change to it.
        void RefreshLogicNames() noexcept;

        // Only each memory's value, for activity that changed nothing else.
        void UpdateLogicNameValues() noexcept;

        void GoToStep(_In_ std::wstring const& blockId) noexcept;

        // The steps a customer can put into a link, by category.
        controls::MenuFlyout BuildAddStepMenu(_In_ std::wstring const& connectionId) noexcept;

        // The activity line is the only part of the inspector that changes on its own, so it is
        // updated in place rather than rebuilding the panel on every tick.
        void UpdateInspectorActivity() noexcept;
        winrt::hstring ActivityText(_In_ std::wstring const& elementId) noexcept;

        // "Iridium, group 3" or a step's name, for either end of a link.
        winrt::hstring DescribeLinkEnd(_In_ std::wstring const& nodeId, _In_ int32_t groupIndex, _In_ bool isSource) noexcept;

        // ---- connection monitor windows, in MainWindowWatch.cpp ----
        void ShowConnectionMenu(_In_ std::wstring const& connectionId, _In_ foundation::Point const& position) noexcept;
        void WatchConnection(_In_ std::wstring const& connectionId) noexcept;
        void WatchNode(_In_ std::wstring const& nodeId) noexcept;

        // Ctrl+M: the selected connection, or everything out of the selected step or endpoint.
        void WatchSelection() noexcept;

        // After anything that changes the patch, its names or its routing.
        void RefreshWatchWindows() noexcept;
        void FeedTraceToWatchWindows() noexcept;
        void CloseWatchWindows() noexcept;

        // "Watch output", at the top of a step's or endpoint's menu.
        void AddWatchNodeItem(_In_ controls::MenuFlyout const& menu, _In_ std::wstring const& nodeId) noexcept;
        ::midipatchbay::WatchPatchState CurrentWatchState() noexcept;
        std::shared_ptr<::midipatchbay::WatchWindows> WatchWindowList() noexcept;

        // ---- dialogs and menus, in MainWindowDialogs.cpp ----
        // True ticks the dialog's startup box, for the Start automatically switch on a temporary patch.
        winrt::fire_and_forget ShowSavePatchDialogAsync(_In_ bool startAutomatically = false);
        winrt::fire_and_forget ShowCreateLoopbackDialogAsync();
        winrt::fire_and_forget ShowDeletePatchDialogAsync();

        void ShowEndpointPalette(_In_ xaml::FrameworkElement const& anchor) noexcept;
        void ShowTestMenu(_In_ xaml::FrameworkElement const& anchor) noexcept;

        // A submenu for each endpoint on the patch that's connected now, with the tools that test it.
        void AppendEndpointTestItems(
            _In_ winrt::Windows::Foundation::Collections::IVector<controls::MenuFlyoutItemBase> const& items) noexcept;
        void ShowNodeMenu(_In_ std::wstring const& nodeId, _In_ foundation::Point const& position, _In_ bool includeEditItems) noexcept;

        // Without a point, the node goes in the middle of what is in view.
        void AddEndpointToPatch(
            _In_ ::midipatchbay::LiveEndpoint const& endpoint,
            _In_ std::optional<foundation::Point> const& center = std::nullopt) noexcept;
        void AddRememberedEndpointToPatch(
            _In_ ::midipatchbay::PatchEndpoint const& remembered,
            _In_ std::optional<foundation::Point> const& center = std::nullopt) noexcept;

        // Endpoints the customer has used in a saved patch but that are not here now. Derived
        // from the patches themselves rather than a separate list, so nothing extra is stored.
        std::vector<::midipatchbay::PatchEndpoint> RememberedEndpoints() noexcept;

        // Whether an endpoint is on this patch already, by endpoint device id.
        bool IsOnCanvas(_In_ std::wstring const& endpointDeviceId) noexcept;
        bool IsOnCanvas(_In_ ::midipatchbay::PatchEndpoint const& endpoint) noexcept;

        void DeleteSelection() noexcept;
        winrt::fire_and_forget DeleteSelectionAsync();

        void LaunchTool(_In_ std::wstring const& toolExeName, _In_ std::wstring const& endpointDeviceId) noexcept;

        // ---- header and messages, in MainWindowRouting.cpp ----
        void UpdatePatchHeader() noexcept;
        void UpdateMessages() noexcept;
        void UpdateConversionNotice() noexcept;
        void UpdateStatusStrip() noexcept;
        void OnActivity() noexcept;
        void ShowStatus(_In_ winrt::hstring const& message, _In_ controls::InfoBarSeverity severity) noexcept;

        // ---- state ----
        midiapp::WindowChrome m_chrome{};
        ::midipatchbay::PatchCanvas m_canvas{};

        // This window's commands, with the customer's own keys on top of the defaults.
        commandkit::CommandRegistry m_commands{};
        int m_commandOverridesToken{ 0 };

        // The docking library's windows for this patch. After m_commands, so it goes first: its
        // window commands live in that registry. Null when docking couldn't start.
        std::shared_ptr<docking::ui::DockManager> m_dockManager{};
        std::shared_ptr<docking::LayoutStore> m_layoutStore{};
        bool m_saveLastLayout{ false };
        bool m_layoutFinalized{ false };

        // A save of the layout is waiting for the docking library to finish the change it made.
        bool m_layoutSaveQueued{ false };

        // Set while this window opens or closes a pane itself, so the layout change it hears back
        // isn't taken for the customer's.
        bool m_syncingPanes{ false };

        // The floating windows' looks, so a new theme or color reaches them too.
        std::vector<std::weak_ptr<std::function<void()>>> m_hostAppearanceRefreshers{};

        // The root of each window the panes are in, so a key can be checked against what has
        // focus in its own window.
        std::map<docking::WindowId, winrt::weak_ref<controls::Grid>> m_hostRoots{};

        // The full step settings in the details pane. The base is what the step holds, as the
        // sections read it back, so building them never counts as a change.
        std::wstring m_stepSectionsBase{};

        // Where the sections are now. Asked once the details pane is cleared, XAML no longer says
        // what holds them, and the panel can't go anywhere else until that lets go of it.
        controls::Panel m_stepSectionsHost{ nullptr };
        bool m_stepEditsPending{ false };
        bool m_applyingStepEdits{ false };
        winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_stepEditTimer{ nullptr };

        // The trace pane's parts, and the endpoints its choices were made for.
        controls::Grid m_tracePane{ nullptr };
        controls::StackPanel m_tracePaneContent{ nullptr };
        controls::Button m_tracePaneRun{ nullptr };
        std::function<void()> m_tracePaneRunTrace{};
        std::wstring m_tracePaneSources{};

        // The script pane and the script running in it, made the first time they're needed and
        // kept, like the trace pane. After m_commands, so it goes first: it runs them.
        std::unique_ptr<::midiapp::ScriptConsole> m_script{};

        // The Profile Builder pane, made the first time it's needed and kept, like the trace
        // pane, and the session its Learn listens with.
        ::midiapp::ci::builder::BuilderPane m_builderPane{};
        midi2::MidiSession m_builderLearnSession{ nullptr };

        // Whether each instrument answers MIDI-CI itself, by "endpoint device id|group". Asked
        // once a window, in the background.
        std::map<std::wstring, ::midipatchbay::CiResponderProbeResult> m_builderProbes{};
        std::set<std::wstring> m_builderProbesRunning{};
        uint64_t m_builderLearnGeneration{ 0 };

        // Where a command that opens a menu shows it, while it runs from a button.
        xaml::FrameworkElement m_commandAnchor{ nullptr };

        // Names, keys, check marks and whether each menu bar item can run, from MainWindowMenu.cpp.
        std::function<void()> m_refreshMenuBar{};

        // Kept here because docking moves it into the title bar, which can be made more than once.
        controls::MenuBar m_menuBar{ nullptr };

        // Made the first time a connection is watched. Closed with this window.
        std::shared_ptr<::midipatchbay::WatchWindows> m_watchWindows{};

        // The patch's SessionKey in the library. Cleared when the patch goes away.
        std::wstring m_patchKey{};
        uint32_t m_libraryToken{ 0 };

        // Set while this window tells the library about its own change, so the change it hears
        // back is not mistaken for somebody else's.
        bool m_committing{ false };

        std::vector<std::wstring> m_undoStates{};
        std::vector<std::wstring> m_redoStates{};
        std::wstring m_committedState{};

        // Pasting the same thing again lands a step further along each time.
        std::wstring m_lastPastedText{};
        int32_t m_pasteRepeat{ 0 };

        // Keyed by link or step id.
        std::unordered_map<std::wstring, ::midipatchbay::RouteStats> m_activity{};

        controls::TextBlock m_activityText{ nullptr };
        std::wstring m_activityElementId{};

        // A MIDI-CI responder's file and what it has been answering, under its activity.
        controls::TextBlock m_ciStatusText{ nullptr };

        // A logic step's last test and its memories, under its activity.
        controls::TextBlock m_logicStatusText{ nullptr };

        // A game controller step: whether its controller is there, and Learn while it listens.
        controls::TextBlock m_controllerStatusText{ nullptr };
        uint64_t m_controllerLearnToken{ 0 };
        uint64_t m_controllerHidLearnToken{ 0 };
        std::wstring m_controllerLearnBlockId{};
        winrt::weak_ref<controls::StackPanel> m_controllerSettingsHost{};

        // An OSC connection: its status, counts and what it heard, refreshed in place.
        std::wstring m_oscInspectedId{};
        controls::TextBlock m_oscStatusText{ nullptr };
        controls::TextBlock m_oscCountsText{ nullptr };
        controls::StackPanel m_oscHeardPanel{ nullptr };
        std::wstring m_oscHeardSignature{};

        controls::InfoBar m_oscFirewallBar{ nullptr };
        std::wstring m_oscFirewallSignature{};
        uint64_t m_oscFirewallCheckedAt{ 0 };
        bool m_oscFirewallChecking{ false };
        bool m_oscFirewallAllowing{ false };

        // The messages last traced, kept for the next trace, and where each one went.
        std::vector<::midipatchbay::TraceMessage> m_traceMessages{};
        std::wstring m_traceSourceId{};
        uint8_t m_traceGroup{ 0 };
        ::midipatchbay::TraceResult m_trace{};
        size_t m_traceIndex{ 0 };

        // Live routing, and the counts it saw last by link or step id, so only what moved lights up.
        bool m_showingLiveRouting{ false };
        bool m_liveRoutingPaused{ false };
        xaml::DispatcherTimer m_liveRoutingTimer{ nullptr };
        std::unordered_map<std::wstring, uint64_t> m_liveRoutingCounts{};

        // The memories and tags list, and each memory's value line with how to read it.
        struct LogicNameValueLine
        {
            std::wstring Name{};
            ::midipatchbay::LogicUnit Unit{ ::midipatchbay::LogicUnit::Number };
            controls::TextBlock Text{ nullptr };
        };

        bool m_showingLogicNames{ false };
        std::vector<LogicNameValueLine> m_logicNameValueLines{};

        // The selected annotation's text box, so double-clicking the annotation goes straight to it.
        controls::TextBox m_annotationTextBox{ nullptr };

        // The selected step's summary and the control a double-click goes to.
        controls::TextBlock m_inspectorSummary{ nullptr };
        controls::Control m_stepSettingsFocus{ nullptr };

        // Set while code changes a settings control, so its handler doesn't save it again.
        bool m_updatingStepSettings{ false };

        // The selected step's mapping rows. Kept here, so a row that maps nothing yet, such as one
        // just added, stays on screen until the step is selected again.
        std::wstring m_inlineMapBlockId{};
        std::array<std::vector<std::pair<int32_t, int32_t>>, TransformMapCount> m_inlineMapRows{};
        std::array<controls::StackPanel, TransformMapCount> m_inlineMapHosts{
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };

        // Typed into the patch but not yet a step for Undo.
        bool m_annotationTextChanged{ false };

        // The inspector is showing. While it is, it follows the selection however that changes;
        // while it isn't, only a click or a request for it opens it.
        bool m_inspectorOpen{ false };

        bool m_settingZoomBox{ false };

        // The palette's tile grids, so a new palette width can resize their tiles.
        std::vector<controls::GridView> m_paletteGrids{};

        // ---- the full step settings: what the sections hold, applied to the step as it changes ----
        std::wstring m_editingBlockId{};
        ::midipatchbay::BlockKind m_editingKind{ ::midipatchbay::BlockKind::MessageTypeFilter };
        ::midipatchbay::BlockSettings m_editingSettings{};
        ::midipatchbay::MessageFilter m_editingFilter{};
        ::midipatchbay::MessageTransform m_editingTransform{};

        bool m_updatingValueSet{ false };
        controls::RadioButtons m_valueModeButtons{ nullptr };
        controls::NumberBox m_valueLowBox{ nullptr };
        controls::NumberBox m_valueHighBox{ nullptr };
        controls::NumberBox m_valueOneBox{ nullptr };
        controls::Panel m_valueRangePanel{ nullptr };
        controls::Panel m_valueOnePanel{ nullptr };
        controls::TextBlock m_valueSetText{ nullptr };
        primitives::ToggleButton m_learnButton{ nullptr };
        controls::TextBlock m_learnStatusText{ nullptr };

        // The keyboard for notes, a grid of numbers for controllers. One fill per value.
        std::vector<std::pair<uint8_t, shapes::Rectangle>> m_valueKeyFills{};
        std::vector<std::pair<uint8_t, primitives::ToggleButton>> m_valueToggles{};

        // What a range click sets next: the bottom first, then the top.
        bool m_learnedLow{ false };

        // Owned here and closed off the UI thread, because closing waits on the service.
        midi2::MidiSession m_learnSession{ nullptr };
        uint64_t m_learnGeneration{ 0 };

        // The response curve editor, in the details pane.
        std::shared_ptr<::midipatchbay::ResponseCurveEditor> m_inspectorCurveEditor{};

        controls::StackPanel m_maskConditionsPanel{ nullptr };

        // The bit picture: one cell per bit, word by word, and the condition a drag changes.
        controls::StackPanel m_maskBitsHost{ nullptr };
        std::vector<controls::Border> m_maskBitCells{};
        controls::TextBlock m_maskVerdictText{ nullptr };
        std::vector<uint32_t> m_maskTestWords{};
        size_t m_maskActiveCondition{ 0 };
        bool m_maskDragging{ false };
        bool m_maskDragChanges{ false };
        uint8_t m_maskDragWord{ 0 };
        uint8_t m_maskDragAnchor{ 0 };

        // Every box that shows a fraction of full scale, so switching between 0 to 127 and
        // percent can retext them all in place.
        controls::NumberBox m_fixedVelocityBox{ nullptr };
        controls::NumberBox m_minimumVelocityBox{ nullptr };
        controls::NumberBox m_maximumVelocityBox{ nullptr };
        controls::CheckBox m_velocityRescaleCheck{ nullptr };
        controls::Canvas m_velocityCurveCanvas{ nullptr };
        bool m_applyingValueScale{ false };

        // One row per controller whose value is reshaped, collected back into the dense array
        // whenever the settings are read, the same way the mapping tables are.
        struct ControlValueRow
        {
            int32_t Controller{ 1 };
            ::midipatchbay::ValueShape Shape{};
        };

        std::vector<ControlValueRow> m_controlValueRows{};
        controls::StackPanel m_controlValuePanel{ nullptr };

        // Parallel to m_controlValueRows.
        std::vector<controls::Canvas> m_controlValuePreviews{};

        controls::Canvas m_aftertouchPreview{ nullptr };

        // Every range box in a shape editor, so switching between 0 to 127 and percent can
        // retext them the way it does the velocity boxes.
        struct ShapeRangeBoxEntry
        {
            controls::NumberBox Box{ nullptr };
            int32_t Which{ AftertouchShapeIndex };
            ShapeField Field{ ShapeField::InputMinimum };
        };

        std::vector<ShapeRangeBoxEntry> m_shapeRangeBoxes{};

        // The generator sections' parts that follow another setting.
        controls::TextBlock m_lfoRateCaption{ nullptr };
        controls::TextBlock m_lfoIntervalCaption{ nullptr };
        controls::NumberBox m_lfoNumberBox{ nullptr };
        controls::NumberBox m_lfoBankBox{ nullptr };
        controls::NumberBox m_lfoIndexBox{ nullptr };
        controls::RadioButtons m_lfoProtocolButtons{ nullptr };

        // The (N)RPN rows and the gate's two triggers, rebuilt as they change.
        controls::StackPanel m_parameterRowsPanel{ nullptr };
        std::array<controls::StackPanel, 2> m_gateTriggerPanels{ nullptr, nullptr };

        // The message type filter's channel and system sections, which only matter while the
        // message types they belong to are let through.
        controls::Panel m_channelVoiceGrid{ nullptr };
        controls::TextBlock m_channelVoiceOffText{ nullptr };
        controls::Panel m_systemGrid{ nullptr };
        controls::TextBlock m_systemOffText{ nullptr };

        // Each (N)RPN transform row's curve, by row.
        std::vector<controls::Canvas> m_parameterCurveCanvases{};

        // Where the audition button plays: the first endpoint the step's messages reach.
        std::wstring m_testEndpointDeviceId{};
        int32_t m_testGroupIndex{ ::midipatchbay::AllGroups };

        uint64_t m_lastTotalMessages{ 0 };
        std::chrono::steady_clock::time_point m_lastRateSample{};

        bool m_loaded{ false };
        bool m_closing{ false };

        // Help > About while it's open.
        winrt::Microsoft::UI::Xaml::Controls::ContentDialog m_aboutDialog{ nullptr };
    };
}

namespace winrt::midipatchbay::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
