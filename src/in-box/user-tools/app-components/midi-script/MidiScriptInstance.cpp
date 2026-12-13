// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptInstance.h"

#include "MidiScriptBindings.h"
#include "MidiScriptJs.h"
#include "MidiScriptText.h"
#include "MidiScriptTokenScan.h"
#include "MidiScriptVariables.h"

#include "MidiAppUtf8.h"
#include "UmpMessageFacts.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <new>

namespace midiscript
{
    namespace
    {
        // The name QuickJS gives the script in error locations, such as "midi-script:12:5".
        constexpr char ScriptFileName[]{ "midi-script" };
        constexpr std::string_view ScriptLocation{ "midi-script:" };

        // The midi.declare settings this engine applies (Bindings::Declare).
        constexpr std::string_view EngineDeclareSettings[]{ "outputs", "fullScale", "velocityZeroIsNoteOff" };

        // A Debug build of QuickJS-ng uses about 7 times the stack for each call that a Release
        // build does, so Limits.StackBytes would refuse ordinary scripts. Release builds, which
        // are what ships, use the limit as it is.
#ifdef _DEBUG
        constexpr size_t DebugStackFactor{ 8 };
#else
        constexpr size_t DebugStackFactor{ 1 };
#endif

        consteval bool EngineAppliesEveryDeclareSetting()
        {
            for (auto const& setting : catalog::DeclareSettings)
            {
                if (std::find(std::begin(EngineDeclareSettings), std::end(EngineDeclareSettings), setting) == std::end(EngineDeclareSettings))
                {
                    return false;
                }
            }

            return true;
        }

        static_assert(EngineAppliesEveryDeclareSetting(), "The API catalog has a midi.declare setting the engine doesn't apply.");

        consteval bool MessageNamesMatchCatalog()
        {
            if (std::size(catalog::MethodNames) != static_cast<size_t>(Bindings::Method::Count))
            {
                return false;
            }

            constexpr std::string_view methods[]{ "getBits", "setBits", "getByte", "setByte", "reset", "copyFrom" };

            for (size_t index = 0; index < std::size(methods); index++)
            {
                if (catalog::MethodNames[index] != methods[index])
                {
                    return false;
                }
            }

            // The read-only fields come first in InfoNames, in catalog order.
            if (std::size(catalog::ReadOnlyFieldNames) != static_cast<size_t>(Bindings::Info::Words))
            {
                return false;
            }

            for (size_t index = 0; index < std::size(catalog::ReadOnlyFieldNames); index++)
            {
                if (catalog::ReadOnlyFieldNames[index] != Bindings::InfoNames[index])
                {
                    return false;
                }
            }

            return true;
        }

        static_assert(MessageNamesMatchCatalog(), "The message's methods or read-only fields don't match the API catalog.");

        constexpr int MethodLengths[]{ 3, 4, 1, 2, 2, 1 };
        static_assert(std::size(MethodLengths) == static_cast<size_t>(Bindings::Method::Count));

        constexpr std::string_view ScaleHelperNames[]{ "scaleUp", "scaleDown", "scaleUpZero", "scaleDownZero" };

        // QuickJS wants function names NUL-terminated. Catalog names are short.
        struct FunctionName
        {
            char Text[64]{};

            explicit FunctionName(_In_ std::string_view name) noexcept
            {
                size_t const length = (std::min)(name.size(), sizeof(Text) - 1);
                std::memcpy(Text, name.data(), length);
                Text[length] = '\0';
            }
        };

        JSValue NewGetter(_In_ JSContext* ctx, _In_ JSValue(*getter)(JSContext*, JSValueConst, int), _In_ std::string_view name, _In_ int magic) noexcept
        {
            JSCFunctionType function{};
            function.getter_magic = getter;
            return JS_NewCFunction2(ctx, function.generic, FunctionName{ name }.Text, 0, JS_CFUNC_getter_magic, magic);
        }

        JSValue NewSetter(_In_ JSContext* ctx, _In_ JSValue(*setter)(JSContext*, JSValueConst, JSValueConst, int), _In_ std::string_view name, _In_ int magic) noexcept
        {
            JSCFunctionType function{};
            function.setter_magic = setter;
            return JS_NewCFunction2(ctx, function.generic, FunctionName{ name }.Text, 1, JS_CFUNC_setter_magic, magic);
        }

        JSValue NewMagicFunction(_In_ JSContext* ctx, _In_ JSCFunctionMagic* method, _In_ std::string_view name, _In_ int length, _In_ int magic) noexcept
        {
            return JS_NewCFunctionMagic(ctx, method, FunctionName{ name }.Text, length, JS_CFUNC_generic_magic, magic);
        }

        JSValue NewFunction(_In_ JSContext* ctx, _In_ JSCFunction* function, _In_ std::string_view name, _In_ int length) noexcept
        {
            return JS_NewCFunction(ctx, function, FunctionName{ name }.Text, length);
        }

        // Defines a non-configurable, non-enumerable accessor. Takes the getter and setter.
        bool DefineAccessor(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ std::string_view name, _In_ JSValue getter, _In_ JSValue setter) noexcept
        {
            if (JS_IsException(getter) || JS_IsException(setter))
            {
                JS_FreeValue(ctx, getter);
                JS_FreeValue(ctx, setter);
                return false;
            }

            JSAtom const atom = JS_NewAtomLen(ctx, name.data(), name.size());

            if (atom == JS_ATOM_NULL)
            {
                JS_FreeValue(ctx, getter);
                JS_FreeValue(ctx, setter);
                return false;
            }

            int const defined = JS_DefinePropertyGetSet(ctx, object, atom, getter, setter, 0);
            JS_FreeAtom(ctx, atom);

            return defined >= 0;
        }

