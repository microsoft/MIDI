# Copyright (c) Microsoft Corporation and Contributors.
# Licensed under the MIT License
# ============================================================================
# This is part of Windows MIDI Services
# Further information: https://aka.ms/midi
# ============================================================================

<#
.SYNOPSIS
Builds ThirdPartyNotices.txt for Windows MIDI Sequencer from notices.json.

.DESCRIPTION
Reads notices.json in this folder and the license files it names, and writes ThirdPartyNotices.txt
beside them. Resources.rc builds that file into midisequencer.exe, and Help > About shows it.

It stops with an error when a license file is missing or empty, when an entry is incomplete, or
when a copy no longer matches the file it was copied from. It finds those files in the NuGet cache,
in the Sequencer's vcpkg_installed folder and in this repository, so run it after a build has
restored the packages.

The licenses listed under redistributed aren't shown in Help > About. midisequencer.vcxproj copies
them into the app's Licenses folder, so they're installed beside it, and this script checks that
every one of them is copied there.

.PARAMETER Check
Changes nothing. Fails when ThirdPartyNotices.txt isn't what this script would write.

.PARAMETER RequireUpstream
Fails, rather than warns, when a package a license file was copied from can't be found.

.PARAMETER VcpkgInstalledRoot
The vcpkg_installed folder to compare with. The Sequencer's own, by default.

.EXAMPLE
pwsh -NoProfile -File src\in-box\user-tools\midi-sequencer\Notices\New-ThirdPartyNotices.ps1 -Check -RequireUpstream
#>
[CmdletBinding()]
param(
    [switch] $Check,
    [switch] $RequireUpstream,
    [string] $NuGetPackageRoot = $(if ($env:NUGET_PACKAGES) { $env:NUGET_PACKAGES } else { Join-Path $env:USERPROFILE '.nuget\packages' }),
    [string] $VcpkgInstalledRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) 'vcpkg_installed')
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$noticesFolder = $PSScriptRoot
$appFolder = Split-Path -Parent $noticesFolder
$manifestPath = Join-Path $noticesFolder 'notices.json'
$outputPath = Join-Path $noticesFolder 'ThirdPartyNotices.txt'
$projectPath = Join-Path $appFolder 'midisequencer.vcxproj'
$assetsPath = Join-Path $appFolder 'obj\project.assets.json'
$vcpkgRoot = $VcpkgInstalledRoot
$repositoryRoot = [System.IO.Path]::GetFullPath((Join-Path $appFolder '..\..\..\..'))

$separator = '-' * 57
$problems = [System.Collections.Generic.List[string]]::new()

# Line endings vary with how Git checked a file out, so comparisons and the output use LF.
function Get-NormalizedText([string] $Path) {
    $text = [System.IO.File]::ReadAllText($Path, [System.Text.UTF8Encoding]::new($false, $true))
    return ($text -replace "`r`n", "`n" -replace "`r", "`n").TrimEnd()
}

function Get-RequiredValue($Entry, [string] $Name, [string] $Where) {
    $property = $Entry.PSObject.Properties[$Name]
    if ($null -eq $property -or [string]::IsNullOrWhiteSpace([string]$property.Value)) {
        $problems.Add("$Where has no $Name.")
        return ''
    }
    return [string]$property.Value
}

# The package versions this build uses, so a version in notices.json can't fall behind.
$projectVersions = @{}
([xml](Get-Content -Raw -LiteralPath $projectPath)).SelectNodes("//*[local-name()='PackageReference']") | ForEach-Object {
    $projectVersions[$_.GetAttribute('Include').ToLowerInvariant()] = $_.GetAttribute('Version')
}
$restoredVersions = @{}
if (Test-Path -LiteralPath $assetsPath) {
    (Get-Content -Raw -LiteralPath $assetsPath | ConvertFrom-Json).libraries.PSObject.Properties.Name | ForEach-Object {
        $id, $version = $_ -split '/', 2
        $restoredVersions[$id.ToLowerInvariant()] = $version
    }
}

