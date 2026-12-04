// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// "Capture MIDI state now", the button in the title bar. For the moment MIDI freezes, such as a
// music app hanging because the MIDI service stopped responding: one click dumps the service
// and the apps using MIDI and runs the reports, then saves everything as one zip. The
// collecting is in EmergencyCapture.cpp; this is the window's side of it.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "App.xaml.h"
#include "BackgroundWork.h"
#include "Elevation.h"
#include "EmergencyCapture.h"
#include "StringResources.h"

namespace native = ::miditroubleshooter;
namespace emergency = ::miditroubleshooter::emergency;
namespace res = ::miditroubleshooter::resources;

namespace winrt::miditroubleshooter::implementation
{
    namespace
    {
        winrt::hstring StepText(_In_ emergency::Step const step)
        {
            switch (step)
            {
            case emergency::Step::ServiceDump: return res::GetString(L"CaptureStateStepServiceDump");
            case emergency::Step::AppDumps:    return res::GetString(L"CaptureStateStepAppDumps");
            case emergency::Step::Services:    return res::GetString(L"CaptureStateStepServices");
            case emergency::Step::EventLog:    return res::GetString(L"CaptureStateStepEventLog");
            case emergency::Step::MidiDiag:    return res::GetString(L"CaptureStateStepMidiDiag");
            case emergency::Step::MidiKsInfo:  return res::GetString(L"CaptureStateStepMidiKsInfo");
            case emergency::Step::Done:
            default:                           return res::GetString(L"CaptureStateStepSaving");
            }
        }

        void ShowInExplorer(_In_ std::wstring const& path) noexcept
        {
            if (auto const idList = ::ILCreateFromPathW(path.c_str()))
            {
                LOG_IF_FAILED(::SHOpenFolderAndSelectItems(idList, 0, nullptr, 0));

                ::ILFree(idList);
            }
        }
    }

