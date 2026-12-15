// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// A step's full settings, in the details pane under its summary. There's one place to change a
// step, whatever its kind: the few-control kinds build theirs in MainWindowStepSettings.cpp, and
// the rest build the larger sections here.
//
// The sections fill in a working copy as they're used. A moment after the last change, the copy
// goes to the step as one change for Undo, so typing a number isn't a change per keystroke.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "DialogParts.h"
#include "MessageText.h"
#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        // Long enough that typing is one change, short enough that a running patch follows the
        // controls without anyone noticing a wait.
        constexpr auto StepEditDelay = std::chrono::milliseconds{ 250 };

        // Through the file format and back, so what is compared and kept is exactly what a saved
        // patch reads back as.
        patchbay::BlockSettings RoundTrip(_In_ patchbay::BlockKind kind, _In_ patchbay::BlockSettings const& settings)
        {
            return patchbay::BlockSettingsFromJson(kind, patchbay::BlockSettingsToJson(kind, settings));
        }

        std::wstring Signature(_In_ patchbay::BlockKind kind, _In_ patchbay::BlockSettings const& settings)
        {
            return patchbay::BlockSettingsSignature(kind, RoundTrip(kind, settings));
        }
    }

    _Use_decl_annotations_
    bool MainWindow::HasFullStepEditor(patchbay::BlockKind kind) noexcept
    {
        switch (kind)
        {
        case patchbay::BlockKind::MessageTypeFilter:
        case patchbay::BlockKind::NoteFilter:
        case patchbay::BlockKind::ControlChangeFilter:
        case patchbay::BlockKind::MessageMaskFilter:
        case patchbay::BlockKind::ParameterFilter:
        case patchbay::BlockKind::Velocity:
        case patchbay::BlockKind::Aftertouch:
        case patchbay::BlockKind::ControlChangeValue:
        case patchbay::BlockKind::ParameterTransform:
        case patchbay::BlockKind::LfoGenerator:
        case patchbay::BlockKind::Gate:
            return true;

        default:
            return false;
        }
    }

    _Use_decl_annotations_
    void MainWindow::BuildFullStepSettings(patchbay::PatchBlock const& block, controls::StackPanel const& body) noexcept
    {
        try
        {
            StopLearning();

            m_editingBlockId = block.Id;
            m_editingKind = block.Kind;
            m_editingSettings = block.Settings;
            m_editingFilter = block.Settings.Filter;
            m_editingTransform = block.Settings.Transform;
            m_maskActiveCondition = 0;
            m_learnedLow = false;

            // Captured now, so a change elsewhere cannot move where a test note plays.
            FindTestDestination(block.Id);

            PrepareTransformRows();
            BuildStepSections();

            // What the sections read back is the starting point. Building them is not a change,
            // even when they tidy what a file held.
            m_stepSectionsBase = Signature(m_editingKind, EditedSettings());

            if (auto const hint = patchbay::BlockKindHint(block.Kind); !hint.empty())
            {
                body.Children().Append(patchbay::parts::Hint(hint));
            }

            DetachStepSections();

            auto const sections = StepSectionsPanel();

            // The first time, they're still where MainWindow.xaml put them.
            if (auto const home = StepSectionsHome(); home.Child() == sections)
            {
                home.Child(nullptr);
            }

            body.Children().Append(sections);
            m_stepSectionsHost = body;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the step's settings.")
    }

    void MainWindow::ScheduleStepEdits() noexcept
    {
        try
        {
            if (m_editingBlockId.empty() || m_closing || m_applyingStepEdits)
            {
                return;
            }

            if (m_stepEditTimer == nullptr)
            {
                m_stepEditTimer = DispatcherQueue().CreateTimer();
                m_stepEditTimer.Interval(StepEditDelay);
                m_stepEditTimer.IsRepeating(false);

                m_stepEditTimer.Tick([weak = get_weak()](auto&&, auto&&) noexcept
                    {
                        if (auto const window = weak.get())
                        {
                            window->FlushStepEdits();
                        }
                    });
            }

            m_stepEditsPending = true;

            // From the last change, not the first.
            m_stepEditTimer.Stop();
            m_stepEditTimer.Start();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to keep the step's settings.")
    }

    void MainWindow::DropStepEdits() noexcept
    {
        m_stepEditsPending = false;

        try
        {
            if (m_stepEditTimer != nullptr)
            {
                m_stepEditTimer.Stop();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop the step settings timer.")
    }

    void MainWindow::FlushStepEdits() noexcept
    {
        if (!m_stepEditsPending || m_applyingStepEdits)
        {
            return;
        }

        DropStepEdits();

        try
        {
            if (m_editingBlockId.empty() || m_closing)
            {
                return;
            }

            // Looked up again: the step can go while the change waits.
            auto* patch = CurrentPatch();
            auto* target = patch == nullptr ? nullptr : patch->FindBlock(m_editingBlockId);

            if (target == nullptr || target->Kind != m_editingKind)
            {
                return;
            }

            auto settings = RoundTrip(target->Kind, EditedSettings());
            auto signature = patchbay::BlockSettingsSignature(target->Kind, settings);

            if (signature == m_stepSectionsBase)
            {
                return;
            }

            m_stepSectionsBase = std::move(signature);
            target->Settings = std::move(settings);

            m_applyingStepEdits = true;
            auto const done = wil::scope_exit([this]() noexcept { m_applyingStepEdits = false; });

            // The details pane stays as it is, so the control being used keeps its focus.
            CommitChange(true, false);
            RebuildCanvas();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to apply the step's settings.")
    }

    void MainWindow::EndStepEditing() noexcept
    {
        try
        {
            if (m_editingBlockId.empty())
            {
                return;
            }

            DropStepEdits();
            StopLearning();

            m_editingBlockId.clear();
            m_stepSectionsBase.clear();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to finish editing the step.")
    }

    void MainWindow::DetachStepSections() noexcept
    {
        try
        {
            if (m_stepSectionsHost == nullptr)
            {
                return;
            }

            auto const host = std::exchange(m_stepSectionsHost, nullptr);
            uint32_t index{};

            if (host.Children().IndexOf(StepSectionsPanel(), index))
            {
                host.Children().RemoveAt(index);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to take the step's settings out of the details pane.")
    }

    _Use_decl_annotations_
    void MainWindow::ResetStepToDefaults(std::wstring const& blockId) noexcept
    {
        try
        {
            auto const* patch = CurrentPatch();
            auto const* block = patch == nullptr ? nullptr : patch->FindBlock(blockId);

            if (block == nullptr || patchbay::IsAnnotation(block->Kind))
            {
                return;
            }

            auto const kind = block->Kind;

            // Whatever was waiting goes first, so Undo takes back the reset on its own.
            FlushStepEdits();

            auto const changed = ChangeStepSettings(blockId, [kind](patchbay::BlockSettings& settings)
                {
                    settings = patchbay::DefaultBlockSettings(kind);
                });

            // The controls show the old settings until they're made again.
            if (changed.has_value())
            {
                RefreshInspector();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to put the step's settings back to their defaults.")
    }
}
