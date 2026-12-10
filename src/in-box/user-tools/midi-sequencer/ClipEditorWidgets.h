// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

namespace winrt::midisequencer::implementation
{
    struct MainWindow;
    class ClipEditorController;

    struct ClipEditorWidgets
    {
        explicit ClipEditorWidgets(_In_ MainWindow& window);
        ClipEditorWidgets(_In_ controls::Grid const& root, _In_ std::wstring const& clipId);
        void Bind(_In_ ClipEditorController& editor);

        controls::Grid EditorPanel{ nullptr };
        controls::Grid EditorHeader{ nullptr };
        controls::StackPanel EditorHeaderLeft{ nullptr };
        controls::ContentPresenter EditorKindMark{ nullptr };
        controls::TextBlock EditorClipName{ nullptr };
        controls::Grid EditorKindChipFrame{ nullptr };
        controls::TextBlock EditorKindChip{ nullptr };
        controls::Grid EditorLengthChipFrame{ nullptr };
        controls::Button EditorLengthButton{ nullptr };
        controls::TextBlock EditorLengthChip{ nullptr };
        controls::Grid EditorUsesChip{ nullptr };
        controls::TextBlock EditorUsesText{ nullptr };
        primitives::ToggleButton EditorFollowKeyToggle{ nullptr };
        shapes::Rectangle EditorSeparator1{ nullptr };
        controls::StackPanel NotesTools{ nullptr };
        controls::StackPanel EditorToolGroup{ nullptr };
        primitives::ToggleButton EditorSelectToggle{ nullptr };
        primitives::ToggleButton EditorDrawToggle{ nullptr };
        primitives::ToggleButton EditorEraseToggle{ nullptr };
        primitives::ToggleButton EditorPreviewToggle{ nullptr };
        controls::Button EditorKeyboardButton{ nullptr };
        controls::Button EditorAutomationButton{ nullptr };
        primitives::ToggleButton EditorGhostToggle{ nullptr };
        primitives::ToggleButton EditorAsPlayedToggle{ nullptr };
        primitives::ToggleButton EditorScaleHighlightToggle{ nullptr };
        primitives::ToggleButton EditorScaleSnapToggle{ nullptr };
        controls::StackPanel PatternTools{ nullptr };
        controls::NumberBox PatternStepsBox{ nullptr };
        controls::ComboBox PatternStepSizeCombo{ nullptr };
        controls::NumberBox PatternSwingBox{ nullptr };
        primitives::ToggleButton PatternKeepLengthToggle{ nullptr };
        primitives::ToggleButton PatternHearToggle{ nullptr };
        controls::StackPanel GeneratorTools{ nullptr };
        controls::DropDownButton GeneratorTypeButton{ nullptr };
        controls::Flyout GeneratorTypeFlyout{ nullptr };
        controls::StackPanel GeneratorTypeList{ nullptr };
        controls::NumberBox GeneratorBarsBox{ nullptr };
        controls::TextBlock GeneratorStepSizeText{ nullptr };
        controls::ComboBox GeneratorStepSizeCombo{ nullptr };
        controls::StackPanel EditorHeaderRight{ nullptr };
        controls::StackPanel GeneratorSeedTools{ nullptr };
        controls::StackPanel GeneratorSeedPart{ nullptr };
        controls::TextBox GeneratorSeedBox{ nullptr };
        controls::Button GeneratorNewSeedButton{ nullptr };
        controls::TextBlock GeneratorEachPassText{ nullptr };
        controls::StackPanel GeneratorPassToggles{ nullptr };
        primitives::ToggleButton GeneratorSameToggle{ nullptr };
        primitives::ToggleButton GeneratorChangesToggle{ nullptr };
        primitives::ToggleButton GeneratorFreezeToggle{ nullptr };
        controls::TextBlock GeneratorFreezeLabel{ nullptr };
        primitives::ToggleButton GeneratorVariationToggle{ nullptr };
        controls::TextBlock GeneratorVariationLabel{ nullptr };
        controls::StackPanel PatternActions{ nullptr };
        controls::Button PatternTemplatesButton{ nullptr };
        controls::MenuFlyout PatternTemplatesMenu{ nullptr };
        controls::Button PatternVaryButton{ nullptr };
        controls::Button PatternMakeNotesButton{ nullptr };
        shapes::Rectangle EditorSeparator2{ nullptr };
        controls::TextBlock ValuesAsLabel{ nullptr };
        controls::ComboBox ValuesAsCombo{ nullptr };
        controls::Button EditorCloseButton{ nullptr };
        controls::Grid EditorBody{ nullptr };
        controls::ColumnDefinition EditorInspectorColumn{ nullptr };
        controls::Grid NoteToolbar{ nullptr };
        controls::TextBlock NoteSelectionText{ nullptr };
        controls::Button EditorQuantizeButton{ nullptr };
        primitives::ToggleButton NoteStrumToggle{ nullptr };
        shapes::Rectangle NoteToolsSeparator{ nullptr };
        controls::Button NoteEditButton{ nullptr };
        controls::MenuFlyout NoteEditMenu{ nullptr };
        controls::Button NoteSelectButton{ nullptr };
        controls::MenuFlyout NoteSelectMenu{ nullptr };
        controls::Button NoteTimingButton{ nullptr };
        controls::MenuFlyout NoteTimingMenu{ nullptr };
        controls::Button NoteLengthButton{ nullptr };
        controls::MenuFlyout NoteLengthMenu{ nullptr };
        controls::Button NotePitchButton{ nullptr };
        controls::MenuFlyout NotePitchMenu{ nullptr };
        controls::Button NoteVelocityButton{ nullptr };
        controls::MenuFlyout NoteVelocityMenu{ nullptr };
        controls::Button NoteCleanUpButton{ nullptr };
        controls::Button NoteOverlapButton{ nullptr };
        controls::TextBlock NoteOverlapText{ nullptr };
        controls::Grid PatternToolbar{ nullptr };
        controls::StackPanel PatternToolbarItems{ nullptr };
        controls::StackPanel PatternToolGroup{ nullptr };
        primitives::ToggleButton PatternSelectToggle{ nullptr };
        primitives::ToggleButton PatternDrawToggle{ nullptr };
        primitives::ToggleButton PatternEraseToggle{ nullptr };
        shapes::Rectangle PatternToolsSeparator{ nullptr };
        controls::Grid EditorCanvasHost{ nullptr };
        controls::ScrollViewer GeneratorPanel{ nullptr };
        controls::StackPanel GeneratorBody{ nullptr };
        controls::Grid EditorInspector{ nullptr };
        controls::TextBlock NoteInspectorTitle{ nullptr };
        controls::StackPanel NoteInspectorBody{ nullptr };
    };
}
