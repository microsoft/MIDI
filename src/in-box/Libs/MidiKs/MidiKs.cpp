// Copyright (c) Microsoft Corporation. All rights reserved.
#include <windows.h>
#include <cguid.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>

#include <devioctl.h>
#include <ks.h>
#include <ksmedia.h>
#include <avrt.h>
#include <wil\com.h>
#include <wil\resource.h>
#include <wil\result_macros.h>
#include <wil\resource.h>

#include "WindowsMidiServices.h"
#include "WindowsMidiServices_i.c"

#include <Devpkey.h>
#include "MidiDefs.h"
#include "MidiKsDef.h"
#include "MidiKsCommon.h"
#include "MidiXProc.h"
#include "MidiKs.h"

#include "midi_timestamp.h"

#include "Feature_Servicing_MIDI2KSOutputWriteHang.h"
#include "Feature_Servicing_MIDI2KSInputRemovalDeadlock.h"
#include "Feature_Servicing_MIDI2TimestampRounding.h"
#include "Feature_Servicing_MIDI2SystemPowerEvents.h"

namespace
{
    // Context for a KS write that the driver may never complete. On abandon this whole
    // struct is deliberately leaked by WriteAbandonablePacketMidiData, because the kernel
    // keeps writing into Overlapped/Header/Payload and signalling CompletionEvent until
    // the IRP finally completes.
    //
    // Do not give this RAII cleanup, a destructor, or move it back onto the stack. Freeing
    // it while the IRP is outstanding lets the kernel write into freed memory, which shows
    // up later as random heap corruption in midisrv, far away from this code.
    struct KsAbandonableWrite
    {
        OVERLAPPED Overlapped{};
        KSSTREAM_HEADER Header{};
        std::unique_ptr<BYTE[]> Payload;
        wil::unique_event CompletionEvent;
        wil::unique_handle PinHandle;
    };
}

KSMidiDevice::~KSMidiDevice()
{
    Shutdown();
}

_Use_decl_annotations_
HRESULT
KSMidiDevice::Initialize(
    LPCWSTR device,
    HANDLE filter,
    UINT pinId,
    MidiTransport transport,
    ULONG& bufferSize,
    DWORD* mmcssTaskId,
    MessageOptionFlags optionFlags,
    MidiFlow flow,
    IMidiCallback *callback,
    LONGLONG context
)
{
    m_Transport = transport;

    m_FilterFilename = wil::make_cotaskmem_string_nothrow(device);
    RETURN_IF_NULL_ALLOC(m_FilterFilename);

    if (!filter)
    {
        // Wrapper opens the handle internally.
        m_FilterHandleWrapper = std::make_unique<KsHandleWrapper>(m_FilterFilename.get());
        RETURN_IF_FAILED(m_FilterHandleWrapper->Open());
    }
    else
    {
        // Duplicate the incoming handle and assign it to the wrapper directly.
        HANDLE dupHandle = nullptr;
        RETURN_IF_WIN32_BOOL_FALSE(
            DuplicateHandle(GetCurrentProcess(), filter, GetCurrentProcess(), &dupHandle, 0, FALSE, DUPLICATE_SAME_ACCESS));

        m_FilterHandleWrapper = std::make_unique<KsHandleWrapper>(m_FilterFilename.get());
        m_FilterHandleWrapper->SetHandle(wil::unique_handle(dupHandle));
        RETURN_IF_FAILED(m_FilterHandleWrapper->RegisterForNotifications());
    }

    // cache the pin id, callback, context, and the requested
    // mmcss task id, these are needed to restore state in the event of a
    // query remove cancel
    m_PinID = pinId;
    m_Callback = callback;
    m_Context = context;
    m_MmcssTaskId = *mmcssTaskId;
    m_BufferSize = bufferSize;
    m_OptionFlags = optionFlags;
    m_Flow = flow;

    // Open and start the stream (handles both cross process and legacy transfers)
    // Opening the stream enables removal and restore callbacks, so we need to hold the
    // lock for the remainder of initialization
    auto lock = m_lock.lock_exclusive();
    RETURN_IF_FAILED(OpenStream());

    // return the mmcss task id and buffer size actually used.
    *mmcssTaskId = m_MmcssTaskId;
    bufferSize = m_BufferSize;
    return S_OK;
}

void
KSMidiDevice::OnRemoveCallback()
{
    if (Feature_Servicing_MIDI2KSInputRemovalDeadlock::IsEnabled())
    {
        // Runs before KsHandleWrapper::Close, which is the only chance to release anything
        // still holding the pin wrapper lock.
        OnRemoveCallbackInternal();
    }

    if (Feature_Servicing_MIDI2KSOutputWriteHang::IsEnabled())
    {
        if (m_WriteTerminateEvent)
        {
            // Must happen before the lock, which an uncompleted write is holding shared.
            m_WriteTerminateEvent.SetEvent();
        }
    }

    // Block until initialization and any pending message sends
    // have completed
    auto lock = m_lock.lock_exclusive();

    // we have a surprise removal/query remove, 
    // shut down the cross process midi pump to prevent further
    // attempts to use the shared memory buffers.
    if (m_CrossProcessMidiPump)
    {
        m_CrossProcessMidiPump->Shutdown();
        m_CrossProcessMidiPump.reset();
    }

    m_DeviceRemoved = true;
}

