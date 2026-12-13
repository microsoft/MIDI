// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptBindings.h"

#include "MidiScriptJs.h"
#include "MidiScriptScale.h"
#include "MidiScriptVariables.h"

#include "MidiAppUtf8.h"

#include <windows.h>
#include <malloc.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace midiscript
{
    namespace
    {
        using js::NumberOf;

        Instance& InstanceOf(_In_ JSContext* ctx) noexcept
        {
            return *static_cast<Instance*>(JS_GetContextOpaque(ctx));
        }

        // A write that was ignored: undefined, or the exception checking mode threw.
        JSValue IgnoredResult(_In_ bool ignored) noexcept
        {
            return ignored ? JS_UNDEFINED : JS_EXCEPTION;
        }

        JSValue IgnoredResult(_In_ bool ignored, _In_ JSValue result) noexcept
        {
            return ignored ? result : JS_EXCEPTION;
        }

        constexpr std::string_view ScaleHelperNames[]{ "scaleUp", "scaleDown", "scaleUpZero", "scaleDownZero" };

        // Output names work after a dot: letters, digits and _, not starting with a digit, 1 to
        // 32 characters (section 15.14).
        bool IsOutputName(_In_ std::string_view name) noexcept
        {
            if (name.empty() || name.size() > 32 || (name[0] >= '0' && name[0] <= '9'))
            {
                return false;
            }

            return std::all_of(name.begin(), name.end(), [](char c)
                {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
                });
        }

        bool EqualIgnoringAsciiCase(_In_ std::string_view a, _In_ std::string_view b) noexcept
        {
            auto const lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };

            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](char x, char y) { return lower(x) == lower(y); });
        }

        bool IsCatalogSetting(_In_ std::string_view name) noexcept
        {
            return std::find(std::begin(catalog::DeclareSettings), std::end(catalog::DeclareSettings), name) != std::end(catalog::DeclareSettings);
        }

        bool IsAllowedInHost(_In_ std::string_view setting, _In_ HostKind host) noexcept
        {
            auto const hostId = HostKindId(host);

            return std::none_of(std::begin(catalog::DeclareNotIn), std::end(catalog::DeclareNotIn), [&](catalog::DeclareNotInHost const& entry)
                {
                    return entry.Setting == setting && entry.Host == hostId;
                });
        }

        // Clamps a number to 0 to top after dropping any fraction. Infinity is the top.
        uint32_t ClampWhole(_In_ double value, _In_ uint32_t top) noexcept
        {
            double const whole = std::trunc(value);

            if (!(whole > 0))
            {
                return 0;
            }

            return whole >= static_cast<double>(top) ? top : static_cast<uint32_t>(whole);
        }
    }

    // ------------------------------------------------------------------------ memory

    JSMallocFunctions const Bindings::MallocFunctions{ Bindings::Calloc, Bindings::Malloc, Bindings::Free, Bindings::Realloc, Bindings::UsableSize };

    namespace
    {
        // True when size more bytes would go over the limit. Marks it, so the engine knows the
        // script ran out of memory even if the script catches the error.
        template <typename Allocator>
        bool OverLimit(_Inout_ Allocator& allocator, _In_ size_t size) noexcept
        {
            if (allocator.Limit != 0 && (size > allocator.Limit || allocator.Used > allocator.Limit - size))
            {
                allocator.Exceeded = true;
                return true;
            }

            return false;
        }
    }

    _Use_decl_annotations_
    void* Bindings::Calloc(void* opaque, size_t count, size_t size) noexcept
    {
        auto& allocator = static_cast<Instance*>(opaque)->m_allocator;

        if (size != 0 && count > SIZE_MAX / size)
        {
            return nullptr;
        }

        if (OverLimit(allocator, count * size))
        {
            return nullptr;
        }

        void* const pointer = std::calloc(count, size);

        if (pointer != nullptr)
        {
            allocator.Used += _msize(pointer);
        }

        return pointer;
    }

    _Use_decl_annotations_
    void* Bindings::Malloc(void* opaque, size_t size) noexcept
    {
        auto& allocator = static_cast<Instance*>(opaque)->m_allocator;

        if (OverLimit(allocator, size))
        {
            return nullptr;
        }

        void* const pointer = std::malloc(size);

        if (pointer != nullptr)
        {
            allocator.Used += _msize(pointer);
        }

        return pointer;
    }

    _Use_decl_annotations_
    void Bindings::Free(void* opaque, void* pointer) noexcept
    {
        if (pointer == nullptr)
        {
            return;
        }

        auto& allocator = static_cast<Instance*>(opaque)->m_allocator;
        size_t const size = _msize(pointer);

        allocator.Used -= (std::min)(allocator.Used, size);
        std::free(pointer);
    }

    _Use_decl_annotations_
    void* Bindings::Realloc(void* opaque, void* pointer, size_t size) noexcept
    {
        if (pointer == nullptr)
        {
            return size == 0 ? nullptr : Malloc(opaque, size);
        }

        if (size == 0)
        {
            Free(opaque, pointer);
            return nullptr;
        }

        auto& allocator = static_cast<Instance*>(opaque)->m_allocator;
        size_t const oldSize = _msize(pointer);

        if (size > oldSize && OverLimit(allocator, size - oldSize))
        {
            return nullptr;
        }

        void* const moved = std::realloc(pointer, size);

        if (moved == nullptr)
        {
            return nullptr;
        }

        allocator.Used = allocator.Used - (std::min)(allocator.Used, oldSize) + _msize(moved);

        return moved;
    }

    _Use_decl_annotations_
    size_t Bindings::UsableSize(void const* pointer) noexcept
    {
        return pointer == nullptr ? 0 : _msize(const_cast<void*>(pointer));
    }

    // ------------------------------------------------------------------------ the hard timeout

    _Use_decl_annotations_
    int Bindings::Interrupt(JSContext*, void* opaque) noexcept
    {
        auto& instance = *static_cast<Instance*>(opaque);

        if (!instance.m_deadlineActive)
        {
            return 0;
        }

        // Once interrupted, stay interrupted until the call ends, so nothing it runs while
        // unwinding (a finally block, a toString) gets more time.
        if (instance.m_interrupted || instance.m_env.Clock->PastDeadline(instance.m_deadline))
        {
            instance.m_interrupted = true;
            return 1;
        }

        return 0;
    }

    // ------------------------------------------------------------------------ host classes

    _Use_decl_annotations_
    void Bindings::MessageFinalizer(JSRuntime* rt, JSValueConst value) noexcept
    {
        JSClassID classId{ 0 };
        auto* const message = static_cast<Instance::HostMessage*>(JS_GetAnyOpaque(value, &classId));

        if (message == nullptr)
        {
            return;
        }

        JS_FreeValueRT(rt, message->WordsArray);
        JS_FreeValueRT(rt, message->Raw);
        js_free_rt(rt, message);
    }

    _Use_decl_annotations_
    void Bindings::MessageMark(JSRuntime* rt, JSValueConst value, JS_MarkFunc* mark) noexcept
    {
        JSClassID classId{ 0 };
        auto* const message = static_cast<Instance::HostMessage*>(JS_GetAnyOpaque(value, &classId));

        if (message == nullptr)
        {
            return;
        }

        JS_MarkValue(rt, message->WordsArray, mark);
        JS_MarkValue(rt, message->Raw, mark);
    }

    JSClassExoticMethods Bindings::CatchAllExotic = []() noexcept
        {
            JSClassExoticMethods methods{};
            methods.has_property = Bindings::CatchAllHas;
            methods.get_property = Bindings::CatchAllGet;
            methods.set_property = Bindings::CatchAllSet;
            return methods;
        }();

    JSClassExoticMethods Bindings::NamesExotic = []() noexcept
        {
            JSClassExoticMethods methods{};
            methods.has_property = Bindings::NamesHas;
            methods.get_property = Bindings::NamesGet;
            methods.set_property = Bindings::NamesSet;
            return methods;
        }();

    _Use_decl_annotations_
    JSValue Bindings::CatchAllGet(JSContext* ctx, JSValueConst, JSAtom atom, JSValueConst receiver) noexcept
    {
        return InstanceOf(ctx).MissingName(ctx, atom, receiver);
    }

    _Use_decl_annotations_
    int Bindings::CatchAllSet(JSContext* ctx, JSValueConst, JSAtom atom, JSValueConst, JSValueConst, int) noexcept
    {
        // A name the host object doesn't have: never a new property (section 15.15).
        return InstanceOf(ctx).IgnoredAtom(ctx, TextId::NameNotThere, atom) ? 1 : -1;
    }

    _Use_decl_annotations_
    int Bindings::CatchAllHas(JSContext* ctx, JSValueConst, JSAtom atom) noexcept
    {
        return JS_HasProperty(ctx, InstanceOf(ctx).m_objectPrototype, atom);
    }

    _Use_decl_annotations_
    JSValue Bindings::NamesGet(JSContext* ctx, JSValueConst object, JSAtom atom, JSValueConst receiver) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const table = static_cast<Instance::NamesTable*>(JS_GetOpaque(object, instance.m_namesClass));

        if (table == nullptr)
        {
            return JS_UNDEFINED;
        }

        int32_t const index = instance.FindName(ctx, *table, atom);

        if (index < 0)
        {
            return instance.MissingName(ctx, atom, receiver);
        }

        bool const fullScale = instance.m_options.FullScale;

        switch (table->Kind)
        {
        case Instance::NamesKind::Run:
            return js::NumberOrUndefined(ctx, variables::Read(instance.m_run[index], fullScale));

        case Instance::NamesKind::Shared:
            return js::NumberOrUndefined(ctx, variables::Read(instance.m_env.Shared->Get(static_cast<size_t>(index)), fullScale));

        case Instance::NamesKind::Host:
        {
            double value{ 0 };
            return instance.m_env.HostValues->Get(static_cast<size_t>(index), value) ? js::Number(ctx, value) : JS_UNDEFINED;
        }

        case Instance::NamesKind::Outputs:
            return JS_NewInt32(ctx, index);

        default:
            return JS_UNDEFINED;
        }
    }

    _Use_decl_annotations_
    int Bindings::NamesSet(JSContext* ctx, JSValueConst object, JSAtom atom, JSValueConst value, JSValueConst, int) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const table = static_cast<Instance::NamesTable*>(JS_GetOpaque(object, instance.m_namesClass));

        if (table == nullptr)
        {
            return 1;
        }

        int32_t const index = instance.FindName(ctx, *table, atom);

        if (index < 0)
        {
            return instance.IgnoredAtom(ctx, TextId::NameNotThere, atom) ? 1 : -1;
        }

        auto const& name = table->Names[index];

        if (table->Kind != Instance::NamesKind::Run && table->Kind != Instance::NamesKind::Shared)
        {
            return instance.Ignored(ctx, TextId::ReadOnly, name) ? 1 : -1;
        }

        // Section 15.4: a number, or undefined to clear it. Nothing else is converted.
        VariableValue stored{};

        if (!JS_IsUndefined(value))
        {
            double number{ 0 };

            if (!NumberOf(value, number))
            {
                return instance.Ignored(ctx, TextId::NotANumber, name) ? 1 : -1;
            }

            stored = variables::FromNumber(number);
        }

        if (table->Kind == Instance::NamesKind::Run)
        {
            instance.m_run[index] = stored;
        }
        else
        {
            instance.m_env.Shared->Set(static_cast<size_t>(index), stored);
        }

        return 1;
    }

    _Use_decl_annotations_
    int Bindings::NamesHas(JSContext* ctx, JSValueConst object, JSAtom atom) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const table = static_cast<Instance::NamesTable*>(JS_GetOpaque(object, instance.m_namesClass));

        if (table != nullptr && instance.FindName(ctx, *table, atom) >= 0)
        {
            return 1;
        }

        return JS_HasProperty(ctx, instance.m_objectPrototype, atom);
    }

    // ------------------------------------------------------------------------ the message

    _Use_decl_annotations_
    JSValue Bindings::FieldGet(JSContext* ctx, JSValueConst thisValue, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const message = instance.MessageOf(thisValue);

        if (message == nullptr)
        {
            return JS_UNDEFINED;
        }

        return js::NumberOrUndefined(ctx, message::ReadField(message->Words, static_cast<Field>(magic), instance.m_options));
    }

    _Use_decl_annotations_
    JSValue Bindings::FieldSet(JSContext* ctx, JSValueConst thisValue, JSValueConst value, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto const name = catalog::FieldNames[magic];
        auto* const message = instance.MessageOf(thisValue);

        if (message == nullptr)
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotAMessage, name));
        }

        double number{ 0 };

        if (!NumberOf(value, number))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotANumber, name));
        }

        switch (message::WriteField(message->Words, static_cast<Field>(magic), number, instance.m_options))
        {
        case WriteOutcome::Written:
            return JS_UNDEFINED;

        case WriteOutcome::ReadOnly:
            return IgnoredResult(instance.Ignored(ctx, TextId::ReadOnly, name));

        case WriteOutcome::VelocityOnNoteOff:
            return IgnoredResult(instance.Ignored(ctx, TextId::VelocityOnNoteOff, name));

        default:
            return IgnoredResult(instance.Ignored(ctx, TextId::FieldNotOnMessage, name));
        }
    }

    _Use_decl_annotations_
    JSValue Bindings::InfoGet(JSContext* ctx, JSValueConst thisValue, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const message = instance.MessageOf(thisValue);

        if (message == nullptr)
        {
            return JS_UNDEFINED;
        }

        uint32_t const* const words = message->Words;

        switch (static_cast<Info>(magic))
        {
        case Info::Type:
            return JS_NewInt32(ctx, message::TypeOf(words[0]));

        case Info::Kind:
            return JS_NewInt32(ctx, static_cast<int32_t>(message::KindOf(words, instance.m_options)));

        case Info::Protocol:
        {
            auto const protocol = message::ProtocolOf(words[0]);
            return protocol == Protocol::None ? JS_UNDEFINED : JS_NewInt32(ctx, static_cast<int32_t>(protocol));
        }

        case Info::WordCount:
            return JS_NewInt32(ctx, message::WordCount(words[0]));

        case Info::ValueBits:
        {
            auto const bits = message::ValueBits(words[0]);
            return bits.has_value() ? JS_NewInt32(ctx, *bits) : JS_UNDEFINED;
        }

        case Info::Words:
            return JS_DupValue(ctx, message->WordsArray);

        case Info::Raw:
            return JS_DupValue(ctx, message->Raw);

        default:
            return JS_UNDEFINED;
        }
    }

    _Use_decl_annotations_
    JSValue Bindings::ReadOnlySet(JSContext* ctx, JSValueConst, JSValueConst, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto const name = magic >= MethodMagicBase ? catalog::MethodNames[magic - MethodMagicBase] : InfoNames[magic];

        return IgnoredResult(instance.Ignored(ctx, TextId::ReadOnly, name));
    }

    _Use_decl_annotations_
    JSValue Bindings::MethodGet(JSContext* ctx, JSValueConst, int magic) noexcept
    {
        return JS_DupValue(ctx, InstanceOf(ctx).m_methods[magic]);
    }

    _Use_decl_annotations_
    JSValue Bindings::RawGet(JSContext* ctx, JSValueConst thisValue, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const raw = static_cast<Instance::HostMessage*>(JS_GetOpaque(thisValue, instance.m_rawClass));

        if (raw == nullptr)
        {
            return JS_UNDEFINED;
        }

        auto const value = message::ReadRaw(raw->Words, static_cast<Raw>(magic));

        return value.has_value() ? JS_NewUint32(ctx, *value) : JS_UNDEFINED;
    }

    _Use_decl_annotations_
    JSValue Bindings::RawSet(JSContext* ctx, JSValueConst thisValue, JSValueConst value, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto const name = catalog::RawNames[magic];
        auto* const raw = static_cast<Instance::HostMessage*>(JS_GetOpaque(thisValue, instance.m_rawClass));

        if (raw == nullptr)
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotAMessage, name));
        }

        double number{ 0 };

        if (!NumberOf(value, number))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotANumber, name));
        }

        // Infinity has no bits to keep (section 15.4).
        if (std::isinf(number))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, name));
        }

        switch (message::WriteRaw(raw->Words, static_cast<Raw>(magic), message::LowBits(number)))
        {
        case WriteOutcome::Written:
            return JS_UNDEFINED;

        case WriteOutcome::ReadOnly:
            return IgnoredResult(instance.Ignored(ctx, TextId::ReadOnly, name));

        default:
            return IgnoredResult(instance.Ignored(ctx, TextId::FieldNotOnMessage, name));
        }
    }

    _Use_decl_annotations_
    JSValue Bindings::CallMethod(JSContext* ctx, JSValueConst thisValue, int argc, JSValueConst* argv, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto const method = static_cast<Method>(magic);
        auto const name = catalog::MethodNames[magic];
        auto* const message = instance.MessageOf(thisValue);

        if (message == nullptr)
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotAMessage, name), method == Method::Reset ? JS_FALSE : JS_UNDEFINED);
        }

        uint32_t* const words = message->Words;
        auto const argument = [&](int index) noexcept { return js::ArgumentNumber(argc, argv, index); };

        // The value a set method stores: a number with bits (section 15.4).
        auto const valueToStore = [&](int index, uint32_t& bits) noexcept -> bool
            {
                double number{ 0 };

                // Ignored and counted, or (checking mode) thrown: the caller tells which by
                // looking for a pending exception.
                if (index >= argc || !NumberOf(argv[index], number))
                {
                    static_cast<void>(instance.Ignored(ctx, TextId::NotANumber, name));
                    return false;
                }

                if (std::isinf(number))
                {
                    static_cast<void>(instance.Ignored(ctx, TextId::BadArguments, name));
                    return false;
                }

                bits = message::LowBits(number);
                return true;
            };

        switch (method)
        {
        case Method::GetBits:
        {
            // A read that gives undefined is never counted (section 15.10).
            auto const value = message::GetBits(words, argument(0), argument(1), argument(2));
            return value.has_value() ? JS_NewUint32(ctx, *value) : JS_UNDEFINED;
        }

        case Method::SetBits:
        {
            uint32_t bits{ 0 };

            if (!valueToStore(3, bits))
            {
                return JS_HasException(ctx) ? JS_EXCEPTION : JS_UNDEFINED;
            }

            return message::SetBits(words, argument(0), argument(1), argument(2), bits) ? JS_UNDEFINED : IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, name));
        }

        case Method::GetByte:
        {
            auto const value = message::GetByte(words, argument(0));
            return value.has_value() ? JS_NewUint32(ctx, *value) : JS_UNDEFINED;
        }

        case Method::SetByte:
        {
            uint32_t bits{ 0 };

            if (!valueToStore(1, bits))
            {
                return JS_HasException(ctx) ? JS_EXCEPTION : JS_UNDEFINED;
            }

            return message::SetByte(words, argument(0), bits) ? JS_UNDEFINED : IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, name));
        }

        case Method::Reset:
        {
            // Left out, or undefined, means no protocol: fine for system messages only.
            std::optional<double> protocol{};

            if (argc >= 2 && !JS_IsUndefined(argv[1]))
            {
                protocol = argument(1);
            }

            if (message::Reset(words, argument(0), protocol))
            {
                return JS_TRUE;
            }

            return IgnoredResult(instance.Ignored(ctx, TextId::ResetFailed, name), JS_FALSE);
        }

        case Method::CopyFrom:
        {
            auto* const other = argc >= 1 ? instance.MessageOf(argv[0]) : nullptr;

            if (other == nullptr)
            {
                return IgnoredResult(instance.Ignored(ctx, TextId::NotAMessage, name));
            }

            std::memmove(words, other->Words, message::WordsPerMessage * sizeof(uint32_t));
            return JS_UNDEFINED;
        }

        default:
            return JS_UNDEFINED;
        }
    }

    // ------------------------------------------------------------------------ globals

    _Use_decl_annotations_
    JSValue Bindings::Forward(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) noexcept
    {
        auto& instance = InstanceOf(ctx);

        // Top-level code can't send anything, and isn't counted (section 15.3).
        if (instance.m_phase != Instance::Phase::InCall)
        {
            return JS_FALSE;
        }

        auto* const message = argc >= 1 ? instance.MessageOf(argv[0]) : nullptr;

        if (message == nullptr)
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::NotAMessage, "forward"), JS_FALSE);
        }

        // forward(m) is output 0. forward(m, undefined) is a mistake, not output 0.
        uint32_t output{ 0 };

        if (argc >= 2)
        {
            double number{ 0 };

            if (!NumberOf(argv[1], number) || !message::IsWholeIn(number, 0, static_cast<double>(instance.m_outputCount) - 1))
            {
                return IgnoredResult(instance.IgnoredValue(ctx, TextId::NoSuchOutput, argv[1]), JS_FALSE);
            }

            output = static_cast<uint32_t>(number);
        }

        // Over the cap: refused and counted, never thrown.
        if (instance.m_forwardCount >= instance.m_forwards.size())
        {
            instance.m_counters.Refused++;
            return JS_FALSE;
        }

        auto& forward = instance.m_forwards[instance.m_forwardCount];
        std::memcpy(forward.Words.data(), message->Words, message::WordsPerMessage * sizeof(uint32_t));
        forward.Output = output;

        uint8_t const wordCount = message::WordCount(forward.Words[0]);
        forward.WordCount = (wordCount >= 1 && wordCount <= message::WordsPerMessage) ? wordCount : static_cast<uint8_t>(message::WordsPerMessage);

        // The run values go with it, as they are now (section 15.3).
        if (!instance.m_run.empty())
        {
            std::copy(instance.m_run.begin(), instance.m_run.end(), instance.m_forwardRun.begin() + (static_cast<size_t>(instance.m_forwardCount) * instance.m_run.size()));
        }

        instance.m_forwardCount++;

        return JS_TRUE;
    }

    _Use_decl_annotations_
    JSValue Bindings::ConsoleWrite(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);

        if (instance.m_env.Console == nullptr)
        {
            return JS_UNDEFINED;
        }

        // A line is for reading, not for moving data: long ones are cut.
        constexpr size_t MaxLineLength{ 1000 };

        std::wstring line{};

        try
        {
            for (int index = 0; index < argc && line.size() <= MaxLineLength; index++)
            {
                if (index > 0)
                {
                    line.push_back(L' ');
                }

                // A message prints as its words, in hex.
                if (auto* const message = instance.MessageOf(argv[index]))
                {
                    uint8_t const count = message::WordCount(message->Words[0]);

                    for (uint8_t word = 0; word < count && word < message::WordsPerMessage; word++)
                    {
                        wchar_t buffer[16]{};
                        swprintf_s(buffer, L"%s0x%08X", word == 0 ? L"" : L" ", message->Words[word]);
                        line.append(buffer);
                    }

                    continue;
                }

                if (JS_IsSymbol(argv[index]))
                {
                    line.append(L"Symbol()");
                    continue;
                }

                js::CString text{ ctx, argv[index] };

                if (!text)
                {
                    return JS_EXCEPTION;
                }

                auto view = text.View();

                if (view.size() > MaxLineLength * 4)
                {
                    view = view.substr(0, MaxLineLength * 4);
                }

                line.append(midiapp::Utf8ToWide(view));
            }

            if (line.size() > MaxLineLength)
            {
                line.resize(MaxLineLength);
                line.append(L"...");
            }
        }
        catch (...)
        {
            // Out of memory on the host's side. The console is best effort.
            return JS_UNDEFINED;
        }

        instance.m_env.Console->Write(static_cast<ConsoleLevel>(magic), std::move(line));

        return JS_UNDEFINED;
    }

    _Use_decl_annotations_
    JSValue Bindings::Declare(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) noexcept
    {
        auto& instance = InstanceOf(ctx);

        if (instance.m_phase != Instance::Phase::TopLevel)
        {
            return instance.Throw(ctx, TextId::DeclareOutsideTopLevel, {});
        }

        if (instance.m_declared)
        {
            return instance.Throw(ctx, TextId::DeclareTwice, {});
        }

        // Before anything can call back into script code: one call, even if this one fails.
        instance.m_declared = true;

        if (argc == 0 || JS_IsUndefined(argv[0]))
        {
            return JS_UNDEFINED;
        }

        JSValueConst settings = argv[0];

        // One plain object: { ... } (section 15.14).
        bool plain = JS_IsObject(settings) && JS_GetClassID(settings) == instance.m_plainObjectClass;

        if (plain)
        {
            JSValue prototype = JS_GetPrototype(ctx, settings);
            plain = JS_IsNull(prototype) || JS_IsStrictEqual(ctx, prototype, instance.m_objectPrototype);
            JS_FreeValue(ctx, prototype);
        }

        if (!plain)
        {
            return instance.Throw(ctx, TextId::DeclareNotObject, {});
        }

        JSPropertyEnum* properties{ nullptr };
        uint32_t count{ 0 };

        if (JS_GetOwnPropertyNames(ctx, &properties, &count, settings, JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK) < 0)
        {
            return JS_EXCEPTION;
        }

        struct Parsed
        {
            bool HasOutputs{ false };
            std::vector<std::string> Outputs{};
            std::optional<bool> FullScale{};
            std::optional<bool> VelocityZeroIsNoteOff{};
        };

        Parsed parsed{};
        JSValue result{ JS_UNDEFINED };

        // Validate everything, then apply it.
        auto const parseOutputs = [&](JSValueConst list) noexcept -> bool
            {
                if (!JS_IsArray(list))
                {
                    instance.Throw(ctx, TextId::DeclareOutputsNotList, {});
                    return false;
                }

                int64_t length{ 0 };

                if (JS_GetLength(ctx, list, &length) < 0)
                {
                    return false;
                }

                uint32_t const maxOutputs = (std::min)(instance.m_env.Limits.MaxOutputs, 64u);

                if (length < 1 || length > static_cast<int64_t>(maxOutputs))
                {
                    instance.Throw(ctx, TextId::DeclareOutputsCount, {});
                    return false;
                }

                try
                {
                    parsed.Outputs.reserve(static_cast<size_t>(length));

                    for (uint32_t index = 0; index < static_cast<uint32_t>(length); index++)
                    {
                        JSValue item = JS_GetPropertyUint32(ctx, list, index);

                        if (JS_IsException(item))
                        {
                            return false;
                        }

                        if (!JS_IsString(item))
                        {
                            JS_FreeValue(ctx, item);
                            instance.Throw(ctx, TextId::DeclareOutputsNotList, {});
                            return false;
                        }

                        js::CString text{ ctx, item };
                        JS_FreeValue(ctx, item);

                        if (!text)
                        {
                            return false;
                        }

                        auto const name = text.View();

                        if (!IsOutputName(name))
                        {
                            instance.Throw(ctx, TextId::DeclareOutputName, { midiapp::Utf8ToWide(name) });
                            return false;
                        }

                        for (auto const& earlier : parsed.Outputs)
                        {
                            if (EqualIgnoringAsciiCase(earlier, name))
                            {
                                instance.Throw(ctx, TextId::DeclareOutputDuplicate, { midiapp::Utf8ToWide(earlier), midiapp::Utf8ToWide(name) });
                                return false;
                            }
                        }

                        parsed.Outputs.emplace_back(name);
                    }
                }
                catch (...)
                {
                    JS_ThrowOutOfMemory(ctx);
                    return false;
                }

                parsed.HasOutputs = true;
                return true;
            };

        for (uint32_t index = 0; index < count; index++)
        {
            JSAtom const atom = properties[index].atom;
            JSValue value = JS_GetProperty(ctx, settings, atom);

            if (JS_IsException(value))
            {
                result = JS_EXCEPTION;
                break;
            }

            // undefined is the same as leaving the setting out.
            if (JS_IsUndefined(value))
            {
                continue;
            }

            JSValue key = JS_AtomToValue(ctx, atom);
            bool const symbol = JS_IsSymbol(key);
            JS_FreeValue(ctx, key);

            js::CString name{ ctx, atom };

            if (!name)
            {
                JS_FreeValue(ctx, value);
                result = JS_EXCEPTION;
                break;
            }

            auto const setting = name.View();
            auto const wideSetting = symbol ? std::wstring{ L"Symbol()" } : midiapp::Utf8ToWide(setting);
            bool ok{ true };

            if (symbol || !IsCatalogSetting(setting))
            {
                instance.Throw(ctx, TextId::DeclareUnknownSetting, { wideSetting });
                ok = false;
            }
            else if (!IsAllowedInHost(setting, instance.m_env.Host))
            {
                instance.Throw(ctx, TextId::DeclareNotInThisHost, { wideSetting });
                ok = false;
            }
            else if (setting == "outputs")
            {
                ok = parseOutputs(value);
            }
            else if (!JS_IsBool(value))
            {
                // Nothing is converted: 1 and "true" aren't true.
                instance.Throw(ctx, TextId::DeclareNotBoolean, { wideSetting });
                ok = false;
            }
            else if (setting == "fullScale")
            {
                parsed.FullScale = JS_ToBool(ctx, value) != 0;
            }
            else if (setting == "velocityZeroIsNoteOff")
            {
                parsed.VelocityZeroIsNoteOff = JS_ToBool(ctx, value) != 0;
            }
            else
            {
                instance.Throw(ctx, TextId::InternalError, {});
                ok = false;
            }

            JS_FreeValue(ctx, value);

            if (!ok)
            {
                result = JS_EXCEPTION;
                break;
            }
        }

        JS_FreePropertyEnum(ctx, properties, count);

        if (JS_IsException(result))
        {
            return result;
        }

        if (parsed.HasOutputs)
        {
            instance.m_outputNames = std::move(parsed.Outputs);

            if (!instance.FillNamesTable(Instance::NamesKind::Outputs, instance.m_outputNames, instance.m_env.Names->IgnoreCase))
            {
                return instance.Throw(ctx, TextId::InternalError, {});
            }
        }

        instance.m_options.FullScale = parsed.FullScale.value_or(false);
        instance.m_options.VelocityZeroIsNoteOff = parsed.VelocityZeroIsNoteOff.value_or(true);

        return JS_UNDEFINED;
    }

    _Use_decl_annotations_
    JSValue Bindings::NewMessage(JSContext* ctx, JSValueConst, int, JSValueConst*) noexcept
    {
        return InstanceOf(ctx).NewMessage(ctx);
    }

    _Use_decl_annotations_
    JSValue Bindings::Scale(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto const helper = static_cast<ScaleHelper>(magic);
        auto const name = ScaleHelperNames[magic];

        double value{ 0 };
        double from{ 0 };
        double to{ 0 };

        // Section 15.10: bad bits, or a value that isn't a number, give undefined and are counted.
        if (argc < 3 ||
            !NumberOf(argv[0], value) ||
            !NumberOf(argv[1], from) ||
            !NumberOf(argv[2], to) ||
            !message::IsWholeIn(from, 1, 32) ||
            !message::IsWholeIn(to, 1, 32))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, name));
        }

        bool const up = helper == ScaleHelper::Up || helper == ScaleHelper::UpZero;

        if (up ? to < from : to > from)
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, name));
        }

        auto const fromBits = static_cast<uint8_t>(from);
        auto const toBits = static_cast<uint8_t>(to);

        // Bringing the value into range isn't a mistake.
        uint32_t const clamped = ClampWhole(value, MaxForBits(fromBits));

        if (fromBits == toBits)
        {
            return JS_NewUint32(ctx, clamped);
        }

        switch (helper)
        {
        case ScaleHelper::Up:
            return JS_NewUint32(ctx, ScaleUp(clamped, fromBits, toBits));

        case ScaleHelper::Down:
            return JS_NewUint32(ctx, ScaleDown(clamped, fromBits, toBits));

        case ScaleHelper::UpZero:
            return JS_NewUint32(ctx, ScaleUpZero(clamped, fromBits, toBits));

        default:
            return JS_NewUint32(ctx, ScaleDownZero(clamped, fromBits, toBits));
        }
    }

    _Use_decl_annotations_
    JSValue Bindings::Combine7(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) noexcept
    {
        auto& instance = InstanceOf(ctx);
        double msb{ 0 };
        double lsb{ 0 };

        if (argc < 2 || !NumberOf(argv[0], msb) || !NumberOf(argv[1], lsb))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, "combine7"));
        }

        return JS_NewUint32(ctx, (ClampWhole(msb, 127) << 7) | ClampWhole(lsb, 127));
    }

    _Use_decl_annotations_
    JSValue Bindings::ReadAt(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) noexcept
    {
        auto& instance = InstanceOf(ctx);
        auto* const table = argc >= 1 ? static_cast<Instance::NamesTable*>(JS_GetOpaque(argv[0], instance.m_namesClass)) : nullptr;
        double bits{ 0 };

        if (table == nullptr ||
            (table->Kind != Instance::NamesKind::Run && table->Kind != Instance::NamesKind::Shared) ||
            argc < 3 ||
            !JS_IsString(argv[1]) ||
            !NumberOf(argv[2], bits) ||
            !message::IsWholeIn(bits, 1, 32))
        {
            return IgnoredResult(instance.Ignored(ctx, TextId::BadArguments, "readAt"));
        }

        JSAtom const atom = JS_ValueToAtom(ctx, argv[1]);

        if (atom == JS_ATOM_NULL)
        {
            return JS_EXCEPTION;
        }

        int32_t const index = instance.FindName(ctx, *table, atom);
        JS_FreeAtom(ctx, atom);

        if (index < 0)
        {
            return IgnoredResult(instance.IgnoredValue(ctx, TextId::NameNotThere, argv[1]));
        }

        VariableValue const value = table->Kind == Instance::NamesKind::Run ?
            instance.m_run[index] :
            instance.m_env.Shared->Get(static_cast<size_t>(index));

        return js::NumberOrUndefined(ctx, variables::ReadAt(value, static_cast<uint8_t>(bits)));
    }
}