# Where a license file was copied from. Each result is a file, and whether the copy must equal it
# or only appear in it: a repository file can hold several notices.
function Find-Upstream($Upstream, [string] $Version, [string] $Where) {
    $kind = Get-RequiredValue $Upstream 'kind' $Where
    $path = Get-RequiredValue $Upstream 'path' $Where
    $package = if ($kind -eq 'repository') { '' } else { Get-RequiredValue $Upstream 'package' $Where }

    switch ($kind) {
        'repository' {
            $file = Join-Path $repositoryRoot $path
            if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
                $problems.Add("$Where names $path in the repository, which isn't there.")
                return @()
            }
            return @([pscustomobject]@{ Path = $file; Contains = $true })
        }
        'nuget' {
            $id = $package.ToLowerInvariant()
            $used = if ($projectVersions.ContainsKey($id)) { $projectVersions[$id] } elseif ($restoredVersions.ContainsKey($id)) { $restoredVersions[$id] } else { $null }
            if ($null -eq $used) {
                $problems.Add("$Where names $package, which midisequencer.vcxproj doesn't reference and the last restore didn't bring in.")
            }
            elseif ($used -ne $Version) {
                $problems.Add("$Where says version $Version, but the build uses $package $used.")
            }
            $file = Join-Path $NuGetPackageRoot "$id\$(if ($used) { $used } else { $Version })\$path"
            return @(if (Test-Path -LiteralPath $file) { [pscustomobject]@{ Path = $file; Contains = $false } })
        }
        'vcpkg' {
            # One installed tree per triplet, as vcpkg_installed\<triplet>\<triplet>\share\<package>
            # from the build, or vcpkg_installed\<triplet>\share\<package> from vcpkg install.
            $shares = @(Get-ChildItem -LiteralPath $vcpkgRoot -Directory -ErrorAction SilentlyContinue | ForEach-Object {
                    Join-Path $_.FullName "$($_.Name)\share\$package"
                    Join-Path $_.FullName "share\$package"
                } | Where-Object { Test-Path -LiteralPath $_ })
            foreach ($share in $shares) {
                $spdx = Join-Path $share 'vcpkg.spdx.json'
                if (Test-Path -LiteralPath $spdx) {
                    $built = ((Get-Content -Raw -LiteralPath $spdx | ConvertFrom-Json).packages | Where-Object { $_.name -eq $package } | Select-Object -First 1).versionInfo
                    if ($built -and ($built -split '#')[0] -ne $Version) {
                        $problems.Add("$Where says version $Version, but $share holds $package $built.")
                    }
                }
            }
            return @($shares | ForEach-Object { Join-Path $_ $path } | Where-Object { Test-Path -LiteralPath $_ } |
                ForEach-Object { [pscustomobject]@{ Path = $_; Contains = $false } })
        }
        default {
            $problems.Add("$Where has an unknown kind '$kind'.")
            return @()
        }
    }
}

$manifest = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
$title = Get-RequiredValue $manifest 'title' 'notices.json'
$components = @($manifest.components)
if ($components.Count -eq 0) { $problems.Add('notices.json lists no components.') }

$index = [System.Text.StringBuilder]::new()
$body = [System.Text.StringBuilder]::new()
$names = @{}
$number = 0

# A license file's text, after checking it's there, isn't empty and still matches where it was
# copied from. $null when it can't be used.
function Get-CheckedLicense([string] $Where, [string] $File, $Upstream, [string] $Version) {
    $path = Join-Path $noticesFolder $File
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        $problems.Add("$Where names $File, which isn't there.")
        return $null
    }

    $text = Get-NormalizedText $path
    if ([string]::IsNullOrWhiteSpace($text)) {
        $problems.Add("$Where names $File, which is empty.")
        return $null
    }

    if ($null -ne $Upstream) {
        $originals = @(Find-Upstream $Upstream $Version $Where)
        if ($originals.Count -eq 0 -and $Upstream.kind -ne 'repository') {
            $message = "$Where`: can't find the package $File was copied from, so the copy wasn't compared. Build the Sequencer first, so its packages are restored."
            if ($RequireUpstream) { $problems.Add($message) } else { Write-Warning $message }
        }
        foreach ($original in $originals) {
            $upstreamText = Get-NormalizedText $original.Path
            $same = if ($original.Contains) { $upstreamText.Contains($text, [System.StringComparison]::Ordinal) } else { $upstreamText -ceq $text }
            if (-not $same) {
                $problems.Add("$Where`: $File no longer matches $($original.Path). Copy the new text and check its terms.")
            }
        }
    }

    return $text
}

foreach ($component in $components) {
    $number++
    $where = "Component $number"
    $name = Get-RequiredValue $component 'name' $where
    $where = "Component $number ($name)"
    $version = Get-RequiredValue $component 'version' $where
    $license = Get-RequiredValue $component 'license' $where
    $source = Get-RequiredValue $component 'source' $where
    $use = Get-RequiredValue $component 'use' $where

    if ($names.ContainsKey($name)) { $problems.Add("$where is listed twice.") }
    $names[$name] = $true

    $files = @($component.files)
    $upstream = @($component.upstream)
    if ($files.Count -eq 0) { $problems.Add("$where names no license file.") }
    if ($upstream.Count -ne $files.Count) { $problems.Add("$where needs one upstream entry for each file.") }

    [void]$index.AppendLine("$number. $name $version ($license)")

    [void]$body.AppendLine($separator)
    [void]$body.AppendLine('')
    [void]$body.AppendLine("$number. $name $version")
    [void]$body.AppendLine("License: $license")
    [void]$body.AppendLine("Source: $source")
    [void]$body.AppendLine($use)

    for ($i = 0; $i -lt $files.Count; $i++) {
        $text = Get-CheckedLicense $where ([string]$files[$i]) $(if ($i -lt $upstream.Count) { $upstream[$i] }) $version
        if ($null -eq $text) { continue }

        [void]$body.AppendLine('')
        [void]$body.AppendLine($text)
    }

    [void]$body.AppendLine('')
}