        // Defines a property with the given flags. Takes the value.
        bool DefineValue(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ std::string_view name, _In_ JSValue value, _In_ int flags) noexcept
        {
            if (JS_IsException(value))
            {
                return false;
            }

            JSAtom const atom = JS_NewAtomLen(ctx, name.data(), name.size());

            if (atom == JS_ATOM_NULL)
            {
                JS_FreeValue(ctx, value);
                return false;
            }

            int const defined = JS_DefinePropertyValue(ctx, object, atom, value, flags);
            JS_FreeAtom(ctx, atom);

            return defined >= 0;
        }

        // A frozen object holding constants.
        template <typename Constants, typename ValueOf>
        JSValue NewConstants(_In_ JSContext* ctx, _In_ Constants const& constants, _In_ ValueOf valueOf) noexcept
        {
            JSValue object = JS_NewObject(ctx);

            if (JS_IsException(object))
            {
                return object;
            }

            for (auto const& constant : constants)
            {
                if (!DefineValue(ctx, object, constant.Name, JS_NewInt32(ctx, valueOf(constant)), JS_PROP_ENUMERABLE))
                {
                    JS_FreeValue(ctx, object);
                    return JS_EXCEPTION;
                }
            }

            if (JS_FreezeObject(ctx, object) < 0)
            {
                JS_FreeValue(ctx, object);
                return JS_EXCEPTION;
            }

            return object;
        }

        std::wstring_view NumberText(_In_ uint64_t number, _Out_writes_(24) wchar_t* buffer) noexcept
        {
            int const length = swprintf_s(buffer, 24, L"%llu", static_cast<unsigned long long>(number));
            return length > 0 ? std::wstring_view{ buffer, static_cast<size_t>(length) } : std::wstring_view{};
        }

        // The line in "    at onMessage (midi-script:12:5)": the first place in the script.
        uint32_t LineOf(_In_ std::string_view stack) noexcept
        {
            size_t const at = stack.find(ScriptLocation);

            if (at == std::string_view::npos)
            {
                return 0;
            }

            uint32_t line{ 0 };

            for (size_t index = at + ScriptLocation.size(); index < stack.size() && stack[index] >= '0' && stack[index] <= '9'; index++)
            {
                line = line * 10 + static_cast<uint32_t>(stack[index] - '0');

                if (line > 100'000'000)
                {
                    return 0;
                }
            }

            return line;
        }
    }

    // ------------------------------------------------------------------------ loading

    _Use_decl_annotations_
    std::unique_ptr<Instance> Instance::Load(std::string_view text, InstanceEnvironment const& environment, std::wstring& error) noexcept
    {
        error.clear();

        std::unique_ptr<Instance> instance{ new (std::nothrow) Instance() };

        if (!instance)
        {
            try
            {
                error = MakeText(environment.Text, TextId::OutOfMemory, {});
            }
            catch (...)
            {
            }

            return nullptr;
        }

        instance->m_env = environment;

        if (!instance->Setup(text, error))
        {
            return nullptr;
        }

        return instance;
    }

    Instance::~Instance()
    {
        FreeAll();
    }

    _Use_decl_annotations_
    bool Instance::Setup(std::string_view text, std::wstring& error) noexcept
    {
        auto const fail = [&](TextId id) noexcept
            {
                error = WideText(id, {});
                return false;
            };

        if (m_env.Names == nullptr ||
            m_env.Clock == nullptr ||
            (!m_env.Names->Shared.empty() && m_env.Shared == nullptr) ||
            (!m_env.Names->Host.empty() && m_env.HostValues == nullptr) ||
            !midiapp::UmpMessageFacts::Initialize())
        {
            return fail(TextId::InternalError);
        }

        // Section 15.1, step 1: the checks on the text come first.
        if (text.size() > m_env.Limits.ScriptBytes)
        {
            return fail(TextId::ScriptTooBig);
        }

        text = midiapp::WithoutUtf8ByteOrderMark(text);

        {
            std::wstring wide{};

            if (!midiapp::TryUtf8ToWide(text, wide))
            {
                return fail(TextId::ScriptNotUtf8);
            }
        }

        if (!CreateRuntime() || !MakeSandbox() || !RegisterClasses() || !MakeHostObjects() || !MakeGlobals())
        {
            return fail(TextId::InternalError);
        }

        // From here on, the script's memory is limited to MemoryBytes on top of the engine's own.
        size_t const engineBytes = m_allocator.Used;

        JSValue function{ JS_UNDEFINED };
        std::vector<std::string> topLevelFunctions{};

        if (!Compile(text, function, topLevelFunctions, error))
        {
            return false;
        }

        m_allocator.Limit = engineBytes + m_env.Limits.MemoryBytes;

        if (m_allocator.Used > m_allocator.Limit)
        {
            JS_FreeValue(m_context, function);
            return fail(TextId::OutOfMemory);
        }

        // Step 2: the top-level code. It consumes function.
        if (!RunTopLevel(function, error))
        {
            return false;
        }

        // Writes to run from top-level code last only until it ends (section 15.1).
        std::fill(m_run.begin(), m_run.end(), variables::Cleared());

        // Step 3: onMessage has to be a function declaration.
        bool const declared = std::find(topLevelFunctions.begin(), topLevelFunctions.end(), "onMessage") != topLevelFunctions.end();

        JSValue global = JS_GetGlobalObject(m_context);
        JSValue onMessage = JS_GetPropertyStr(m_context, global, "onMessage");
        JS_FreeValue(m_context, global);

        if (JS_IsException(onMessage))
        {
            js::ClearException(m_context);
            return fail(m_allocator.Exceeded ? TextId::OutOfMemory : TextId::MissingOnMessage);
        }

        if (!declared || !JS_IsFunction(m_context, onMessage))
        {
            JS_FreeValue(m_context, onMessage);
            return fail(TextId::MissingOnMessage);
        }

        m_onMessage = onMessage;
        m_outputCount = (std::max)(static_cast<uint32_t>(m_outputNames.size()), 1u);

        try
        {
            m_notes.Prepare(m_outputCount);
            m_forwards.resize(m_env.Limits.ForwardsPerCall);
            m_forwardRun.resize(static_cast<size_t>(m_env.Limits.ForwardsPerCall) * m_run.size());
        }
        catch (...)
        {
            return fail(TextId::InternalError);
        }

        // The host's names are read only while loading: the step may change them afterward.
        m_env.Names = nullptr;
        m_phase = Phase::Ready;

        return true;
    }