void
KSMidiDevice::OnRestoreCallback()
{
    // Block until initialization and any pending message sends
    // have completed
    auto lock = m_lock.lock_exclusive();

    if (m_DeviceRemoved)
    {
        // The device was removed and query remove was cancelled,
        // restore the stream
        if (SUCCEEDED(OpenStream()))
        {
            m_DeviceRemoved = false;
        }
    }
}

HRESULT
KSMidiDevice::OpenStream()
{
    if (Feature_Servicing_MIDI2KSOutputWriteHang::IsEnabled())
    {
        if (!m_WriteTerminateEvent)
        {
            m_WriteTerminateEvent.create(wil::EventOptions::ManualReset);
        }

        // Re-arm after a query remove cancel, otherwise every later write aborts immediately.
        m_WriteTerminateEvent.ResetEvent();
    }

    auto cleanupOnFailure = wil::scope_exit([&]() {
        if (m_CrossProcessMidiPump)
        {
            m_CrossProcessMidiPump->Shutdown();
            m_CrossProcessMidiPump.reset();
        }
    });

    // If we do not yet have the pin handle wrapper, create and initialize it
    if (!m_PinHandleWrapper)
    {   
        // Duplicate the handle to safely pass it to another component or store it.
        wil::unique_handle handleDupe(m_FilterHandleWrapper->GetHandle());
        RETURN_IF_NULL_ALLOC(handleDupe);

        m_PinHandleWrapper = std::make_unique<KsHandleWrapper>(m_FilterFilename.get(), m_PinID, m_Transport, handleDupe.get());

        // register our callbacks before the pin is opened, so the handler is ready
        // to go immediately after it is opened.
        RETURN_IF_FAILED(m_PinHandleWrapper->RegisterOnRemoveCallback([this]()
            {
                OnRemoveCallback();
            }));
        RETURN_IF_FAILED(m_PinHandleWrapper->RegisterOnRestoreCallback([this]()
            {
                OnRestoreCallback();
            }));

        RETURN_IF_FAILED(m_PinHandleWrapper->Open());
    }

    BOOL looped = ((m_Transport == MidiTransport_CyclicByteStream) || (m_Transport == MidiTransport_CyclicUMP));

    if (looped)
    {
        // If we do not yet have the MEMORY_MAPPED_PIPE data filled in, create and initialize
        // it.
        if (!m_MidiPipe)
        {
            GUID generatedName;
            wil::unique_cotaskmem_string readEventName;

            m_MidiPipe.reset(new (std::nothrow) MEMORY_MAPPED_PIPE);
            RETURN_IF_NULL_ALLOC(m_MidiPipe);

            m_MidiPipe->MessageOptions = m_OptionFlags;
            m_MidiPipe->DataFormat = (m_Transport == MidiTransport_CyclicByteStream)?MidiDataFormats_ByteStream:MidiDataFormats_UMP;

            // generate a unique name for the read event
            RETURN_IF_FAILED(CoCreateGuid(&generatedName));
            RETURN_IF_FAILED(StringFromCLSID(generatedName, &readEventName));

            m_MidiPipe->WriteEvent.create(wil::EventOptions::ManualReset);

            m_MidiPipe->ReadEventName = L"Global\\";
            m_MidiPipe->ReadEventName += readEventName.get();
            m_MidiPipe->ReadEvent.reset(CreateEvent(NULL, TRUE, FALSE, m_MidiPipe->ReadEventName.c_str()));
        }

        // We're looped, so create the cross process midi pump and configure
        // for cross process data flow
        m_CrossProcessMidiPump.reset(new (std::nothrow) CMidiXProc());
        RETURN_IF_NULL_ALLOC(m_CrossProcessMidiPump);

        // if we're looped (cyclic buffer), we need to
        // configure the buffer, registers, and event.
        RETURN_IF_FAILED(ConfigureLoopedBuffer());
        RETURN_IF_FAILED(ConfigureLoopedRegisters());
        RETURN_IF_FAILED(ConfigureLoopedEvent());
    }
    else
    {
        // Buffer size isn't applicable for
        // legacy messages sent through ioctl
        m_BufferSize = 0;
    }

    // Start the pin (applicable for both looped and legacy)
    RETURN_IF_FAILED(PinSetState(KSSTATE_ACQUIRE));
    RETURN_IF_FAILED(PinSetState(KSSTATE_PAUSE));
    RETURN_IF_FAILED(PinSetState(KSSTATE_RUN));

    // The pin is ready to go, initialize the cross process midi pump to start moving data
    if (m_CrossProcessMidiPump)
    {
        std::unique_ptr<MEMORY_MAPPED_PIPE> emptyPipe;
        RETURN_IF_FAILED(m_CrossProcessMidiPump->Initialize(&m_MmcssTaskId, (m_Flow == MidiFlowIn)?m_MidiPipe:emptyPipe, (m_Flow == MidiFlowOut)?m_MidiPipe:emptyPipe, m_Callback, m_Context, true));
    }

    cleanupOnFailure.release();

    return S_OK;
}

