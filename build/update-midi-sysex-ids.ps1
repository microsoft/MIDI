<#
.SYNOPSIS
Refreshes the list of manufacturer SysEx IDs that the Windows MIDI Services tools ship with.

.DESCRIPTION
Reads the MIDI Association's table of assigned SysEx ID numbers and writes it to
src\in-box\user-tools\app-components\midi-app-shared\MidiSysExIds.json, which MIDI Explorer builds in. New IDs
are assigned every week or so, so run this before each release and check the result in with it.

The app has its own "Refresh SysEx ID list" command for people who want newer names between
releases. Both read the same page and write the same file format, so keep them in step:
the app's reader is midiapp::ParseSysExIdTable in midi-app-shared\MidiSysExIdList.cpp.

.PARAMETER OutFile
Where to write the list. Defaults to the copy in midi-app-shared.

.PARAMETER Source
The page to read. Defaults to https://midi.org/sysexidtable

.EXAMPLE
pwsh -File build\update-midi-sysex-ids.ps1
#>
param(
    [string]$OutFile = (Join-Path $PSScriptRoot '..\src\in-box\user-tools\app-components\midi-app-shared\MidiSysExIds.json'),
    [string]$Source = 'https://midi.org/sysexidtable'
)

$ErrorActionPreference = 'Stop'

Write-Host "Reading $Source"
$html = (Invoke-WebRequest -Uri $Source -UseBasicParsing).Content

$rows = [regex]::Matches($html, '<tr[^>]*>\s*<td[^>]*>(?<id>.*?)</td>\s*<td[^>]*>(?<name>.*?)</td>\s*</tr>', 'Singleline')

$seen = @{}
$entries = [System.Collections.Generic.List[object]]::new()

foreach ($row in $rows) {
    $idText = ([regex]::Replace($row.Groups['id'].Value, '<[^>]+>', '')).Trim()
    $name = [System.Net.WebUtility]::HtmlDecode(([regex]::Replace($row.Groups['name'].Value, '<[^>]+>', ''))).Trim() -replace '\s+', ' '

    # "41H" or "00H 00H 41H"; anything else is a heading or a range
    if ($idText -notmatch '^([0-9A-Fa-f]{2})H(\s+([0-9A-Fa-f]{2})H\s+([0-9A-Fa-f]{2})H)?$') { continue }

    $id = if ($Matches[2]) { '{0} {1} {2}' -f $Matches[1], $Matches[3], $Matches[4] } else { $Matches[1] }
    $id = $id.ToUpperInvariant()

    # bracketed entries say what a range is for; "Reserved" isn't a name
    if ([string]::IsNullOrWhiteSpace($name) -or $name.StartsWith('[') -or $name -eq 'Reserved') { continue }

    # a 3 byte ID starts with 00; a 1 byte ID of 00 means "look at the next two"
    if ($id -eq '00') { continue }

    if ($seen.ContainsKey($id)) { continue }
    $seen[$id] = $true

    $entries.Add([ordered]@{ id = $id; name = $name })
}

if ($entries.Count -lt 100) {
    throw "Only $($entries.Count) IDs found. The page has probably changed shape; check $Source and this script's pattern."
}

$list = [ordered]@{
    '$comment'    = 'Manufacturer SysEx IDs assigned by the MIDI Association and AMEI, from the source page below. Written by build\update-midi-sysex-ids.ps1; refresh it before each release. MIDI Explorer can also refresh its own copy.'
    listFormat    = 1
    source        = $Source
    retrieved     = (Get-Date).ToUniversalTime().ToString('yyyy-MM-dd')
    manufacturers = $entries
}

$json = $list | ConvertTo-Json -Depth 4
[System.IO.File]::WriteAllText((Resolve-Path -LiteralPath (Split-Path $OutFile -Parent)).Path + '\' + (Split-Path $OutFile -Leaf), $json + "`n", [System.Text.UTF8Encoding]::new($false))

Write-Host "Wrote $($entries.Count) IDs to $OutFile"