    bool Instance::CreateRuntime() noexcept
    {
        m_runtime = JS_NewRuntime2(&Bindings::MallocFunctions, this);

        if (m_runtime == nullptr)
        {
            return false;
        }

        JS_SetRuntimeOpaque(m_runtime, this);
        JS_SetMaxStackSize(m_runtime, m_env.Limits.StackBytes * DebugStackFactor);
        JS_UpdateStackTop(m_runtime);
        JS_SetInterruptHandler(m_runtime, Bindings::Interrupt, this);

        for (auto& method : m_methods)
        {
            method = JS_UNDEFINED;
        }

        // The context scripts run in has no compiler: no eval, no Function(...) (section 15.8).
        m_context = JS_NewContextRaw(m_runtime);

        if (m_context == nullptr)
        {
            return false;
        }

        JS_SetContextOpaque(m_context, this);

        if (JS_AddIntrinsicBaseObjects(m_context) < 0 || JS_AddIntrinsicTypedArrays(m_context) < 0)
        {
            return false;
        }

        JSValue object = JS_NewObject(m_context);

        if (JS_IsException(object))
        {
            return false;
        }

        m_plainObjectClass = JS_GetClassID(object);
        m_objectPrototype = JS_GetPrototype(m_context, object);
        JS_FreeValue(m_context, object);

        if (!JS_IsObject(m_objectPrototype))
        {
            return false;
        }

        m_protoAtom = JS_NewAtom(m_context, "__proto__");

        return m_protoAtom != JS_ATOM_NULL;
    }

    bool Instance::MakeSandbox() noexcept
    {
        JSContext* const ctx = m_context;
        JSValue global = JS_GetGlobalObject(ctx);
        bool ok{ true };

        // Every global that isn't on the catalog's list goes (section 15.8, step 1).
        JSPropertyEnum* properties{ nullptr };
        uint32_t count{ 0 };

        if (JS_GetOwnPropertyNames(ctx, &properties, &count, global, JS_GPN_STRING_MASK) < 0)
        {
            ok = false;
        }

        for (uint32_t index = 0; ok && index < count; index++)
        {
            js::CString name{ ctx, properties[index].atom };

            if (!name)
            {
                ok = false;
                break;
            }

            if (std::find(std::begin(catalog::JavaScriptGlobals), std::end(catalog::JavaScriptGlobals), name.View()) == std::end(catalog::JavaScriptGlobals))
            {
                ok = JS_DeleteProperty(ctx, global, properties[index].atom, 0) == 1;
            }
        }

        if (properties != nullptr)
        {
            JS_FreePropertyEnum(ctx, properties, count);
        }

        // Then the members that would make a promise, read the time or randomness, use BigInt,
        // or take memory out from under a host buffer.
        for (auto const& removed : catalog::RemovedMembers)
        {
            if (!ok)
            {
                break;
            }

            JSValue holder = JS_DupValue(ctx, global);
            std::string_view path{ removed.Path };

            while (ok && !path.empty())
            {
                size_t const dot = path.find('.');
                std::string_view const part = path.substr(0, dot);
                path = dot == std::string_view::npos ? std::string_view{} : path.substr(dot + 1);

                JSAtom const atom = JS_NewAtomLen(ctx, part.data(), part.size());
                JSValue next = atom == JS_ATOM_NULL ? JS_EXCEPTION : JS_GetProperty(ctx, holder, atom);

                if (atom != JS_ATOM_NULL)
                {
                    JS_FreeAtom(ctx, atom);
                }

                JS_FreeValue(ctx, holder);
                holder = next;
                ok = JS_IsObject(holder);
            }

            if (ok)
            {
                JSAtom const member = JS_NewAtomLen(ctx, removed.Member.data(), removed.Member.size());
                ok = member != JS_ATOM_NULL && JS_DeleteProperty(ctx, holder, member, 0) == 1;

                if (member != JS_ATOM_NULL)
                {
                    JS_FreeAtom(ctx, member);
                }
            }

            JS_FreeValue(ctx, holder);
        }

        JS_FreeValue(ctx, global);

        if (!ok)
        {
            js::ClearException(ctx);
        }

        return ok;
    }

    bool Instance::RegisterClasses() noexcept
    {
        JS_NewClassID(m_runtime, &m_messageClass);
        JS_NewClassID(m_runtime, &m_rawClass);
        JS_NewClassID(m_runtime, &m_namesClass);
        JS_NewClassID(m_runtime, &m_catchAllClass);

        JSClassDef const message{ "MidiMessage", Bindings::MessageFinalizer, Bindings::MessageMark, nullptr, nullptr };
        JSClassDef const raw{ "MidiRawFields", Bindings::MessageFinalizer, Bindings::MessageMark, nullptr, nullptr };
        JSClassDef const names{ "MidiNames", nullptr, nullptr, nullptr, &Bindings::NamesExotic };
        JSClassDef const catchAll{ "MidiHostObject", nullptr, nullptr, nullptr, &Bindings::CatchAllExotic };

        return JS_NewClass(m_runtime, m_messageClass, &message) == 0 &&
            JS_NewClass(m_runtime, m_rawClass, &raw) == 0 &&
            JS_NewClass(m_runtime, m_namesClass, &names) == 0 &&
            JS_NewClass(m_runtime, m_catchAllClass, &catchAll) == 0;
    }