HRESULT
KSMidiDevice::Shutdown()
{
    if (Feature_Servicing_MIDI2KSOutputWriteHang::IsEnabled())
    {
        if (m_WriteTerminateEvent)
        {
            // Must happen before the lock, which an uncompleted write is holding shared.
            m_WriteTerminateEvent.SetEvent();
        }
    }

    {
        auto lock = m_lock.lock_exclusive();

        // tear down all cross process work before
        // closing out pin and filter handles, which will
        // invalidate the memory addresses.
        if (m_CrossProcessMidiPump)
        {
            m_CrossProcessMidiPump->Shutdown();
            m_CrossProcessMidiPump.reset();
        }

        if (m_MidiPipe)
        {
            m_MidiPipe->Data.BufferAddress = nullptr;
            m_MidiPipe->Registers.ReadPosition = nullptr;
            m_MidiPipe->Registers.WritePosition = nullptr;
        }

        if (m_PinHandleWrapper && m_PinHandleWrapper->IsOpen())
        {
            RETURN_IF_FAILED(PinSetState(KSSTATE_PAUSE));
            RETURN_IF_FAILED(PinSetState(KSSTATE_ACQUIRE));
            RETURN_IF_FAILED(PinSetState(KSSTATE_STOP));
        }
    }

    m_PinHandleWrapper.reset();
    m_FilterHandleWrapper.reset();
    
    // if a worker has configured mmcss and hasn't yet cleaned
    // it up, this is our last chance
    DisableMmcss(m_MmcssHandle);

    return S_OK;
}

_Use_decl_annotations_
HRESULT
KSMidiDevice::PinSetState(
    KSSTATE pinState
)
{
    KSPROPERTY property {0};
    ULONG propertySize {sizeof(property)};

    property.Set    = KSPROPSETID_Connection; 
    property.Id     = KSPROPERTY_CONNECTION_STATE;       
    property.Flags  = KSPROPERTY_TYPE_SET;

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    // Using lamba function to prevent handle from dissapearing when being used. 
    RETURN_IF_FAILED(m_PinHandleWrapper->Execute([&](HANDLE h) {
        return SyncIoctl(
            h,
            IOCTL_KS_PROPERTY,
            &property,
            propertySize,
            &pinState,
            sizeof(KSSTATE),
            nullptr);
    }));

    m_CurrentState = pinState;
    return S_OK;
}

HRESULT
KSMidiDevice::ConfigureLoopedBuffer()
{
    KSMIDILOOPED_BUFFER_PROPERTY property {0};
    KSMIDILOOPED_BUFFER buffer{0};
    ULONG propertySize {sizeof(property)};

    property.Property.Set           = KSPROPSETID_MidiLoopedStreaming; 
    property.Property.Id            = KSPROPERTY_MIDILOOPEDSTREAMING_BUFFER;       
    property.Property.Flags         = KSPROPERTY_TYPE_GET;

    // Seems to be a reasonable balance for now,
    // TBD make this configurable via api or registry.
    property.RequestedBufferSize    = m_BufferSize;

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    RETURN_IF_FAILED(m_PinHandleWrapper->Execute([&](HANDLE h) {
        return SyncIoctl(
            h,
            IOCTL_KS_PROPERTY,
            &property,
            propertySize,
            &buffer,
            sizeof(buffer),
            nullptr);
    }));

    m_MidiPipe->Data.BufferAddress = (PBYTE) buffer.BufferAddress;
    m_BufferSize = m_MidiPipe->Data.BufferSize = buffer.ActualBufferSize;
    return S_OK;
}

HRESULT
KSMidiDevice::ConfigureLoopedRegisters()
{
    KSPROPERTY property {0};
    KSMIDILOOPED_REGISTERS registers {0};
    ULONG propertySize {sizeof(property)};

    property.Set    = KSPROPSETID_MidiLoopedStreaming; 
    property.Id     = KSPROPERTY_MIDILOOPEDSTREAMING_REGISTERS;       
    property.Flags  = KSPROPERTY_TYPE_GET;

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    RETURN_IF_FAILED(m_PinHandleWrapper->Execute([&](HANDLE h) {
        return SyncIoctl(
            h,
            IOCTL_KS_PROPERTY,
            &property,
            propertySize,
            &registers,
            sizeof(registers),
            nullptr);
    }));

    m_MidiPipe->Registers.ReadPosition = (PULONG) registers.ReadPosition;
    m_MidiPipe->Registers.WritePosition = (PULONG) registers.WritePosition;

    return S_OK;
}

