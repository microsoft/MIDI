# Copyright (c) Microsoft Corporation and Contributors.
# Licensed under the MIT License
# ============================================================================
# This is part of Windows MIDI Services
# Further information: https://aka.ms/midi
# ============================================================================

# Makes the MIDI Script engine's generated files from the API catalog, midi-script-api.json
# (MIDI Script contract, section 15.17):
#
#   MidiScriptCatalog.g.h            the kinds, fields, bit locations and reset words the engine reads
#   midi-script.d.ts                 TypeScript declarations, so VS Code completes and checks scripts
#   conformance\catalog-kinds.js     a conformance test for every message type and status: what a
#   conformance\catalog-kinds.json   script reads, what writing every friendly field does, and reset
#
#   pwsh -File generate-catalog.ps1           writes the files
#   pwsh -File generate-catalog.ps1 -Check    fails if any of them is out of date
#
# Never edit the generated files by hand. Change the catalog and run this script.

param(
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$here = $PSScriptRoot
$catalogPath = Join-Path $here 'midi-script-api.json'
$headerPath = Join-Path $here 'MidiScriptCatalog.g.h'
$typesPath = Join-Path $here 'midi-script.d.ts'

$catalog = Get-Content -Raw -LiteralPath $catalogPath | ConvertFrom-Json

function PascalCase([string]$name)
{
    return $name.Substring(0, 1).ToUpperInvariant() + $name.Substring(1)
}

function Names($object)
{
    if ($null -eq $object) { return @() }
    return @($object.PSObject.Properties | ForEach-Object { $_.Name })
}

function Fail([string]$message)
{
    throw "midi-script-api.json: $message"
}

# A bit location is [word, high, low]. A friendly field may have two parts, high part first.
function Parts($location)
{
    $parts = [System.Collections.Generic.List[object]]::new()

    if ($location.Count -eq 3 -and -not ($location[0] -is [array]))
    {
        $parts.Add(@($location))
    }
    else
    {
        foreach ($part in $location) { $parts.Add(@($part)) }
    }

    return , $parts
}

function CheckBits($bits, [string]$what)
{
    if ($bits.Count -ne 3) { Fail "$what needs [word, high, low]" }
    $word, $high, $low = $bits

    if ($word -lt 0 -or $word -gt 3 -or $high -gt 31 -or $low -lt 0 -or $high -lt $low)
    {
        Fail "$what has a bad location [$word, $high, $low]"
    }

    if ($word -eq 0 -and $high -ge 28 -and $what -notmatch 'messageType')
    {
        Fail "$what covers the message type bits"
    }
}

# ---- Kinds
$kinds = @($catalog.kinds)
$kindNumbers = @{}

foreach ($kind in $kinds)
{
    if ($kindNumbers.ContainsKey($kind.name)) { Fail "kind $($kind.name) is listed twice" }
    if (@($kinds | Where-Object { $_.number -eq $kind.number }).Count -ne 1) { Fail "kind number $($kind.number) is used twice" }
    $kindNumbers[$kind.name] = [int]$kind.number
}

if (-not $kindNumbers.ContainsKey('Unknown') -or $kindNumbers['Unknown'] -ne 0) { Fail 'Unknown has to be kind 0' }

$kindCount = ($kinds | Measure-Object -Property number -Maximum).Maximum + 1

# ---- Friendly fields, in catalog order
$fields = @($catalog.fields | ForEach-Object { $_.name })
$fieldIndex = @{}
for ($i = 0; $i -lt $fields.Count; $i++) { $fieldIndex[$fields[$i]] = $i }

foreach ($required in 'group', 'channel', 'value')
{
    if (-not $fieldIndex.ContainsKey($required)) { Fail "the field list needs $required" }
}

# ---- Raw names: messageType, group and channel first, then the rest in alphabetical order
$rawSet = [System.Collections.Generic.SortedSet[string]]::new([System.StringComparer]::Ordinal)

foreach ($type in $catalog.messageTypes)
{
    foreach ($name in Names $type.raw) { [void]$rawSet.Add($name) }
}

foreach ($layout in $catalog.layouts)
{
    foreach ($name in Names $layout.raw) { [void]$rawSet.Add($name) }
}

foreach ($fixed in 'messageType', 'group', 'channel')
{
    if ($rawSet.Contains($fixed)) { Fail "$fixed is a raw name every message type has; don't list it" }
}

$rawNames = @('messageType', 'group', 'channel') + @($rawSet)
$rawIndex = @{}
for ($i = 0; $i -lt $rawNames.Count; $i++) { $rawIndex[$rawNames[$i]] = $i }

# ---- Message types
$types = @($catalog.messageTypes | Sort-Object -Property type)

if ($types.Count -ne 16) { Fail 'messageTypes needs all 16 types' }

for ($t = 0; $t -lt 16; $t++)
{
    if ($types[$t].type -ne $t) { Fail "messageTypes is missing type $t" }
    if (-not $kindNumbers.ContainsKey($types[$t].fallbackKind)) { Fail "type $t has an unknown fallbackKind" }
}

# ---- Layouts: each catalog layout, then one fallback for each type
$layouts = [System.Collections.Generic.List[object]]::new()

function TypeRaw($typeEntry)
{
    $map = [ordered]@{}

    foreach ($name in Names $typeEntry.raw)
    {
        CheckBits $typeEntry.raw.$name "type $($typeEntry.type) raw $name"
        $map[$name] = $typeEntry.raw.$name
    }

    return $map
}

foreach ($entry in $catalog.layouts)
{
    $typeEntry = $types[$entry.type]
    $where = "layout $($entry.kind) (type $($entry.type), status $($entry.status))"

    if (-not $kindNumbers.ContainsKey($entry.kind)) { Fail "$where has an unknown kind" }
    if ($null -eq ($typeEntry.PSObject.Properties['kindStatus'])) { Fail "$where is on a type with no kindStatus" }

    $raw = TypeRaw $typeEntry

    foreach ($name in Names $entry.raw)
    {
        if ($raw.Contains($name)) { Fail "$where repeats the type's raw $name" }
        CheckBits $entry.raw.$name "$where raw $name"
        $raw[$name] = $entry.raw.$name
    }

    $friendly = [ordered]@{}

    if ($entry.PSObject.Properties['friendly'])
    {
        foreach ($name in Names $entry.friendly)
        {
            if (-not $fieldIndex.ContainsKey($name)) { Fail "$where has an unknown friendly field $name" }
            if ($name -eq 'group' -or $name -eq 'channel') { Fail "$where lists $name, which comes from the message type" }

            $parts = Parts $entry.friendly.$name
            if ($parts.Count -gt 2) { Fail "$where friendly $name has more than two parts" }
            foreach ($part in $parts) { CheckBits $part "$where friendly $name" }
            $friendly[$name] = $parts
        }
    }

    $when = @{}

    if ($entry.PSObject.Properties['friendlyWhen'])
    {
        foreach ($name in Names $entry.friendlyWhen)
        {
            if (-not $friendly.Contains($name)) { Fail "$where has friendlyWhen for $name, which it doesn't have" }
            if ($entry.friendlyWhen.$name -ne 'bankValid') { Fail "$where has an unknown friendlyWhen condition" }
            if (-not $raw.Contains('bankValid')) { Fail "$where needs a bankValid raw field" }
            $when[$name] = 'BankValid'
        }
    }

    $valueField = $null
    $valueBits = 0
    $fullScaleBits = 0

    if ($entry.PSObject.Properties['value'])
    {
        $valueField = $entry.value
        if (-not $friendly.Contains($valueField)) { Fail "$where takes its value from $valueField, which it doesn't have" }
        $valueBits = [int]$entry.valueBits
        $fullScaleBits = [int]$entry.fullScaleBits
    }

    $reset = @()

    if ($entry.PSObject.Properties['reset'])
    {
        $reset = @($entry.reset | ForEach-Object {
            if ($_ -notmatch '^[0-9A-F]{8}$') { Fail "$where has a reset word that isn't 8 hex digits" }
            [Convert]::ToUInt32($_, 16)
        })

        if ((($reset[0] -shr 28) -band 0xF) -ne $entry.type) { Fail "$where reset word has the wrong type" }
    }

    $layouts.Add([pscustomobject]@{
        Type = [int]$entry.type
        Status = [int]$entry.status
        Kind = $entry.kind
        Protocol = if ($typeEntry.PSObject.Properties['protocol']) { $typeEntry.protocol } else { 'None' }
        Friendly = $friendly
        When = $when
        ValueField = $valueField
        ValueBits = $valueBits
        FullScaleBits = $fullScaleBits
        ValueSigned = [bool]($entry.PSObject.Properties['valueSigned'] -and $entry.valueSigned)
        VelocityZeroIsNoteOff = [bool]($entry.PSObject.Properties['velocityZeroIsNoteOff'] -and $entry.velocityZeroIsNoteOff)
        Reset = $reset
        Raw = $raw
    })
}

$fallbackIndex = @{}

foreach ($typeEntry in $types)
{
    $fallbackIndex[[int]$typeEntry.type] = $layouts.Count

    $layouts.Add([pscustomobject]@{
        Type = [int]$typeEntry.type
        Status = -1
        Kind = $typeEntry.fallbackKind
        Protocol = if ($typeEntry.PSObject.Properties['protocol']) { $typeEntry.protocol } else { 'None' }
        Friendly = [ordered]@{}
        When = @{}
        ValueField = $null
        ValueBits = 0
        FullScaleBits = 0
        ValueSigned = $false
        VelocityZeroIsNoteOff = $false
        Reset = @()
        Raw = TypeRaw $typeEntry
    })
}

# Two layouts for the same type and status would make the kind ambiguous.
$seen = @{}
foreach ($layout in $layouts)
{
    if ($layout.Status -lt 0) { continue }
    $key = "$($layout.Type)/$($layout.Status)"
    if ($seen.ContainsKey($key)) { Fail "type $($layout.Type) status $($layout.Status) has two layouts" }
    $seen[$key] = $true
}

# ---- Declare settings for this version
$declareSettings = @($catalog.declare | Where-Object { [int]$_.since -le [int]$catalog.midiVersion } | ForEach-Object { $_.name })

# ============================================================================ C++ header
$nl = "`r`n"
$h = [System.Text.StringBuilder]::new()

function Line([string]$text = '')
{
    [void]$h.Append($text).Append($nl)
}

function BitsText($bits)
{
    if ($null -eq $bits) { return 'NoBits' }
    return "Bits{ $($bits[0]), $($bits[1]), $($bits[2]) }"
}

Line '// Copyright (c) Microsoft Corporation and Contributors.'
Line '// Licensed under the MIT License'
Line '// ============================================================================'
Line '// This is part of Windows MIDI Services'
Line '// Further information: https://aka.ms/midi'
Line '// ============================================================================'
Line
Line '// <auto-generated>'
Line '// Made by generate-catalog.ps1 from midi-script-api.json. Do not edit: change the catalog and'
Line '// run the script again.'
Line '// </auto-generated>'
Line
Line '#pragma once'
Line
Line '#include <array>'
Line '#include <cstdint>'
Line '#include <string_view>'
Line
Line 'namespace midiscript::catalog'
Line '{'
Line "    inline constexpr uint32_t CatalogVersion{ $($catalog.catalogVersion) };"
Line "    inline constexpr uint32_t MidiVersion{ $($catalog.midiVersion) };"
Line
Line '    // What a message is. The numbers never change once released.'
Line '    enum class Kind : uint8_t'
Line '    {'
foreach ($kind in ($kinds | Sort-Object -Property number))
{
    Line "        $($kind.name) = $($kind.number),"
}
Line '    };'
Line
Line "    inline constexpr uint32_t KindCount{ $kindCount };"
Line
Line '    struct KindName'
Line '    {'
Line '        Kind Value;'
Line '        std::string_view Name;'
Line '    };'
Line
Line '    inline constexpr KindName KindNames[]'
Line '    {'
foreach ($kind in ($kinds | Sort-Object -Property number))
{
    Line "        { Kind::$($kind.name), ""$($kind.name)"" },"
}
Line '    };'
Line
Line '    enum class Protocol : uint8_t'
Line '    {'
Line '        None = 0,'
foreach ($name in Names $catalog.constants.Protocol)
{
    Line "        $name = $($catalog.constants.Protocol.$name),"
}
Line '    };'
Line
Line '    // The friendly fields, in catalog order.'
Line '    enum class Field : uint8_t'
Line '    {'
foreach ($name in $fields) { Line "        $(PascalCase $name)," }
Line '        Count'
Line '    };'
Line
Line "    inline constexpr size_t FieldCount{ $($fields.Count) };"
Line
Line '    inline constexpr std::array<std::string_view, FieldCount> FieldNames'
Line '    {'
foreach ($name in $fields) { Line "        ""$name""," }
Line '    };'
Line
Line '    // The read-only message properties.'
Line '    inline constexpr std::string_view ReadOnlyFieldNames[]'
Line '    {'
foreach ($entry in $catalog.readOnlyFields) { Line "        ""$($entry.name)""," }
Line '    };'
Line
Line '    // Every m.raw name. messageType, group and channel come first.'
Line '    enum class Raw : uint8_t'
Line '    {'
foreach ($name in $rawNames) { Line "        $(PascalCase $name)," }
Line '        Count'
Line '    };'
Line
Line "    inline constexpr size_t RawCount{ $($rawNames.Count) };"
Line
Line '    inline constexpr std::array<std::string_view, RawCount> RawNames'
Line '    {'
foreach ($name in $rawNames) { Line "        ""$name""," }
Line '    };'
Line
Line '    // The midi.declare settings this version accepts.'
Line '    inline constexpr std::string_view DeclareSettings[]'
Line '    {'
foreach ($name in $declareSettings) { Line "        ""$name""," }
Line '    };'
Line
Line '    // A setting a host refuses: the setting, then the host.'
Line '    struct DeclareNotInHost'
Line '    {'
Line '        std::string_view Setting;'
Line '        std::string_view Host;'
Line '    };'
Line
Line '    inline constexpr DeclareNotInHost DeclareNotIn[]'
Line '    {'
foreach ($setting in @($catalog.declare | Where-Object { [int]$_.since -le [int]$catalog.midiVersion }))
{
    if ($null -eq $setting.PSObject.Properties['notIn']) { continue }
    foreach ($hostName in @($setting.notIn)) { Line "        { ""$($setting.name)"", ""$hostName"" }," }
}
Line '    };'
Line
Line '    // A bit location: word 0 to 3, bits High down to Low. Word NoWord means "not there".'
Line '    struct Bits'
Line '    {'
Line '        uint8_t Word{ 0xFF };'
Line '        uint8_t High{ 0 };'
Line '        uint8_t Low{ 0 };'
Line
Line '        constexpr bool Present() const noexcept { return Word != 0xFF; }'
Line '        constexpr uint8_t Width() const noexcept { return static_cast<uint8_t>(High - Low + 1); }'
Line '    };'
Line
Line '    inline constexpr Bits NoBits{};'
Line
Line "    inline constexpr Bits GroupBits{ $($catalog.groupBits[0]), $($catalog.groupBits[1]), $($catalog.groupBits[2]) };"
Line "    inline constexpr Bits ChannelBits{ $($catalog.channelBits[0]), $($catalog.channelBits[1]), $($catalog.channelBits[2]) };"
Line '    inline constexpr Bits MessageTypeBits{ 0, 31, 28 };'
Line
Line '    // When a friendly field is there only if another bit says so.'
Line '    enum class Condition : uint8_t'
Line '    {'
Line '        None,'
Line '        BankValid,'
Line '    };'
Line
Line '    struct Layout'
Line '    {'
Line '        uint8_t Type;'
Line ''
Line '        // -1 for the fallback layout of a type: any status no other layout has.'
Line '        int16_t Status;'
Line '        Kind MessageKind;'
Line '        Protocol MessageProtocol;'
Line ''
Line '        // Field::Count when the message has no m.value.'
Line '        Field ValueField;'
Line '        uint8_t ValueBits;'
Line '        uint8_t FullScaleBits;'
Line '        bool ValueSigned;'
Line '        bool VelocityZeroIsNoteOff;'
Line ''
Line '        // 0 when reset can''t make this layout.'
Line '        uint8_t ResetWordCount;'
Line '        std::array<uint32_t, 4> Reset;'
Line ''
Line '        // A friendly field in two parts (MIDI 1.0 pitch bend) has its high part in Friendly'
Line '        // and its low part in FriendlyLow.'
Line '        std::array<Bits, FieldCount> Friendly;'
Line '        std::array<Bits, FieldCount> FriendlyLow;'
Line '        std::array<Condition, FieldCount> FriendlyWhen;'
Line ''
Line '        // messageType, group and channel are left out here: every message has the first, and'
Line '        // the SDK says which types have the other two.'
Line '        std::array<Bits, RawCount> RawBits;'
Line '    };'
Line
Line "    inline constexpr size_t LayoutCount{ $($layouts.Count) };"
Line
Line '    inline constexpr std::array<Layout, LayoutCount> Layouts'
Line '    {{'

foreach ($layout in $layouts)
{
    $friendlyHigh = @()
    $friendlyLow = @()
    $friendlyWhen = @()

    foreach ($name in $fields)
    {
        if ($layout.Friendly.Contains($name))
        {
            $parts = $layout.Friendly[$name]
            $friendlyHigh += BitsText $parts[0]
            $friendlyLow += if ($parts.Count -gt 1) { BitsText $parts[1] } else { 'NoBits' }
        }
        else
        {
            $friendlyHigh += 'NoBits'
            $friendlyLow += 'NoBits'
        }

        $friendlyWhen += if ($layout.When.ContainsKey($name)) { "Condition::$($layout.When[$name])" } else { 'Condition::None' }
    }

    $rawBits = @()
    foreach ($name in $rawNames)
    {
        $rawBits += if ($layout.Raw.Contains($name)) { BitsText $layout.Raw[$name] } else { 'NoBits' }
    }

    $resetWords = @(0, 0, 0, 0)
    for ($i = 0; $i -lt $layout.Reset.Count; $i++) { $resetWords[$i] = $layout.Reset[$i] }
    $resetText = ($resetWords | ForEach-Object { '0x{0:X8}u' -f $_ }) -join ', '

    $valueField = if ($layout.ValueField) { "Field::$(PascalCase $layout.ValueField)" } else { 'Field::Count' }
    $signed = if ($layout.ValueSigned) { 'true' } else { 'false' }
    $velocityZero = if ($layout.VelocityZeroIsNoteOff) { 'true' } else { 'false' }

    $label = if ($layout.Status -ge 0) { "type $($layout.Type), status 0x{0:X}" -f $layout.Status } else { "type $($layout.Type), any other status" }

    Line "        // $($layout.Kind): $label"
    Line '        Layout{'
    Line "            $($layout.Type), $($layout.Status), Kind::$($layout.Kind), Protocol::$($layout.Protocol),"
    Line "            $valueField, $($layout.ValueBits), $($layout.FullScaleBits), $signed, $velocityZero,"
    Line "            $($layout.Reset.Count), { $resetText },"
    Line "            {{ $($friendlyHigh -join ', ') }},"
    Line "            {{ $($friendlyLow -join ', ') }},"
    Line "            {{ $($friendlyWhen -join ', ') }},"
    Line "            {{ $($rawBits -join ', ') }}"
    Line '        },'
}

Line '    }};'
Line
Line '    struct TypeInfo'
Line '    {'
Line '        // Where the status that picks a layout is. NoBits when the type has one layout.'
Line '        Bits KindStatus;'
Line '        uint8_t FallbackLayout;'
Line ''
Line '        // The raw field that has to hold ChannelWhenEquals for m.channel to be there.'
Line '        // Raw::Count when the SDK''s answer alone decides.'
Line '        Raw ChannelWhenRaw;'
Line '        uint8_t ChannelWhenEquals;'
Line '    };'
Line
Line '    inline constexpr std::array<TypeInfo, 16> Types'
Line '    {{'
foreach ($typeEntry in $types)
{
    $kindStatus = if ($typeEntry.PSObject.Properties['kindStatus']) { BitsText $typeEntry.kindStatus } else { 'NoBits' }
    $whenRaw = 'Raw::Count'
    $whenEquals = 0

    if ($typeEntry.PSObject.Properties['channelWhen'])
    {
        $whenRaw = "Raw::$(PascalCase $typeEntry.channelWhen.raw)"
        $whenEquals = [int]$typeEntry.channelWhen.equals
    }

    Line "        TypeInfo{ $kindStatus, $($fallbackIndex[[int]$typeEntry.type]), $whenRaw, $whenEquals },"
}
Line '    }};'
Line
Line '    // The layout for each type and status value. Built once, at compile time.'
Line '    inline constexpr auto LayoutLookup = []() consteval'
Line '    {'
Line '        std::array<std::array<uint8_t, 256>, 16> lookup{};'
Line
Line '        for (size_t type = 0; type < 16; type++)'
Line '        {'
Line '            lookup[type].fill(Types[type].FallbackLayout);'
Line '        }'
Line
Line '        for (size_t index = 0; index < LayoutCount; index++)'
Line '        {'
Line '            if (Layouts[index].Status >= 0)'
Line '            {'
Line '                lookup[Layouts[index].Type][static_cast<uint8_t>(Layouts[index].Status)] = static_cast<uint8_t>(index);'
Line '            }'
Line '        }'
Line
Line '        return lookup;'
Line '    }();'
Line
Line '    inline constexpr std::string_view ProtocolNames[]'
Line '    {'
foreach ($name in Names $catalog.constants.Protocol) { Line "        ""$name""," }
Line '    };'
Line
Line '    // The globals a script sees, in catalog order.'
Line '    enum class GlobalType : uint8_t'
Line '    {'
Line '        Function,'
Line '        Object,'
Line '        HostObject,'
Line '        Constants,'
Line '        Reserved,'
Line '    };'
Line
Line '    struct GlobalName'
Line '    {'
Line '        std::string_view Name;'
Line '        GlobalType Type;'
Line '    };'
Line
Line '    inline constexpr GlobalName Globals[]'
Line '    {'
foreach ($global in $catalog.globals)
{
    $globalType = switch ($global.type)
    {
        'function' { 'Function' }
        'object' { 'Object' }
        'hostObject' { 'HostObject' }
        'constants' { 'Constants' }
        'reserved' { 'Reserved' }
        default { Fail "Global $($global.name) has an unknown type: $($global.type)" }
    }

    Line "        { ""$($global.name)"", GlobalType::$globalType },"
}
Line '    };'
Line
Line '    // What the midi object holds, in catalog order.'
Line '    inline constexpr std::string_view MidiMemberNames[]'
Line '    {'
foreach ($member in $catalog.midi) { Line "        ""$($member.name)""," }
Line '    };'
Line
Line '    // The methods every message has, in catalog order.'
Line '    inline constexpr std::string_view MethodNames[]'
Line '    {'
foreach ($method in $catalog.methods) { Line "        ""$($method.name)""," }
Line '    };'
Line
Line '    struct ConstantName'
Line '    {'
Line '        std::string_view Name;'
Line '        uint32_t Value;'
Line '    };'
foreach ($set in Names $catalog.constants)
{
    Line
    Line "    inline constexpr ConstantName ${set}Constants[]"
    Line '    {'
    foreach ($name in Names $catalog.constants.$set) { Line "        { ""$name"", $($catalog.constants.$set.$name) }," }
    Line '    };'
}
Line
Line '    // The JavaScript built-ins a script keeps (contract section 15.8). Every other global is deleted.'
Line '    inline constexpr std::string_view JavaScriptGlobals[]'
Line '    {'
foreach ($name in $catalog.javascript.globals) { Line "        ""$name""," }
Line '    };'
Line
Line '    // Members deleted from the built-ins that stay: the object path, then the member.'
Line '    struct RemovedMember'
Line '    {'
Line '        std::string_view Path;'
Line '        std::string_view Member;'
Line '    };'
Line
Line '    inline constexpr RemovedMember RemovedMembers[]'
Line '    {'
foreach ($entry in $catalog.javascript.removedMembers)
{
    $dot = $entry.LastIndexOf('.')
    if ($dot -lt 1) { Fail "removedMembers entry $entry needs an object and a member" }
    Line "        { ""$($entry.Substring(0, $dot))"", ""$($entry.Substring($dot + 1))"" },"
}
Line '    };'
Line '}'

$header = $h.ToString()

# ============================================================================ TypeScript declarations
$d = [System.Text.StringBuilder]::new()

function TsLine([string]$text = '')
{
    [void]$d.Append($text).Append($nl)
}

function Summary([string]$indent, [string]$text)
{
    TsLine "$indent/** $text */"
}

# Where each raw name is, and on which kinds.
$rawWhere = @{}
foreach ($layout in $layouts)
{
    foreach ($name in $layout.Raw.Keys)
    {
        $bits = $layout.Raw[$name]
        $text = "word $($bits[0]) bits $($bits[1])-$($bits[2])"
        if (-not $rawWhere.ContainsKey($name)) { $rawWhere[$name] = [ordered]@{} }
        if (-not $rawWhere[$name].Contains($text)) { $rawWhere[$name][$text] = [System.Collections.Generic.List[string]]::new() }
        $label = if ($layout.Status -ge 0) { $layout.Kind } else { "type $($layout.Type)" }
        if (-not $rawWhere[$name][$text].Contains($label)) { $rawWhere[$name][$text].Add($label) }
    }
}

TsLine '// Copyright (c) Microsoft Corporation and Contributors.'
TsLine '// Licensed under the MIT License'
TsLine '// ============================================================================'
TsLine '// This is part of Windows MIDI Services'
TsLine '// Further information: https://aka.ms/midi'
TsLine '// ============================================================================'
TsLine
TsLine '// <auto-generated>'
TsLine '// Made by generate-catalog.ps1 from midi-script-api.json. Do not edit.'
TsLine '// </auto-generated>'
TsLine
TsLine '// What a MIDI Script sees. Put this file next to your scripts, add // @ts-check to the top of a'
TsLine '// script and /** @param {MidiMessage} m */ above onMessage, and Visual Studio Code completes'
TsLine '// the names and underlines a misspelled one.'
TsLine "// MIDI Script contract version $($catalog.midiVersion), API catalog version $($catalog.catalogVersion)."
TsLine
TsLine 'declare const Kind: Readonly<{'
foreach ($kind in ($kinds | Sort-Object -Property number)) { TsLine "    readonly $($kind.name): $($kind.number);" }
TsLine '}>;'
TsLine
TsLine '/** A Kind constant. Compare with the names in Kind, never with numbers. */'
TsLine 'type MidiKind = (typeof Kind)[keyof typeof Kind];'
TsLine
foreach ($set in 'Protocol', 'Channels', 'Groups')
{
    $summary = ($catalog.globals | Where-Object { $_.name -eq $set }).summary
    Summary '' $summary
    TsLine "declare const ${set}: Readonly<{"
    foreach ($name in Names $catalog.constants.$set) { TsLine "    readonly ${name}: $($catalog.constants.$set.$name);" }
    TsLine '}>;'
    TsLine
}
TsLine '/** Protocol.Midi1 or Protocol.Midi2. */'
TsLine 'type MidiProtocol = (typeof Protocol)[keyof typeof Protocol];'
TsLine
TsLine '/** Each field exactly as the message stores it, by its UMP specification name. undefined when the message has no such field. */'
TsLine 'interface MidiRawFields {'
foreach ($name in $rawNames)
{
    if ($name -eq 'messageType') { $where = 'word 0 bits 31-28, on every message. Writing it is ignored.' }
    elseif ($name -eq 'group') { $where = "word $($catalog.groupBits[0]) bits $($catalog.groupBits[1])-$($catalog.groupBits[2]), on message types that have a group." }
    elseif ($name -eq 'channel') { $where = "word $($catalog.channelBits[0]) bits $($catalog.channelBits[1])-$($catalog.channelBits[2]), on message types that have a channel." }
    else
    {
        $where = (@($rawWhere[$name].Keys | ForEach-Object { "$_ on $($rawWhere[$name][$_] -join ', ')" }) -join '; ') + '.'
    }

    Summary '    ' $where
    TsLine "    ${name}: number | undefined;"
}
TsLine '}'
TsLine
TsLine '/** A Universal MIDI Packet message. The fields read undefined when the message has no such part. */'
TsLine 'interface MidiMessage {'
foreach ($entry in $catalog.readOnlyFields)
{
    Summary '    ' $entry.summary
    $tsType = switch ($entry.name)
    {
        'kind' { 'MidiKind' }
        'protocol' { 'MidiProtocol | undefined' }
        'valueBits' { 'number | undefined' }
        default { 'number' }
    }
    TsLine "    readonly $($entry.name): $tsType;"
}
Summary '    ' 'The four words. Only the first wordCount belong to the message.'
TsLine '    readonly words: Uint32Array;'
Summary '    ' 'Each field exactly as stored, with no scaling and no clamping.'
TsLine '    readonly raw: MidiRawFields;'
foreach ($entry in $catalog.fields)
{
    Summary '    ' $entry.summary
    TsLine "    $($entry.name): number | undefined;"
}
foreach ($method in $catalog.methods)
{
    Summary '    ' $method.summary
    switch ($method.name)
    {
        'getBits' { TsLine '    getBits(word: number, high: number, low: number): number | undefined;' }
        'setBits' { TsLine '    setBits(word: number, high: number, low: number, value: number): void;' }
        'getByte' { TsLine '    getByte(n: number): number | undefined;' }
        'setByte' { TsLine '    setByte(n: number, value: number): void;' }
        'reset' { TsLine '    reset(kind: MidiKind, protocol?: MidiProtocol): boolean;' }
        'copyFrom' { TsLine '    copyFrom(other: MidiMessage): void;' }
        default { Fail "no TypeScript signature for method $($method.name)" }
    }
}
TsLine '}'
TsLine
TsLine '/** The settings midi.declare accepts. */'
TsLine 'interface MidiDeclareSettings {'
foreach ($setting in ($catalog.declare | Where-Object { [int]$_.since -le [int]$catalog.midiVersion }))
{
    Summary '    ' $setting.summary
    $tsType = switch ($setting.type) { 'boolean' { 'boolean' } 'string[]' { 'string[]' } default { 'unknown' } }
    TsLine "    $($setting.name)?: $tsType;"
}
TsLine '}'
TsLine
TsLine '/** Values the host provides, by name. Reading a name it doesn''t provide gives undefined. */'
TsLine 'interface MidiScriptVariables {'
TsLine '    [name: string]: number | undefined;'
TsLine '}'
TsLine
foreach ($global in $catalog.globals)
{
    Summary '' $global.summary

    switch ($global.name)
    {
        'forward' { TsLine 'declare function forward(m: MidiMessage, output?: number): boolean;' }
        'console' { TsLine 'declare const console: Readonly<{ log(...values: unknown[]): void; warn(...values: unknown[]): void; error(...values: unknown[]): void; }>;' }
        'run' { TsLine 'declare const run: MidiScriptVariables;' }
        'shared' { TsLine 'declare const shared: MidiScriptVariables;' }
        'host' { TsLine 'declare const host: Readonly<MidiScriptVariables>;' }
        'outputs' { TsLine 'declare const outputs: Readonly<{ [name: string]: number | undefined }>;' }
        'midi' {
            TsLine 'declare const midi: Readonly<{'
            foreach ($member in $catalog.midi)
            {
                Summary '    ' $member.summary
                switch ($member.name)
                {
                    'version' { TsLine '    readonly version: number;' }
                    'declare' { TsLine '    declare(settings?: MidiDeclareSettings): void;' }
                    'newMessage' { TsLine '    newMessage(): MidiMessage;' }
                    'combine7' { TsLine '    combine7(msb: number, lsb: number): number | undefined;' }
                    'readAt' { TsLine '    readAt(scope: MidiScriptVariables, name: string, bits: number): number | undefined;' }
                    default { TsLine "    $($member.name)(value: number, fromBits: number, toBits: number): number | undefined;" }
                }
            }
            TsLine '}>;'
        }
        { $_ -in 'Kind', 'Protocol', 'Channels', 'Groups' } { }
        default { TsLine "declare const $($global.name): Readonly<{}>;" }
    }

    if ($global.name -notin 'Kind', 'Protocol', 'Channels', 'Groups') { TsLine }
}

$declarations = $d.ToString()

# ============================================================================ Conformance test
# A conformance test for every message type and status (contract sections 15.13 and 17): what a
# script reads from each message, what writing every friendly field does, and the words reset
# makes. The script and the expected values both come from the catalog, through the bindings,
# so the same file checks any later engine and every host.

$kindsScriptPath = Join-Path $here 'conformance\catalog-kinds.js'
$kindsTestPath = Join-Path $here 'conformance\catalog-kinds.json'

# Message sizes in words, from the UMP specification's table of message types (M2-104).
$wordCounts = @(1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4)

# The engine asks the SDK which types have a group and a channel. Types 2 and 4 have both in
# every UMP version, so the test checks them only there.
$groupAndChannelTypes = @(2, 4)

# Something in every field. Word 1's top bit is clear, so a signed value reads as positive, and
# the low byte of word 0 isn't 0, so a MIDI 1.0 note on stays a note on and bankValid is 1.
$noise = @([uint64]0x0A6B354D, [uint64]0x3C5A96E1, [uint64]0x2468ACE1, [uint64]0x13579BDF)

# What the write case writes to each friendly field: small enough for every field that has it.
$writeValues = [ordered]@{
    group = 5; channel = 6; note = 49; velocity = 82; pressure = 35; pitchBend = 119
    controller = 20; controllerValue = 69; controllerBank = 57; controllerIndex = 40
    program = 22; bankMsb = 91; bankLsb = 108; value = 74
}

foreach ($name in $fields)
{
    if (-not $writeValues.Contains($name)) { Fail "the conformance test needs a value to write to $name" }
}

$allOnes = [uint64]4294967295

function BitMask([int]$width)
{
    if ($width -ge 32) { return $allOnes }
    return ([uint64]1 -shl $width) - 1
}

function WidthOf($bits) { return [int]$bits[1] - [int]$bits[2] + 1 }

function ReadBitsOf($words, $bits)
{
    return ([uint64]$words[$bits[0]] -shr [int]$bits[2]) -band (BitMask (WidthOf $bits))
}

function WriteBitsOf($words, $bits, [uint64]$value)
{
    $mask = (BitMask (WidthOf $bits)) -shl [int]$bits[2]
    $keep = [uint64]$words[$bits[0]] -band ($allOnes -bxor $mask)
    $words[$bits[0]] = ($keep -bor (($value -band (BitMask (WidthOf $bits))) -shl [int]$bits[2])) -band $allOnes
}

function PartsWidthOf($parts)
{
    $width = 0
    foreach ($part in $parts) { $width += WidthOf $part }
    return $width
}

function ReadPartsOf($words, $parts)
{
    if ($parts.Count -eq 1) { return ReadBitsOf $words $parts[0] }
    return ((ReadBitsOf $words $parts[0]) -shl (WidthOf $parts[1])) -bor (ReadBitsOf $words $parts[1])
}

function WritePartsOf($words, $parts, [uint64]$value)
{
    if ($parts.Count -eq 1)
    {
        WriteBitsOf $words $parts[0] $value
        return
    }

    WriteBitsOf $words $parts[0] ($value -shr (WidthOf $parts[1]))
    WriteBitsOf $words $parts[1] ($value -band (BitMask (WidthOf $parts[1])))
}

foreach ($layout in $layouts)
{
    foreach ($name in $layout.Friendly.Keys)
    {
        if ($writeValues[$name] -gt (BitMask (PartsWidthOf $layout.Friendly[$name])))
        {
            Fail "the conformance test's value for $name doesn't fit $($layout.Kind) (type $($layout.Type))"
        }
    }
}

foreach ($name in 'group', 'channel')
{
    if ($writeValues[$name] -gt 15) { Fail "the conformance test's value for $name doesn't fit 4 bits" }
}

# The friendly field a name reaches in a layout, or $null. value is m.value: the layout's own
# value field when it has one, or else the field its value comes from.
function TargetOf($layout, $words, [string]$name)
{
    $target = $null

    if ($layout.Friendly.Contains($name)) { $target = $name }
    elseif ($name -eq 'value' -and $layout.ValueField) { $target = $layout.ValueField }

    if ($target -and $layout.When.ContainsKey($target) -and (ReadBitsOf $words $layout.Raw['bankValid']) -ne 1)
    {
        $target = $null
    }

    return $target
}

# What shared holds after a script writes the friendly read into it: signed values below 0 stop
# at 0, as every write of a negative number to shared does (section 7).
function FriendlyRead($layout, $words, [string]$target)
{
    $value = ReadPartsOf $words $layout.Friendly[$target]

    if ($target -eq $layout.ValueField -and $layout.ValueSigned -and $value -ge 2147483648) { return 0 }
    return $value
}

$sharedNames = [System.Collections.Generic.List[string]]::new()
foreach ($name in 'kind', 'type', 'wordCount', 'protocol', 'valueBits') { $sharedNames.Add($name) }
foreach ($name in $fields) { $sharedNames.Add($name) }
foreach ($name in $rawNames) { $sharedNames.Add("raw_$name") }

$folded = @{}
foreach ($name in $sharedNames)
{
    $key = $name.ToLowerInvariant()
    if ($folded.ContainsKey($key)) { Fail "the conformance test's shared names $name and $($folded[$key]) differ only in case" }
    $folded[$key] = $name
}

function Hex([uint64]$word) { return '"{0:X8}"' -f [uint32]$word }

function WordsText($words, [int]$count)
{
    return '[' + ((0..($count - 1) | ForEach-Object { Hex $words[$_] }) -join ', ') + ']'
}

function JsonList($items) { return '[' + (($items | ForEach-Object { "`"$_`"" }) -join ', ') + ']' }

$k = [System.Text.StringBuilder]::new()
function KLine([string]$text = '') { [void]$k.Append($text).Append($nl) }

KLine '"use strict";'
KLine ''
KLine '// Generated by generate-catalog.ps1 from midi-script-api.json. Don''t edit it by hand.'
KLine '//'
KLine '// Reports everything the engine reads from each message in shared. Then, when run.action is 1,'
KLine '// writes every friendly field and forwards the message. When it''s 2, forwards a message reset'
KLine '// to run.resetKind and run.resetProtocol instead.'
KLine ''
KLine "const friendly = $(JsonList $fields);"
KLine "const raw = $(JsonList $rawNames);"
KLine "const writes = { $((@($writeValues.Keys) | ForEach-Object { "$($_): $($writeValues[$_])" }) -join ', ') };"
KLine 'const spare = midi.newMessage();'
KLine ''
KLine 'function onMessage(m) {'
KLine '  shared.kind = m.kind;'
KLine '  shared.type = m.type;'
KLine '  shared.wordCount = m.wordCount;'
KLine '  shared.protocol = m.protocol;'
KLine '  shared.valueBits = m.valueBits;'
KLine '  for (const name of friendly) {'
KLine '    shared[name] = m[name];'
KLine '  }'
KLine '  for (const name of raw) {'
KLine '    shared["raw_" + name] = m.raw[name];'
KLine '  }'
KLine '  if (run.action === 1) {'
KLine '    for (const name of friendly) {'
KLine '      m[name] = writes[name];'
KLine '    }'
KLine '  } else if (run.action === 2) {'
KLine '    spare.reset(run.resetKind, run.resetProtocol);'
KLine '    forward(spare);'
KLine '    return;'
KLine '  }'
KLine '  forward(m);'
KLine '}'

$kindsScript = $k.ToString()

# Every status of the types that have one, except type 1, whose status is a whole byte: there,
# every status with a layout and a few without.
$typeOneUnknown = @(0x00, 0x80, 0xF0, 0xF4, 0xF5, 0xF7, 0xF9, 0xFD)
$cases = [System.Collections.Generic.List[string]]::new()

function LayoutFor([int]$type, [int]$status)
{
    foreach ($layout in $layouts)
    {
        if ($layout.Type -eq $type -and $layout.Status -eq $status) { return $layout }
    }

    return $layouts[$fallbackIndex[$type]]
}

function AddCase([string]$name, [string]$inText, [string]$outText, [string]$sharedText)
{
    $text = "    {$nl      `"name`": `"$name`",$nl      `"in`": [ $inText ],$nl      `"out`": [ $outText ]"
    if ($sharedText) { $text += ",$nl      `"sharedAfter`": { $sharedText }" }
    $cases.Add($text + "$nl    }")
}

foreach ($typeEntry in $types)
{
    $type = [int]$typeEntry.type
    $statuses = @(-1)

    if ($typeEntry.PSObject.Properties['kindStatus'])
    {
        $statusWidth = WidthOf $typeEntry.kindStatus
        $statuses = if ($statusWidth -le 4) { 0..((1 -shl $statusWidth) - 1) } else { @(@($layouts | Where-Object { $_.Type -eq $type -and $_.Status -ge 0 } | ForEach-Object { $_.Status }) + $typeOneUnknown | Sort-Object -Unique) }
    }

    foreach ($status in $statuses)
    {
        $layout = if ($status -ge 0) { LayoutFor $type $status } else { $layouts[$fallbackIndex[$type]] }
        $count = $wordCounts[$type]

        $words = [uint64[]]::new(4)
        for ($i = 0; $i -lt 4; $i++) { $words[$i] = if ($i -lt $count) { $noise[$i] } else { [uint64]0 } }
        WriteBitsOf $words @(0, 31, 28) $type
        if ($status -ge 0) { WriteBitsOf $words $typeEntry.kindStatus $status }

        $where = if ($status -ge 0) { "Type $type, status $status ($($layout.Kind))" } else { "Type $type ($($layout.Kind))" }
        $hasGroupAndChannel = $groupAndChannelTypes -contains $type

        $shared = [System.Collections.Generic.List[string]]::new()
        $shared.Add("`"kind`": $($kindNumbers[$layout.Kind])")
        $shared.Add("`"type`": $type")
        $shared.Add("`"wordCount`": $count")
        $shared.Add("`"protocol`": $(switch ($layout.Protocol) { 'Midi1' { 1 } 'Midi2' { 2 } default { 'null' } })")
        $shared.Add("`"valueBits`": $(if ($layout.ValueField) { $layout.ValueBits } else { 'null' })")

        foreach ($name in $fields)
        {
            if ($name -eq 'group' -or $name -eq 'channel')
            {
                if ($hasGroupAndChannel)
                {
                    $bits = if ($name -eq 'group') { $catalog.groupBits } else { $catalog.channelBits }
                    $shared.Add("`"$name`": $(ReadBitsOf $words $bits)")
                }

                continue
            }

            $target = TargetOf $layout $words $name
            $shared.Add("`"$name`": $(if ($target) { FriendlyRead $layout $words $target } else { 'null' })")
        }

        $shared.Add("`"raw_messageType`": $type")

        if ($hasGroupAndChannel)
        {
            $shared.Add("`"raw_group`": $(ReadBitsOf $words $catalog.groupBits)")
            $shared.Add("`"raw_channel`": $(ReadBitsOf $words $catalog.channelBits)")
        }

        foreach ($name in $layout.Raw.Keys)
        {
            $shared.Add("`"raw_$name`": $(ReadBitsOf $words $layout.Raw[$name])")
        }

        $wordsText = WordsText $words $count
        AddCase "$where reads its fields" "{ `"words`": $wordsText }" "{ `"output`": 0, `"words`": $wordsText }" ($shared -join ', ')

        if ($hasGroupAndChannel -and $layout.Friendly.Count -gt 0)
        {
            $written = [uint64[]]$words.Clone()

            foreach ($name in $fields)
            {
                if ($name -eq 'group' -or $name -eq 'channel')
                {
                    $bits = if ($name -eq 'group') { $catalog.groupBits } else { $catalog.channelBits }
                    WriteBitsOf $written $bits $writeValues[$name]
                    continue
                }

                $target = TargetOf $layout $written $name
                if ($target) { WritePartsOf $written $layout.Friendly[$target] $writeValues[$name] }
            }

            AddCase "$where writes every friendly field" "{ `"words`": $wordsText, `"run`": { `"action`": 1 } }" "{ `"output`": 0, `"words`": $(WordsText $written $count) }" $null
        }
    }
}

foreach ($layout in $layouts)
{
    if ($layout.Reset.Count -eq 0) { continue }

    $protocols = switch ($layout.Protocol) { 'Midi1' { @(1) } 'Midi2' { @(2) } default { @(1, 2) } }

    foreach ($protocol in $protocols)
    {
        $resetWords = [uint64[]]::new(4)
        for ($i = 0; $i -lt $layout.Reset.Count; $i++) { $resetWords[$i] = $layout.Reset[$i] }
        $protocolName = if ($protocol -eq 1) { 'Midi1' } else { 'Midi2' }

        AddCase "reset(Kind.$($layout.Kind), Protocol.$protocolName) makes type $($layout.Type), status $($layout.Status)" `
            "{ `"words`": [`"20903C40`"], `"run`": { `"action`": 2, `"resetKind`": $($kindNumbers[$layout.Kind]), `"resetProtocol`": $protocol } }" `
            "{ `"output`": 0, `"words`": $(WordsText $resetWords $layout.Reset.Count) }" $null
    }
}

$t = [System.Text.StringBuilder]::new()
[void]$t.Append("{$nl")
[void]$t.Append("  `"script`": `"catalog-kinds.js`",$nl")
[void]$t.Append("  `"host`": `"patchbay`",$nl")
[void]$t.Append("  `"names`": {$nl")
[void]$t.Append("    `"run`": [`"action`", `"resetKind`", `"resetProtocol`"],$nl")
[void]$t.Append("    `"shared`": $(JsonList $sharedNames)$nl")
[void]$t.Append("  },$nl")
[void]$t.Append("  `"cases`": [$nl")
[void]$t.Append(($cases -join ",$nl"))
[void]$t.Append("$nl  ]$nl}$nl")
$kindsTest = $t.ToString()

# ============================================================================ Write or check
$utf8 = [System.Text.UTF8Encoding]::new($false)
$outputs = @(
    @{ Path = $headerPath; Text = $header },
    @{ Path = $typesPath; Text = $declarations },
    @{ Path = $kindsScriptPath; Text = $kindsScript },
    @{ Path = $kindsTestPath; Text = $kindsTest }
)

$stale = @()

foreach ($output in $outputs)
{
    $current = if (Test-Path -LiteralPath $output.Path) { [System.IO.File]::ReadAllText($output.Path) } else { $null }

    if ($current -ne $output.Text)
    {
        $stale += $output.Path

        if (-not $Check)
        {
            [System.IO.File]::WriteAllText($output.Path, $output.Text, $utf8)
            Write-Host "Wrote $($output.Path)"
        }
    }
}

if ($Check)
{
    if ($stale.Count -gt 0)
    {
        Write-Host "Out of date. Run generate-catalog.ps1:"
        $stale | ForEach-Object { Write-Host "  $_" }
        exit 1
    }

    Write-Host 'Generated files are up to date.'
}