    bool Instance::MakeHostObjects() noexcept
    {
        JSContext* const ctx = m_context;

        // The end of every host object's prototype chain: names that aren't there (section 15.15).
        m_catchAll = JS_NewObjectProtoClass(ctx, m_objectPrototype, m_catchAllClass);

        if (JS_IsException(m_catchAll) || JS_PreventExtensions(ctx, m_catchAll) < 0)
        {
            return false;
        }

        // What every message has: m, and each message from midi.newMessage().
        m_messagePrototype = JS_NewObjectProto(ctx, m_catchAll);

        if (JS_IsException(m_messagePrototype))
        {
            return false;
        }

        bool ok{ true };

        for (size_t field = 0; ok && field < catalog::FieldCount; field++)
        {
            auto const name = catalog::FieldNames[field];
            auto const magic = static_cast<int>(field);
            ok = DefineAccessor(ctx, m_messagePrototype, name, NewGetter(ctx, Bindings::FieldGet, name, magic), NewSetter(ctx, Bindings::FieldSet, name, magic));
        }

        for (int info = 0; ok && info < static_cast<int>(Bindings::Info::Count); info++)
        {
            auto const name = Bindings::InfoNames[info];
            ok = DefineAccessor(ctx, m_messagePrototype, name, NewGetter(ctx, Bindings::InfoGet, name, info), NewSetter(ctx, Bindings::ReadOnlySet, name, info));
        }

        // Methods are accessors too, so writing over one is ignored and counted.
        for (int method = 0; ok && method < static_cast<int>(MethodCount); method++)
        {
            auto const name = catalog::MethodNames[method];
            m_methods[method] = NewMagicFunction(ctx, Bindings::CallMethod, name, MethodLengths[method], method);
            ok = !JS_IsException(m_methods[method]) &&
                JS_FreezeObject(ctx, m_methods[method]) >= 0 &&
                DefineAccessor(ctx, m_messagePrototype, name, NewGetter(ctx, Bindings::MethodGet, name, method), NewSetter(ctx, Bindings::ReadOnlySet, name, Bindings::MethodMagicBase + method));
        }

        if (!ok || JS_FreezeObject(ctx, m_messagePrototype) < 0)
        {
            return false;
        }

        // m.raw
        m_rawPrototype = JS_NewObjectProto(ctx, m_catchAll);

        if (JS_IsException(m_rawPrototype))
        {
            return false;
        }

        for (size_t raw = 0; ok && raw < catalog::RawCount; raw++)
        {
            auto const name = catalog::RawNames[raw];
            auto const magic = static_cast<int>(raw);
            ok = DefineAccessor(ctx, m_rawPrototype, name, NewGetter(ctx, Bindings::RawGet, name, magic), NewSetter(ctx, Bindings::RawSet, name, magic));
        }

        if (!ok || JS_FreezeObject(ctx, m_rawPrototype) < 0)
        {
            return false;
        }

        // m itself: the same object on every call (section 15.9).
        m_message = NewMessage(ctx);

        if (JS_IsException(m_message))
        {
            return false;
        }

        m_incoming = MessageOf(m_message);

        // The names the host provides, fixed before the script runs (section 15.1, step 1).
        auto const& names = *m_env.Names;

        if (!FillNamesTable(NamesKind::Run, names.Run, names.IgnoreCase) ||
            !FillNamesTable(NamesKind::Shared, names.Shared, names.IgnoreCase) ||
            !FillNamesTable(NamesKind::Host, names.Host, names.IgnoreCase) ||
            !FillNamesTable(NamesKind::Outputs, {}, names.IgnoreCase) ||
            !FillNamesTable(NamesKind::Reserved, {}, false))
        {
            return false;
        }

        try
        {
            m_run.assign(names.Run.size(), variables::Cleared());
        }
        catch (...)
        {
            return false;
        }

        return m_incoming != nullptr;
    }

