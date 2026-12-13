# PROTOTYPE. Captures every comp in this folder to shots\<name>.png with headless Edge, so the comps
# can be reviewed without opening a browser window. Nothing is shown on screen.
#
#   pwsh -File capture.ps1            every page
#   pwsh -File capture.ps1 -Page 2    pages whose name starts with 2

param(
    [string] $Page = '',
    [string] $Edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
    [string] $EdgeProfile = (Join-Path $env:TEMP 'midi-patchbay-comps-edge-profile')
)

$ErrorActionPreference = 'Stop'
$shots = Join-Path $PSScriptRoot 'shots'
New-Item -ItemType Directory -Path $shots -Force | Out-Null

# Width and height of the whole page, caption and notes included.
$sizes = @{
    '1-library'    = @(1304, 880)
    '2-editor'     = @(1724, 1190)
    '3-converted'  = @(1500, 820)
    '4-note-filter' = @(1304, 1000)
    '5-message-mask' = @(1304, 1180)
    '6-inspectors' = @(1304, 790)
    '7-connection-monitor' = @(1740, 1180)
    '8-connection-monitor-window' = @(1600, 1240)
    '9-curve-dialog' = @(1304, 1334)
    '10-curve-two-keys' = @(1304, 1204)
    '11-curve-in-patch' = @(1724, 1130)
    '12-curve-controllers' = @(1304, 1454)
    '13-curve-points-and-presets' = @(1304, 1998)
    'index'        = @(1100, 760)
}

$percentPages = @('9-curve-dialog', '10-curve-two-keys', '11-curve-in-patch', '12-curve-controllers')

foreach ($file in Get-ChildItem $PSScriptRoot -Filter '*.html' | Sort-Object Name) {
    if ($Page -and -not $file.BaseName.StartsWith($Page)) {
        continue
    }

    # a name starting with _ is a fragment that other pages show in a frame
    if ($file.BaseName.StartsWith('_')) {
        continue
    }

    $size = if ($sizes.ContainsKey($file.BaseName)) { $sizes[$file.BaseName] } else { @(1304, 900) }

    # The response curve comps also follow the app's High-resolution values setting, so they are
    # captured a second time with values shown as percentages (?values=percent).
    $runs = @(@{ Suffix = ''; Query = '' })
    if ($percentPages -contains $file.BaseName) {
        $runs += @{ Suffix = '-percent'; Query = '?values=percent' }
    }

    foreach ($run in $runs) {
        $png = Join-Path $shots ($file.BaseName + $run.Suffix + '.png')
        $url = 'file:///' + ($file.FullName -replace '\\', '/') + $run.Query

        if (Test-Path $png) {
            Remove-Item $png
        }

        # The size is one quoted argument: a bare 1304,900 would be read as a PowerShell array.
        $windowSize = '--window-size={0},{1}' -f $size[0], $size[1]

        & $Edge --headless=new --disable-gpu --hide-scrollbars --force-device-scale-factor=1 `
            "--user-data-dir=$EdgeProfile" $windowSize "--screenshot=$png" --virtual-time-budget=3000 $url 2>$null | Out-Null

        Write-Host ("{0,-24} {1}" -f ($file.BaseName + $run.Suffix + '.html'), $(if (Test-Path $png) { 'captured' } else { 'NOT captured' }))
    }
}