HRESULT
KSMidiDevice::ConfigureLoopedEvent()
{
    KSPROPERTY property {0};
    ULONG propertySize {sizeof(property)};
    KSMIDILOOPED_EVENT2 LoopedEvent {0};

    LoopedEvent.WriteEvent = m_MidiPipe->WriteEvent.get();
    LoopedEvent.ReadEvent = m_MidiPipe->ReadEvent.get();

    property.Set    = KSPROPSETID_MidiLoopedStreaming; 
    property.Id     = KSPROPERTY_MIDILOOPEDSTREAMING_NOTIFICATION_EVENT;       
    property.Flags  = KSPROPERTY_TYPE_SET;

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    RETURN_IF_FAILED(m_PinHandleWrapper->Execute([&](HANDLE h) {
        return SyncIoctl(
            h,
            IOCTL_KS_PROPERTY,
            &property,
            propertySize,
            &LoopedEvent,
            sizeof(LoopedEvent),
            nullptr);
    }));

    return S_OK;
}

_Use_decl_annotations_
HRESULT
KSMidiOutDevice::Initialize(
    LPCWSTR device,
    HANDLE filter,
    UINT pinId,
    MidiTransport transport,
    ULONG bufferSize,
    DWORD* mmcssTaskId,    
    MessageOptionFlags optionFlags
)
{
    RETURN_IF_FAILED(KSMidiDevice::Initialize(device, filter, pinId, transport, bufferSize, mmcssTaskId, optionFlags, MidiFlowOut, nullptr, 0));

    return S_OK;
}

_Use_decl_annotations_
HRESULT
KSMidiOutDevice::SendMidiMessage(
    MessageOptionFlags optionFlags,
    void * midiData,
    UINT32 length,
    LONGLONG position
)
{
    auto lock = m_lock.lock_shared();

    // The length must be one of the valid UMP data lengths
    RETURN_HR_IF(E_INVALIDARG, length == 0);
    RETURN_HR_IF(E_HANDLE, m_DeviceRemoved);

    if (m_CrossProcessMidiPump)
    {
        auto hr = m_CrossProcessMidiPump->SendMidiMessage(optionFlags, midiData, length, position);
        LOG_IF_FAILED(hr);
        return hr;
    }
    else
    {
        // using standard, write via standard streaming ioctls
        auto hr = WritePacketMidiData(midiData, length, position);
        LOG_IF_FAILED(hr);
        return hr;
    }
}

_Use_decl_annotations_
HRESULT
KSMidiOutDevice::WritePacketMidiData(
    void* midiData,
    UINT32 length,
    LONGLONG position
)
{
    if (Feature_Servicing_MIDI2KSOutputWriteHang::IsEnabled())
    {
        return WriteAbandonablePacketMidiData(midiData, length, position);
    }

    // For legacy midi 1, the position is not provided to
    // the driver via either the PresentationTime, or the
    // TimeDetaMs
    UNREFERENCED_PARAMETER(position);

    KSSTREAM_HEADER kssh {0};
    KSMUSICFORMAT *event = nullptr;
    UINT32 totalLength = 0;

    // total size of the payload is the leading structure + message size
    totalLength = DWORD_ALIGN(sizeof(KSMUSICFORMAT) + length);

    // allocate and zero an event, so we can send everything as a single message
    event = reinterpret_cast<KSMUSICFORMAT*>(new BYTE[totalLength]{0});
    RETURN_HR_IF(E_OUTOFMEMORY, nullptr == event);

    auto cleanupOnExit = wil::scope_exit([&]()
    {
        delete[] event;
    });

    // The byte count here is the size of the actual midi message, without
    // leading KSMUSICFORMAT structure size or padding
    event->ByteCount = length;

    // now we can copy over the message data into the KSMUSICFORMAT
    CopyMemory(event + 1, midiData, length);

    kssh.Size = sizeof(KSSTREAM_HEADER);

    // mirroring win32 midi, presentation time on outgoing messages
    // is always 1.
    kssh.PresentationTime.Numerator = 1;
    kssh.PresentationTime.Denominator = 1;

    // the length here is the allocated size of event, so 
    // header structure + data + padding
    kssh.DataUsed = kssh.FrameExtent = totalLength;

    kssh.Data = reinterpret_cast<BYTE*>(event);

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    HRESULT hr = m_PinHandleWrapper->Execute([&](HANDLE h) {
        return SyncIoctl(
            h,
            IOCTL_KS_WRITE_STREAM,
            nullptr,
            0,
            (UCHAR*)&kssh,
            kssh.Size,
            nullptr);
    });

    RETURN_IF_FAILED(hr);

    return S_OK;
}

