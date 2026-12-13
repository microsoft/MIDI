// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include "pch.h"
#include "McpPipe.h"
#include "McpControl.h"
#include "McpDispatch.h"
#include "McpMessages.h"
#include <sddl.h>
#include <wil/resource.h>
#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

#pragma comment(lib, "advapi32.lib")

namespace commandkit::mcp
{
    namespace
    {
        struct LocalDelete
        {
            void operator()(_In_opt_ void* pointer) const noexcept { LocalFree(pointer); }
        };
        using LocalMemory = std::unique_ptr<void, LocalDelete>;

        struct NativeControlLease final : ControlLease
        {
            wil::unique_handle handle;
        };

        wil::unique_handle Event()
        {
            wil::unique_handle result{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
            THROW_LAST_ERROR_IF(!result);
            return result;
        }

        void Cancel(_In_ HANDLE pipe, _Inout_ OVERLAPPED& operation) noexcept
        {
            if (!CancelIoEx(pipe, &operation) && GetLastError() != ERROR_NOT_FOUND) { LOG_LAST_ERROR(); }
            DWORD transferred{};
            if (!GetOverlappedResult(pipe, &operation, &transferred, TRUE) &&
                GetLastError() != ERROR_OPERATION_ABORTED && GetLastError() != ERROR_BROKEN_PIPE &&
                GetLastError() != ERROR_PIPE_NOT_CONNECTED) { LOG_LAST_ERROR(); }
        }

        std::atomic<uint64_t> NextPeer{ 1 };
        constexpr size_t MaximumQueuedBytes = 1024 * 1024;

        std::wstring UserSid(_In_ HANDLE process)
        {
            wil::unique_handle token;
            THROW_IF_WIN32_BOOL_FALSE(OpenProcessToken(process, TOKEN_QUERY, token.put()));
            DWORD length{};
            if (GetTokenInformation(token.get(), TokenUser, nullptr, 0, &length) || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
            {
                THROW_HR(E_UNEXPECTED);
            }
            std::vector<std::byte> bytes(length);
            THROW_IF_WIN32_BOOL_FALSE(GetTokenInformation(token.get(), TokenUser, bytes.data(), length, &length));
            auto user = reinterpret_cast<TOKEN_USER const*>(bytes.data());
            wchar_t* text{};
            THROW_IF_WIN32_BOOL_FALSE(ConvertSidToStringSidW(user->User.Sid, &text));
            LocalMemory memory{ text };
            return std::wstring{ text };
        }
    }

    _Use_decl_annotations_
    std::wstring PipeName(std::wstring_view appId, std::wstring_view userSid)
    {
        if (appId.empty() || appId.size() > 64 || !std::all_of(appId.begin(), appId.end(), [](wchar_t c)
            {
                return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-';
            }) || !userSid.starts_with(L"S-1-") || userSid.size() <= 4 || userSid.size() > 184 ||
            !std::all_of(userSid.begin() + 4, userSid.end(), [](wchar_t c) { return (c >= L'0' && c <= L'9') || c == L'-'; }))
        {
            throw std::invalid_argument("Invalid MCP pipe app ID or SID.");
        }
        return L"\\\\.\\pipe\\Microsoft.WindowsMidi." + std::wstring{ appId } + L".Mcp." + std::wstring{ userSid };
    }

    std::wstring CurrentUserSid() { return UserSid(GetCurrentProcess()); }

    _Use_decl_annotations_
    std::wstring ControlName(std::wstring_view appId, std::wstring_view userSid)
    {
        auto const pipe = PipeName(appId, userSid);
        constexpr std::wstring_view prefix{ LR"(\\.\pipe\)" };
        return L"Global\\" + pipe.substr(prefix.size()) + L".Control";
    }

    _Use_decl_annotations_
    std::shared_ptr<ControlLease> TryAcquireControlLease(std::wstring_view appId)
    {
        auto const sid = CurrentUserSid();
        auto const name = ControlName(appId, sid);
        auto const acl = L"O:" + sid + L"D:P(A;;GA;;;" + sid + L")";
        PSECURITY_DESCRIPTOR descriptor{};
        THROW_IF_WIN32_BOOL_FALSE(ConvertStringSecurityDescriptorToSecurityDescriptorW(
            acl.c_str(), SDDL_REVISION_1, &descriptor, nullptr));
        LocalMemory security{ descriptor };
        SECURITY_ATTRIBUTES attributes{ sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE };
        // The handle reserves the global name. No thread owns or waits on this mutex.
        SetLastError(ERROR_SUCCESS);
        wil::unique_handle handle{ CreateMutexExW(&attributes, name.c_str(), 0, READ_CONTROL | SYNCHRONIZE) };
        auto const error = GetLastError();
        THROW_LAST_ERROR_IF(!handle);
        if (error == ERROR_ALREADY_EXISTS) { return {}; }
        auto lease = std::make_shared<NativeControlLease>();
        lease->handle = std::move(handle);
        return lease;
    }

    _Use_decl_annotations_
    bool IsCurrentUserProcess(uint32_t processId)
    {
        wil::unique_handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId) };
        THROW_LAST_ERROR_IF(!process);
        return UserSid(process.get()) == CurrentUserSid();
    }

