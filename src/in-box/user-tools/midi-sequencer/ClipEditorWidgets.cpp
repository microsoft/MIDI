// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    ClipEditorWidgets::ClipEditorWidgets(MainWindow& window)
    {
        EditorPanel = window.EditorPanel();
        EditorHeader = window.EditorHeader();
        EditorHeaderLeft = window.EditorHeaderLeft();
        EditorKindMark = window.EditorKindMark();
        EditorClipName = window.EditorClipName();
        EditorKindChipFrame = window.EditorKindChipFrame();
        EditorKindChip = window.EditorKindChip();
        EditorLengthChipFrame = window.EditorLengthChipFrame();
        EditorLengthButton = window.EditorLengthButton();
        EditorLengthChip = window.EditorLengthChip();
        EditorUsesChip = window.EditorUsesChip();
        EditorUsesText = window.EditorUsesText();
        EditorFollowKeyToggle = window.EditorFollowKeyToggle();
        EditorSeparator1 = window.EditorSeparator1();
        NotesTools = window.NotesTools();
        EditorToolGroup = window.EditorToolGroup();
        EditorSelectToggle = window.EditorSelectToggle();
        EditorDrawToggle = window.EditorDrawToggle();
        EditorEraseToggle = window.EditorEraseToggle();
        EditorPreviewToggle = window.EditorPreviewToggle();
        EditorKeyboardButton = window.EditorKeyboardButton();
        EditorAutomationButton = window.EditorAutomationButton();
        EditorGhostToggle = window.EditorGhostToggle();
        EditorAsPlayedToggle = window.EditorAsPlayedToggle();
        EditorScaleHighlightToggle = window.EditorScaleHighlightToggle();
        EditorScaleSnapToggle = window.EditorScaleSnapToggle();
        PatternTools = window.PatternTools();
        PatternStepsBox = window.PatternStepsBox();
        PatternStepSizeCombo = window.PatternStepSizeCombo();
        PatternSwingBox = window.PatternSwingBox();
        PatternKeepLengthToggle = window.PatternKeepLengthToggle();
        PatternHearToggle = window.PatternHearToggle();
        GeneratorTools = window.GeneratorTools();
        GeneratorTypeButton = window.GeneratorTypeButton();
        GeneratorTypeFlyout = window.GeneratorTypeFlyout();
        GeneratorTypeList = window.GeneratorTypeList();
        GeneratorBarsBox = window.GeneratorBarsBox();
        GeneratorStepSizeText = window.GeneratorStepSizeText();
        GeneratorStepSizeCombo = window.GeneratorStepSizeCombo();
        EditorHeaderRight = window.EditorHeaderRight();
        GeneratorSeedTools = window.GeneratorSeedTools();
        GeneratorSeedPart = window.GeneratorSeedPart();
        GeneratorSeedBox = window.GeneratorSeedBox();
        GeneratorNewSeedButton = window.GeneratorNewSeedButton();
        GeneratorEachPassText = window.GeneratorEachPassText();
        GeneratorPassToggles = window.GeneratorPassToggles();
        GeneratorSameToggle = window.GeneratorSameToggle();
        GeneratorChangesToggle = window.GeneratorChangesToggle();
        GeneratorFreezeToggle = window.GeneratorFreezeToggle();
        GeneratorFreezeLabel = window.GeneratorFreezeLabel();
        GeneratorVariationToggle = window.GeneratorVariationToggle();
        GeneratorVariationLabel = window.GeneratorVariationLabel();
        PatternActions = window.PatternActions();
        PatternTemplatesButton = window.PatternTemplatesButton();
        PatternTemplatesMenu = window.PatternTemplatesMenu();
        PatternVaryButton = window.PatternVaryButton();
        PatternMakeNotesButton = window.PatternMakeNotesButton();
        EditorSeparator2 = window.EditorSeparator2();
        ValuesAsLabel = window.ValuesAsLabel();
        ValuesAsCombo = window.ValuesAsCombo();
        EditorCloseButton = window.EditorCloseButton();
        EditorBody = window.EditorBody();
        EditorInspectorColumn = window.EditorInspectorColumn();
        NoteToolbar = window.NoteToolbar();
        NoteSelectionText = window.NoteSelectionText();
        EditorQuantizeButton = window.EditorQuantizeButton();
        NoteStrumToggle = window.NoteStrumToggle();
        NoteToolsSeparator = window.NoteToolsSeparator();
        NoteEditButton = window.NoteEditButton();
        NoteEditMenu = window.NoteEditMenu();
        NoteSelectButton = window.NoteSelectButton();
        NoteSelectMenu = window.NoteSelectMenu();
        NoteTimingButton = window.NoteTimingButton();
        NoteTimingMenu = window.NoteTimingMenu();
        NoteLengthButton = window.NoteLengthButton();
        NoteLengthMenu = window.NoteLengthMenu();
        NotePitchButton = window.NotePitchButton();
        NotePitchMenu = window.NotePitchMenu();
        NoteVelocityButton = window.NoteVelocityButton();
        NoteVelocityMenu = window.NoteVelocityMenu();
        NoteCleanUpButton = window.NoteCleanUpButton();
        NoteOverlapButton = window.NoteOverlapButton();
        NoteOverlapText = window.NoteOverlapText();
        PatternToolbar = window.PatternToolbar();
        PatternToolbarItems = window.PatternToolbarItems();
        PatternToolGroup = window.PatternToolGroup();
        PatternSelectToggle = window.PatternSelectToggle();
        PatternDrawToggle = window.PatternDrawToggle();
        PatternEraseToggle = window.PatternEraseToggle();
        PatternToolsSeparator = window.PatternToolsSeparator();
        EditorCanvasHost = window.EditorCanvasHost();
        GeneratorPanel = window.GeneratorPanel();
        GeneratorBody = window.GeneratorBody();
        EditorInspector = window.EditorInspector();
        NoteInspectorTitle = window.NoteInspectorTitle();
        NoteInspectorBody = window.NoteInspectorBody();
    }

    _Use_decl_annotations_
    ClipEditorWidgets::ClipEditorWidgets(controls::Grid const& root, std::wstring const& clipId)
    {
        auto const suffix = L"@pane.clipEditor:" + clipId;
        auto const scope = [&](xaml::DependencyObject const& node, wchar_t const* name)
        {
            automation::AutomationProperties::SetAutomationId(node, winrt::hstring{ name + suffix });
        };
        auto const find = [&](wchar_t const* name)
        {
            auto node = root.FindName(name).as<xaml::DependencyObject>();
            scope(node, name);
            return node;
        };
        EditorPanel = root;
        scope(EditorPanel, L"EditorPanel");
        EditorHeader = find(L"EditorHeader").as<controls::Grid>();
        EditorHeaderLeft = find(L"EditorHeaderLeft").as<controls::StackPanel>();
        EditorKindMark = find(L"EditorKindMark").as<controls::ContentPresenter>();
        EditorClipName = find(L"EditorClipName").as<controls::TextBlock>();
        EditorKindChipFrame = find(L"EditorKindChipFrame").as<controls::Grid>();
        EditorKindChip = find(L"EditorKindChip").as<controls::TextBlock>();
        EditorLengthChipFrame = find(L"EditorLengthChipFrame").as<controls::Grid>();
        EditorLengthButton = find(L"EditorLengthButton").as<controls::Button>();
        EditorLengthChip = find(L"EditorLengthChip").as<controls::TextBlock>();
        EditorUsesChip = find(L"EditorUsesChip").as<controls::Grid>();
        EditorUsesText = find(L"EditorUsesText").as<controls::TextBlock>();
        EditorFollowKeyToggle = find(L"EditorFollowKeyToggle").as<primitives::ToggleButton>();
        EditorSeparator1 = find(L"EditorSeparator1").as<shapes::Rectangle>();
        NotesTools = find(L"NotesTools").as<controls::StackPanel>();
        EditorToolGroup = find(L"EditorToolGroup").as<controls::StackPanel>();
        EditorSelectToggle = find(L"EditorSelectToggle").as<primitives::ToggleButton>();
        EditorDrawToggle = find(L"EditorDrawToggle").as<primitives::ToggleButton>();
        EditorEraseToggle = find(L"EditorEraseToggle").as<primitives::ToggleButton>();
        EditorPreviewToggle = find(L"EditorPreviewToggle").as<primitives::ToggleButton>();
        EditorKeyboardButton = find(L"EditorKeyboardButton").as<controls::Button>();
        EditorAutomationButton = find(L"EditorAutomationButton").as<controls::Button>();
        EditorGhostToggle = find(L"EditorGhostToggle").as<primitives::ToggleButton>();
        EditorAsPlayedToggle = find(L"EditorAsPlayedToggle").as<primitives::ToggleButton>();
        EditorScaleHighlightToggle = find(L"EditorScaleHighlightToggle").as<primitives::ToggleButton>();
        EditorScaleSnapToggle = find(L"EditorScaleSnapToggle").as<primitives::ToggleButton>();
        PatternTools = find(L"PatternTools").as<controls::StackPanel>();
        PatternStepsBox = find(L"PatternStepsBox").as<controls::NumberBox>();
        PatternStepSizeCombo = find(L"PatternStepSizeCombo").as<controls::ComboBox>();
        PatternSwingBox = find(L"PatternSwingBox").as<controls::NumberBox>();
        PatternKeepLengthToggle = find(L"PatternKeepLengthToggle").as<primitives::ToggleButton>();
        PatternHearToggle = find(L"PatternHearToggle").as<primitives::ToggleButton>();
        GeneratorTools = find(L"GeneratorTools").as<controls::StackPanel>();
        GeneratorTypeButton = find(L"GeneratorTypeButton").as<controls::DropDownButton>();
        GeneratorTypeFlyout = GeneratorTypeButton.Flyout().as<controls::Flyout>();
        GeneratorTypeList = GeneratorTypeFlyout.Content().as<controls::StackPanel>();
        scope(GeneratorTypeFlyout, L"GeneratorTypeFlyout");
        scope(GeneratorTypeList, L"GeneratorTypeList");
        GeneratorBarsBox = find(L"GeneratorBarsBox").as<controls::NumberBox>();
        GeneratorStepSizeText = find(L"GeneratorStepSizeText").as<controls::TextBlock>();
        GeneratorStepSizeCombo = find(L"GeneratorStepSizeCombo").as<controls::ComboBox>();
        EditorHeaderRight = find(L"EditorHeaderRight").as<controls::StackPanel>();
        GeneratorSeedTools = find(L"GeneratorSeedTools").as<controls::StackPanel>();
        GeneratorSeedPart = find(L"GeneratorSeedPart").as<controls::StackPanel>();
        GeneratorSeedBox = find(L"GeneratorSeedBox").as<controls::TextBox>();
        GeneratorNewSeedButton = find(L"GeneratorNewSeedButton").as<controls::Button>();
        GeneratorEachPassText = find(L"GeneratorEachPassText").as<controls::TextBlock>();
        GeneratorPassToggles = find(L"GeneratorPassToggles").as<controls::StackPanel>();
        GeneratorSameToggle = find(L"GeneratorSameToggle").as<primitives::ToggleButton>();
        GeneratorChangesToggle = find(L"GeneratorChangesToggle").as<primitives::ToggleButton>();
        GeneratorFreezeToggle = find(L"GeneratorFreezeToggle").as<primitives::ToggleButton>();
        GeneratorFreezeLabel = find(L"GeneratorFreezeLabel").as<controls::TextBlock>();
        GeneratorVariationToggle = find(L"GeneratorVariationToggle").as<primitives::ToggleButton>();
        GeneratorVariationLabel = find(L"GeneratorVariationLabel").as<controls::TextBlock>();
        PatternActions = find(L"PatternActions").as<controls::StackPanel>();
        PatternTemplatesButton = find(L"PatternTemplatesButton").as<controls::Button>();
        PatternTemplatesMenu = PatternTemplatesButton.Flyout().as<controls::MenuFlyout>();
        scope(PatternTemplatesMenu, L"PatternTemplatesMenu");
        PatternVaryButton = find(L"PatternVaryButton").as<controls::Button>();
        PatternMakeNotesButton = find(L"PatternMakeNotesButton").as<controls::Button>();
        EditorSeparator2 = find(L"EditorSeparator2").as<shapes::Rectangle>();
        ValuesAsLabel = find(L"ValuesAsLabel").as<controls::TextBlock>();
        ValuesAsCombo = find(L"ValuesAsCombo").as<controls::ComboBox>();
        EditorCloseButton = find(L"EditorCloseButton").as<controls::Button>();
        EditorBody = find(L"EditorBody").as<controls::Grid>();
        EditorInspectorColumn = EditorBody.ColumnDefinitions().GetAt(1);
        scope(EditorInspectorColumn, L"EditorInspectorColumn");
        NoteToolbar = find(L"NoteToolbar").as<controls::Grid>();
        NoteSelectionText = find(L"NoteSelectionText").as<controls::TextBlock>();
        EditorQuantizeButton = find(L"EditorQuantizeButton").as<controls::Button>();
        NoteStrumToggle = find(L"NoteStrumToggle").as<primitives::ToggleButton>();
        NoteToolsSeparator = find(L"NoteToolsSeparator").as<shapes::Rectangle>();
        NoteEditButton = find(L"NoteEditButton").as<controls::Button>();
        NoteEditMenu = NoteEditButton.Flyout().as<controls::MenuFlyout>();
        scope(NoteEditMenu, L"NoteEditMenu");
        NoteSelectButton = find(L"NoteSelectButton").as<controls::Button>();
        NoteSelectMenu = NoteSelectButton.Flyout().as<controls::MenuFlyout>();
        scope(NoteSelectMenu, L"NoteSelectMenu");
        NoteTimingButton = find(L"NoteTimingButton").as<controls::Button>();
        NoteTimingMenu = NoteTimingButton.Flyout().as<controls::MenuFlyout>();
        scope(NoteTimingMenu, L"NoteTimingMenu");
        NoteLengthButton = find(L"NoteLengthButton").as<controls::Button>();
        NoteLengthMenu = NoteLengthButton.Flyout().as<controls::MenuFlyout>();
        scope(NoteLengthMenu, L"NoteLengthMenu");
        NotePitchButton = find(L"NotePitchButton").as<controls::Button>();
        NotePitchMenu = NotePitchButton.Flyout().as<controls::MenuFlyout>();
        scope(NotePitchMenu, L"NotePitchMenu");
        NoteVelocityButton = find(L"NoteVelocityButton").as<controls::Button>();
        NoteVelocityMenu = NoteVelocityButton.Flyout().as<controls::MenuFlyout>();
        scope(NoteVelocityMenu, L"NoteVelocityMenu");
        NoteCleanUpButton = find(L"NoteCleanUpButton").as<controls::Button>();
        NoteOverlapButton = find(L"NoteOverlapButton").as<controls::Button>();
        NoteOverlapText = find(L"NoteOverlapText").as<controls::TextBlock>();
        PatternToolbar = find(L"PatternToolbar").as<controls::Grid>();
        PatternToolbarItems = find(L"PatternToolbarItems").as<controls::StackPanel>();
        PatternToolGroup = find(L"PatternToolGroup").as<controls::StackPanel>();
        PatternSelectToggle = find(L"PatternSelectToggle").as<primitives::ToggleButton>();
        PatternDrawToggle = find(L"PatternDrawToggle").as<primitives::ToggleButton>();
        PatternEraseToggle = find(L"PatternEraseToggle").as<primitives::ToggleButton>();
        PatternToolsSeparator = find(L"PatternToolsSeparator").as<shapes::Rectangle>();
        EditorCanvasHost = find(L"EditorCanvasHost").as<controls::Grid>();
        GeneratorPanel = find(L"GeneratorPanel").as<controls::ScrollViewer>();
        GeneratorBody = find(L"GeneratorBody").as<controls::StackPanel>();
        EditorInspector = find(L"EditorInspector").as<controls::Grid>();
        NoteInspectorTitle = find(L"NoteInspectorTitle").as<controls::TextBlock>();
        NoteInspectorBody = find(L"NoteInspectorBody").as<controls::StackPanel>();
    }

    _Use_decl_annotations_
    void ClipEditorWidgets::Bind(ClipEditorController& editor)
    {
        auto const weak = editor.WeakEditor();
        EditorHeader.SizeChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorHeaderSizeChanged(sender, args); } });
        EditorLengthButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorLengthClick(sender, args); } });
        EditorFollowKeyToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorFollowKeyClick(sender, args); } });
        NotesTools.SizeChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorHeaderSizeChanged(sender, args); } });
        EditorSelectToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorSelectClick(sender, args); } });
        EditorDrawToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorDrawClick(sender, args); } });
        EditorEraseToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorEraseClick(sender, args); } });
        EditorPreviewToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorPreviewClick(sender, args); } });
        EditorKeyboardButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorKeyboardClick(sender, args); } });
        EditorAutomationButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorAutomationClick(sender, args); } });
        EditorGhostToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorGhostClick(sender, args); } });
        EditorAsPlayedToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorAsPlayedClick(sender, args); } });
        EditorScaleHighlightToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorScaleHighlightClick(sender, args); } });
        EditorScaleSnapToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorScaleSnapClick(sender, args); } });
        PatternTools.SizeChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorHeaderSizeChanged(sender, args); } });
        PatternStepsBox.ValueChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternStepsChanged(sender, args); } });
        PatternStepSizeCombo.SelectionChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternStepSizeChanged(sender, args); } });
        PatternSwingBox.ValueChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternSwingChanged(sender, args); } });
        PatternKeepLengthToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternKeepLengthClick(sender, args); } });
        PatternHearToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternHearClick(sender, args); } });
        GeneratorTools.SizeChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorHeaderSizeChanged(sender, args); } });
        GeneratorBarsBox.ValueChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorBarsChanged(sender, args); } });
        GeneratorStepSizeCombo.SelectionChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorStepSizeChanged(sender, args); } });
        EditorHeaderRight.SizeChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorHeaderSizeChanged(sender, args); } });
        GeneratorSeedBox.KeyDown([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorSeedKeyDown(sender, args); } });
        GeneratorSeedBox.LostFocus([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorSeedCommitted(sender, args); } });
        GeneratorNewSeedButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternVaryClick(sender, args); } });
        GeneratorSameToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorSameClick(sender, args); } });
        GeneratorChangesToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorChangesClick(sender, args); } });
        GeneratorFreezeToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorFreezeClick(sender, args); } });
        GeneratorVariationToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnGeneratorVariationClick(sender, args); } });
        PatternTemplatesMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternTemplatesOpening(sender, args); } });
        PatternVaryButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternVaryClick(sender, args); } });
        PatternMakeNotesButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternMakeNotesClick(sender, args); } });
        ValuesAsCombo.SelectionChanged([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnValuesAsChanged(sender, args); } });
        EditorCloseButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorCloseClick(sender, args); } });
        EditorQuantizeButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnEditorQuantizeClick(sender, args); } });
        NoteStrumToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteStrumToggleClick(sender, args); } });
        NoteEditMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteEditMenuOpening(sender, args); } });
        NoteSelectMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteToolsMenuOpening(sender, args); } });
        NoteTimingMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteToolsMenuOpening(sender, args); } });
        NoteLengthMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteToolsMenuOpening(sender, args); } });
        NotePitchMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteToolsMenuOpening(sender, args); } });
        NoteVelocityMenu.Opening([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteToolsMenuOpening(sender, args); } });
        NoteCleanUpButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteCleanUpClick(sender, args); } });
        NoteOverlapButton.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnNoteOverlapClick(sender, args); } });
        PatternSelectToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternSelectClick(sender, args); } });
        PatternDrawToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternDrawClick(sender, args); } });
        PatternEraseToggle.Click([weak](auto const& sender, auto const& args) { if (auto view = weak.get()) { view->OnPatternEraseClick(sender, args); } });
    }
}