_Use_decl_annotations_
HRESULT
KSMidiOutDevice::WriteAbandonablePacketMidiData(
    void* midiData,
    UINT32 length,
    LONGLONG position
)
{
    if (m_OutputDisabled.load())
    {
        return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_AVAILABLE);
    }

    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    UINT32 totalLength = DWORD_ALIGN(sizeof(KSMUSICFORMAT) + length);

    auto context = std::make_unique<KsAbandonableWrite>();

    context->Payload.reset(new (std::nothrow) BYTE[totalLength]{0});
    RETURN_IF_NULL_ALLOC(context->Payload);

    auto musicFormat = reinterpret_cast<KSMUSICFORMAT*>(context->Payload.get());
    musicFormat->ByteCount = length;
    CopyMemory(musicFormat + 1, midiData, length);

    context->Header.Size = sizeof(KSSTREAM_HEADER);
    context->Header.PresentationTime.Numerator = 1;
    context->Header.PresentationTime.Denominator = 1;

    UNREFERENCED_PARAMETER(position);

    context->Header.DataUsed = context->Header.FrameExtent = totalLength;
    context->Header.Data = context->Payload.get();

    // Owning a duplicate keeps the wrapper lock from being held across the write.
    context->PinHandle.reset(m_PinHandleWrapper->GetHandle());
    RETURN_HR_IF_NULL(E_HANDLE, context->PinHandle);

    context->CompletionEvent.create(wil::EventOptions::ManualReset);
    context->Overlapped.hEvent = context->CompletionEvent.get();

    ULONG bytesReturned{ 0 };

    if (DeviceIoControl(
            context->PinHandle.get(),
            IOCTL_KS_WRITE_STREAM,
            nullptr,
            0,
            &context->Header,
            context->Header.Size,
            &bytesReturned,
            &context->Overlapped))
    {
        m_ConsecutiveWriteTimeouts = 0;
        return S_OK;
    }

    DWORD lastError = GetLastError();
    if (lastError != ERROR_IO_PENDING)
    {
        m_ConsecutiveWriteTimeouts = 0;
        RETURN_IF_FAILED(HRESULT_FROM_WIN32(lastError));
    }

    HANDLE waitHandles[] = { context->CompletionEvent.get(), m_WriteTerminateEvent.get() };
    DWORD waitCount = m_WriteTerminateEvent ? ARRAYSIZE(waitHandles) : 1;
    ULONG timeout = WriteTimeoutBaseMilliseconds + (totalLength * WriteTimeoutMillisecondsPerByte);

    DWORD waitResult = WaitForMultipleObjects(waitCount, waitHandles, FALSE, timeout);

    if (waitResult == WAIT_OBJECT_0)
    {
        HRESULT completionResult = S_OK;
        if (!GetOverlappedResult(context->PinHandle.get(), &context->Overlapped, &bytesReturned, FALSE))
        {
            completionResult = HRESULT_FROM_WIN32(GetLastError());
        }

        m_ConsecutiveWriteTimeouts = 0;
        RETURN_IF_FAILED(completionResult);

        return S_OK;
    }

    HRESULT hr = (waitResult == WAIT_TIMEOUT) ?
        HRESULT_FROM_WIN32(ERROR_TIMEOUT) :
        HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED);

    CancelIoEx(context->PinHandle.get(), &context->Overlapped);

    if (WaitForSingleObject(context->CompletionEvent.get(), WriteCancelGraceMilliseconds) != WAIT_OBJECT_0)
    {
        // Intentional leak. Some devices (seen on Arduino/CircuitPython USB MIDI) ignore
        // both CancelIoEx and cleanup, so this IRP stays outstanding until the hardware is
        // physically removed. The kernel still owns the payload, overlapped and completion
        // event, so calling the destructor here corrupts the heap when the IRP completes.
        //
        // The pin handle is the one thing that must NOT be leaked. The IRP can only
        // complete once every handle to the pin is closed, and the thread that issued it
        // cannot finish terminating until then, because thread exit waits on its own
        // pending IRPs. Leaking this handle deadlocks client teardown.
        context->PinHandle.reset();
        context.release();

        m_OutputDisabled = true;

        // Dropping the last pin handle triggers IRP_MJ_CLEANUP, the only remaining chance
        // for the driver to release the abandoned write.
        m_PinHandleWrapper->Close();
    }
    else if (hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT))
    {
        // A wedged pin stops completing write IRPs entirely, so retiring it keeps senders
        // and client teardown from blocking on every subsequent message.
        if (m_ConsecutiveWriteTimeouts.fetch_add(1) + 1 >= ConsecutiveWriteTimeoutLimit)
        {
            m_OutputDisabled = true;
        }
    }

    RETURN_IF_FAILED(hr);

    return S_OK;
}

void
KSMidiInDevice::OnRemoveCallbackInternal()
{
    // The worker holds the pin wrapper lock shared for the whole blocking read, and the
    // PnP thread is about to call KsHandleWrapper::Close, which needs it exclusive.
    // SyncIoctl waits on this event, so signalling it releases the reader no matter what
    // the driver does with the cancel. Without this, the cfgmgr32 callback deadlocks and
    // PnP can never finish removing the device, which needs a reboot to clear.
    //
    // Avoid reading m_ThreadHandle here: Shutdown() can concurrently reset it, and the PnP
    // removal callback runs on a different thread. The terminate event handle is only ever
    // created once (during Initialize) and then only signalled, so it is safe to test/use.
    if (m_ThreadTerminateEvent)
    {
        m_ThreadTerminateEvent.SetEvent();
    }
}

