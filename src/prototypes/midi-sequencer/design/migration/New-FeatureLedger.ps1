# PROTOTYPE. Builds the Sequencer feature ledger from the source, so the ledger can be rebuilt
# whenever the source changes.
#
#   pwsh -File New-FeatureLedger.ps1                      write the ledger files next to this script
#   pwsh -File New-FeatureLedger.ps1 -Check               write nothing; fail if a file is stale or a problem is found
#   pwsh -File New-FeatureLedger.ps1 -CompareWith <rev>   also list the rows added, removed or changed since that revision
#
# What it reads (all under src\in-box\user-tools\midi-sequencer):
#   MainWindow.xaml                 every event handler on every control, and the menu accelerators
#   MainWindow.xaml.cpp             the window key table and focus filtering
#   MainWindowShellKeys.cpp         the window shortcut operations
#   *.cpp                           menu items built in code, and counts of every kind of gesture
#   Strings\en-US\Resources.resw    labels, menu text and undo labels
#   AppSettings.cpp                 every value the app remembers (and the shared window settings)
#   RemoteControl.h                 every remote control action
#   SequenceModel.h                 every generator kind
#   KeyRouting.h                    the focus rules for keys
#   AppCommand.cpp                  the command IDs mapped to one operation (MappedCommandList)
# What it reads from this folder:
#   ledger-map.psd1                 which family, owner and pane each file belongs to
#   ledger-curated.csv              rows written by hand, and fixes to generated rows, by key
#   ledger-evidence.csv             what has been checked, by key
#
# Nothing here is shipped. It does not read or change a configuration file of the MIDI service.

[CmdletBinding()]
param(
    [string] $SourceRoot,
    [string] $OutputFolder,
    [string] $CompareWith,
    [switch] $Check
)

Set-StrictMode -Version 3.0
$ErrorActionPreference = 'Stop'

if (-not $SourceRoot) { $SourceRoot = Join-Path $PSScriptRoot '..\..\..\..\in-box\user-tools\midi-sequencer' }
if (-not $OutputFolder) { $OutputFolder = $PSScriptRoot }
$SourceRoot = (Resolve-Path -LiteralPath $SourceRoot).Path
$OutputFolder = (Resolve-Path -LiteralPath $OutputFolder).Path

Add-Type -AssemblyName System.Xml.Linq

$map = Import-PowerShellDataFile -LiteralPath (Join-Path $PSScriptRoot 'ledger-map.psd1')
$utf8 = New-Object System.Text.UTF8Encoding($false)
$problems = New-Object System.Collections.Generic.List[string]
$notes = New-Object System.Collections.Generic.List[string]

$evidenceDefault = 'not yet checked'
$evidenceStates = @('not yet checked', 'checked in old UI', 'checked in new UI', 'not applicable')
$columns = @('Key', 'Family', 'Kind', 'OldEntryPoint', 'Source', 'ModelOperation', 'CommandId', 'CommandIdSource', 'PaneMenu', 'PersistenceUndo', 'Owner', 'Evidence', 'EvidenceRef', 'Notes')
$kindOrder = @('xaml-handler', 'xaml-accelerator', 'key', 'route', 'code-menu', 'resw-menu', 'resw-undo', 'setting', 'remote', 'generator', 'hand')

# ---------------------------------------------------------------------------------------------
# Reading the source
# ---------------------------------------------------------------------------------------------

function Sort-Ordinal([string[]] $Items) {
    $copy = @($Items)
    [Array]::Sort($copy, [StringComparer]::Ordinal)
    return $copy
}

function Read-Text([string] $Path) {
    return [IO.File]::ReadAllText($Path, [Text.Encoding]::UTF8)
}

$text = @{}
foreach ($f in Get-ChildItem -LiteralPath $SourceRoot -File) {
    if ($f.Extension -in '.cpp', '.h', '.xaml', '.idl') { $text[$f.Name] = Read-Text $f.FullName }
}
$fileNames = Sort-Ordinal @($text.Keys)
$cppNames = @($fileNames | Where-Object { $_ -like '*.cpp' })

function Get-Stem([string] $Name) { return [IO.Path]::GetFileNameWithoutExtension($Name) }

$entryCache = @{}
function Get-FileEntry([string] $Name) {
    $stem = Get-Stem $Name
    if ($entryCache.ContainsKey($stem)) { return $entryCache[$stem] }
    $found = $null
    foreach ($e in $map.FileMap) {
        if ($stem -match $e.Stem) { $found = $e; break }
    }
    $entryCache[$stem] = $found
    return $found
}