# Licenses installed as files in the app's Licenses folder rather than shown in Help > About.
# midisequencer.vcxproj copies each one there with a CopyFileToFolders item.
$copied = @{}
$copiedNames = @{}
([xml](Get-Content -Raw -LiteralPath $projectPath)).SelectNodes("//*[local-name()='CopyFileToFolders']") | ForEach-Object {
    $include = $_.GetAttribute('Include')
    if ($include -like 'Notices\redistributed\*') {
        $destination = ($_.SelectNodes("*[local-name()='DestinationFolders']") | ForEach-Object InnerText) -join ';'
        $key = ($include.Substring('Notices\'.Length) -replace '\\', '/').ToLowerInvariant()
        $copied[$key] = $destination
        $copiedNames[$key] = $include
    }
}

$redistributed = @(if ($manifest.PSObject.Properties['redistributed']) { $manifest.redistributed })
$listed = @{}
$number = 0

foreach ($entry in $redistributed) {
    $number++
    $where = "Redistributed $number"
    $name = Get-RequiredValue $entry 'name' $where
    $where = "Redistributed $number ($name)"
    $version = Get-RequiredValue $entry 'version' $where

    $files = @($entry.files)
    $upstream = @($entry.upstream)
    if ($files.Count -eq 0) { $problems.Add("$where names no license file.") }
    if ($upstream.Count -ne $files.Count) { $problems.Add("$where needs one upstream entry for each file.") }

    for ($i = 0; $i -lt $files.Count; $i++) {
        $file = [string]$files[$i]
        $key = $file.ToLowerInvariant()
        $listed[$key] = $true

        if (-not $key.StartsWith('redistributed/')) {
            $problems.Add("$where names $file, which isn't in the redistributed folder.")
        }
        [void](Get-CheckedLicense $where $file $(if ($i -lt $upstream.Count) { $upstream[$i] }) $version)

        if (-not $copied.ContainsKey($key)) {
            $problems.Add("$where`: midisequencer.vcxproj has no CopyFileToFolders item for Notices\$($file -replace '/', '\'), so it isn't installed.")
        }
        elseif ($copied[$key] -ne '$(OutDir)Licenses') {
            $problems.Add("$where`: midisequencer.vcxproj copies $file to '$($copied[$key])', not to `$(OutDir)Licenses.")
        }
    }
}

foreach ($key in $copied.Keys) {
    if (-not $listed.ContainsKey($key)) {
        $problems.Add("midisequencer.vcxproj installs $($copiedNames[$key]), which notices.json doesn't list under redistributed.")
    }
}

if ($problems.Count -gt 0) {
    throw "ThirdPartyNotices.txt wasn't built:`n  $(($problems | Select-Object -Unique) -join "`n  ")"
}

$notices = [System.Text.StringBuilder]::new()
[void]$notices.AppendLine('THIRD-PARTY SOFTWARE NOTICES AND INFORMATION')
[void]$notices.AppendLine('Do Not Translate or Localize')
[void]$notices.AppendLine('')
[void]$notices.AppendLine("$title incorporates material from the projects listed below. The original copyright notices and the licenses under which Microsoft received such material are set forth below, for informational purposes only. Microsoft reserves all rights not expressly granted herein, whether by implication, estoppel or otherwise.")
[void]$notices.AppendLine('')
[void]$notices.Append($index.ToString())
[void]$notices.AppendLine('')
[void]$notices.Append($body.ToString())
[void]$notices.AppendLine($separator)
[void]$notices.AppendLine('')
[void]$notices.Append('END OF THIRD-PARTY SOFTWARE NOTICES AND INFORMATION')
$text = ($notices.ToString() -replace "`r`n", "`n") + "`n"

if ($Check) {
    if (-not (Test-Path -LiteralPath $outputPath)) {
        throw 'ThirdPartyNotices.txt is missing. Run New-ThirdPartyNotices.ps1.'
    }
    if (((Get-NormalizedText $outputPath) + "`n") -cne $text) {
        throw 'ThirdPartyNotices.txt is out of date. Run New-ThirdPartyNotices.ps1.'
    }
    Write-Output "ThirdPartyNotices.txt is current: $($components.Count) components. $($redistributed.Count) redistributed licenses are copied to Licenses."
    return
}

[System.IO.File]::WriteAllText($outputPath, $text, [System.Text.UTF8Encoding]::new($false))
Write-Output "Wrote $outputPath`: $($components.Count) components. $($redistributed.Count) redistributed licenses are copied to Licenses."