HRESULT
KSMidiInDevice::Shutdown()
{
    m_Running = FALSE;

    if (m_ThreadHandle)
    {
        if (Feature_Servicing_MIDI2KSInputRemovalDeadlock::IsEnabled())
        {
            // Ordering matters. The worker holds the pin wrapper lock shared until this event
            // wakes it, and PinSetState below needs that same lock. Signalling afterwards
            // deadlocks against a concurrent KsHandleWrapper::Close.
            m_ThreadTerminateEvent.SetEvent();

            // Pausing the pin works around drivers that clone stream pointers without
            // registering a cancel callback. It is best effort: on a surprise removal the pin
            // is already gone, and failing here must not abandon the rest of the teardown.
            if (m_PinHandleWrapper && m_PinHandleWrapper->IsOpen() && m_CurrentState == KSSTATE_RUN)
            {
                LOG_IF_FAILED(PinSetState(KSSTATE_PAUSE));
            }

            // Wait for the worker to finish using this object rather than for the thread to
            // terminate. A driver holding the worker's read IRP blocks thread termination
            // forever, and joining the thread handle would hang every client behind this.
            if (m_ThreadExitedEvent)
            {
                WaitForSingleObject(m_ThreadExitedEvent.get(), INFINITE);
            }

            // Closing a thread handle does not wait, so a thread still stuck in termination is
            // left to unwind whenever its IRP is finally released.
            m_ThreadHandle.reset();
        }
        else
        {
            // If we have a worker thread (standard bytestream), and the pin is open and running
            // pause the pin prior to stopping the worker thread. This works around an issue
            // with some drivers cloning stream pointers and not registering for a cancel callback,
            // which results in their IRP not being completed. Pausing before terminating the worker thread
            // deletes the stream pointers to get a good cleanup, working around the driver issue.
            if (m_PinHandleWrapper && m_PinHandleWrapper->IsOpen() && m_CurrentState == KSSTATE_RUN)
            {
                RETURN_IF_FAILED(PinSetState(KSSTATE_PAUSE));
            }

            // First shut down the worker thread so it will not
            // attempt to use the pin/filter/swr lock after they've
            // been cleaned up by the base clase.
            m_ThreadTerminateEvent.SetEvent();
            WaitForSingleObject(m_ThreadHandle.get(), INFINITE);
            m_ThreadHandle.reset();
        }
    }

    // safe to clean up the base class now that any looped
    // worker threads are cleaned up.
    HRESULT hr = KSMidiDevice::Shutdown();

    return hr;
}

// PMB: Changed from 256 to 2048 to support larger incoming data chunks with fewer 
//      calls, especially for SysEx. Will want to monitor over time to see if this 
//      has any negative impact.
//#define MIDI_DATA_BUFFER_LENGTH 256
#define MIDI_DATA_BUFFER_LENGTH 2048


typedef struct
{
    KSMUSICFORMAT   ksMusicFormat;
    BYTE            abInputBuffer[MIDI_DATA_BUFFER_LENGTH];
} MIDI_EVENT;

namespace
{
    // Same rationale as KsAbandonableWrite: if a driver will not complete the read IRP, the
    // kernel keeps owning Overlapped/Header/Event, so on abandon the struct is leaked rather
    // than freed. Do not give this RAII cleanup or move it back onto the stack.
    struct KsAbandonableRead
    {
        OVERLAPPED Overlapped{};
        KSSTREAM_HEADER Header{};
        MIDI_EVENT Event{};
        wil::unique_event CompletionEvent;
        wil::unique_handle PinHandle;
    };
}

_Use_decl_annotations_
LONGLONG
KSMidiInDevice::AnchoredInputTimestamp(
    ULONG timeDeltaMs
)
{
    LARGE_INTEGER qpc{ 0 };
    QueryPerformanceCounter(&qpc);

    LONGLONG const now = qpc.QuadPart;
    LONGLONG const deltaTicks = (LONGLONG)timeDeltaMs * m_qpcFrequency / MILLISECONDS_PER_SECOND;
    LONGLONG const maximumAgeTicks = InputTimestampMaximumAgeMilliseconds * m_qpcFrequency / MILLISECONDS_PER_SECOND;

    LONGLONG const timestamp = m_StartTime + deltaTicks;

    if (timestamp > now || now - timestamp > maximumAgeTicks)
    {
        // Only this device's worker thread reads or writes the anchor once the port is running.
        m_StartTime = now - deltaTicks;

        return now;
    }

    return timestamp;
}