    bool Instance::MakeGlobals() noexcept
    {
        JSContext* const ctx = m_context;
        JSValue global = JS_GetGlobalObject(ctx);
        bool ok{ true };

        auto const makeMidi = [&]() noexcept -> JSValue
            {
                JSValue midi = JS_NewObject(ctx);

                if (JS_IsException(midi))
                {
                    return midi;
                }

                bool made{ true };

                for (auto const& name : catalog::MidiMemberNames)
                {
                    JSValue member{ JS_EXCEPTION };

                    if (name == "version")
                    {
                        member = JS_NewInt32(ctx, static_cast<int32_t>(catalog::MidiVersion));
                    }
                    else if (name == "declare")
                    {
                        member = NewFunction(ctx, Bindings::Declare, name, 1);
                    }
                    else if (name == "newMessage")
                    {
                        member = NewFunction(ctx, Bindings::NewMessage, name, 0);
                    }
                    else if (name == "combine7")
                    {
                        member = NewFunction(ctx, Bindings::Combine7, name, 2);
                    }
                    else if (name == "readAt")
                    {
                        member = NewFunction(ctx, Bindings::ReadAt, name, 3);
                    }
                    else
                    {
                        auto const helper = std::find(std::begin(ScaleHelperNames), std::end(ScaleHelperNames), name);

                        if (helper != std::end(ScaleHelperNames))
                        {
                            member = NewMagicFunction(ctx, Bindings::Scale, name, 3, static_cast<int>(helper - std::begin(ScaleHelperNames)));
                        }
                    }

                    // A catalog member the engine doesn't know fails here, so it can't be missed.
                    if (!DefineValue(ctx, midi, name, member, JS_PROP_ENUMERABLE))
                    {
                        made = false;
                        break;
                    }
                }

                if (!made || JS_FreezeObject(ctx, midi) < 0)
                {
                    JS_FreeValue(ctx, midi);
                    return JS_EXCEPTION;
                }

                return midi;
            };

        auto const makeConsole = [&]() noexcept -> JSValue
            {
                JSValue console = JS_NewObject(ctx);

                if (JS_IsException(console))
                {
                    return console;
                }

                bool const made =
                    DefineValue(ctx, console, "log", NewMagicFunction(ctx, Bindings::ConsoleWrite, "log", 0, static_cast<int>(ConsoleLevel::Log)), JS_PROP_ENUMERABLE) &&
                    DefineValue(ctx, console, "warn", NewMagicFunction(ctx, Bindings::ConsoleWrite, "warn", 0, static_cast<int>(ConsoleLevel::Warning)), JS_PROP_ENUMERABLE) &&
                    DefineValue(ctx, console, "error", NewMagicFunction(ctx, Bindings::ConsoleWrite, "error", 0, static_cast<int>(ConsoleLevel::Error)), JS_PROP_ENUMERABLE);

                if (!made || JS_FreezeObject(ctx, console) < 0)
                {
                    JS_FreeValue(ctx, console);
                    return JS_EXCEPTION;
                }

                return console;
            };

        auto const makeFrozenObject = [&]() noexcept -> JSValue
            {
                JSValue object = JS_NewObject(ctx);

                if (!JS_IsException(object) && JS_FreezeObject(ctx, object) < 0)
                {
                    JS_FreeValue(ctx, object);
                    return JS_EXCEPTION;
                }

                return object;
            };

        for (auto const& entry : catalog::Globals)
        {
            if (!ok)
            {
                break;
            }

            auto const name = entry.Name;
            JSValue value{ JS_EXCEPTION };

            if (name == "forward")
            {
                value = NewFunction(ctx, Bindings::Forward, name, 2);
            }
            else if (name == "console")
            {
                value = makeConsole();
            }
            else if (name == "run")
            {
                value = NewNamesObject(NamesKind::Run);
            }
            else if (name == "shared")
            {
                value = NewNamesObject(NamesKind::Shared);
            }
            else if (name == "host")
            {
                value = NewNamesObject(NamesKind::Host);
            }
            else if (name == "outputs")
            {
                value = NewNamesObject(NamesKind::Outputs);
            }
            else if (name == "midi")
            {
                value = makeMidi();
            }
            else if (name == "Kind")
            {
                value = NewConstants(ctx, catalog::KindNames, [](catalog::KindName const& kind) { return static_cast<int32_t>(kind.Value); });
            }
            else if (name == "Protocol")
            {
                value = NewConstants(ctx, catalog::ProtocolConstants, [](catalog::ConstantName const& constant) { return static_cast<int32_t>(constant.Value); });
            }
            else if (name == "Channels")
            {
                value = NewConstants(ctx, catalog::ChannelsConstants, [](catalog::ConstantName const& constant) { return static_cast<int32_t>(constant.Value); });
            }
            else if (name == "Groups")
            {
                value = NewConstants(ctx, catalog::GroupsConstants, [](catalog::ConstantName const& constant) { return static_cast<int32_t>(constant.Value); });
            }
            else if (name == "tables" || name == "controls")
            {
                // Host objects in v2. In v1 they hold no names (section 4).
                value = NewNamesObject(NamesKind::Reserved);
            }
            else if (name == "Table" || name == "Transport" || name == "SysEx")
            {
                value = makeFrozenObject();
            }

            // None of the host's globals can be reassigned, deleted or declared again (section 15.8).
            ok = DefineValue(ctx, global, name, value, 0);
        }

        JS_FreeValue(ctx, global);

        if (!ok)
        {
            js::ClearException(ctx);
        }

        return ok;
    }

    _Use_decl_annotations_
    bool Instance::Compile(std::string_view text, JSValue& function, std::vector<std::string>& topLevelFunctions, std::wstring& error) noexcept
    {
        function = JS_UNDEFINED;
        topLevelFunctions.clear();

        std::string source{};

        try
        {
            source.assign(text);
        }
        catch (...)
        {
            error = WideText(TextId::InternalError, {});
            return false;
        }

        // Compile in a context of its own that has a compiler but no RegExp compiler, so a
        // regular expression is a syntax error (section 15.8, step 2).
        JSContext* compiler = JS_NewContextRaw(m_runtime);

        if (compiler == nullptr || JS_AddIntrinsicBaseObjects(compiler) < 0 || JS_AddIntrinsicEval(compiler) < 0)
        {
            if (compiler != nullptr)
            {
                JS_FreeContext(compiler);
            }

            error = WideText(TextId::InternalError, {});
            return false;
        }

        // The memory limit applies while compiling (section 15.11).
        m_allocator.Limit = m_allocator.Used + m_env.Limits.MemoryBytes;
        JS_UpdateStackTop(m_runtime);

        JSValue compiled = JS_Eval(compiler, source.c_str(), source.size(), ScriptFileName, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_STRICT | JS_EVAL_FLAG_COMPILE_ONLY);

        if (JS_IsException(compiled))
        {
            if (m_allocator.Exceeded)
            {
                js::ClearException(compiler);
                error = WideText(TextId::OutOfMemory, {});
            }
            else
            {
                error = ExceptionText(compiler);
            }

            JS_FreeContext(compiler);
            return false;
        }

        // Step 3: what QuickJS reads but the contract refuses.
        TokenScanResult scan{};

        try
        {
            scan = ScanTokens(text);
        }
        catch (...)
        {
            JS_FreeValue(compiler, compiled);
            JS_FreeContext(compiler);
            error = WideText(TextId::InternalError, {});
            return false;
        }

        if (!scan.Refused.empty())
        {
            JS_FreeValue(compiler, compiled);
            JS_FreeContext(compiler);

            wchar_t buffer[24]{};
            auto const refused = WideText(TextId::RefusedSyntax, { midiapp::Utf8ToWide(scan.Refused) });
            error = WideText(TextId::AtLine, { refused, NumberText(scan.Line, buffer) });
            return false;
        }

        // Step 4: move the compiled script into the context with no compiler. Source text is
        // left behind to save memory; line numbers stay.
        size_t size{ 0 };
        uint8_t* bytes = JS_WriteObject(compiler, &size, compiled, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE);
        JS_FreeValue(compiler, compiled);

        if (bytes == nullptr)
        {
            js::ClearException(compiler);
            JS_FreeContext(compiler);
            error = WideText(m_allocator.Exceeded ? TextId::OutOfMemory : TextId::InternalError, {});
            return false;
        }

        JS_FreeContext(compiler);

        function = JS_ReadObject(m_context, bytes, size, JS_READ_OBJ_BYTECODE);
        js_free_rt(m_runtime, bytes);

        if (JS_IsException(function))
        {
            function = JS_UNDEFINED;

            if (m_allocator.Exceeded)
            {
                js::ClearException(m_context);
                error = WideText(TextId::OutOfMemory, {});
            }
            else
            {
                error = ExceptionText(m_context);
            }

            return false;
        }

        topLevelFunctions = std::move(scan.TopLevelFunctions);

        return true;
    }