    _Use_decl_annotations_
    std::wstring ProcessPath(uint32_t processId)
    {
        wil::unique_handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId) };
        THROW_LAST_ERROR_IF(!process);
        std::wstring result(32768, L'\0');
        auto count = static_cast<DWORD>(result.size());
        THROW_IF_WIN32_BOOL_FALSE(QueryFullProcessImageNameW(process.get(), 0, result.data(), &count));
        result.resize(count);
        return result;
    }

    _Use_decl_annotations_
    std::wstring BridgeGreeting(std::wstring_view hostPath)
    {
        if (hostPath.empty() || hostPath.size() > 1024) { throw std::invalid_argument("Invalid MCP bridge host path."); }
        wire::JsonObject greeting;
        greeting.Insert(L"bridge", wire::JsonValue::CreateNumberValue(1));
        greeting.Insert(L"host", wire::JsonValue::CreateStringValue(winrt::hstring{ hostPath }));
        return std::wstring{ greeting.Stringify() };
    }

    _Use_decl_annotations_
    bool ReadBridgeGreeting(std::wstring_view greeting, std::wstring_view executable, std::wstring& identity)
    {
        identity.clear();
        wire::JsonObject value;
        std::wstring host;
        if (executable.empty() || executable.size() > 1024 || greeting.size() > 4096 ||
            !wire::FitsJson(greeting) || !wire::JsonObject::TryParse(winrt::hstring{ greeting }, value)) { return false; }
        auto const version = value.GetNamedValue(L"bridge", nullptr);
        if (!version || version.ValueType() != wire::JsonValueType::Number || version.GetNumber() != 1 ||
            !wire::Text(value, L"host", host) || host.empty() || host.size() > 1024) { return false; }
        identity = L"{\"executable\":" + std::wstring{ wire::JsonValue::CreateStringValue(winrt::hstring{ executable }).Stringify() } +
            L",\"host\":" + std::wstring{ wire::JsonValue::CreateStringValue(host).Stringify() } + L"}";
        return identity.size() <= 4096;
    }

    _Use_decl_annotations_
    bool BridgeOutputValid(std::wstring_view message)
    {
        wire::JsonObject root;
        std::wstring version, method;
        if (!wire::FitsJson(message) || !wire::JsonObject::TryParse(winrt::hstring{ message }, root) ||
            !wire::Text(root, L"jsonrpc", version) || version != L"2.0") { return false; }
        if (root.HasKey(L"method"))
        {
            return !root.HasKey(L"id") && !root.HasKey(L"result") && !root.HasKey(L"error") &&
                wire::Text(root, L"method", method) && !method.empty() &&
                (!root.HasKey(L"params") || wire::Object(root, L"params"));
        }
        if (!root.HasKey(L"id") || root.HasKey(L"result") == root.HasKey(L"error")) { return false; }
        auto const id = root.GetNamedValue(L"id");
        if (id.ValueType() != wire::JsonValueType::Null && id.ValueType() != wire::JsonValueType::String &&
            (id.ValueType() != wire::JsonValueType::Number || !std::isfinite(id.GetNumber()) ||
                std::abs(id.GetNumber()) > 9007199254740991.0 || std::floor(id.GetNumber()) != id.GetNumber())) { return false; }
        if (root.HasKey(L"result")) { return id.ValueType() != wire::JsonValueType::Null && wire::Object(root, L"result"); }
        auto const error = wire::Object(root, L"error");
        auto const code = error ? error.GetNamedValue(L"code", nullptr) : nullptr;
        std::wstring description;
        return code && code.ValueType() == wire::JsonValueType::Number && std::isfinite(code.GetNumber()) &&
            std::floor(code.GetNumber()) == code.GetNumber() && wire::Text(error, L"message", description);
    }

    struct PipePeer::State
    {
        uint64_t id{ NextPeer.fetch_add(1) };
        wil::unique_handle stop{ Event() }, outgoing{ Event() };
        std::atomic<bool> open{ true };
        std::mutex mutex;
        std::deque<std::string> messages;
        size_t bytes{};

        bool Pop(_Out_ std::string& message)
        {
            std::lock_guard lock{ mutex };
            if (messages.empty()) { ResetEvent(outgoing.get()); return false; }
            message = std::move(messages.front());
            messages.pop_front();
            bytes -= message.size();
            if (messages.empty()) { ResetEvent(outgoing.get()); }
            return true;
        }
    };

    _Use_decl_annotations_
    PipePeer::PipePeer(std::shared_ptr<State> state) : m_state(std::move(state)) {}
    PipePeer::~PipePeer() = default;
    uint64_t PipePeer::Id() const noexcept { return m_state->id; }
    bool PipePeer::Open() const noexcept { return m_state->open.load(); }
    void PipePeer::Close() noexcept { m_state->open = false; LOG_IF_WIN32_BOOL_FALSE(SetEvent(m_state->stop.get())); }

    _Use_decl_annotations_
    bool PipePeer::Send(std::wstring_view message)
    {
        auto bytes = winrt::to_string(message);
        if (bytes.empty() || bytes.size() > MaximumMessageBytes || bytes.find_first_of("\r\n") != std::string::npos ||
            bytes.find('\0') != std::string::npos)
        {
            Close();
            return false;
        }
        bytes += '\n';
        bool queued{};
        {
            std::lock_guard lock{ m_state->mutex };
            if (m_state->open && m_state->messages.size() < 16 && bytes.size() <= MaximumQueuedBytes - m_state->bytes)
            {
                m_state->bytes += bytes.size();
                m_state->messages.push_back(std::move(bytes));
                queued = SetEvent(m_state->outgoing.get()) != FALSE;
            }
        }
        if (!queued) { Close(); }
        return queued;
    }

    struct PipeServer::State : std::enable_shared_from_this<State>
    {
        PipeCallbacks callbacks;
        wil::unique_handle stop{ Event() };
        std::vector<std::thread> workers;
        std::atomic<bool> stopped{};
        std::shared_ptr<detail::PipeDispatchQueue> dispatch;

        bool Connect(_In_ HANDLE pipe)
        {
            auto event = Event();
            OVERLAPPED operation{};
            operation.hEvent = event.get();
            if (ConnectNamedPipe(pipe, &operation)) { return true; }
            auto const error = GetLastError();
            if (error == ERROR_PIPE_CONNECTED) { return true; }
            THROW_HR_IF(HRESULT_FROM_WIN32(error), error != ERROR_IO_PENDING);
            HANDLE waits[]{ stop.get(), event.get() };
            auto const result = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (result != WAIT_OBJECT_0 + 1)
            {
                Cancel(pipe, operation);
                THROW_LAST_ERROR_IF(result == WAIT_FAILED);
                return false;
            }
            DWORD bytes{};
            THROW_IF_WIN32_BOOL_FALSE(GetOverlappedResult(pipe, &operation, &bytes, FALSE));
            return true;
        }

        void Exchange(_In_ HANDLE pipe, _In_ std::shared_ptr<PipePeer> const& peer,
            _Inout_ detail::PipeDispatchQueue::Ticket& ticket)
        {
            auto readEvent = Event();
            auto writeEvent = Event();
            OVERLAPPED read{}, write{};
            read.hEvent = readEvent.get();
            write.hEvent = writeEvent.get();
            std::array<char, 4096> input{};
            std::string output;
            size_t written{};
            bool reading{}, writing{}, greeted{};
            auto const greetBy = GetTickCount64() + 10000;
            LineBuffer framing;
            auto cancel = wil::scope_exit([&]
            {
                if (reading) { Cancel(pipe, read); }
                if (writing) { Cancel(pipe, write); }
            });
            auto const startRead = [&]
            {
                ResetEvent(readEvent.get());
                read = {};
                read.hEvent = readEvent.get();
                DWORD count{};
                auto const done = ReadFile(pipe, input.data(), static_cast<DWORD>(input.size()), &count, &read);
                auto const error = done ? ERROR_SUCCESS : GetLastError();
                if (!done && error != ERROR_IO_PENDING) { return false; }
                reading = true;
                if (done) { SetEvent(readEvent.get()); }
                return true;
            };
            if (!startRead()) { return; }
            while (!stopped && peer->Open())
            {
                auto const now = GetTickCount64();
                if (!greeted && now >= greetBy) { return; }
                HANDLE waits[]{ stop.get(), peer->m_state->stop.get(), readEvent.get(), writeEvent.get(), peer->m_state->outgoing.get() };
                auto const timeout = greeted ? 60000u : static_cast<DWORD>(greetBy - now);
                auto const wait = WaitForMultipleObjects(writing ? 4 : 5, waits, FALSE, timeout);
                if (wait == WAIT_OBJECT_0 || wait == WAIT_OBJECT_0 + 1) { return; }
                if (wait == WAIT_TIMEOUT) { if (!greeted) { return; } continue; }
                THROW_LAST_ERROR_IF(wait == WAIT_FAILED);
                if (wait == WAIT_OBJECT_0 + 2)
                {
                    DWORD count{};
                    if (!GetOverlappedResult(pipe, &read, &count, FALSE) || count == 0) { return; }
                    reading = false;
                    std::vector<std::string> lines;
                    if (!framing.Feed(std::string_view{ input.data(), count }, lines)) { return; }
                    for (auto const& line : lines)
                    {
                        std::wstring text{ winrt::to_hstring(line) };
                        if (!greeted)
                        {
                            ULONG process{};
                            THROW_IF_WIN32_BOOL_FALSE(GetNamedPipeClientProcessId(pipe, &process));
                            std::wstring identity;
                            if (!ReadBridgeGreeting(text, ProcessPath(process), identity)) { return; }
                            ticket = dispatch->Connect([self = shared_from_this(), peer, identity = std::move(identity)]
                                {
                                    try { self->callbacks.connected(peer, identity); }
                                    catch (...) { peer->Close(); throw; }
                                }, [self = shared_from_this(), id = peer->Id()] { self->callbacks.closed(id); });
                            if (!ticket) { return; }
                            greeted = true;
                        }
                        else if (!dispatch->Post(ticket, [self = shared_from_this(), peer, text = std::move(text)]
                            {
                                try { if (peer->Open()) { self->callbacks.message(peer, text); } }
                                catch (...) { peer->Close(); throw; }
                            })) { return; }
                    }
                    if (!startRead()) { return; }
                }
                else if (wait == WAIT_OBJECT_0 + 3)
                {
                    DWORD count{};
                    if (!GetOverlappedResult(pipe, &write, &count, FALSE) || count == 0) { return; }
                    writing = false;
                    ResetEvent(writeEvent.get());
                    write = {};
                    write.hEvent = writeEvent.get();
                    written += count;
                    if (written == output.size()) { output.clear(); written = 0; }
                }
                if (!writing)
                {
                    if (output.empty()) { peer->m_state->Pop(output); }
                    if (!output.empty())
                    {
                        ResetEvent(writeEvent.get());
                        DWORD count{};
                        auto const done = WriteFile(pipe, output.data() + written, static_cast<DWORD>(output.size() - written), &count, &write);
                        if (!done && GetLastError() != ERROR_IO_PENDING) { return; }
                        writing = true;
                        if (done) { SetEvent(writeEvent.get()); }
                    }
                }
            }
        }

        void Worker(_In_ wil::unique_hfile pipe) noexcept
        {
            try
            {
                winrt::init_apartment(winrt::apartment_type::multi_threaded);
                auto uninitialize = wil::scope_exit([] { winrt::uninit_apartment(); });
                while (!stopped)
                {
                    if (!Connect(pipe.get())) { break; }
                    auto peer = std::make_shared<PipePeer>(std::make_shared<PipePeer::State>());
                    detail::PipeDispatchQueue::Ticket ticket;
                    try { Exchange(pipe.get(), peer, ticket); }
                    catch (...) { LOG_CAUGHT_EXCEPTION(); }
                    peer->Close();
                    if (!DisconnectNamedPipe(pipe.get()) && GetLastError() != ERROR_PIPE_NOT_CONNECTED) { LOG_LAST_ERROR(); }
                    if (!dispatch->Retire(ticket) && !stopped)
                    {
                        LOG_HR(E_ABORT);
                        stopped = true;
                        LOG_IF_WIN32_BOOL_FALSE(SetEvent(stop.get()));
                    }
                }
            }
            catch (...) { LOG_CAUGHT_EXCEPTION(); }
        }

        void Stop() noexcept
        {
            stopped = true;
            if (dispatch) { dispatch->Stop(); }
            LOG_IF_WIN32_BOOL_FALSE(SetEvent(stop.get()));
            for (auto& worker : workers) { if (worker.joinable()) { worker.join(); } }
            workers.clear();
        }
    };

    PipeServer::PipeServer() = default;
    PipeServer::~PipeServer() { Stop(); }

    _Use_decl_annotations_
    void PipeServer::Start(std::wstring_view appId, PipeCallbacks callbacks)
    {
        if (m_state) { throw std::logic_error("Stop the MCP pipe before restarting it."); }
        if (!callbacks.dispatch || !callbacks.connected || !callbacks.message || !callbacks.closed)
        {
            throw std::invalid_argument("Incomplete MCP pipe callbacks.");
        }
        auto const sid = CurrentUserSid();
        auto const name = PipeName(appId, sid);
        auto const acl = L"D:P(A;;GA;;;" + sid + L")";
        PSECURITY_DESCRIPTOR descriptor{};
        THROW_IF_WIN32_BOOL_FALSE(ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(), SDDL_REVISION_1, &descriptor, nullptr));
        LocalMemory security{ descriptor };
        SECURITY_ATTRIBUTES attributes{ sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE };
        auto state = std::make_shared<State>();
        state->callbacks = std::move(callbacks);
        state->dispatch = std::make_shared<detail::PipeDispatchQueue>(state->callbacks.dispatch);
        std::array<wil::unique_hfile, 4> pipes;
        for (size_t i = 0; i < pipes.size(); ++i)
        {
            auto const first = i == 0 ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0;
            pipes[i].reset(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | first,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                static_cast<DWORD>(pipes.size()), 65536, 65536, 0, &attributes));
            THROW_LAST_ERROR_IF(pipes[i].get() == INVALID_HANDLE_VALUE);
        }
        try
        {
            for (auto& pipe : pipes)
            {
                state->workers.emplace_back([state, pipe = std::move(pipe)]() mutable { state->Worker(std::move(pipe)); });
            }
        }
        catch (...) { state->Stop(); throw; }
        m_state = std::move(state);
    }

    void PipeServer::Stop() noexcept
    {
        auto state = std::exchange(m_state, {});
        if (state) { state->Stop(); }
    }
}
