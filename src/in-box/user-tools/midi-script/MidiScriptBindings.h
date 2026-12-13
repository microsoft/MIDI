// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

// The C functions QuickJS-ng calls: the allocator, the interrupt check, the host classes and
// every function and property the host gives a script. Internal to the engine.
//
// QuickJS calls these from inside a script, so none may throw. Each one that allocates on the
// C++ heap catches std::bad_alloc itself.

#include <sal.h>

#include <string_view>

#include "MidiScriptInstance.h"

namespace midiscript
{
    struct Bindings
    {
        // ---- memory (every QuickJS allocation for one runtime)
        static void* Calloc(_In_ void* opaque, _In_ size_t count, _In_ size_t size) noexcept;
        static void* Malloc(_In_ void* opaque, _In_ size_t size) noexcept;
        static void Free(_In_ void* opaque, _In_opt_ void* pointer) noexcept;
        static void* Realloc(_In_ void* opaque, _In_opt_ void* pointer, _In_ size_t size) noexcept;
        static size_t UsableSize(_In_opt_ void const* pointer) noexcept;
        static JSMallocFunctions const MallocFunctions;

        // ---- the hard timeout
        static int Interrupt(_In_ JSContext* ctx, _In_ void* opaque) noexcept;

        // ---- host classes
        static void MessageFinalizer(_In_ JSRuntime* rt, _In_ JSValueConst value) noexcept;
        static void MessageMark(_In_ JSRuntime* rt, _In_ JSValueConst value, _In_ JS_MarkFunc* mark) noexcept;

        static JSValue CatchAllGet(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom, _In_ JSValueConst receiver) noexcept;
        static int CatchAllSet(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom, _In_ JSValueConst value, _In_ JSValueConst receiver, _In_ int flags) noexcept;
        static int CatchAllHas(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom) noexcept;
        static JSClassExoticMethods CatchAllExotic;

        static JSValue NamesGet(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom, _In_ JSValueConst receiver) noexcept;
        static int NamesSet(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom, _In_ JSValueConst value, _In_ JSValueConst receiver, _In_ int flags) noexcept;
        static int NamesHas(_In_ JSContext* ctx, _In_ JSValueConst object, _In_ JSAtom atom) noexcept;
        static JSClassExoticMethods NamesExotic;

        // ---- the message object. magic says which field, property or method.
        enum class Info : int
        {
            Type,
            Kind,
            Protocol,
            WordCount,
            ValueBits,
            Words,
            Raw,
            Count
        };

        static constexpr std::string_view InfoNames[]{ "type", "kind", "protocol", "wordCount", "valueBits", "words", "raw" };

        // In catalog order (catalog::MethodNames).
        enum class Method : int
        {
            GetBits,
            SetBits,
            GetByte,
            SetByte,
            Reset,
            CopyFrom,
            Count
        };

        // A read-only setter's magic: an Info, or MethodMagicBase plus a Method.
        static constexpr int MethodMagicBase{ 100 };

        static JSValue FieldGet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int magic) noexcept;
        static JSValue FieldSet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ JSValueConst value, _In_ int magic) noexcept;
        static JSValue InfoGet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int magic) noexcept;
        static JSValue ReadOnlySet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ JSValueConst value, _In_ int magic) noexcept;
        static JSValue MethodGet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int magic) noexcept;
        static JSValue RawGet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int magic) noexcept;
        static JSValue RawSet(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ JSValueConst value, _In_ int magic) noexcept;
        static JSValue CallMethod(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv, _In_ int magic) noexcept;

        // ---- globals
        static JSValue Forward(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv) noexcept;
        static JSValue ConsoleWrite(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv, _In_ int magic) noexcept;
        static JSValue Declare(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv) noexcept;
        static JSValue NewMessage(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv) noexcept;

        enum class ScaleHelper : int
        {
            Up,
            Down,
            UpZero,
            DownZero,
        };

        static JSValue Scale(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv, _In_ int magic) noexcept;
        static JSValue Combine7(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv) noexcept;
        static JSValue ReadAt(_In_ JSContext* ctx, _In_ JSValueConst thisValue, _In_ int argc, _In_reads_(argc) JSValueConst* argv) noexcept;
    };
}