    _Use_decl_annotations_
    bool Instance::RunTopLevel(JSValue function, std::wstring& error) noexcept
    {
        auto& clock = *m_env.Clock;

        m_phase = Phase::TopLevel;
        m_interrupted = false;

        uint64_t const start = clock.NowMicroseconds();
        m_deadline = start + m_env.Limits.LoadTimeoutMicroseconds;
        m_deadlineActive = true;

        JS_UpdateStackTop(m_runtime);
        JSValue result = JS_EvalFunction(m_context, function);

        bool const threw = JS_IsException(result);
        std::wstring thrown{};

        if (!threw)
        {
            JS_FreeValue(m_context, result);
        }
        else if (m_interrupted || m_allocator.Exceeded)
        {
            js::ClearException(m_context);
        }
        else
        {
            // While the time limit still applies: a script's own toString can't hang this.
            thrown = ExceptionText(m_context);
        }

        m_deadlineActive = false;
        clock.CallEnded();

        uint64_t const elapsed = clock.NowMicroseconds() - start;
        m_phase = Phase::Setup;

        if (m_allocator.Exceeded)
        {
            error = WideText(TextId::OutOfMemory, {});
            return false;
        }

        if (m_interrupted || elapsed >= m_env.Limits.LoadTimeoutMicroseconds)
        {
            error = WideText(TextId::TopLevelTooLong, {});
            return false;
        }

        if (threw)
        {
            error = std::move(thrown);
            return false;
        }

        return true;
    }

    void Instance::FreeAll() noexcept
    {
        if (m_runtime == nullptr)
        {
            return;
        }

        // Tearing down never fails for lack of memory, and never stops partway.
        m_allocator.Limit = 0;
        m_deadlineActive = false;
        JS_UpdateStackTop(m_runtime);

        if (m_context != nullptr)
        {
            JSContext* const ctx = m_context;

            js::ClearException(ctx);

            JS_FreeValue(ctx, m_onMessage);
            JS_FreeValue(ctx, m_message);

            for (auto& method : m_methods)
            {
                JS_FreeValue(ctx, method);
            }

            JS_FreeValue(ctx, m_rawPrototype);
            JS_FreeValue(ctx, m_messagePrototype);
            JS_FreeValue(ctx, m_catchAll);
            JS_FreeValue(ctx, m_objectPrototype);

            for (auto& table : m_names)
            {
                for (auto const atom : table.Atoms)
                {
                    JS_FreeAtom(ctx, atom);
                }

                for (auto const& alias : table.Aliases)
                {
                    JS_FreeAtom(ctx, alias.first);
                }

                table.Atoms.clear();
                table.Aliases.clear();
            }

            if (m_protoAtom != JS_ATOM_NULL)
            {
                JS_FreeAtom(ctx, m_protoAtom);
            }

            JS_FreeContext(ctx);
            m_context = nullptr;
        }

        JS_FreeRuntime(m_runtime);
        m_runtime = nullptr;
    }

    // ------------------------------------------------------------------------ host objects

    _Use_decl_annotations_
    JSValue Instance::NewMessage(JSContext* ctx) noexcept
    {
        // The four words, in a fixed-length buffer the script can't resize or detach.
        uint8_t const zeros[message::WordsPerMessage * sizeof(uint32_t)]{};
        JSValue buffer = JS_NewArrayBufferCopy(ctx, zeros, sizeof(zeros));

        if (JS_IsException(buffer))
        {
            return buffer;
        }

        size_t size{ 0 };
        uint8_t* const bytes = JS_GetArrayBuffer(ctx, &size, buffer);

        JSValue arguments[]{ buffer, JS_NewInt32(ctx, 0), JS_NewInt32(ctx, static_cast<int32_t>(message::WordsPerMessage)) };
        JSValue words = JS_NewTypedArray(ctx, static_cast<int>(std::size(arguments)), arguments, JS_TYPED_ARRAY_UINT32);
        JS_FreeValue(ctx, buffer);

        if (JS_IsException(words))
        {
            return words;
        }

        if (bytes == nullptr || size != sizeof(zeros))
        {
            JS_FreeValue(ctx, words);
            return JS_ThrowInternalError(ctx, "message buffer");
        }

        auto* const wordPointer = reinterpret_cast<uint32_t*>(bytes);

        // m.raw keeps its own reference to the words, so it works even after the message is gone.
        auto* rawOpaque = static_cast<HostMessage*>(js_mallocz(ctx, sizeof(HostMessage)));

        if (rawOpaque == nullptr)
        {
            JS_FreeValue(ctx, words);
            return JS_EXCEPTION;
        }

        rawOpaque->Words = wordPointer;
        rawOpaque->WordsArray = JS_DupValue(ctx, words);
        rawOpaque->Raw = JS_UNDEFINED;

        JSValue raw = JS_NewObjectProtoClass(ctx, m_rawPrototype, m_rawClass);

        if (JS_IsException(raw))
        {
            JS_FreeValue(ctx, rawOpaque->WordsArray);
            js_free(ctx, rawOpaque);
            JS_FreeValue(ctx, words);
            return raw;
        }

        JS_SetOpaque(raw, rawOpaque);

        auto* opaque = static_cast<HostMessage*>(js_mallocz(ctx, sizeof(HostMessage)));

        if (opaque == nullptr)
        {
            JS_FreeValue(ctx, raw);
            JS_FreeValue(ctx, words);
            return JS_EXCEPTION;
        }

        opaque->Words = wordPointer;
        opaque->WordsArray = words;
        opaque->Raw = raw;

        JSValue result = JS_NewObjectProtoClass(ctx, m_messagePrototype, m_messageClass);

        if (JS_IsException(result))
        {
            JS_FreeValue(ctx, opaque->Raw);
            JS_FreeValue(ctx, opaque->WordsArray);
            js_free(ctx, opaque);
            return result;
        }

        JS_SetOpaque(result, opaque);

        // Host objects aren't extensible: no new properties, ever (section 15.15).
        if (JS_PreventExtensions(ctx, raw) < 0 || JS_PreventExtensions(ctx, result) < 0)
        {
            JS_FreeValue(ctx, result);
            return JS_EXCEPTION;
        }

        return result;
    }