    void MainWindow::InitializeStateCapture() noexcept
    {
        try
        {
            // Closing mid-capture would end the process while the dumps are still being written,
            // and leave private memory dumps in the temp folder. The capture dialog says to wait.
            AppWindow().Closing([weak = get_weak()](auto const&, winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args)
                {
                    if (auto const strong = weak.get(); strong != nullptr && strong->m_capturingState)
                    {
                        args.Cancel(true);
                    }
                });
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to set up capturing the MIDI state.")
    }

    _Use_decl_annotations_
    winrt::fire_and_forget MainWindow::OnCaptureStateClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        auto lifetime = get_strong();

        try
        {
            if (m_capturingState)
            {
                co_return;
            }

            // The dumps need administrator rights, so this copy hands over to an elevated one,
            // which starts the capture as soon as its window is up.
            if (!m_elevated)
            {
                if (!RelaunchElevatedForStateCapture())
                {
                    co_await ShowCaptureResultAsync(res::GetString(L"CaptureStateDeclined"));
                }

                co_return;
            }

            CaptureMidiStateAsync();
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to start capturing the MIDI state.")
    }

    bool MainWindow::RelaunchElevatedForStateCapture() noexcept
    {
        try
        {
            // ownership goes to the elevated copy before it starts, or it finds this window
            // still up, raises it, and exits just as this one closes
            ::midiapp::SingleInstance::Release();

            if (native::TryRelaunchElevated(L"--relaunched --capture-midi-state"))
            {
                Close();
                return true;
            }

            ::midiapp::SingleInstance::Reacquire();
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to relaunch with administrator rights to capture the MIDI state.")

        return false;
    }

    winrt::fire_and_forget MainWindow::CaptureMidiStateAsync() noexcept
    {
        auto lifetime = get_strong();

        if (m_capturingState || m_openDialog != nullptr || m_closing)
        {
            co_return;
        }

        m_capturingState = true;

        auto const clearBusy = wil::scope_exit([this]() noexcept
            {
                m_capturingState = false;

                try
                {
                    if (!m_closing)
                    {
                        CaptureStateButton().IsEnabled(true);
                    }
                }
                catch (...)
                {
                }
            });

        std::wstring folder{};

        try
        {
            CaptureStateButton().IsEnabled(false);

            auto const dialog = CaptureStateDialog();
            dialog.XamlRoot(Content().XamlRoot());

            CaptureStateStepText().Text(StepText(emergency::Step::ServiceDump));
            CaptureStateProgress().Value(0);

            // It has no buttons, but Escape would still close it, so it stays up until the
            // capture says it's done. Shared, because on the closing path the handler is left
            // registered: removing it there would touch XAML from the background thread.
            auto const allowClose = std::make_shared<bool>(false);

            auto const closingToken = dialog.Closing([allowClose](controls::ContentDialog const&, controls::ContentDialogClosingEventArgs const& args)
                {
                    if (!*allowClose)
                    {
                        args.Cancel(true);
                    }
                });

            m_openDialog = dialog;
            auto const shown = dialog.ShowAsync();

            emergency::CaptureContext context{};
            context.ToolVersion = m_systemInformation.ToolVersion;
            context.WindowsVersion = m_systemInformation.WindowsVersion;
            context.Elevated = m_elevated;

            auto const queue = DispatcherQueue();
            emergency::CaptureResult result{};

            co_await native::RunOnBackgroundAsync([&result, &context, queue, weak = get_weak()]()
                {
                    result = emergency::Capture(context, [queue, weak](emergency::Step const step)
                        {
                            queue.TryEnqueue([weak, step]()
                                {
                                    try
                                    {
                                        if (auto const strong = weak.get(); strong != nullptr && !strong->m_closing)
                                        {
                                            strong->CaptureStateStepText().Text(StepText(step));
                                            strong->CaptureStateProgress().Value(static_cast<double>(step));
                                        }
                                    }
                                    catch (...)
                                    {
                                    }
                                });
                        });
                });

            folder = result.Folder;

            // a queue that refused the resume means the window is going away, and this is
            // still on the background thread, where no XAML may be touched
            if (m_closing)
            {
                emergency::DeleteFolder(folder);
                co_return;
            }

            *allowClose = true;
            dialog.Hide();
            dialog.Closing(closingToken);
            m_openDialog = nullptr;

            // only one dialog can be open at a time, including one still closing
            co_await shown;

            if (m_closing)
            {
                emergency::DeleteFolder(folder);
                co_return;
            }

            if (folder.empty())
            {
                co_await ShowCaptureResultAsync(res::GetString(L"CaptureStateNoFolder"));
                co_return;
            }

            // Saved somewhere the customer chooses. A canceled dialog is asked about, so an
            // accidental Cancel doesn't throw away the state of a freeze that may not come back.
            std::wstring path{};

            while (path.empty())
            {
                path = ShowSaveFileDialog(std::wstring{ res::GetString(L"SaveZipFileType") }, L"zip", emergency::SuggestedFileName());

                if (path.empty() &&
                    co_await ConfirmAsync(res::GetString(L"CaptureStateDiscardTitle"), res::GetString(L"CaptureStateDiscardMessage")))
                {
                    emergency::DeleteFolder(folder);
                    co_return;
                }

                if (m_closing)
                {
                    emergency::DeleteFolder(folder);
                    co_return;
                }
            }

            CaptureStateButton().IsEnabled(false);

            bool zipped{ false };

            co_await native::RunOnBackgroundAsync([&zipped, &folder, &path]()
                {
                    zipped = emergency::ZipFolder(folder, path);
                });

            if (m_closing)
            {
                if (zipped)
                {
                    emergency::DeleteFolder(folder);
                }

                co_return;
            }

            // Nothing is thrown away when the zip can't be written: the files stay in their
            // folder, which is shown instead.
            if (!zipped)
            {
                ShowInExplorer(folder);
                co_await ShowCaptureResultAsync(res::FormatString(L"CaptureStateZipFailedFormat", winrt::hstring{ folder }));
                co_return;
            }

            emergency::DeleteFolder(folder);
            ShowInExplorer(path);

            if (!result.ServiceDumped)
            {
                co_await ShowCaptureResultAsync(res::FormatString(L"CaptureStateNoServiceDumpFormat",
                    winrt::hstring{ path }, winrt::hstring{ result.ServiceDumpError }));
            }
        }
        catch (...)
        {
            m_openDialog = nullptr;

            // a capture that went wrong partway through still mustn't leave its dumps behind
            emergency::DeleteFolder(folder);

            MIDI_TSHOOT_LOG_GENERAL_EXCEPTION(L"Unable to capture the MIDI state.");
        }
    }

    _Use_decl_annotations_
    foundation::IAsyncAction MainWindow::ShowCaptureResultAsync(winrt::hstring const message)
    {
        auto lifetime = get_strong();

        if (m_openDialog != nullptr || m_closing)
        {
            co_return;
        }

        try
        {
            CaptureStateResultDialog().Title(winrt::box_value(res::GetString(L"CaptureStateResultTitle")));
            CaptureStateResultText().Text(message);
            CaptureStateResultDialog().XamlRoot(Content().XamlRoot());

            m_openDialog = CaptureStateResultDialog();

            co_await CaptureStateResultDialog().ShowAsync();

            m_openDialog = nullptr;
        }
        catch (...)
        {
            m_openDialog = nullptr;
        }
    }
}