HRESULT
KSMidiInDevice::ReadAbandonableMidiData()
{
    if (!m_PinHandleWrapper)
    {
        return E_HANDLE;
    }

    // Allocated once per worker, not per message, so the steady state costs no more than the
    // original stack based read.
    auto context = std::make_unique<KsAbandonableRead>();

    // Owning a duplicate is what keeps the pin wrapper lock from being held across the read.
    // Holding it there let a cfgmgr32 PnP callback deadlock against this thread, which wedges
    // device removal badly enough to need a reboot.
    context->PinHandle.reset(m_PinHandleWrapper->GetHandle());
    RETURN_HR_IF_NULL(E_HANDLE, context->PinHandle);

    context->CompletionEvent.create(wil::EventOptions::ManualReset);

    while (m_Running)
    {
        // Both of these must be cleared before every read. Some drivers accumulate into the
        // event buffer rather than overwriting it from zero, so reusing a dirty buffer makes
        // each read return the whole history again plus the new message.
        ZeroMemory(&context->Event, sizeof(context->Event));

        // The KSSTREAM_HEADER must be reinitialized before each call
        ZeroMemory(&context->Header, sizeof(context->Header));
        context->Header.Size = sizeof(KSSTREAM_HEADER);
        context->Header.PresentationTime.Numerator = 1;
        context->Header.PresentationTime.Denominator = 1;
        context->Header.FrameExtent = sizeof(context->Event);
        context->Header.Data = &context->Event;

        ZeroMemory(&context->Overlapped, sizeof(context->Overlapped));
        context->CompletionEvent.ResetEvent();
        context->Overlapped.hEvent = context->CompletionEvent.get();

        ULONG bytesReturned{ 0 };
        HRESULT hr = S_OK;

        if (!DeviceIoControl(
                context->PinHandle.get(),
                IOCTL_KS_READ_STREAM,
                nullptr,
                0,
                &context->Header,
                context->Header.Size,
                &bytesReturned,
                &context->Overlapped))
        {
            DWORD lastError = GetLastError();

            if (lastError != ERROR_IO_PENDING)
            {
                LOG_IF_FAILED(HRESULT_FROM_WIN32(lastError));
                return HRESULT_FROM_WIN32(lastError);
            }

            HANDLE waitHandles[] = { context->CompletionEvent.get(), m_ThreadTerminateEvent.get() };

            if (WAIT_OBJECT_0 != WaitForMultipleObjects(ARRAYSIZE(waitHandles), waitHandles, FALSE, INFINITE))
            {
                // Terminating. CancelIoEx targets just this request and returns immediately,
                // where CancelIo waits for the cancelled IRPs to complete and therefore never
                // returns against a driver that does not complete them.
                CancelIoEx(context->PinHandle.get(), &context->Overlapped);

                if (WaitForSingleObject(context->CompletionEvent.get(), ReadCancelGraceMilliseconds) != WAIT_OBJECT_0)
                {
                    // Intentional leak, see KsAbandonableRead. The handle is the exception and
                    // must be closed, because the IRP only completes once every handle to the
                    // pin is gone.
                    context->PinHandle.reset();
                    context.release();
                }

                return HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED);
            }

            if (!GetOverlappedResult(context->PinHandle.get(), &context->Overlapped, &bytesReturned, FALSE))
            {
                hr = HRESULT_FROM_WIN32(GetLastError());
            }
        }

        if (SUCCEEDED(hr))
        {
            UINT32 payloadSize = context->Event.ksMusicFormat.ByteCount;
            PVOID data = reinterpret_cast<BYTE*>(&context->Event.ksMusicFormat + 1);

            if (m_MidiInCallback && payloadSize > 0)
            {
                if (Feature_Servicing_MIDI2TimestampRounding::IsEnabled())
                {
                    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
                    {
                        LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, AnchoredInputTimestamp(context->Event.ksMusicFormat.TimeDeltaMs), m_MidiInCallbackContext));
                    }
                    else
                    {
                        LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, m_StartTime + ((LONGLONG)context->Event.ksMusicFormat.TimeDeltaMs * m_qpcFrequency / MILLISECONDS_PER_SECOND), m_MidiInCallbackContext));
                    }
                }
                else
                {
                    LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, m_StartTime + (context->Event.ksMusicFormat.TimeDeltaMs * (m_qpcFrequency / MILLISECONDS_PER_SECOND)), m_MidiInCallbackContext));
                }
            }
        }
        else if (hr == HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED))
        {
            return hr;
        }
        else
        {
            LOG_IF_FAILED(hr);
        }
    }

    return S_OK;
}