    _Use_decl_annotations_
    JSValue Instance::NewNamesObject(NamesKind kind) noexcept
    {
        JSValue object = JS_NewObjectProtoClass(m_context, m_objectPrototype, m_namesClass);

        if (JS_IsException(object))
        {
            return object;
        }

        JS_SetOpaque(object, &m_names[static_cast<size_t>(kind)]);

        if (JS_PreventExtensions(m_context, object) < 0)
        {
            JS_FreeValue(m_context, object);
            return JS_EXCEPTION;
        }

        return object;
    }

    _Use_decl_annotations_
    bool Instance::FillNamesTable(NamesKind kind, std::vector<std::string> const& names, bool ignoreCase) noexcept
    {
        auto& table = m_names[static_cast<size_t>(kind)];

        for (auto const atom : table.Atoms)
        {
            JS_FreeAtom(m_context, atom);
        }

        for (auto const& alias : table.Aliases)
        {
            JS_FreeAtom(m_context, alias.first);
        }

        table.Atoms.clear();
        table.Aliases.clear();
        table.Kind = kind;
        table.IgnoreCase = ignoreCase;

        try
        {
            table.Names = names;
            table.WideNames.clear();
            table.WideNames.reserve(names.size());
            table.Atoms.reserve(names.size());
            table.Aliases.reserve(MaxAliases);

            for (auto const& name : names)
            {
                std::wstring wide{};

                if (!midiapp::TryUtf8ToWide(name, wide))
                {
                    return false;
                }

                table.WideNames.push_back(std::move(wide));

                JSAtom const atom = JS_NewAtomLen(m_context, name.data(), name.size());

                if (atom == JS_ATOM_NULL)
                {
                    js::ClearException(m_context);
                    return false;
                }

                table.Atoms.push_back(atom);
            }
        }
        catch (...)
        {
            return false;
        }

        return true;
    }

    _Use_decl_annotations_
    int32_t Instance::FindName(JSContext* ctx, NamesTable& table, JSAtom atom) noexcept
    {
        for (size_t index = 0; index < table.Atoms.size(); index++)
        {
            if (table.Atoms[index] == atom)
            {
                return static_cast<int32_t>(index);
            }
        }

        if (!table.IgnoreCase || table.Atoms.empty())
        {
            return -1;
        }

        for (auto const& alias : table.Aliases)
        {
            if (alias.first == atom)
            {
                return alias.second == NotThere ? -1 : static_cast<int32_t>(alias.second);
            }
        }

        // A spelling not seen before. Work it out once, and remember it while there's room.
        uint32_t found{ NotThere };

        {
            js::CString name{ ctx, atom };

            if (!name)
            {
                js::ClearException(ctx);
                return -1;
            }

            std::wstring const wide = midiapp::Utf8ToWide(name.View());

            for (size_t index = 0; !wide.empty() && index < table.WideNames.size(); index++)
            {
                auto const& candidate = table.WideNames[index];

                if (::CompareStringOrdinal(wide.data(), static_cast<int>(wide.size()), candidate.data(), static_cast<int>(candidate.size()), TRUE) == CSTR_EQUAL)
                {
                    found = static_cast<uint32_t>(index);
                    break;
                }
            }
        }

        if (table.Aliases.size() < MaxAliases)
        {
            table.Aliases.emplace_back(JS_DupAtom(ctx, atom), found);
        }

        return found == NotThere ? -1 : static_cast<int32_t>(found);
    }

    _Use_decl_annotations_
    Instance::HostMessage* Instance::MessageOf(JSValueConst value) const noexcept
    {
        return static_cast<HostMessage*>(JS_GetOpaque(value, m_messageClass));
    }

    _Use_decl_annotations_
    JSValue Instance::MissingName(JSContext* ctx, JSAtom atom, JSValueConst receiver) noexcept
    {
        // __proto__ is Object.prototype's accessor, and has to see the object it was read from.
        if (atom == m_protoAtom)
        {
            return JS_GetPrototype(ctx, receiver);
        }

        int const has = JS_HasProperty(ctx, m_objectPrototype, atom);

        if (has < 0)
        {
            return JS_EXCEPTION;
        }

        if (has > 0)
        {
            return JS_GetProperty(ctx, m_objectPrototype, atom);
        }

        if (!m_env.Checking)
        {
            return JS_UNDEFINED;
        }

        // Symbols are how JavaScript itself asks about an object, so they never throw.
        JSValue key = JS_AtomToValue(ctx, atom);
        bool const symbol = JS_IsSymbol(key);
        JS_FreeValue(ctx, key);

        if (symbol)
        {
            return JS_UNDEFINED;
        }

        IgnoredAtom(ctx, TextId::NameNotThere, atom);
        return JS_EXCEPTION;
    }

    // ------------------------------------------------------------------------ calls

