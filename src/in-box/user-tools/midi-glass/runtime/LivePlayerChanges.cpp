// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Value change rows that are more than one channel voice message: a dump, a raw message, a
// sequence or a page change. The channel voice rows go out straight from the binding engine.
// These go through the sequence runner, once for each value that goes out.

#include "pch.h"
#include "LivePlayer.h"

namespace glass
{
    namespace
    {
        // Controls that report through Switched rather than ValueChanged. Their Value change
        // plan runs from RunPressPlan, once on the press and once on the release.
        bool IsPressed(_In_ ControlKind kind) noexcept
        {
            return kind == ControlKind::Button || kind == ControlKind::Toggle || kind == ControlKind::Pad;
        }
    }

    _Use_decl_annotations_
    void LivePlayer::RunPressPlan(uint32_t controlIndex, bool isOn) noexcept
    {
        auto const trigger = isOn ? MessageTrigger::TurnsOn : MessageTrigger::TurnsOff;

        if (!m_outputEnabled || m_runner == nullptr)
        {
            return;
        }

        auto const* const changes = m_plans.Find(controlIndex, MessageTrigger::Changes);
        auto const* const held = m_plans.Find(controlIndex, MessageTrigger::TurnsOn);

        // Without Value change rows, or while the On rows run until the next press, a press
        // behaves exactly as it always has.
        if (changes == nullptr ||
            (!isOn && held != nullptr && held->Loops && !held->StopsOnRelease && m_runner->IsRunning(controlIndex)))
        {
            RunPlan(controlIndex, trigger);
            return;
        }

        // Lifting the finger stops anything that was running while it was held.
        if (!isOn && ((held != nullptr && held->StopsOnRelease) || changes->StopsOnRelease))
        {
            m_runner->CancelFor(controlIndex);
        }

        auto const plan = m_plans.ForPress(controlIndex, isOn);

        if (plan.Actions.empty())
        {
            return;
        }

        // A plan that runs until the next press: the second press stops it.
        if (plan.Loops && !plan.StopsOnRelease && m_runner->IsRunning(controlIndex))
        {
            m_runner->CancelFor(controlIndex);
            return;
        }

        try
        {
            m_runner->Run(controlIndex, plan);
        }
        catch (...)
        {
            // The runner catches its own failures. Nothing here may leave a noexcept function.
        }
    }

    _Use_decl_annotations_
    void LivePlayer::QueueChangesPlan(uint32_t controlIndex, bool sent, bool isFinal) noexcept
    {
        if (!m_outputEnabled || m_runner == nullptr || m_dispatcher == nullptr)
        {
            return;
        }

        auto const* const control = m_document.ControlAtIndex(controlIndex);

        // A switch runs its plan once for each position it lands on, from SwitchMoved.
        if (control == nullptr || control->Kind == ControlKind::Switch || IsPressed(control->Kind))
        {
            return;
        }

        auto const* const plan = m_plans.Find(controlIndex, MessageTrigger::Changes);

        if (plan == nullptr)
        {
            return;
        }

        // Letting go stops a plan that runs only while held. Otherwise each value that goes out
        // starts the plan again, so a sequence on a fader being dragged restarts with every step
        // and the one for where the fader stops plays out.
        auto const stop = isFinal && plan->StopsOnRelease;

        if (!stop && !(sent && TakesInput(controlIndex)))
        {
            return;
        }

        try
        {
            std::weak_ptr<LivePlayer> weak{ weak_from_this() };

            m_dispatcher.TryEnqueue([weak, controlIndex, stop]()
                {
                    try
                    {
                        auto strong = weak.lock();

                        if (strong == nullptr || strong->m_stopping || strong->m_runner == nullptr)
                        {
                            return;
                        }

                        if (stop)
                        {
                            strong->m_runner->CancelFor(controlIndex);
                            return;
                        }

                        // Found again rather than carried over, in case the layout changed in
                        // between.
                        if (auto const* const latest = strong->m_plans.Find(controlIndex, MessageTrigger::Changes);
                            latest != nullptr && strong->m_outputEnabled)
                        {
                            strong->m_runner->Run(controlIndex, *latest);
                        }
                    }
                    catch (...)
                    {
                        // A plan that could not start is dropped. The channel voice rows went.
                    }
                });
        }
        catch (...)
        {
            // The dispatcher is shutting down.
        }
    }

    _Use_decl_annotations_
    void LivePlayer::QueueSwitchPlan(uint32_t controlIndex, int32_t from, int32_t to) noexcept
    {
        if (!m_outputEnabled || m_runner == nullptr || m_dispatcher == nullptr)
        {
            return;
        }

        try
        {
            std::weak_ptr<LivePlayer> weak{ weak_from_this() };

            m_dispatcher.TryEnqueue([weak, controlIndex, from, to]()
                {
                    try
                    {
                        auto strong = weak.lock();

                        if (strong == nullptr || strong->m_stopping || strong->m_runner == nullptr ||
                            !strong->m_outputEnabled)
                        {
                            return;
                        }

                        // One plan, so what the old position does is not cut short by what the
                        // new one starts: the runner replaces whatever this control is running.
                        auto const plan = strong->m_plans.ForSwitchMove(controlIndex, from, to);

                        strong->m_runner->Run(controlIndex, plan);
                    }
                    catch (...)
                    {
                        // A plan that could not start is dropped. The channel voice rows went.
                    }
                });
        }
        catch (...)
        {
            // The dispatcher is shutting down.
        }
    }
}