# Text between a pair of brackets, starting at the opening one. Skips strings and comments.
function Get-Balanced([string] $Text, [int] $Open, [char] $OpenChar, [char] $CloseChar) {
    $depth = 0
    $n = $Text.Length
    for ($i = $Open; $i -lt $n; $i++) {
        $c = $Text[$i]
        if ($c -eq '"') {
            $i++
            while ($i -lt $n -and $Text[$i] -ne '"') { if ($Text[$i] -eq '\') { $i++ }; $i++ }
            continue
        }
        if ($c -eq "'" -and $i + 2 -lt $n -and ($Text[$i + 2] -eq "'" -or ($Text[$i + 1] -eq '\' -and $i + 3 -lt $n -and $Text[$i + 3] -eq "'"))) {
            $i += if ($Text[$i + 1] -eq '\') { 3 } else { 2 }
            continue
        }
        if ($c -eq '/' -and $i + 1 -lt $n) {
            if ($Text[$i + 1] -eq '/') {
                $end = $Text.IndexOf("`n", $i)
                if ($end -lt 0) { return $null }
                $i = $end
                continue
            }
            if ($Text[$i + 1] -eq '*') {
                $end = $Text.IndexOf('*/', $i + 2)
                if ($end -lt 0) { return $null }
                $i = $end + 1
                continue
            }
        }
        if ($c -eq $OpenChar) { $depth++ }
        elseif ($c -eq $CloseChar) {
            $depth--
            if ($depth -eq 0) { return $Text.Substring($Open + 1, $i - $Open - 1) }
        }
    }
    return $null
}

$skipCalls = '^(Content|Tag|Name|SelectedIndex|SelectedItem|IsChecked|Value|Text|IsEnabled|Visibility|Handled|Items|Source|Key|Modifiers|Size|Count|Append|Close|Hide|Focus|Current|Width|Height|Sender|Clear|Size|Begin|End|Reset|Insert|Remove|Set|Add|Header|Margin|Opacity|Style|Children|Background|Foreground)$|^(Is|Has|Can|Get|Try|Find|Compute|Make|Format)[A-Z]'

function Remove-NoiseFromCode([string] $Code) {
    $t = [regex]::Replace($Code, '/\*.*?\*/', '', 'Singleline')
    $t = [regex]::Replace($t, '//[^\r\n]*', '')
    return [regex]::Replace($t, '"(?:\\.|[^"\\])*"', '""')
}

# The first few function calls in a piece of code: a quick way to see which operation it runs.
function Get-Calls([string] $Code, [int] $Max = 3) {
    $found = New-Object System.Collections.Generic.List[string]
    foreach ($m in [regex]::Matches((Remove-NoiseFromCode $Code), '(?<![\w])(?:\w+(?:->|\.|::))*([A-Z]\w*)\s*\(')) {
        $name = $m.Groups[1].Value
        if ($name -cmatch $skipCalls) { continue }
        if (-not $found.Contains($name)) { [void]$found.Add($name) }
        if ($found.Count -ge $Max) { break }
    }
    return (($found | ForEach-Object { $_ + '()' }) -join '; ')
}

# The body of a window or inherited editor member function, or $null.
function Get-FunctionBody([string] $File, [string] $Name) {
    $t = $text[$File]
    $m = [regex]::Match($t, '\b(?:MainWindow|ClipEditorController)::' + [regex]::Escape($Name) + '\s*\(')
    if (-not $m.Success) { return $null }
    $params = Get-Balanced $t ($m.Index + $m.Length - 1) '(' ')'
    if ($null -eq $params) { return $null }
    $afterParams = $m.Index + $m.Length + $params.Length
    $open = $t.IndexOf('{', $afterParams)
    if ($open -lt 0) { return $null }
    return Get-Balanced $t $open '{' '}'
}

# Where each function begins in a file, so a position can be named by the function around it.
$functionStarts = @{}
function Get-FunctionAt([string] $File, [int] $Position) {
    if (-not $functionStarts.ContainsKey($File)) {
        $list = New-Object System.Collections.Generic.List[object]
        foreach ($m in [regex]::Matches($text[$File], '(?m)^ {4}(?![\s/#])[^;\r\n]*?\b[A-Za-z_]\w*::(~?[A-Za-z_]\w*)\s*\(')) {
            [void]$list.Add([pscustomobject]@{ Index = $m.Index; Name = $m.Groups[1].Value })
        }
        $functionStarts[$File] = $list
    }
    $name = ''
    foreach ($s in $functionStarts[$File]) {
        if ($s.Index -gt $Position) { break }
        $name = $s.Name
    }
    return $name
}

function Get-EnumMembers([string] $File, [string] $EnumName) {
    $m = [regex]::Match($text[$File], 'enum\s+class\s+' + [regex]::Escape($EnumName) + '\b[^{]*\{([^}]*)\}')
    if (-not $m.Success) { $problems.Add("Enum $EnumName was not found in $File."); return @() }
    $members = New-Object System.Collections.Generic.List[string]
    foreach ($part in (Remove-NoiseFromCode $m.Groups[1].Value).Split(',')) {
        $name = ($part -replace '=.*$', '').Trim()
        if ($name) { [void]$members.Add($name) }
    }
    return $members.ToArray()
}

# ---------------------------------------------------------------------------------------------
# Resources
# ---------------------------------------------------------------------------------------------

$resw = @{}
$reswDoc = New-Object System.Xml.XmlDocument
$reswDoc.LoadXml((Read-Text (Join-Path $SourceRoot 'Strings\en-US\Resources.resw')))
foreach ($d in $reswDoc.SelectNodes('/root/data')) {
    $v = $d.SelectSingleNode('value')
    $resw[$d.GetAttribute('name')] = if ($null -ne $v) { $v.InnerText } else { '' }
}

# Which files use each resource key, either as L"Key" or through x:Uid.
$reswUse = @{}
foreach ($name in $fileNames) {
    $t = $text[$name]
    foreach ($m in [regex]::Matches($t, 'L"([A-Za-z][A-Za-z0-9_.]*)"')) {
        $k = $m.Groups[1].Value
        if ($resw.ContainsKey($k)) {
            if (-not $reswUse.ContainsKey($k)) { $reswUse[$k] = New-Object System.Collections.Generic.List[string] }
            if (-not $reswUse[$k].Contains($name)) { [void]$reswUse[$k].Add($name) }
        }
    }
}
$uidUsed = @{}
foreach ($name in $fileNames | Where-Object { $_ -like '*.xaml' }) {
    foreach ($m in [regex]::Matches($text[$name], 'x:Uid="([^"]+)"')) { $uidUsed[$m.Groups[1].Value] = $name }
}

function Get-Label([string] $Uid) {
    foreach ($suffix in 'Text', 'Content', 'Header', '[using:Microsoft.UI.Xaml.Automation]AutomationProperties.Name', '[using:Microsoft.UI.Xaml.Controls]ToolTipService.ToolTip') {
        $k = "$Uid.$suffix"
        if ($resw.ContainsKey($k) -and $resw[$k]) { return $resw[$k] }
    }
    return ''
}

function Get-ReswValue([string] $Key) {
    if ($resw.ContainsKey($Key)) { return ($resw[$Key] -replace '\s+', ' ').Trim() }
    return ''
}

# ---------------------------------------------------------------------------------------------
# Hand-written input
# ---------------------------------------------------------------------------------------------

function Read-CsvFile([string] $Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return @() }
    $raw = Read-Text $Path
    if (-not $raw.Trim()) { return @() }
    return @(ConvertFrom-Csv -InputObject $raw)
}

function Get-Field($Row, [string] $Name) {
    $p = $Row.PSObject.Properties[$Name]
    if ($null -eq $p -or $null -eq $p.Value) { return '' }
    return ([string]$p.Value).Trim()
}

$curated = @{}
$curatedHand = New-Object System.Collections.Generic.List[object]
$curatedUsed = @{}
foreach ($r in Read-CsvFile (Join-Path $PSScriptRoot 'ledger-curated.csv')) {
    $k = Get-Field $r 'Key'
    if (-not $k) { continue }
    if ($curated.ContainsKey($k)) { $problems.Add("ledger-curated.csv has the key $k twice."); continue }
    $curated[$k] = $r
    if ((Get-Field $r 'Kind') -eq 'hand') { [void]$curatedHand.Add($r) }
}

$evidence = @{}
foreach ($r in Read-CsvFile (Join-Path $PSScriptRoot 'ledger-evidence.csv')) {
    $k = Get-Field $r 'Key'
    if (-not $k) { continue }
    $status = Get-Field $r 'Evidence'
    if ($evidenceStates -notcontains $status) { $problems.Add("ledger-evidence.csv: $k has the unknown status '$status'.") }
    $evidence[$k] = $r
}
$evidenceUsed = @{}

# ---------------------------------------------------------------------------------------------
# Rows
# ---------------------------------------------------------------------------------------------

$rows = New-Object System.Collections.Generic.List[object]
$keyCount = @{}
$reswClaimed = @{}

function New-UniqueKey([string] $Base) {
    if (-not $keyCount.ContainsKey($Base)) { $keyCount[$Base] = 1; return $Base }
    $keyCount[$Base]++
    return "$Base#$($keyCount[$Base])"
}

function ConvertTo-LowerCamel([string] $Text) {
    if (-not $Text) { return '' }
    return $Text.Substring(0, 1).ToLowerInvariant() + $Text.Substring(1)
}

function Get-HandlerVerb([string] $Name) {
    $v = $Name -creplace '^On', '' -creplace '^Menu', ''
    $v = $v -creplace '(SelectionChanged|ValueChanged|Toggled|Changed|Click|Opening|Checked|Unchecked|LostFocus|GotFocus|KeyDown|Loaded|SizeChanged|PointerPressed|PointerMoved|PointerReleased|PointerCaptureLost|DragOver|Drop|Tapped)$', ''
    if (-not $v) { $v = $Name }
    return ConvertTo-LowerCamel $v
}

function Resolve-Placement([string] $PrimaryFile, [string] $NameText, [string] $FamilyHint) {
    $entry = if ($PrimaryFile) { Get-FileEntry $PrimaryFile } else { $null }
    $family = $FamilyHint
    if (-not $family) {
        foreach ($r in $map.StrongRules) { if ($NameText -cmatch $r.Match) { $family = $r.Family; break } }
    }
    if (-not $family -and $null -ne $entry -and $entry['Names']) {
        foreach ($r in $map.NameRules) { if ($NameText -cmatch $r.Match) { $family = $r.Family; break } }
    }
    if (-not $family -and $null -ne $entry) { $family = $entry.Family }
    if (-not $family) { $family = 'UNMAPPED' }
    return [pscustomobject]@{
        Family = $family
        Owner  = if ($null -ne $entry) { $entry.Owner } else { 'UNMAPPED' }
        Pane   = if ($null -ne $entry) { $entry.Pane } else { '' }
    }
}

function Add-Row {
    param(
        [string] $Key,
        [string] $Kind,
        [string] $Entry,
        [string[]] $SourceFiles,
        [string] $PrimaryFile,
        [string] $ModelOp = '',
        [string] $NameText = '',
        [string] $FamilyHint = '',
        [string] $OwnerHint = '',
        [string] $PaneHint = '',
        [string] $Verb = '',
        [string] $CommandId = '',
        [string] $Persistence = '',
        [string] $Notes = ''
    )

    $place = Resolve-Placement $PrimaryFile $NameText $FamilyHint
    $family = $place.Family
    $domain = if ($map.Families.ContainsKey($family)) { $map.Families[$family].Domain } else { 'app' }
    $row = [ordered]@{
        Key             = $Key
        Family          = $family
        Kind            = $Kind
        OldEntryPoint   = $Entry
        Source          = ($SourceFiles | Where-Object { $_ } | Select-Object -Unique) -join '; '
        ModelOperation  = $ModelOp
        CommandId       = if ($CommandId) { $CommandId } elseif ($Verb) { "$domain.$Verb" } else { '' }
        CommandIdSource = 'auto'
        PaneMenu        = if ($PaneHint) { $PaneHint } else { $place.Pane }
        PersistenceUndo = if ($Persistence) { $Persistence } elseif ($map.Families.ContainsKey($family)) { $map.Families[$family].Persistence } else { '' }
        Owner           = if ($OwnerHint) { $OwnerHint } else { $place.Owner }
        Evidence        = $evidenceDefault
        EvidenceRef     = ''
        Notes           = $Notes
    }

    if ($curated.ContainsKey($Key) -and (Get-Field $curated[$Key] 'Kind') -ne 'hand') {
        $c = $curated[$Key]
        $curatedUsed[$Key] = $true
        foreach ($pair in @(@('Family', 'Family'), @('OldEntryPoint', 'OldEntryPoint'), @('Source', 'Source'), @('ModelOperation', 'ModelOperation'), @('CommandId', 'CommandId'), @('PaneMenu', 'PaneMenu'), @('PersistenceUndo', 'PersistenceUndo'), @('Owner', 'Owner'), @('Notes', 'Notes'))) {
            $v = Get-Field $c $pair[1]
            if ($v) {
                $row[$pair[0]] = $v
                if ($pair[0] -eq 'CommandId') { $row['CommandIdSource'] = 'curated' }
            }
        }
        if ($row['Family'] -ne $family -and $map.Families.ContainsKey($row['Family']) -and -not (Get-Field $c 'PersistenceUndo')) {
            $row['PersistenceUndo'] = $map.Families[$row['Family']].Persistence
        }
    }

    if ($evidence.ContainsKey($Key)) {
        $evidenceUsed[$Key] = $true
        $e = $evidence[$Key]
        $row['Evidence'] = Get-Field $e 'Evidence'
        $row['EvidenceRef'] = Get-Field $e 'EvidenceRef'
    }

    [void]$rows.Add($row)
    return $row
}

# ---- 1. XAML handlers and accelerators -------------------------------------------------------

$xamlName = 'MainWindow.xaml'
$xnameName = [System.Xml.Linq.XName]::Get('Name', 'http://schemas.microsoft.com/winfx/2006/xaml')
$xnameUid = [System.Xml.Linq.XName]::Get('Uid', 'http://schemas.microsoft.com/winfx/2006/xaml')
$handlerFile = @{}
foreach ($name in $cppNames) {
    foreach ($m in [regex]::Matches($text[$name], '\b(?:MainWindow|ClipEditorController)::(On[A-Z]\w+)\s*\(')) {
        if (-not $handlerFile.ContainsKey($m.Groups[1].Value)) { $handlerFile[$m.Groups[1].Value] = $name }
    }
}

function Get-ElementName($El) {
    $a = $El.Attribute($xnameName)
    if ($null -ne $a) { return $a.Value }
    $a = $El.Attribute('Name')
    if ($null -ne $a) { return $a.Value }
    return ''
}

function Get-ElementUid($El) {
    $a = $El.Attribute($xnameUid)
    if ($null -ne $a) { return $a.Value }
    return ''
}

$xamlDoc = [System.Xml.Linq.XDocument]::Parse($text[$xamlName])
$handlerOfElement = @{}

foreach ($el in $xamlDoc.Descendants()) {
    $tag = $el.Name.LocalName
    if ($tag.Contains('.')) { continue }
    foreach ($attr in $el.Attributes()) {
        if ($attr.IsNamespaceDeclaration) { continue }
        if ($attr.Value -cnotmatch '^On[A-Z]\w+$') { continue }
        $event = $attr.Name.LocalName
        $handler = $attr.Value
        $ident = Get-ElementName $el
        $uid = Get-ElementUid $el
        if (-not $ident) { $ident = $uid }
        if (-not $ident) {
            $parent = $el.Parent
            $parentIdent = ''
            while ($null -ne $parent -and -not $parentIdent) {
                $parentIdent = Get-ElementName $parent
                if (-not $parentIdent) { $parentIdent = Get-ElementUid $parent }
                $parent = $parent.Parent
            }
            $ident = "$tag-in-$parentIdent"
        }

        $label = if ($uid) { Get-Label $uid } else { '' }
        $labelUids = @($uid)
        if (-not $label) {
            foreach ($child in $el.Descendants()) {
                $cu = Get-ElementUid $child
                if ($cu) { $label = Get-Label $cu; if ($label) { $labelUids += $cu; break } }
            }
        }

        $pane = ''
        foreach ($anc in $el.Ancestors()) {
            $an = Get-ElementName $anc
            if (-not $an) { continue }
            foreach ($pr in $map.XamlPanes) { if ($an -match $pr.Match) { $pane = $pr.Pane; break } }
            if ($pane) { break }
        }

        $impl = if ($handlerFile.ContainsKey($handler)) { $handlerFile[$handler] } else { '' }
        $body = if ($impl) { Get-FunctionBody $impl $handler } else { $null }
        if (-not $impl) { $problems.Add("The handler $handler (on $ident) is in MainWindow.xaml but no window or inherited editor source defines it.") }
        $calls = if ($null -ne $body) { Get-Calls $body 3 } else { '' }

        $entry = "$tag $ident $event -> $handler"
        if ($label) { $entry += " [$(($label -replace '\s+', ' ').Trim())]" }
        $key = New-UniqueKey "xaml:$ident.$event"
        $row = Add-Row -Key $key -Kind 'xaml-handler' -Entry $entry -SourceFiles @($xamlName, $impl) -PrimaryFile $impl `
            -ModelOp $calls -NameText "$handler $ident" -PaneHint $pane -Verb (Get-HandlerVerb $handler)
        $handlerOfElement[$el] = $key
        foreach ($lu in $labelUids) {
            foreach ($rk in $resw.Keys) { if ($rk.StartsWith("$lu.")) { $reswClaimed[$rk] = $key } }
        }
    }
}

foreach ($el in $xamlDoc.Descendants()) {
    if ($el.Name.LocalName -ne 'KeyboardAccelerator') { continue }
    $key = $el.Attribute('Key')
    if ($null -eq $key) { continue }
    $mods = $el.Attribute('Modifiers')
    $combo = (@(if ($null -ne $mods) { ($mods.Value -replace 'Control', 'Ctrl' -replace ',\s*', '+') }) + $key.Value | Where-Object { $_ }) -join '+'
    $owner = $el.Parent
    while ($null -ne $owner -and $owner.Name.LocalName.Contains('.')) { $owner = $owner.Parent }
    $ownerIdent = if ($null -ne $owner) { Get-ElementName $owner } else { '' }
    $clickAttr = if ($null -ne $owner) { $owner.Attribute('Click') } else { $null }
    $handler = if ($null -ne $clickAttr) { $clickAttr.Value } else { '' }
    $impl = if ($handler -and $handlerFile.ContainsKey($handler)) { $handlerFile[$handler] } else { '' }
    $body = if ($impl) { Get-FunctionBody $impl $handler } else { $null }
    $calls = if ($null -ne $body) { Get-Calls $body 3 } else { '' }
    [void](Add-Row -Key (New-UniqueKey "accel:$combo") -Kind 'xaml-accelerator' -Entry "Menu accelerator $combo on $ownerIdent -> $handler" `
        -SourceFiles @($xamlName, $impl) -PrimaryFile $impl -ModelOp $calls -NameText "$handler $ownerIdent" -PaneHint 'Main menu: File' -Verb (Get-HandlerVerb $handler))
}

# ---- 2. The window key table ----------------------------------------------------------------

$windowCpp = 'MainWindow.xaml.cpp'
$dispatchCpp = 'MainWindowShellKeys.cpp'
$keyInit = Get-FunctionBody $windowCpp 'InitializeKeyboard'
$keyRoute = Get-FunctionBody $windowCpp 'OnKeyboardAccelerator'
$keyDispatch = Get-FunctionBody $dispatchCpp 'RunWindowShortcut'
if ($null -eq $keyInit -or $null -eq $keyRoute -or $null -eq $keyDispatch -or $keyRoute -notmatch '\bRunWindowShortcut\s*\(') {
    $problems.Add('The window key table, focus handler or RunWindowShortcut connection was not found; the key rows could not be built.')
}
else {
    # Each run of case labels shares one body.
    $caseBody = @{}
    $labelMatches = [regex]::Matches($keyDispatch, 'case\s+VirtualKey::(\w+)\s*:')
    for ($i = 0; $i -lt $labelMatches.Count; $i++) {
        $start = $labelMatches[$i].Index + $labelMatches[$i].Length
        $end = if ($i + 1 -lt $labelMatches.Count) { $labelMatches[$i + 1].Index } else { $keyDispatch.Length }
        $caseBody[$labelMatches[$i].Groups[1].Value] = $keyDispatch.Substring($start, $end - $start)
    }
    for ($i = $labelMatches.Count - 2; $i -ge 0; $i--) {
        $k = $labelMatches[$i].Groups[1].Value
        if (-not $caseBody[$k].Trim()) { $caseBody[$k] = $caseBody[$labelMatches[$i + 1].Groups[1].Value] }
    }

    foreach ($m in [regex]::Matches($keyInit, 'add\(\s*VirtualKey::(\w+)\s*,\s*VirtualKeyModifiers::(\w+)\s*\)')) {
        $k = $m.Groups[1].Value
        $mod = $m.Groups[2].Value -replace 'Control', 'Ctrl' -replace '^None$', ''
        $combo = if ($mod) { "$mod+$k" } else { $k }
        $body = if ($caseBody.ContainsKey($k)) { $caseBody[$k] } else { '' }
        if (-not $body) { $problems.Add("The key $combo is registered but RunWindowShortcut has no case for it.") }
        $calls = Get-Calls $body 4
        [void](Add-Row -Key (New-UniqueKey "key:$combo") -Kind 'key' -Entry "Window shortcut $combo (root keyboard accelerator)" `
            -SourceFiles @($windowCpp, $dispatchCpp) -PrimaryFile $windowCpp -ModelOp $calls -NameText $calls -PaneHint 'Shell: window' -Verb (ConvertTo-LowerCamel (($calls -split '[();\s]+' | Where-Object { $_ } | Select-Object -First 1))))
    }
}

# ---- 2b. Key tables of the panes (a switch on the key inside a handler) ----------------------

function Get-CaseBodies([string] $Code) {
    $bodies = [ordered]@{}
    $labels = [regex]::Matches($Code, 'case\s+VirtualKey::(\w+)\s*:')
    for ($i = 0; $i -lt $labels.Count; $i++) {
        $start = $labels[$i].Index + $labels[$i].Length
        $end = if ($i + 1 -lt $labels.Count) { $labels[$i + 1].Index } else { $Code.Length }
        $bodies[$labels[$i].Groups[1].Value] = $Code.Substring($start, $end - $start)
    }
    $names = @($bodies.Keys)
    for ($i = $names.Count - 2; $i -ge 0; $i--) {
        if (-not $bodies[$names[$i]].Trim()) { $bodies[$names[$i]] = $bodies[$names[$i + 1]] }
    }
    return $bodies
}

foreach ($table in $map.KeyTables) {
    $body = Get-FunctionBody $table.File $table.Function
    if ($null -eq $body) { $problems.Add("The key table function $($table.Function) was not found in $($table.File)."); continue }
    $cases = Get-CaseBodies $body
    if ($cases.Count -eq 0) { $problems.Add("The key table function $($table.Function) has no case labels; update KeyTables in ledger-map.psd1."); continue }
    foreach ($k in $cases.Keys) {
        $calls = Get-Calls $cases[$k] 4
        $verb = ConvertTo-LowerCamel (($calls -split '[();\s]+' | Where-Object { $_ } | Select-Object -First 1))
        [void](Add-Row -Key (New-UniqueKey "key:$($table.Prefix):$k") -Kind 'key' -Entry "Key $k when $($table.Scope) ($($table.Function))" `
            -SourceFiles @($table.File) -PrimaryFile $table.File -ModelOp $calls -FamilyHint $table.Family -PaneHint $table.Pane -Verb $verb)
    }
}

# ---- 3. Key routing rules (the rows themselves are written by hand) -------------------------

$requiredKeys = New-Object System.Collections.Generic.List[string]
foreach ($enumName in 'FocusedPart', 'WindowKey') {
    foreach ($member in Get-EnumMembers 'KeyRouting.h' $enumName) {
        [void]$requiredKeys.Add("route:$enumName.$member")
    }
}

# ---- 4. Menu items built in code ------------------------------------------------------------

$menuHelpers = '(?m)^[ \t]*(?:\w+\.)?(?:add|addKind|addItem|AddItem|item|addRow|command)\s*\('
foreach ($name in $cppNames) {
    $t = $text[$name]
    if ($t -notmatch 'MenuFlyout') { continue }
    $stem = Get-Stem $name

    foreach ($m in [regex]::Matches($t, $menuHelpers)) {
        $open = $m.Index + $m.Length - 1
        $args = Get-Balanced $t $open '(' ')'
        if ($null -eq $args) { continue }
        $lambda = $args.IndexOf('[')
        $head = if ($lambda -ge 0) { $args.Substring(0, $lambda) } else { $args }
        $keys = @([regex]::Matches($head, 'L"([A-Z]\w+)"') | ForEach-Object { $_.Groups[1].Value } | Where-Object { $resw.ContainsKey($_) } | Select-Object -Unique)
        if ($keys.Count -eq 0) { continue }
        $tail = if ($lambda -ge 0) { $args.Substring($lambda) } else { '' }
        $label = ($keys | ForEach-Object { Get-ReswValue $_ }) -join ' / '
        $function = Get-FunctionAt $name $m.Index
        $calls = Get-Calls $tail 3
        $rowKey = New-UniqueKey "menu:$stem`:$($keys[0])"
        [void](Add-Row -Key $rowKey -Kind 'code-menu' -Entry "Menu item built in code [$label] in $function" -SourceFiles @($name) -PrimaryFile $name `
            -ModelOp $calls -NameText ($keys -join ' ') -Verb (ConvertTo-LowerCamel ($keys[0] -replace '^Menu', '')))
        foreach ($k in $keys) { if (-not $reswClaimed.ContainsKey($k)) { $reswClaimed[$k] = $rowKey } }
    }

    foreach ($m in [regex]::Matches($t, 'controls::(?:Toggle)?MenuFlyout(?:Sub)?Item\s+(\w+)\s*\{\s*\}')) {
        $var = $m.Groups[1].Value
        $window = $t.Substring($m.Index, [Math]::Min(3500, $t.Length - $m.Index))
        $tm = [regex]::Match($window, '\b' + [regex]::Escape($var) + '\.Text\(([^;]*)\);')
        if (-not $tm.Success) { continue }
        $keys = @([regex]::Matches($tm.Groups[1].Value, 'L"([A-Z]\w+)"') | ForEach-Object { $_.Groups[1].Value } | Where-Object { $resw.ContainsKey($_) } | Select-Object -Unique)
        if ($keys.Count -eq 0) { continue }
        $cm = [regex]::Match($window, '\b' + [regex]::Escape($var) + '\.Click\(')
        $calls = ''
        if ($cm.Success) {
            $body = Get-Balanced $window ($cm.Index + $cm.Length - 1) '(' ')'
            if ($null -ne $body) { $calls = Get-Calls $body 3 }
        }
        $label = ($keys | ForEach-Object { Get-ReswValue $_ }) -join ' / '
        $function = Get-FunctionAt $name $m.Index
        $rowKey = New-UniqueKey "menu:$stem`:$($keys[0])"
        [void](Add-Row -Key $rowKey -Kind 'code-menu' -Entry "Menu item built in code [$label] in $function" -SourceFiles @($name) -PrimaryFile $name `
            -ModelOp $calls -NameText ($keys -join ' ') -Verb (ConvertTo-LowerCamel ($keys[0] -replace '^Menu', '')))
        foreach ($k in $keys) { if (-not $reswClaimed.ContainsKey($k)) { $reswClaimed[$k] = $rowKey } }
    }
}

# ---- 5. Resource keys for menus and undo labels that no row above has claimed ---------------

function Get-PrimaryUse([string] $ResKey) {
    if (-not $reswUse.ContainsKey($ResKey)) { return '' }
    $uses = @($reswUse[$ResKey])
    foreach ($u in $uses) { if ($u -like 'MainWindow*.cpp') { return $u } }
    foreach ($u in $uses) { if ($u -like '*.cpp') { return $u } }
    return $uses[0]
}

foreach ($rk in Sort-Ordinal @($resw.Keys)) {
    if ($rk.Contains('.')) { continue }
    $kind = ''
    if ($rk -cmatch '^Undo[A-Z]') { $kind = 'resw-undo' }
    elseif ($rk -cmatch '^Menu[A-Z]' -and -not $reswClaimed.ContainsKey($rk)) { $kind = 'resw-menu' }
    if (-not $kind) { continue }
    $use = Get-PrimaryUse $rk
    $uses = if ($reswUse.ContainsKey($rk)) { @($reswUse[$rk]) } else { @() }
    $value = Get-ReswValue $rk
    $verb = ConvertTo-LowerCamel ($rk -replace '^(Undo|Menu)', '')
    if ($kind -eq 'resw-undo') {
        [void](Add-Row -Key "resw:$rk" -Kind $kind -Entry "Undo step [$value]" -SourceFiles $uses -PrimaryFile $use `
            -ModelOp '' -NameText $rk -Verb $verb -Persistence 'Undoable; keeps this undo label' -Notes $(if (-not $use) { 'Not used in any source file.' } else { '' }))
    }
    else {
        [void](Add-Row -Key "resw:$rk" -Kind $kind -Entry "Menu text [$value]" -SourceFiles $uses -PrimaryFile $use `
            -ModelOp '' -NameText $rk -Verb $verb -Notes 'The menu item is not built by a pattern the script knows; check how it is shown.')
    }
}

# ---- 6. Settings ----------------------------------------------------------------------------

$settingsSources = @(
    @{ File = 'AppSettings.cpp'; Header = 'AppSettings.h'; Pattern = 'constexpr\s+wchar_t\s+Value(\w+)\[\]\s*=\s*L"(\w+)"' }
)
$sharedSettings = Join-Path (Split-Path $SourceRoot -Parent) 'app-components\midi-app-shared\MidiAppSettings.cpp'
$sharedHeader = Join-Path (Split-Path $SourceRoot -Parent) 'app-components\midi-app-shared\MidiAppSettings.h'
$settingValues = New-Object System.Collections.Generic.List[object]
foreach ($s in $settingsSources) {
    foreach ($m in [regex]::Matches($text[$s.File], $s.Pattern)) {
        [void]$settingValues.Add([pscustomobject]@{ Stored = $m.Groups[2].Value; File = $s.File; HeaderText = $text[$s.Header]; Shared = $false })
    }
}
if ((Test-Path -LiteralPath $sharedSettings) -and (Test-Path -LiteralPath $sharedHeader)) {
    $sharedHeaderText = Read-Text $sharedHeader
    foreach ($m in [regex]::Matches((Read-Text $sharedSettings), 'wchar_t\s+Value(\w+)\[\]\s*=\s*L"(\w+)"')) {
        [void]$settingValues.Add([pscustomobject]@{ Stored = $m.Groups[2].Value; File = '(shared) MidiAppSettings.cpp'; HeaderText = $sharedHeaderText; Shared = $true })
    }
}
else {
    $problems.Add('The shared settings (midi-app-shared\MidiAppSettings.cpp) were not found; the window and theme settings rows are missing.')
}

foreach ($sv in $settingValues) {
    $stored = $sv.Stored
    $getter = if ($map.Getters.ContainsKey($stored)) { $map.Getters[$stored] } else { $stored }
    $rule = $map.SettingRules | Where-Object { $stored -match $_.Match } | Select-Object -First 1
    $page = if ($null -ne $rule) { $rule.Page } else { 'UNMAPPED' }
    $family = if ($null -ne $rule) { $rule.Family } else { 'UNMAPPED' }
    $hasGetter = [regex]::IsMatch($sv.HeaderText, '\b' + [regex]::Escape($getter) + '\s*\(')
    $users = New-Object System.Collections.Generic.List[string]
    foreach ($name in $fileNames) {
        if ($name -like 'AppSettings.*') { continue }
        if ($text[$name] -match ('[.>]' + [regex]::Escape($getter) + '\s*\(')) { [void]$users.Add($name) }
    }
    $sourceList = @($sv.File) + @($users | Select-Object -First 6)
    $extra = if ($users.Count -gt 6) { "Also used in $($users.Count - 6) more files." } else { '' }
    $noteText = (@($extra, $(if (-not $hasGetter) { "No function named $getter was found; check the mapping in ledger-map.psd1." } else { '' })) | Where-Object { $_ }) -join ' '
    $primary = if ($users.Count -gt 0) { @($users | Where-Object { $_ -like 'MainWindow*' } | Select-Object -First 1) } else { @() }
    [void](Add-Row -Key "setting:$stored" -Kind 'setting' -Entry "Remembered value $stored (read as $getter)" -SourceFiles $sourceList -PrimaryFile 'AppSettings.cpp' `
        -FamilyHint $family -OwnerHint 'D' -PaneHint "Settings: $page" -CommandId "settings.$(ConvertTo-LowerCamel $stored)" `
        -Persistence 'Stored in app settings, not in the song; not undoable' -Notes $noteText)
}

# ---- 7. Remote control actions --------------------------------------------------------------

$remoteBody = $text['MainWindowRemote.cpp']
foreach ($member in Get-EnumMembers 'RemoteControl.h' 'RemoteAction') {
    $m = [regex]::Match($remoteBody, 'case\s+(?:seq::)?RemoteAction::' + $member + '\s*:')
    $calls = ''
    if ($m.Success) {
        $after = $remoteBody.Substring($m.Index + $m.Length)
        $next = [regex]::Match($after, 'case\s+(?:seq::)?RemoteAction::\w+\s*:|default\s*:')
        $chunk = if ($next.Success) { $after.Substring(0, $next.Index) } else { $after.Substring(0, [Math]::Min(1500, $after.Length)) }
        if (-not $chunk.Trim()) { $calls = '(shares the next case)' } else { $calls = Get-Calls $chunk 3 }
    }
    else {
        $problems.Add("Remote action $member has no case in MainWindowRemote.cpp.")
    }
    [void](Add-Row -Key "remote:$member" -Kind 'remote' -Entry "Remote control action $member (wire map in RemoteControl.h)" -SourceFiles @('RemoteControl.h', 'MainWindowRemote.cpp') `
        -PrimaryFile 'MainWindowRemote.cpp' -ModelOp $calls -FamilyHint 'F19' -Verb (ConvertTo-LowerCamel $member) `
        -Persistence 'Same result as the matching on-screen command; the wire map does not change')
}

# ---- 8. Generators --------------------------------------------------------------------------

$generatorMembers = @(Get-EnumMembers 'SequenceModel.h' 'GeneratorType')
foreach ($member in $generatorMembers) {
    if (-not $map.Generators.ContainsKey($member)) {
        $problems.Add("Generator kind $member is in SequenceModel.h but not in ledger-map.psd1.")
        $title = $member
    }
    else { $title = $map.Generators[$member] }
    $users = @($fileNames | Where-Object { $text[$_] -match ('GeneratorType::' + $member + '\b') })
    $primary = @($users | Where-Object { (Get-FileEntry $_) -and (Get-FileEntry $_).Owner -eq 'E' } | Select-Object -First 1)
    $primaryFile = if ($primary.Count -gt 0) { $primary[0] } else { if ($users.Count -gt 0) { $users[0] } else { 'SequenceModel.h' } }
    [void](Add-Row -Key "generator:$member" -Kind 'generator' -Entry "Generator kind $title" -SourceFiles (@('SequenceModel.h') + $users) -PrimaryFile $primaryFile `
        -ModelOp 'SequenceGenerator render and the kind editor' -FamilyHint 'F10' -OwnerHint 'E' -PaneHint 'Clip editor tab: generator' -Verb "create$member")
}
foreach ($k in $map.Generators.Keys) {
    if ($generatorMembers -notcontains $k) { $problems.Add("ledger-map.psd1 lists the generator $k, but SequenceModel.h has no such kind.") }
}
if ($generatorMembers.Count -ne 13) { $problems.Add("Expected 13 generator kinds but found $($generatorMembers.Count).") }

# ---- 9. Rows written by hand ----------------------------------------------------------------

foreach ($h in $curatedHand) {
    $k = Get-Field $h 'Key'
    $family = Get-Field $h 'Family'
    $entry = Get-Field $h 'OldEntryPoint'
    $sourceText = Get-Field $h 'Source'
    if (-not $family -or -not $entry -or -not $sourceText) { $problems.Add("The hand-written row $k needs Family, OldEntryPoint and Source."); continue }
    if ($keyCount.ContainsKey($k)) { $problems.Add("The hand-written row $k has the same key as a generated row."); continue }
    $keyCount[$k] = 1
    $files = @($sourceText -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    foreach ($f in $files) {
        if (-not $text.ContainsKey($f) -and $f -notmatch '[ (]|^\(') { $problems.Add("The hand-written row $k names the source file $f, which does not exist.") }
    }
    $primaryFile = ''
    foreach ($f in $files) { if ($text.ContainsKey($f) -and (Get-FileEntry $f)) { $primaryFile = $f; break } }
    $row = Add-Row -Key $k -Kind 'hand' -Entry $entry -SourceFiles $files -PrimaryFile $primaryFile -FamilyHint $family -NameText ''
    $curatedUsed[$k] = $true
    # The curated values were applied by Add-Row only for non-hand rows, so apply them here.
    foreach ($pair in @(@('ModelOperation', 'ModelOperation'), @('CommandId', 'CommandId'), @('PaneMenu', 'PaneMenu'), @('PersistenceUndo', 'PersistenceUndo'), @('Owner', 'Owner'), @('Notes', 'Notes'))) {
        $v = Get-Field $h $pair[1]
        if ($v) {
            $row[$pair[0]] = $v
            if ($pair[0] -eq 'CommandId') { $row['CommandIdSource'] = 'curated' }
        }
    }
    if (-not (Get-Field $h 'PersistenceUndo') -and $map.Families.ContainsKey($family)) { $row['PersistenceUndo'] = $map.Families[$family].Persistence }
    $row['Source'] = $files -join '; '
}

# ---- 10. Command IDs mapped to one operation (contracts.md section 3.1) ----------------------
# The source is the list of record: MappedCommandList in AppCommand.cpp. ledger-map.psd1 names the
# operation each one calls. A row whose command ID is mapped says so in CommandIdSource. This is a
# source check only, so it leaves Evidence alone.

$mappedIds = New-Object System.Collections.Generic.List[string]
$mappedOperations = if ($map.ContainsKey('MappedOperations')) { $map.MappedOperations } else { @{} }
$commandFile = 'AppCommand.cpp'
if ($text.ContainsKey($commandFile)) {
    $listMatch = [regex]::Match($text[$commandFile], '\bMappedCommandList\b[^{]*\{')
    $listBody = if ($listMatch.Success) { Get-Balanced $text[$commandFile] ($listMatch.Index + $listMatch.Length - 1) '{' '}' } else { $null }
    if ($null -eq $listBody) { $problems.Add("$commandFile has no MappedCommandList the script can read.") }
    else {
        foreach ($m in [regex]::Matches((Remove-NoiseFromCode ($listBody -replace '\.Id\s*=\s*L"([^"]+)"', '.Id = ID<$1>')), 'ID<([^>]+)>')) {
            [void]$mappedIds.Add($m.Groups[1].Value)
        }
    }
    foreach ($id in $mappedIds) {
        if (-not $mappedOperations.ContainsKey($id)) { $problems.Add("The command ID $id is mapped in $commandFile, but ledger-map.psd1 doesn't name its operation in MappedOperations.") }
        if (@($rows | Where-Object { $_['CommandId'] -ceq $id }).Count -eq 0) { $problems.Add("The command ID $id is mapped in $commandFile, but no ledger row has it.") }
    }
    foreach ($id in Sort-Ordinal @($mappedOperations.Keys)) {
        if (-not $mappedIds.Contains($id)) { $problems.Add("ledger-map.psd1 names an operation for $id, but MappedCommandList in $commandFile doesn't have it.") }
    }
    foreach ($r in $rows) {
        if ($mappedIds.Contains($r['CommandId'])) { $r['CommandIdSource'] = 'mapped' }
    }
}
else {
    $notes.Add("$commandFile wasn't found, so no command ID is mapped.")
}

# ---------------------------------------------------------------------------------------------
# Checks
# ---------------------------------------------------------------------------------------------

$rowKeys = @{}
foreach ($r in $rows) { $rowKeys[$r['Key']] = $true }

foreach ($k in $requiredKeys) {
    if (-not $rowKeys.ContainsKey($k)) { $problems.Add("Missing hand-written row $k (every member of the key routing tables needs one).") }
}
foreach ($k in Sort-Ordinal @($curated.Keys)) {
    if (-not $curatedUsed.ContainsKey($k)) { $problems.Add("ledger-curated.csv has a row or fix for $k, but no such row exists now.") }
}
foreach ($k in Sort-Ordinal @($evidence.Keys)) {
    if (-not $evidenceUsed.ContainsKey($k)) { $problems.Add("ledger-evidence.csv has the key $k, but no such row exists now.") }
}

$unmapped = @($rows | Where-Object { $_['Family'] -eq 'UNMAPPED' -or $_['Owner'] -eq 'UNMAPPED' })
foreach ($r in $unmapped) { $problems.Add("Row $($r['Key']) has no family or owner (family $($r['Family']), owner $($r['Owner'])); fix ledger-map.psd1 or add a fix to ledger-curated.csv.") }

$partialFiles = @($cppNames | Where-Object { $_ -like 'MainWindow*.cpp' })
foreach ($f in $partialFiles) {
    if ($null -eq (Get-FileEntry $f)) { $problems.Add("The file $f has no owner in ledger-map.psd1.") }
}
$unownedFiles = @($fileNames | Where-Object { $null -eq (Get-FileEntry $_) -and $_ -notlike 'MainWindow*.cpp' })
foreach ($f in $unownedFiles) { $notes.Add("No family or owner for the file $f.") }

# Gesture sources: every file with a gesture handler must be named by a hand-written row.
$gesturePatterns = [ordered]@{
    Click           = '\.Click\('
    RightTapped     = '\bRightTapped\b'
    ContextRequested = '\bContextRequested\b'
    PointerPressed  = '\bPointerPressed\b'
    PointerMoved    = '\bPointerMoved\b'
    PointerReleased = '\bPointerReleased\b'
    DoubleTapped    = '\bDoubleTapped\b'
    Tapped          = '(?<!Double|Right)\bTapped\b'
    WheelChanged    = '\bPointerWheelChanged\b'
    KeyDown         = '\b(?:Preview)?KeyDown\s*\('
    KeyUp           = '\b(?:Preview)?KeyUp\s*\('
    ShowAt          = '\bShowAt\s*\('
    DragDrop        = '\b(?:DragStarting|DragOver|DragEnter|Drop|DropCompleted)\s*\('
    Focus           = '\b(?:GotFocus|LostFocus|GettingFocus|LosingFocus)\s*\('
    Manipulation    = '\bManipulation(?:Delta|Started|Completed)\b'
}
$gestureKinds = @('RightTapped', 'ContextRequested', 'PointerPressed', 'DoubleTapped', 'WheelChanged', 'KeyDown', 'KeyUp', 'DragDrop', 'Manipulation')
$handSources = @{}
foreach ($r in $rows) {
    if ($r['Kind'] -ne 'hand') { continue }
    foreach ($s in ($r['Source'] -split ';')) { $handSources[$s.Trim()] = $true }
}

$inventory = New-Object System.Collections.Generic.List[object]
foreach ($name in @($fileNames | Where-Object { $_ -like '*.cpp' -or $_ -like '*.xaml' -or $_ -like '*.h' })) {
    $t = $text[$name]
    $counts = [ordered]@{}
    $total = 0
    foreach ($g in $gesturePatterns.Keys) {
        $c = [regex]::Matches($t, $gesturePatterns[$g]).Count
        $counts[$g] = $c
        if ($gestureKinds -contains $g) { $total += $c }
    }
    if ($t -notmatch '\.Click\(|Click=|RightTapped|PointerPressed|KeyDown|ShowAt' -and $total -eq 0) { continue }
    $entry = Get-FileEntry $name
    $covered = $handSources.ContainsKey($name)
    $o = [ordered]@{
        File   = $name
        Owner  = if ($null -ne $entry) { $entry.Owner } else { '' }
        Family = if ($null -ne $entry) { $entry.Family } else { '' }
    }
    foreach ($g in $gesturePatterns.Keys) { $o[$g] = $counts[$g] }
    $o['HandRow'] = if ($covered) { 'yes' } elseif ($total -gt 0) { 'MISSING' } else { 'not needed' }
    [void]$inventory.Add([pscustomobject]$o)
    if ($total -gt 0 -and -not $covered -and $name -notlike '*.xaml') {
        $problems.Add("The file $name handles gestures or keys in code but no hand-written row names it (see code-event-inventory.csv).")
    }
}

# Resource keys the scanner didn't find in any source file or x:Uid. Code can build a key name at
# run time, so this doesn't prove a key is unused.
$unreferenced = New-Object System.Collections.Generic.List[string]
foreach ($rk in Sort-Ordinal @($resw.Keys)) {
    $base = if ($rk.Contains('.')) { $rk.Substring(0, $rk.IndexOf('.')) } else { $rk }
    if ($reswUse.ContainsKey($rk) -or $uidUsed.ContainsKey($base) -or $reswUse.ContainsKey($base)) { continue }
    [void]$unreferenced.Add($rk)
}

# ---------------------------------------------------------------------------------------------
# Output
# ---------------------------------------------------------------------------------------------

function Get-RowSortKey($Row) {
    $f = $Row['Family']
    $k = [array]::IndexOf($kindOrder, $Row['Kind'])
    if ($k -lt 0) { $k = 99 }
    return ('{0}|{1:00}|{2}' -f $f, $k, $Row['Key'])
}

$sorted = @($rows | Sort-Object -Property @{ Expression = { Get-RowSortKey $_ } } -CaseSensitive)
$sortedKeys = @($sorted | ForEach-Object { Get-RowSortKey $_ })
$order = New-Object 'System.Collections.Generic.List[object]'
$pairs = New-Object 'System.Collections.Generic.List[object]'
for ($i = 0; $i -lt $rows.Count; $i++) { [void]$pairs.Add([pscustomobject]@{ Sort = (Get-RowSortKey $rows[$i]); Row = $rows[$i] }) }
$sortArray = @($pairs | ForEach-Object { $_.Sort })
$rowArray = @($pairs | ForEach-Object { $_.Row })
[Array]::Sort($sortArray, $rowArray, [StringComparer]::Ordinal)
$sorted = $rowArray

function ConvertTo-CsvText($Objects, [string[]] $Cols) {
    $lines = @($Objects | ForEach-Object {
        $o = [ordered]@{}
        foreach ($c in $Cols) { $o[$c] = if ($_ -is [System.Collections.IDictionary]) { $_[$c] } else { $_.$c } }
        [pscustomobject]$o
    } | ConvertTo-Csv -NoTypeInformation)
    if ($lines.Count -eq 0) { return ($Cols | ForEach-Object { '"' + $_ + '"' }) -join ',' }
    return ($lines -join "`n") + "`n"
}

$ledgerCsv = ConvertTo-CsvText $sorted $columns
$inventoryColumns = @('File', 'Owner', 'Family') + @($gesturePatterns.Keys) + @('HandRow')
$inventoryCsv = ConvertTo-CsvText $inventory $inventoryColumns

# Summary
$sb = New-Object System.Text.StringBuilder
function Add-Line([string] $Line = '') { [void]$sb.Append($Line).Append("`n") }

Add-Line '# Sequencer feature ledger: summary'
Add-Line
Add-Line 'This file is made by `New-FeatureLedger.ps1`. Do not edit it by hand.'
Add-Line
Add-Line '## Rows by family and kind'
Add-Line
$usedKinds = @($kindOrder | Where-Object { $k = $_; @($rows | Where-Object { $_['Kind'] -eq $k }).Count -gt 0 })
Add-Line ('| Family | Title | Total | ' + ($usedKinds -join ' | ') + ' |')
Add-Line ('| --- | --- | ---: | ' + (($usedKinds | ForEach-Object { '---:' }) -join ' | ') + ' |')
$familyIds = Sort-Ordinal @($map.Families.Keys)
foreach ($fid in $familyIds + @('UNMAPPED')) {
    $inFamily = @($rows | Where-Object { $_['Family'] -eq $fid })
    if ($fid -eq 'UNMAPPED' -and $inFamily.Count -eq 0) { continue }
    $title = if ($map.Families.ContainsKey($fid)) { $map.Families[$fid].Title } else { 'Not placed yet' }
    $cells = foreach ($k in $usedKinds) { @($inFamily | Where-Object { $_['Kind'] -eq $k }).Count }
    Add-Line ("| $fid | $title | $($inFamily.Count) | " + ($cells -join ' | ') + ' |')
}
Add-Line ("| Total | | $($rows.Count) | " + (($usedKinds | ForEach-Object { $k = $_; @($rows | Where-Object { $_['Kind'] -eq $k }).Count }) -join ' | ') + ' |')
Add-Line
Add-Line '## Rows by owner'
Add-Line
Add-Line '| Owner | Role | Rows |'
Add-Line '| --- | --- | ---: |'
foreach ($o in Sort-Ordinal @($map.Owners.Keys)) {
    Add-Line "| $o | $($map.Owners[$o]) | $(@($rows | Where-Object { $_['Owner'] -eq $o }).Count) |"
}
Add-Line
Add-Line '## Evidence status'
Add-Line
Add-Line '| Status | Rows |'
Add-Line '| --- | ---: |'
foreach ($s in $evidenceStates) { Add-Line "| $s | $(@($rows | Where-Object { $_['Evidence'] -eq $s }).Count) |" }
Add-Line
Add-Line '## Command IDs'
Add-Line
Add-Line 'Where each row''s command ID comes from. `auto` and `curated` IDs are candidates. A `mapped` ID is in `MappedCommandList` in `AppCommand.cpp`, and every way of starting it calls the one operation named below. That was checked against the source only. Whether the behavior still works is the evidence status above.'
Add-Line
Add-Line '| Source | Rows |'
Add-Line '| --- | ---: |'
foreach ($s in @('auto', 'curated', 'mapped')) { Add-Line "| $s | $(@($rows | Where-Object { $_['CommandIdSource'] -eq $s }).Count) |" }
Add-Line
if ($mappedIds.Count -gt 0) {
    Add-Line '| Mapped ID | Operation | Rows |'
    Add-Line '| --- | --- | ---: |'
    foreach ($id in $mappedIds) {
        $operation = if ($mappedOperations.ContainsKey($id)) { $mappedOperations[$id] } else { '' }
        Add-Line "| ``$id`` | $operation | $(@($rows | Where-Object { $_['CommandId'] -ceq $id }).Count) |"
    }
    Add-Line
}
Add-Line '## Generators'
Add-Line
Add-Line "$($generatorMembers.Count) kinds found in the source: $(($generatorMembers | ForEach-Object { if ($map.Generators.ContainsKey($_)) { $map.Generators[$_] } else { $_ } }) -join ', ')."
Add-Line
Add-Line '## Things the script could not place'
Add-Line
if ($problems.Count -eq 0) { Add-Line 'None.' }
else {
    foreach ($p in $problems | Select-Object -First 60) { Add-Line "- $p" }
    if ($problems.Count -gt 60) { Add-Line "- And $($problems.Count - 60) more." }
}
Add-Line
Add-Line '## Resource keys not found by the scanner'
Add-Line
Add-Line "The scanner didn't find $($unreferenced.Count) of $($resw.Count) keys in Resources.resw in any source file or x:Uid. That doesn't mean they're unused: code can build a key name at run time and look it up. Don't remove them because of this list. They're listed so they aren't lost, and they aren't part of the ledger."
Add-Line
if ($unreferenced.Count -gt 0) {
    Add-Line (($unreferenced | Select-Object -First 40 | ForEach-Object { "``$_``" }) -join ', ')
    if ($unreferenced.Count -gt 40) { Add-Line; Add-Line "And $($unreferenced.Count - 40) more." }
    Add-Line
}
if ($notes.Count -gt 0) {
    Add-Line '## Notes'
    Add-Line
    foreach ($n in $notes | Select-Object -First 40) { Add-Line "- $n" }
    Add-Line
}
$summaryText = $sb.ToString()

# Partial ownership
$sb = New-Object System.Text.StringBuilder
Add-Line '# MainWindow partial ownership'
Add-Line
Add-Line 'This file is made by `New-FeatureLedger.ps1` from `ledger-map.psd1`. Do not edit it by hand. To change an owner, change the map and run the script again.'
Add-Line
Add-Line 'The owner is the session that moves the behavior in that file to the new design. The pane is where the behavior shows up in the new layout.'
Add-Line
Add-Line '| Owner | Role | Files | Handler rows |'
Add-Line '| --- | --- | ---: | ---: |'
foreach ($o in Sort-Ordinal @($map.Owners.Keys)) {
    $ownedPartials = @($partialFiles | Where-Object { $e = Get-FileEntry $_; $null -ne $e -and $e.Owner -eq $o })
    Add-Line "| $o | $($map.Owners[$o]) | $($ownedPartials.Count) | $(@($rows | Where-Object { $_['Kind'] -eq 'xaml-handler' -and $_['Owner'] -eq $o }).Count) |"
}
Add-Line
foreach ($o in Sort-Ordinal @($map.Owners.Keys)) {
    Add-Line "## Owner ${o}: $($map.Owners[$o])"
    Add-Line
    Add-Line '| Partial | Family | Pane |'
    Add-Line '| --- | --- | --- |'
    foreach ($f in $partialFiles) {
        $e = Get-FileEntry $f
        if ($null -eq $e -or $e.Owner -ne $o) { continue }
        Add-Line "| $f | $($e.Family) $($map.Families[$e.Family].Title) | $($e.Pane) |"
    }
    Add-Line
}
$unownedPartials = @($partialFiles | Where-Object { $null -eq (Get-FileEntry $_) })
if ($unownedPartials.Count -gt 0) {
    Add-Line '## No owner yet'
    Add-Line
    foreach ($f in $unownedPartials) { Add-Line "- $f" }
    Add-Line
}
Add-Line '## Other source files'
Add-Line
Add-Line 'A model, engine or helper file belongs to the same owner as the feature it serves.'
Add-Line
foreach ($o in Sort-Ordinal @($map.Owners.Keys)) {
    $others = @($fileNames | Where-Object { $_ -notlike 'MainWindow*.cpp' -and $_ -like '*.cpp' -and ($e = Get-FileEntry $_) -and $e.Owner -eq $o })
    if ($others.Count -gt 0) { Add-Line "- **$o**: $($others -join ', ')" }
}
Add-Line
$ownershipText = $sb.ToString()

# Comparison with an earlier run
$changesText = ''
if ($CompareWith) {
    $oldCsvText = ''
    if (Test-Path -LiteralPath $CompareWith) { $oldCsvText = Read-Text $CompareWith }
    else {
        $repoRoot = (& git -C $PSScriptRoot rev-parse --show-toplevel).Trim()
        $relative = (Join-Path $PSScriptRoot 'feature-ledger.csv').Substring($repoRoot.Length).TrimStart('\', '/') -replace '\\', '/'
        $oldCsvText = (& git -C $repoRoot show "${CompareWith}:$relative") -join "`n"
        if ($LASTEXITCODE -ne 0) { throw "Could not read $relative at $CompareWith." }
    }
    $old = @{}
    foreach ($r in @(ConvertFrom-Csv -InputObject $oldCsvText)) { $old[$r.Key] = $r }
    $new = @{}
    foreach ($r in $rows) { $new[$r['Key']] = $r }
    $added = @(Sort-Ordinal @($new.Keys | Where-Object { -not $old.ContainsKey($_) }))
    $removed = @(Sort-Ordinal @($old.Keys | Where-Object { -not $new.ContainsKey($_) }))
    $changed = New-Object System.Collections.Generic.List[string]
    foreach ($k in Sort-Ordinal @($new.Keys | Where-Object { $old.ContainsKey($_) })) {
        foreach ($c in 'Family', 'OldEntryPoint', 'ModelOperation', 'CommandId', 'PaneMenu', 'Owner') {
            if ([string]$old[$k].$c -ne [string]$new[$k][$c]) { [void]$changed.Add("$k ($c)") ; break }
        }
    }
    $sb = New-Object System.Text.StringBuilder
    Add-Line '# Sequencer feature ledger: changes since the earlier run'
    Add-Line
    Add-Line "Added: $($added.Count). Removed: $($removed.Count). Changed: $($changed.Count)."
    Add-Line
    foreach ($section in @(@('Added', $added), @('Removed', $removed), @('Changed', @($changed)))) {
        Add-Line "## $($section[0])"
        Add-Line
        if (@($section[1]).Count -eq 0) { Add-Line 'None.' } else { foreach ($k in $section[1]) { Add-Line "- ``$k``" } }
        Add-Line
    }
    $changesText = $sb.ToString()
}

# Write, or check
$outputs = [ordered]@{
    'feature-ledger.csv'         = $ledgerCsv
    'feature-ledger-summary.md'  = $summaryText
    'partial-ownership.md'       = $ownershipText
    'code-event-inventory.csv'   = $inventoryCsv
}
if ($changesText) { $outputs['feature-ledger-changes.md'] = $changesText }

if ($Check) {
    foreach ($name in $outputs.Keys) {
        $path = Join-Path $OutputFolder $name
        $existing = if (Test-Path -LiteralPath $path) { (Read-Text $path) -replace "`r`n", "`n" } else { $null }
        if ($existing -ne $outputs[$name]) { $problems.Add("$name is out of date; run New-FeatureLedger.ps1 and commit the result.") }
    }
}
else {
    foreach ($name in $outputs.Keys) {
        [IO.File]::WriteAllText((Join-Path $OutputFolder $name), $outputs[$name], $utf8)
    }
}

Write-Host "Rows: $($rows.Count). Hand-written: $(@($rows | Where-Object { $_['Kind'] -eq 'hand' }).Count). Problems: $($problems.Count)."
foreach ($p in $problems | Select-Object -First 25) { Write-Host "  $p" }
if ($problems.Count -gt 25) { Write-Host "  ... and $($problems.Count - 25) more (see feature-ledger-summary.md)." }
if ($Check -and $problems.Count -gt 0) { exit 1 }