    _Use_decl_annotations_
    CallResult Instance::OnMessage(uint32_t const* words, uint8_t wordCount, VariableValue const* run, size_t runCount) noexcept
    {
        CallResult result{};
        m_forwardCount = 0;

        if (m_phase != Phase::Ready ||
            words == nullptr ||
            wordCount < 1 ||
            wordCount > message::WordsPerMessage ||
            runCount != m_run.size() ||
            (runCount != 0 && run == nullptr))
        {
            result.Status = CallStatus::Threw;
            m_lastError = WideText(TextId::InternalError, {});
            return result;
        }

        if (m_allocator.Exceeded)
        {
            result.Status = CallStatus::OutOfMemory;
            m_lastError = WideText(TextId::OutOfMemory, {});
            return result;
        }

        for (uint32_t index = 0; index < message::WordsPerMessage; index++)
        {
            m_incoming->Words[index] = index < wordCount ? words[index] : 0;
        }

        std::copy(run, run + runCount, m_run.begin());

        auto& clock = *m_env.Clock;

        m_phase = Phase::InCall;
        m_interrupted = false;

        uint64_t const start = clock.NowMicroseconds();
        m_deadline = start + m_env.Limits.TimeoutMicroseconds;
        m_deadlineActive = true;

        JS_UpdateStackTop(m_runtime);
        JSValue returned = JS_Call(m_context, m_onMessage, JS_UNDEFINED, 1, &m_message);

        bool const threw = JS_IsException(returned);
        std::wstring thrown{};

        if (!threw)
        {
            JS_FreeValue(m_context, returned);
        }
        else if (m_interrupted || m_allocator.Exceeded)
        {
            js::ClearException(m_context);
        }
        else
        {
            thrown = ExceptionText(m_context);
        }

        m_deadlineActive = false;
        clock.CallEnded();

        result.ElapsedMicroseconds = clock.NowMicroseconds() - start;
        m_phase = Phase::Ready;

        if (m_allocator.Exceeded)
        {
            result.Status = CallStatus::OutOfMemory;
            m_lastError = WideText(TextId::OutOfMemory, {});
        }
        else if (m_interrupted || result.ElapsedMicroseconds >= m_env.Limits.TimeoutMicroseconds)
        {
            // Returning after the deadline doesn't avoid the timeout (section 15.11).
            result.Status = CallStatus::TimedOut;
            m_lastError = WideText(TextId::CallTooLong, {});
        }
        else if (threw)
        {
            result.Status = CallStatus::Threw;
            m_lastError = std::move(thrown);
        }

        if (result.Status != CallStatus::Returned)
        {
            // An error throws away the call's forwards (section 15.3).
            m_forwardCount = 0;
        }

        return result;
    }

    _Use_decl_annotations_
    VariableValue const* Instance::ForwardRun(uint32_t index) const noexcept
    {
        return m_run.empty() ? nullptr : m_forwardRun.data() + (static_cast<size_t>(index) * m_run.size());
    }

    Counters Instance::TakeCounters() noexcept
    {
        Counters const counters = m_counters;
        m_counters = {};

        return counters;
    }

    // ------------------------------------------------------------------------ text and errors

    _Use_decl_annotations_
    std::wstring Instance::ExceptionText(JSContext* ctx) noexcept
    {
        JSValue exception = JS_GetException(ctx);
        std::wstring text{};
        uint32_t line{ 0 };

        {
            js::CString message{ ctx, exception };

            if (message)
            {
                text = midiapp::Utf8ToWide(message.View());
            }
            else
            {
                js::ClearException(ctx);
            }
        }

        if (JS_IsError(exception))
        {
            JSValue stack = JS_GetPropertyStr(ctx, exception, "stack");

            if (JS_IsException(stack))
            {
                js::ClearException(ctx);
            }
            else if (JS_IsString(stack))
            {
                js::CString stackText{ ctx, stack };

                if (stackText)
                {
                    line = LineOf(stackText.View());
                }
                else
                {
                    js::ClearException(ctx);
                }
            }

            JS_FreeValue(ctx, stack);
        }

        JS_FreeValue(ctx, exception);

        if (text.empty())
        {
            text = L"?";
        }

        if (line == 0)
        {
            return text;
        }

        wchar_t buffer[24]{};
        auto withLine = WideText(TextId::AtLine, { text, NumberText(line, buffer) });

        return withLine.empty() ? text : withLine;
    }

    _Use_decl_annotations_
    std::wstring Instance::WideText(TextId id, std::initializer_list<std::wstring_view> arguments) noexcept
    {
        try
        {
            return MakeText(m_env.Text, id, arguments);
        }
        catch (...)
        {
            return {};
        }
    }

    _Use_decl_annotations_
    std::string Instance::Utf8Text(TextId id, std::initializer_list<std::wstring_view> arguments) noexcept
    {
        return midiapp::WideToUtf8(WideText(id, arguments));
    }

    _Use_decl_annotations_
    JSValue Instance::Throw(JSContext* ctx, TextId id, std::initializer_list<std::wstring_view> arguments) noexcept
    {
        std::string const text = Utf8Text(id, arguments);

        return JS_ThrowTypeError(ctx, "%s", text.empty() ? "MIDI Script error" : text.c_str());
    }

    _Use_decl_annotations_
    bool Instance::Ignored(JSContext* ctx, TextId id, std::string_view name) noexcept
    {
        if (!m_env.Checking)
        {
            m_counters.Ignored++;
            return true;
        }

        Throw(ctx, id, { midiapp::Utf8ToWide(name) });
        return false;
    }

    _Use_decl_annotations_
    bool Instance::IgnoredAtom(JSContext* ctx, TextId id, JSAtom atom) noexcept
    {
        if (!m_env.Checking)
        {
            m_counters.Ignored++;
            return true;
        }

        js::CString name{ ctx, atom };

        if (!name)
        {
            return false;
        }

        Throw(ctx, id, { midiapp::Utf8ToWide(name.View()) });
        return false;
    }

    _Use_decl_annotations_
    bool Instance::IgnoredValue(JSContext* ctx, TextId id, JSValueConst value) noexcept
    {
        if (!m_env.Checking)
        {
            m_counters.Ignored++;
            return true;
        }

        if (JS_IsSymbol(value))
        {
            Throw(ctx, id, { L"Symbol()" });
            return false;
        }

        js::CString name{ ctx, value };

        if (!name)
        {
            return false;
        }

        Throw(ctx, id, { midiapp::Utf8ToWide(name.View()) });
        return false;
    }
}