HRESULT
KSMidiInDevice::SendRequestToDriver()
{
    if (Feature_Servicing_MIDI2KSInputRemovalDeadlock::IsEnabled())
    {
        return ReadAbandonableMidiData();
    }

    while (m_Running)
    {
        MIDI_EVENT event {0};
        KSSTREAM_HEADER kssh {0};

        // the KSSTREAM_HEADER struct must be reinitialized before
        // each call, or we get an error when we try to call ReadData
        kssh.Size = sizeof(KSSTREAM_HEADER);

        kssh.PresentationTime.Numerator = 1;
        kssh.PresentationTime.Denominator = 1;

        kssh.FrameExtent = sizeof(event);
        kssh.Data = &event;

        if (!m_PinHandleWrapper)
        {
            return E_HANDLE;
        }

        HRESULT hr = m_PinHandleWrapper->Execute([&](HANDLE h) {
            return SyncIoctl(
                h,
                IOCTL_KS_READ_STREAM,
                nullptr,
                0,
                (UCHAR*)&kssh,
                kssh.Size,
                nullptr,
                INFINITE,
                m_ThreadTerminateEvent.get());
        });

        if (SUCCEEDED(hr))
        {
            UINT32 payloadSize = event.ksMusicFormat.ByteCount;
            PVOID data = reinterpret_cast<BYTE*>(&event.ksMusicFormat + 1);

            // if payload size is 0, no need to call back, when the handle
            // is closed and the SyncIoctl returns, it may succeed, but have no data.
            if (m_MidiInCallback && payloadSize > 0)
            {
                // For MidiIn, PresentationTime from the KSSTREAM_HEADER is empty, and legacy drivers provide the TimeDeltaMs
                // in the ksmusicformat, which is the time elapsed from the start of the pin for the given buffer.
                // 
                // convert the delta to HNS time, and then add it to the start time to get the QPC that it would have arrived.
                if (Feature_Servicing_MIDI2TimestampRounding::IsEnabled())
                {
                    if (Feature_Servicing_MIDI2SystemPowerEvents::IsEnabled())
                    {
                        LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, AnchoredInputTimestamp(event.ksMusicFormat.TimeDeltaMs), m_MidiInCallbackContext));
                    }
                    else
                    {
                        LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, m_StartTime + ((LONGLONG)event.ksMusicFormat.TimeDeltaMs * m_qpcFrequency / MILLISECONDS_PER_SECOND), m_MidiInCallbackContext));
                    }
                }
                else
                {
                    LOG_IF_FAILED(m_MidiInCallback->Callback(MessageOptionFlags_None, data, payloadSize, m_StartTime + (event.ksMusicFormat.TimeDeltaMs * (m_qpcFrequency / MILLISECONDS_PER_SECOND)), m_MidiInCallbackContext));
                }
            }
        }
        else
        {
            // if our operation was cancelled, then the pin handle is being closed,
            // exit the worker (even if we are still in a running state)
            if (hr == HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED))
            {
                return HRESULT_FROM_WIN32(ERROR_OPERATION_ABORTED);
            }
            else
            {
                // return hr;
                LOG_IF_FAILED(hr);
            }
        }
    }
    return S_OK;
}

_Use_decl_annotations_
DWORD WINAPI
KSMidiInDevice::MidiInWorker(
    LPVOID param
)
{
    auto coinit = wil::CoInitializeEx(COINIT_MULTITHREADED);

    KSMidiInDevice *This = reinterpret_cast<KSMidiInDevice*>(param);
    if (This)
    {
        // Must fire on every path, including the EnableMmcss failure below, or shutdown waits
        // forever.
        auto signalExit = wil::scope_exit([This]()
            {
                if (Feature_Servicing_MIDI2KSInputRemovalDeadlock::IsEnabled())
                {
                    if (This->m_ThreadExitedEvent)
                    {
                        This->m_ThreadExitedEvent.SetEvent();
                    }
                }
            });

        // Enable MMCSS for the midi in worker thread
        if (SUCCEEDED(EnableMmcss(This->m_ThreadOwnedMmcssHandle, This->m_MmcssTaskId)))
        {
            // signal that our thread is started, and
            // mmcss is configured, so initialization can
            // retrieve the task id.
            This->m_ThreadStartedEvent.SetEvent();
            This->SendRequestToDriver();
            DisableMmcss(This->m_ThreadOwnedMmcssHandle);
        }
    }

    return 0;
}

_Use_decl_annotations_
HRESULT
KSMidiInDevice::Initialize(
    LPCWSTR device,
    HANDLE filter,
    UINT pinId,
    MidiTransport transport,
    ULONG bufferSize,
    DWORD* mmcssTaskId,
    IMidiCallback *callback,
    LONGLONG context,
    MessageOptionFlags optionFlags
)
{
    RETURN_HR_IF(E_INVALIDARG, nullptr == callback);
    RETURN_IF_FAILED(KSMidiDevice::Initialize(device, filter, pinId, transport, bufferSize, mmcssTaskId, optionFlags, MidiFlowIn, callback, context));

    // Start time for the port, the timestamps returned in TimeDeltaMs by
    // legacy drivers is relative to the start time
    LARGE_INTEGER qpc{ 0 };

    QueryPerformanceFrequency(&qpc);
    m_qpcFrequency = qpc.QuadPart;

    QueryPerformanceCounter(&qpc);
    m_StartTime = qpc.QuadPart;

    // Spin up the worker thread if using IOCTL_KS_READ_STREAM
    if (m_Transport == MidiTransport_StandardByteStream)
    {
        m_MmcssTaskId = *mmcssTaskId;

        m_ThreadTerminateEvent.create(wil::EventOptions::ManualReset);
        m_ThreadStartedEvent.create(wil::EventOptions::ManualReset);

        if (Feature_Servicing_MIDI2KSInputRemovalDeadlock::IsEnabled())
        {
            m_ThreadExitedEvent.create(wil::EventOptions::ManualReset);
        }

        m_MidiInCallback = callback;
        m_MidiInCallbackContext = context;

        m_ThreadHandle.reset(CreateThread(nullptr, 0, MidiInWorker, this, 0, nullptr));
        RETURN_LAST_ERROR_IF_NULL(m_ThreadHandle);

        RETURN_HR_IF(E_FAIL, WaitForSingleObject(m_ThreadStartedEvent.get(), 30000) != WAIT_OBJECT_0);

        *mmcssTaskId = m_MmcssTaskId;
    }

    return S_OK;
}
