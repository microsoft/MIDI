<#
.SYNOPSIS
Measures how the Windows MIDI Sequencer starts, how much memory it uses, and how well its window keeps up while a song plays.

.DESCRIPTION
This script launches the Sequencer once, opens a Windows MIDI Services session and plays the sample sequence out loud. Every invocation that launches the app needs the person at the PC to say yes to that named run first. There is no batch or automatic retry. Read performance-baseline.md in this folder before using it.

What a run can reach (checked against the source at the commit this script was written for, not at run time):
  - The sample sequence's tracks all play to the General MIDI Synth. If the synth isn't found, the tracks have no output and the
    run measures nothing useful.
  - The app opens a Windows MIDI Services session and an output connection to the synth. The Mixer sliders the script moves send
    controller messages to the synth.
  - Settings can add more connections: the metronome's device, clock and time code outputs, a clock to follow, a transpose
    keyboard, remote control, and Play chords with a chosen default output. The script reads those settings first and refuses to
    start if any of them would add a route outside the declared scope. This is a source-and-settings check, not message-level
    isolation. The script can't see which endpoint each message reaches or prevent concurrent settings changes. Do not run if
    the build's routing or concurrent changes cannot be accounted for; see performance-baseline.md.

For each run it:
  1. Starts the app with the sample sequence and times how long the window, then the sample, takes to appear.
  2. Waits for things to settle and records memory, handles and threads.
  3. Pings the window's thread about every 20 ms for the whole run. A ping is a WM_NULL message sent with SendMessageTimeout. It
     measures how long the window's message loop takes to answer. That is an event-loop proxy only: it is not the time to draw a
     frame, and it says nothing about MIDI timing. A ping does not use the keyboard, the mouse or the foreground window.
  4. Presses Play through UI Automation, then (second half of playback) opens the MIDI Mixer, moves a few sliders and scrolls the
     biggest scrollable area through UI Automation patterns. This does not use the keyboard or the mouse either.
  5. Cleans up, one step at a time, and reports each step: presses Stop and checks that Play is off, stops the ping, puts the
     sliders back, closes the app through its window (answering Discard) and waits for that process to exit.

This script never force-kills the app. If it can't confirm that playback stopped or that the app it started has exited, it stops
the measurement, leaves the app as it is, keeps the settings snapshot file, and prints what it knows. Then ask the person at the
PC what to do. Don't kill the app, send a panic or restart a service to recover.

Before any launch it saves the app's settings to a snapshot file in -OutputFolder and reads the file back to check it. After each
run, once the app it started has exited, it puts the settings back from the snapshot and checks them. It never restores settings
while a copy of the Sequencer is running, because the app writes its settings when it closes.

Drawing notes and pointer-only gestures cannot be measured without taking the mouse, so they are not part of this script.

.PARAMETER Label
A short name for this one launch, for example baseline-423fe43-run-1.

.PARAMETER OutputFolder
Where results and settings snapshots go. Defaults to G:\midi-scratch\sequencer-baseline.

.PARAMETER ConsentGiven
Required to launch the app, check settings, run the self test, or restore settings from a file. Add it only when the person at the PC has said yes to this specific named action. It covers one launch, never subsequent invocations.

.PARAMETER CheckOnly
Reads the app's settings and reports whether a run would be refused. It launches nothing, opens no MIDI session, and changes nothing.

.PARAMETER SelfTest
Tests the helpers (statistics, the ping, the settings snapshot and restore, the settings check, reading the resource file) without launching the app. It creates a hidden message-only window inside the PowerShell process to test the ping and writes a test key next to the app's settings, so it needs -ConsentGiven too.

.PARAMETER RestoreSettingsFrom
A settings snapshot file this script wrote. Puts the app's settings back from it and checks them, then stops. It refuses while any copy of the Sequencer is running. Use it only when the person at the PC asks for it.

.PARAMETER CompareWith
Path to an earlier result .json file. Runs the app once, then prints the metrics of both results side by side.

.PARAMETER CompareFiles
Two result .json files (before, then after). Prints their medians side by side without launching the app.

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -CheckOnly -ConsentGiven
.EXAMPLE
.\Measure-SequencerBaseline.ps1 -SelfTest -ConsentGiven
.EXAMPLE
.\Measure-SequencerBaseline.ps1 -Label baseline-423fe43-run-1 -ConsentGiven

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -Label after-step-4-run-1 -ConsentGiven -CompareWith G:\midi-scratch\sequencer-baseline\baseline-423fe43-run-1-<time>.json

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -CompareFiles before.json, after.json
#>
[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$')]
    [string] $Label = 'baseline',
    [string] $Exe = '',
    [string] $OutputFolder = 'G:\midi-scratch\sequencer-baseline',
    [int] $IdleSeconds = 5,
    [int] $SettleSeconds = 5,
    [int] $PlaySeconds = 20,
    [int] $StartupTimeoutSeconds = 60,
    [int] $StopTimeoutSeconds = 5,
    [int] $CloseTimeoutSeconds = 30,
    [int] $PingIntervalMilliseconds = 20,
    [int] $X = 100,
    [int] $Y = 100,
    [int] $Width = 1240,
    [int] $Height = 900,
    [string] $SampleName = 'Night Drive Sketch',
    [ValidateSet('Software\Microsoft\Windows MIDI Services\Tools\midisequencer')]
    [string] $SettingsKeyPath = 'Software\Microsoft\Windows MIDI Services\Tools\midisequencer',
    [string] $CompareWith = '',
    [string[]] $CompareFiles = @(),
    [string] $RestoreSettingsFrom = '',
    [switch] $ConsentGiven,
    [switch] $CheckOnly,
    [switch] $SelfTest
)

$ErrorActionPreference = 'Stop'

$repositoryRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\..\..\..'))
$resourceFile = Join-Path $repositoryRoot 'src\in-box\user-tools\midi-sequencer\Strings\en-US\Resources.resw'

if ([string]::IsNullOrEmpty($Exe))
{
    $Exe = Join-Path $repositoryRoot 'src\in-box\vsfiles-sdk\out\midisequencer\x64\Release\midisequencer.exe'
}

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes

if (-not ('SequencerPerfNative' -as [type]))
{
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;

public static class SequencerPerfNative
{
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }

    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", SetLastError = true)]
    public static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr wParam, IntPtr lParam, uint flags, uint timeout, out IntPtr result);

    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out RECT rect);
    [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr window, int x, int y, int width, int height, bool repaint);
    [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
}

// Sends WM_NULL to a window on a background thread and records how long each answer takes.
public sealed class PingRun
{
    private readonly IntPtr m_window;
    private readonly int m_interval;
    private readonly uint m_timeout;
    private readonly List<double> m_times = new List<double>();
    private readonly List<double> m_latencies = new List<double>();
    private readonly Stopwatch m_clock = Stopwatch.StartNew();
    private readonly object m_lock = new object();
    private Thread m_thread;
    private volatile bool m_stop;
    private int m_failures;

    public PingRun(IntPtr window, int intervalMilliseconds, int timeoutMilliseconds)
    {
        m_window = window;
        m_interval = intervalMilliseconds;
        m_timeout = (uint)timeoutMilliseconds;
    }

    public double ElapsedMilliseconds { get { return m_clock.Elapsed.TotalMilliseconds; } }

    public int Failures { get { return m_failures; } }

    public void Start()
    {
        m_thread = new Thread(Loop);
        m_thread.IsBackground = true;
        m_thread.Start();
    }

    // Returns false when the ping thread didn't finish in time. It is a background thread, so it never keeps PowerShell open.
    public bool Stop()
    {
        m_stop = true;

        if (m_thread != null)
        {
            if (!m_thread.Join((int)m_timeout + 2000))
            {
                return false;
            }

            m_thread = null;
        }

        return true;
    }

    public double[] Times()
    {
        lock (m_lock) { return m_times.ToArray(); }
    }

    public double[] Latencies()
    {
        lock (m_lock) { return m_latencies.ToArray(); }
    }

    private void Loop()
    {
        // SMTO_BLOCK | SMTO_ABORTIFHUNG
        const uint flags = 0x1 | 0x2;

        while (!m_stop)
        {
            double begin = m_clock.Elapsed.TotalMilliseconds;
            IntPtr result;
            IntPtr answered = SequencerPerfNative.SendMessageTimeout(m_window, 0, IntPtr.Zero, IntPtr.Zero, flags, m_timeout, out result);
            double end = m_clock.Elapsed.TotalMilliseconds;

            lock (m_lock)
            {
                m_times.Add(begin);
                m_latencies.Add(end - begin);

                if (answered == IntPtr.Zero)
                {
                    m_failures++;
                }
            }

            int wait = m_interval - (int)(end - begin);

            if (wait > 0)
            {
                Thread.Sleep(wait);
            }
        }
    }
}

// A message-only window on its own thread, so the self test has something to ping that isn't the app.
public sealed class MessageOnlyWindow
{
    [StructLayout(LayoutKind.Sequential)]
    private struct MSG { public IntPtr window; public uint message; public IntPtr wParam; public IntPtr lParam; public uint time; public int x; public int y; }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateWindowExW(uint exStyle, string className, string windowName, uint style, int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter);

    [DllImport("user32.dll")] private static extern int GetMessageW(out MSG message, IntPtr window, uint min, uint max);
    [DllImport("user32.dll")] private static extern bool TranslateMessage(ref MSG message);
    [DllImport("user32.dll")] private static extern IntPtr DispatchMessageW(ref MSG message);
    [DllImport("user32.dll")] private static extern bool DestroyWindow(IntPtr window);
    [DllImport("user32.dll")] private static extern bool PostThreadMessageW(uint thread, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("kernel32.dll")] private static extern uint GetCurrentThreadId();

    private Thread m_thread;
    private uint m_threadId;
    private readonly ManualResetEvent m_ready = new ManualResetEvent(false);

    public IntPtr Handle { get; private set; }

    public MessageOnlyWindow()
    {
        m_thread = new Thread(Run);
        m_thread.IsBackground = true;
        m_thread.Start();
        m_ready.WaitOne();
    }

    public void Close()
    {
        // WM_QUIT
        PostThreadMessageW(m_threadId, 0x12, IntPtr.Zero, IntPtr.Zero);
        m_thread.Join();
    }

    private void Run()
    {
        m_threadId = GetCurrentThreadId();

        // HWND_MESSAGE is (HWND)-3.
        Handle = CreateWindowExW(0, "STATIC", "", 0, 0, 0, 0, 0, new IntPtr(-3), IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        m_ready.Set();

        MSG message;

        while (GetMessageW(out message, IntPtr.Zero, 0, 0) > 0)
        {
            TranslateMessage(ref message);
            DispatchMessageW(ref message);
        }

        DestroyWindow(Handle);
    }
}
'@
}

# ---------------------------------------------------------------------------------------------
# Statistics
# ---------------------------------------------------------------------------------------------

function Get-Percentile
{
    param([double[]] $Values, [double] $Percent)

    $sorted = @($Values | Sort-Object)

    if ($sorted.Count -eq 0)
    {
        return $null
    }

    $index = [int][Math]::Ceiling($Percent / 100.0 * $sorted.Count) - 1
    $index = [Math]::Min($sorted.Count - 1, [Math]::Max(0, $index))

    return [double]$sorted[$index]
}

function Get-Median
{
    param([double[]] $Values)

    return Get-Percentile -Values $Values -Percent 50
}

function Get-LatencyStats
{
    param([double[]] $Times, [double[]] $Latencies, [double] $From, [double] $To)

    $inside = New-Object System.Collections.Generic.List[double]

    for ($i = 0; $i -lt $Times.Count; $i++)
    {
        if ($Times[$i] -ge $From -and $Times[$i] -lt $To)
        {
            $inside.Add($Latencies[$i])
        }
    }

    $values = $inside.ToArray()

    if ($values.Count -eq 0)
    {
        return [ordered]@{ Count = 0; P50 = $null; P95 = $null; P99 = $null; Max = $null; Over50 = 0; Over100 = 0 }
    }

    return [ordered]@{
        Count   = $values.Count
        P50     = [Math]::Round((Get-Percentile $values 50), 2)
        P95     = [Math]::Round((Get-Percentile $values 95), 2)
        P99     = [Math]::Round((Get-Percentile $values 99), 2)
        Max     = [Math]::Round(($values | Measure-Object -Maximum).Maximum, 2)
        Over50  = @($values | Where-Object { $_ -gt 50 }).Count
        Over100 = @($values | Where-Object { $_ -gt 100 }).Count
    }
}

# ---------------------------------------------------------------------------------------------
# The app's own settings (its window placement and so on)
# ---------------------------------------------------------------------------------------------

# Settings are kept in a form that turns into JSON and back without losing anything: numbers as
# invariant text, bytes as base64, and values and child keys in name order. Arrays are assigned
# directly, never returned from a function, so PowerShell doesn't unroll or wrap them.

$script:SnapshotFormat = 1
$script:MaximumKeyDepth = 20

function Get-KeyTree
{
    param([Microsoft.Win32.RegistryKey] $Key, [int] $Depth = 0)

    if ($Depth -gt $script:MaximumKeyDepth)
    {
        throw "The settings go deeper than $($script:MaximumKeyDepth) keys, more than this script can save exactly."
    }

    $invariant = [System.Globalization.CultureInfo]::InvariantCulture
    $values = @()

    foreach ($name in @($Key.GetValueNames() | Sort-Object))
    {
        $kind = $Key.GetValueKind($name)
        $raw = $Key.GetValue($name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $entry = [pscustomobject]@{ Name = $name; Kind = $kind.ToString(); Data = $null }

        if ($kind -eq 'String' -or $kind -eq 'ExpandString')
        {
            $entry.Data = [string]$raw
        }
        elseif ($kind -eq 'DWord')
        {
            $entry.Data = ([int]$raw).ToString($invariant)
        }
        elseif ($kind -eq 'QWord')
        {
            $entry.Data = ([long]$raw).ToString($invariant)
        }
        elseif ($kind -eq 'MultiString')
        {
            $entry.Data = [string[]]@()

            if ($null -ne $raw) { $entry.Data = [string[]]$raw }
        }
        elseif ($kind -eq 'Binary' -or $kind -eq 'None')
        {
            $entry.Data = ''

            if ($null -ne $raw) { $entry.Data = [Convert]::ToBase64String([byte[]]$raw) }
        }
        else
        {
            throw "The setting '$name' has a kind ($kind) this script can't save and restore exactly."
        }

        $values += $entry
    }

    $children = @()

    foreach ($childName in @($Key.GetSubKeyNames() | Sort-Object))
    {
        $opened = $Key.OpenSubKey($childName)

        if ($null -eq $opened)
        {
            throw "Couldn't read the settings key '$childName'."
        }

        try { $children += [pscustomobject]@{ Name = $childName; Tree = (Get-KeyTree $opened ($Depth + 1)) } }
        finally { $opened.Close() }
    }

    return [pscustomobject]@{ Values = $values; Children = $children }
}

# Makes the key match the tree: sets every value in it, then removes values and child keys that
# aren't in it. The key is never deleted and rebuilt, so a failure part way leaves the other values in place.
function Sync-KeyTree
{
    param([Microsoft.Win32.RegistryKey] $Key, $Tree)

    $invariant = [System.Globalization.CultureInfo]::InvariantCulture
    $wantedValues = @{}

    foreach ($value in @($Tree.Values | Where-Object { $null -ne $_ }))
    {
        $kind = [Microsoft.Win32.RegistryValueKind]$value.Kind
        $wantedValues[[string]$value.Name] = $true

        if ($kind -eq 'String' -or $kind -eq 'ExpandString')
        {
            $Key.SetValue([string]$value.Name, [string]$value.Data, $kind)
        }
        elseif ($kind -eq 'DWord')
        {
            $Key.SetValue([string]$value.Name, [int]::Parse([string]$value.Data, $invariant), $kind)
        }
        elseif ($kind -eq 'QWord')
        {
            $Key.SetValue([string]$value.Name, [long]::Parse([string]$value.Data, $invariant), $kind)
        }
        elseif ($kind -eq 'MultiString')
        {
            $lines = [string[]]@()

            if ($null -ne $value.Data) { $lines = [string[]]@($value.Data) }

            $Key.SetValue([string]$value.Name, $lines, $kind)
        }
        elseif ($kind -eq 'Binary' -or $kind -eq 'None')
        {
            $Key.SetValue([string]$value.Name, [Convert]::FromBase64String([string]$value.Data), $kind)
        }
        else
        {
            throw "The snapshot has a setting '$($value.Name)' of a kind ($kind) this script can't restore."
        }
    }

    foreach ($name in @($Key.GetValueNames()))
    {
        if (-not $wantedValues.ContainsKey($name))
        {
            $Key.DeleteValue($name, $false)
        }
    }

    $wantedChildren = @{}

    foreach ($child in @($Tree.Children | Where-Object { $null -ne $_ }))
    {
        $wantedChildren[[string]$child.Name] = $true
        $opened = $Key.CreateSubKey([string]$child.Name)

        try { Sync-KeyTree $opened $child.Tree }
        finally { $opened.Close() }
    }

    foreach ($name in @($Key.GetSubKeyNames()))
    {
        if (-not $wantedChildren.ContainsKey($name))
        {
            $Key.DeleteSubKeyTree($name, $false)
        }
    }
}

function Read-Settings
{
    param([string] $Path)

    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($Path)

    if ($null -eq $key)
    {
        return [pscustomobject]@{ Path = $Path; Existed = $false; Tree = $null }
    }

    try { return [pscustomobject]@{ Path = $Path; Existed = $true; Tree = (Get-KeyTree $key) } }
    finally { $key.Close() }
}

function ConvertTo-SettingsJson
{
    param($Settings)

    return ($Settings | ConvertTo-Json -Depth 100 -Compress)
}

function Read-SettingsSnapshot
{
    param([string] $File)

    $document = [System.IO.File]::ReadAllText($File, [System.Text.Encoding]::UTF8) | ConvertFrom-Json

    if ($document.Format -ne $script:SnapshotFormat -or $null -eq $document.Settings -or [string]::IsNullOrEmpty($document.Settings.Path))
    {
        throw "Not a settings snapshot this script wrote: $File"
    }

    return $document.Settings
}

# Writes the snapshot to a new file, flushes it to disk, and reads it back. Throws unless the file
# holds exactly what was read from the app's settings.
function Save-SettingsSnapshot
{
    param($Settings, [string] $File)

    $document = [pscustomobject]@{
        Format   = $script:SnapshotFormat
        Taken    = (Get-Date).ToString('s')
        Computer = $env:COMPUTERNAME
        Settings = $Settings
    }

    $bytes = (New-Object System.Text.UTF8Encoding($false)).GetBytes(($document | ConvertTo-Json -Depth 100))

    # CreateNew: an earlier snapshot is never overwritten.
    $stream = New-Object System.IO.FileStream($File, [System.IO.FileMode]::CreateNew, [System.IO.FileAccess]::Write, [System.IO.FileShare]::None)

    try
    {
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush($true)
    }
    finally
    {
        $stream.Dispose()
    }

    if ((ConvertTo-SettingsJson (Read-SettingsSnapshot $File)) -ne (ConvertTo-SettingsJson $Settings))
    {
        throw "The settings snapshot file doesn't read back the same as the settings: $File"
    }
}

# Puts the settings back from a snapshot and reads them again. True only when they match exactly.
# The caller must make sure no copy of the Sequencer is running first.
function Restore-Settings
{
    param($Settings)

    if (-not $Settings.Existed)
    {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($Settings.Path, $false)
    }
    else
    {
        $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($Settings.Path)

        try { Sync-KeyTree $key $Settings.Tree }
        finally { $key.Close() }
    }

    return ((ConvertTo-SettingsJson (Read-Settings $Settings.Path)) -eq (ConvertTo-SettingsJson $Settings))
}

# ---------------------------------------------------------------------------------------------
# What a run can reach
# ---------------------------------------------------------------------------------------------

# The settings that can add a device to a run of the sample sequence, read the same way the app
# reads them (AppSettings.cpp, MainWindowPlayback.cpp at the commit this script was written for).
# Returns the reasons to refuse a run. Anything the script can't read counts as a reason.
function Get-SettingsScopeProblems
{
    param($Settings)

    $problems = New-Object System.Collections.Generic.List[string]
    $values = @{}

    if ($Settings.Existed -and $null -ne $Settings.Tree)
    {
        foreach ($value in @($Settings.Tree.Values | Where-Object { $null -ne $_ }))
        {
            $values[[string]$value.Name] = $value
        }
    }

    $readNumber = {
        param([string] $Name)

        $value = $values[$Name]

        if ($null -eq $value) { return 0 }

        if ($value.Kind -ne 'DWord')
        {
            $problems.Add("$Name isn't stored as a number, so the script can't tell what the app does with it.")
            return 0
        }

        return [int]::Parse([string]$value.Data, [System.Globalization.CultureInfo]::InvariantCulture)
    }

    $readText = {
        param([string] $Name)

        $value = $values[$Name]

        if ($null -eq $value) { return '' }

        if ($value.Kind -ne 'String' -and $value.Kind -ne 'ExpandString')
        {
            $problems.Add("$Name isn't stored as text, so the script can't tell what the app does with it.")
            return ''
        }

        return [string]$value.Data
    }

    # The device an object names by "id" or "name", or '' when it names none.
    $deviceOf = {
        param($Object)

        if ($null -eq $Object -or $Object -isnot [System.Management.Automation.PSCustomObject]) { return '' }

        $parts = @()

        foreach ($field in 'name', 'id')
        {
            $property = $Object.PSObject.Properties[$field]

            if ($null -ne $property -and $null -ne $property.Value -and [string]$property.Value -ne '')
            {
                $parts += [string]$property.Value
            }
        }

        return ($parts -join ' / ')
    }

    # An object setting: $null when it is empty, otherwise the parsed object. A setting that isn't a
    # JSON object counts as a reason to refuse.
    $readObject = {
        param([string] $Name)

        $text = & $readText $Name

        if ([string]::IsNullOrWhiteSpace($text)) { return $null }

        $parsed = $null

        try { $parsed = $text | ConvertFrom-Json }
        catch { $parsed = $null }

        if ($null -eq $parsed -or $parsed -isnot [System.Management.Automation.PSCustomObject])
        {
            $problems.Add("$Name can't be read as one setting, so the script can't tell which device it names.")
            return $null
        }

        return $parsed
    }

    # "enabled" when it is true or false; otherwise the app's default.
    $enabledOf = {
        param($Object, [bool] $Default)

        # JSON names are case-sensitive in the app. "Enabled" must not override its default.
        $flag = $Object.PSObject.Properties | Where-Object { $_.Name -ceq 'enabled' } | Select-Object -First 1

        if ($null -ne $flag -and $flag.Value -is [bool]) { return $flag.Value }

        return $Default
    }

    if ((& $readNumber 'RemoteControlEnabled') -ne 0)
    {
        $problems.Add('Remote control is on. It creates a bidirectional virtual endpoint for commands and feedback.')
    }

    if ((& $readNumber 'MetronomeEnabled') -ne 0)
    {
        $device = @((& $readText 'MetronomeEndpointName'), (& $readText 'MetronomeEndpointId') | Where-Object { $_ -ne '' }) -join ' / '

        if ($device -ne '')
        {
            $problems.Add("The metronome is on and plays to a chosen device ($device), not the synth.")
        }
    }

    $clockText = & $readText 'ClockOutputs'

    if (-not [string]::IsNullOrWhiteSpace($clockText))
    {
        $clocks = $null

        # Assigned first, then wrapped: Windows PowerShell passes a parsed array on as one object.
        try { $parsedClocks = $clockText | ConvertFrom-Json; $clocks = @($parsedClocks) }
        catch { $clocks = $null }

        if ($null -eq $clocks -or -not $clockText.TrimStart().StartsWith('['))
        {
            $problems.Add("ClockOutputs can't be read as a list, so the script can't tell where clock goes.")
        }
        else
        {
            foreach ($clock in $clocks)
            {
                $device = & $deviceOf $clock

                if ($device -ne '')
                {
                    $problems.Add("Clock goes to a device ($device).")
                }
            }
        }
    }

    $timeCode = & $readObject 'TimeCode'

    if ($null -ne $timeCode)
    {
        $device = & $deviceOf $timeCode

        if ($device -ne '' -and (& $enabledOf $timeCode $true))
        {
            $problems.Add("Time code is on and goes to a device ($device).")
        }
    }

    $follow = & $readObject 'FollowClock'

    if ($null -ne $follow)
    {
        $device = & $deviceOf $follow

        if ($device -ne '' -and (& $enabledOf $follow $false))
        {
            $problems.Add("The sequence follows the clock of a device ($device). That opens it as an input.")
        }
    }

    $transpose = & $readObject 'TransposeSource'

    if ($null -ne $transpose)
    {
        $device = & $deviceOf $transpose

        if ($device -ne '')
        {
            $problems.Add("A transpose keyboard is set ($device). That opens it as an input.")
        }
    }

    if ((& $readNumber 'PlayChords') -ne 0)
    {
        $device = @((& $readText 'DefaultOutputName'), (& $readText 'DefaultOutputId') | Where-Object { $_ -ne '' }) -join ' / '

        if ($device -ne '')
        {
            $problems.Add("Play chords is on and plays to a chosen default output ($device). The sample has no chords today, but the check doesn't rely on that.")
        }
    }

    return ,$problems.ToArray()
}

# Unfinished performance recordings make the app offer to recover them when it starts
# (MainWindow.xaml.cpp), and that dialog would get in the way of a run.
function Get-UnfinishedPerformances
{
    $folder = Join-Path $env:LOCALAPPDATA 'Microsoft\Windows MIDI Sequencer\Unfinished performances'

    if (-not (Test-Path -LiteralPath $folder))
    {
        return ,@()
    }

    return ,@(Get-ChildItem -LiteralPath $folder -Filter '*.seqperf' -File -ErrorAction Stop)
}

function Get-RunningSequencers
{
    return ,@(Get-Process -ErrorAction Stop | Where-Object { $_.ProcessName -eq 'midisequencer' })
}

# Every reason to refuse a run before anything is launched.
function Get-RunRefusals
{
    param($Settings)

    $refusals = New-Object System.Collections.Generic.List[string]

    foreach ($problem in (Get-SettingsScopeProblems $Settings)) { $refusals.Add($problem) }

    $unfinished = Get-UnfinishedPerformances

    if ($unfinished.Count -gt 0)
    {
        $refusals.Add("$($unfinished.Count) unfinished performance recording(s) are waiting. The app offers to recover them when it starts. Deal with them in the app first.")
    }

    $running = Get-RunningSequencers

    if ($running.Count -gt 0)
    {
        $refusals.Add("A copy of the Sequencer is already running (process $(($running | ForEach-Object { $_.Id }) -join ', ')). Close it in the app first. This script never closes an app it did not start.")
    }

    if (-not (Test-Path -LiteralPath $Exe))
    {
        $refusals.Add("The app isn't built: $Exe")
    }
    elseif ([System.IO.Path]::GetFileName($Exe) -ine 'midisequencer.exe')
    {
        $refusals.Add('Use an unrenamed midisequencer.exe build so the running-app checks can identify it.')
    }

    # The script closes the app by answering Discard by name. Without the text it couldn't close it.
    if ([string]::IsNullOrEmpty((Get-ResourceText 'SaveChangesDiscard')))
    {
        $refusals.Add("Couldn't find the Discard button text in $resourceFile, so the script couldn't close the app after a run.")
    }

    return ,$refusals.ToArray()
}

# ---------------------------------------------------------------------------------------------
# UI Automation helpers (patterns only: no keyboard, mouse or foreground window)
# ---------------------------------------------------------------------------------------------

function Find-ById
{
    param($Root, [string] $Id)

    $condition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::AutomationIdProperty, $Id)

    return $Root.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $condition)
}

function Get-Pattern
{
    param($Element, $Pattern)

    $found = $null

    if ($Element.TryGetCurrentPattern($Pattern, [ref] $found))
    {
        return $found
    }

    return $null
}

function Get-ResourceText
{
    param([string] $Name)

    if (-not (Test-Path $resourceFile))
    {
        return $null
    }

    [xml] $resources = Get-Content -Raw -Encoding UTF8 $resourceFile
    $node = $resources.root.data | Where-Object { $_.name -eq $Name } | Select-Object -First 1

    if ($null -eq $node)
    {
        return $null
    }

    return [string]$node.value
}

# ---------------------------------------------------------------------------------------------
# Process numbers
# ---------------------------------------------------------------------------------------------

function Get-ProcessSample
{
    param([System.Diagnostics.Process] $Process)

    $Process.Refresh()

    $privateWorkingSet = $null

    try
    {
        $counter = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess=$($Process.Id)" -ErrorAction Stop
        $privateWorkingSet = [Math]::Round($counter.WorkingSetPrivate / 1MB, 1)
    }
    catch { }

    return [ordered]@{
        WorkingSetMB        = [Math]::Round($Process.WorkingSet64 / 1MB, 1)
        PrivateWorkingSetMB = $privateWorkingSet
        PrivateBytesMB      = [Math]::Round($Process.PrivateMemorySize64 / 1MB, 1)
        PeakWorkingSetMB    = [Math]::Round($Process.PeakWorkingSet64 / 1MB, 1)
        Handles             = $Process.HandleCount
        Threads             = $Process.Threads.Count
        CpuSeconds          = [Math]::Round($Process.TotalProcessorTime.TotalSeconds, 3)
    }
}

# ---------------------------------------------------------------------------------------------
# Self test
# ---------------------------------------------------------------------------------------------

if ($SelfTest)
{
    if (-not $ConsentGiven)
    {
        Write-Host 'The self test creates a hidden window inside this PowerShell process and writes a test key next to the app''s settings. Nothing was started.'
        Write-Host 'Add -ConsentGiven when the person at the PC has said yes to this run.'
        exit 2
    }

    $failures = 0

    function Assert-That
    {
        param([bool] $Condition, [string] $Message)

        if ($Condition) { Write-Host "  ok    $Message" }
        else { Write-Host "  FAIL  $Message"; $script:failures++ }
    }

    Write-Host 'Statistics'
    $sample = 1..100 | ForEach-Object { [double]$_ }
    Assert-That ((Get-Percentile $sample 50) -eq 50) 'median of 1..100 is 50'
    Assert-That ((Get-Percentile $sample 95) -eq 95) 'P95 of 1..100 is 95'
    Assert-That ((Get-Percentile $sample 99) -eq 99) 'P99 of 1..100 is 99'
    Assert-That ((Get-Median @(5.0)) -eq 5) 'median of one value is that value'
    Assert-That ($null -eq (Get-Median @())) 'median of nothing is null'

    $stats = Get-LatencyStats -Times @(0.0, 10.0, 20.0, 30.0) -Latencies @(1.0, 60.0, 120.0, 2.0) -From 5 -To 25
    Assert-That ($stats.Count -eq 2 -and $stats.Over50 -eq 2 -and $stats.Over100 -eq 1 -and $stats.Max -eq 120) 'phase window picks the right samples'

    Write-Host 'Ping'
    $window = New-Object MessageOnlyWindow
    $ping = New-Object PingRun($window.Handle, $PingIntervalMilliseconds, 2000)
    $ping.Start()
    Start-Sleep -Milliseconds 1000
    $pingStopped = $ping.Stop()
    $window.Close()
    $latencies = $ping.Latencies()
    Assert-That $pingStopped 'the ping thread stops when asked'
    Assert-That ($latencies.Count -ge 20) "got $($latencies.Count) pings in one second"
    Assert-That ($ping.Failures -eq 0) 'no failed pings against an idle window'
    Assert-That ((Get-Median $latencies) -lt 20) "idle median is $([Math]::Round((Get-Median $latencies), 2)) ms"

    Write-Host 'Settings snapshot and restore'
    $testPath = 'Software\Microsoft\Windows MIDI Services\Tools\SequencerBaselineSelfTest-' + [Guid]::NewGuid().ToString('N')
    New-Item -ItemType Directory -Path $OutputFolder -Force | Out-Null
    $testFile = Join-Path $OutputFolder ("selftest-{0}-settings.json" -f (Get-Date).ToString('yyyyMMdd-HHmmss'))
    $missing = Read-Settings $testPath

    if ($missing.Existed -or (Test-Path -LiteralPath $testFile))
    {
        throw 'The self-test output already exists. Nothing there was changed.'
    }

    try
    {
        Assert-That (-not $missing.Existed) 'test key starts missing'

        $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($testPath)
        $key.SetValue('Number', 42, [Microsoft.Win32.RegistryValueKind]::DWord)
        $key.SetValue('Big', [long]1099511627776, [Microsoft.Win32.RegistryValueKind]::QWord)
        $key.SetValue('Text', 'hello', [Microsoft.Win32.RegistryValueKind]::String)
        $key.SetValue('Unexpanded', '%TEMP%\x', [Microsoft.Win32.RegistryValueKind]::ExpandString)
        $key.SetValue('NoLines', [string[]]@(), [Microsoft.Win32.RegistryValueKind]::MultiString)
        $key.SetValue('OneLine', [string[]]@('one'), [Microsoft.Win32.RegistryValueKind]::MultiString)
        $key.SetValue('TwoLines', [string[]]@('one', 'two'), [Microsoft.Win32.RegistryValueKind]::MultiString)
        $key.SetValue('NoBytes', [byte[]]@(), [Microsoft.Win32.RegistryValueKind]::Binary)
        $child = $key.CreateSubKey('Child')
        $child.SetValue('Bytes', [byte[]](1, 2, 3), [Microsoft.Win32.RegistryValueKind]::Binary)
        $grandchild = $child.CreateSubKey('Grandchild')
        $grandchild.SetValue('Deep', 'yes', [Microsoft.Win32.RegistryValueKind]::String)
        $grandchild.Close()
        $child.Close()
        $key.Close()

        $saved = Read-Settings $testPath
        Save-SettingsSnapshot $saved $testFile
        Assert-That (Test-Path -LiteralPath $testFile) 'the snapshot file was written and read back the same'

        $overwritten = $false

        try { Save-SettingsSnapshot $saved $testFile; $overwritten = $true }
        catch { }

        Assert-That (-not $overwritten) 'an existing snapshot file is never overwritten'

        $fromFile = Read-SettingsSnapshot $testFile
        Assert-That ((ConvertTo-SettingsJson $fromFile) -eq (ConvertTo-SettingsJson $saved)) 'the snapshot file holds exactly what was read'

        $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath, $true)
        $key.SetValue('Number', 7, [Microsoft.Win32.RegistryValueKind]::DWord)
        $key.SetValue('Extra', 'x', [Microsoft.Win32.RegistryValueKind]::String)
        $key.SetValue('TwoLines', [string[]]@('changed'), [Microsoft.Win32.RegistryValueKind]::MultiString)
        $key.DeleteValue('OneLine')
        $key.DeleteSubKeyTree('Child')
        $key.CreateSubKey('ExtraChild').Close()
        $key.Close()

        Assert-That (Restore-Settings $fromFile) 'restore from the file reads back the same'

        $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath)
        $options = [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames
        Assert-That ($key.GetValue('Number') -eq 42 -and $key.GetValueKind('Number') -eq 'DWord') 'a number comes back with its kind'
        Assert-That ($key.GetValue('Big') -eq 1099511627776 -and $key.GetValueKind('Big') -eq 'QWord') 'a 64-bit number comes back with its kind'
        Assert-That ($key.GetValue('Unexpanded', $null, $options) -eq '%TEMP%\x' -and $key.GetValueKind('Unexpanded') -eq 'ExpandString') 'expandable text comes back unexpanded'
        Assert-That (@($key.GetValue('NoLines')).Count -eq 0 -and $key.GetValueKind('NoLines') -eq 'MultiString') 'an empty list of lines comes back'
        Assert-That ((@($key.GetValue('OneLine')) -join '|') -eq 'one') 'a list of one line comes back'
        Assert-That ((@($key.GetValue('TwoLines')) -join '|') -eq 'one|two') 'a list of two lines comes back'
        Assert-That ($null -eq $key.GetValue('Extra')) 'a value added later is removed'
        Assert-That (@($key.GetSubKeyNames()) -notcontains 'ExtraChild') 'a key added later is removed'

        $deep = $null
        $bytes = $null
        $childKey = $key.OpenSubKey('Child')

        if ($null -ne $childKey)
        {
            $bytes = $childKey.GetValue('Bytes')
            $grandchildKey = $childKey.OpenSubKey('Grandchild')
            if ($null -ne $grandchildKey) { $deep = $grandchildKey.GetValue('Deep'); $grandchildKey.Close() }
            $childKey.Close()
        }

        $key.Close()
        Assert-That ($null -ne $bytes -and ($bytes -join ',') -eq '1,2,3') 'a deleted child key comes back'
        Assert-That ($deep -eq 'yes') 'its own child key comes back'

        Assert-That (Restore-Settings $missing) 'restoring a missing key reads back the same'
        Assert-That ($null -eq [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath)) 'restoring a missing key deletes it'
    }
    finally
    {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($testPath, $false)

        if (Test-Path -LiteralPath $testFile) { Remove-Item -LiteralPath $testFile }
    }

    Write-Host 'Settings check (made-up settings only)'

    function New-FakeSettings
    {
        param([hashtable] $Values)

        $entries = @()

        foreach ($name in @($Values.Keys | Sort-Object))
        {
            $kind = 'String'
            if ($Values[$name] -is [int]) { $kind = 'DWord' }
            $entries += [pscustomobject]@{ Name = $name; Kind = $kind; Data = [string]$Values[$name] }
        }

        return [pscustomobject]@{ Path = 'fake'; Existed = $true; Tree = [pscustomobject]@{ Values = $entries; Children = @() } }
    }

    function Get-ProblemCount
    {
        param([hashtable] $Values)

        return (Get-SettingsScopeProblems (New-FakeSettings $Values)).Count
    }

    Assert-That ((Get-SettingsScopeProblems ([pscustomobject]@{ Path = 'fake'; Existed = $false; Tree = $null })).Count -eq 0) 'no settings at all is allowed'
    Assert-That ((Get-ProblemCount @{ RemoteControlEnabled = 0; MetronomeEnabled = 1; PlayChords = 1; ClockOutputs = '[]'; TimeCode = '{}'; FollowClock = '{"id":"a","enabled":false}'; TransposeSource = '{"id":"","name":""}' }) -eq 0) 'settings that only reach the synth are allowed'
    Assert-That ((Get-ProblemCount @{ RemoteControlEnabled = 1 }) -eq 1) 'remote control on is refused'
    Assert-That ((Get-ProblemCount @{ MetronomeEnabled = 1; MetronomeEndpointName = 'Drum box' }) -eq 1) 'a metronome on a chosen device is refused'
    Assert-That ((Get-ProblemCount @{ MetronomeEnabled = 0; MetronomeEndpointName = 'Drum box' }) -eq 0) 'a metronome that is off is allowed'
    Assert-That ((Get-ProblemCount @{ ClockOutputs = '[{"id":"a","name":"Out"}]' }) -eq 1) 'a clock output is refused'
    Assert-That ((Get-ProblemCount @{ ClockOutputs = '{"id":"a"}' }) -eq 1) 'clock outputs that are not a list are refused'
    Assert-That ((Get-ProblemCount @{ ClockOutputs = 'not json' }) -eq 1) 'clock outputs that cannot be read are refused'
    Assert-That ((Get-ProblemCount @{ TimeCode = '{"id":"a"}' }) -eq 1) 'time code with a device and no on/off is refused (the app treats it as on)'
    Assert-That ((Get-ProblemCount @{ TimeCode = '{"id":"a","enabled":false}' }) -eq 0) 'time code that is off is allowed'
    Assert-That ((Get-ProblemCount @{ TimeCode = '{"id":"a","Enabled":false}' }) -eq 1) 'a differently cased flag does not turn time code off in the app'
    Assert-That ((Get-ProblemCount @{ FollowClock = '{"id":"a"}' }) -eq 0) 'following a clock with no on/off is allowed (the app treats it as off)'
    Assert-That ((Get-ProblemCount @{ FollowClock = '{"id":"a","enabled":true}' }) -eq 1) 'following a clock that is on is refused'
    Assert-That ((Get-ProblemCount @{ TransposeSource = '{"name":"Keys"}' }) -eq 1) 'a transpose keyboard is refused'
    Assert-That ((Get-ProblemCount @{ TransposeSource = '[1]' }) -eq 1) 'a transpose setting that is not one object is refused'
    Assert-That ((Get-ProblemCount @{ PlayChords = 1; DefaultOutputId = 'x' }) -eq 1) 'play chords to a chosen default output is refused'
    Assert-That ((Get-ProblemCount @{ PlayChords = 0; DefaultOutputId = 'x' }) -eq 0) 'a default output with play chords off is allowed'
    Assert-That ((Get-ProblemCount @{ RemoteControlEnabled = 'yes' }) -eq 1) 'a number setting stored as text is refused'

    Write-Host 'Resources and files'
    $discard = Get-ResourceText 'SaveChangesDiscard'
    Assert-That (-not [string]::IsNullOrEmpty($discard)) "found the Discard button text: '$discard'"
    Assert-That (-not [string]::IsNullOrEmpty((Get-ResourceText 'SampleSequenceName'))) "found the sample name: '$(Get-ResourceText 'SampleSequenceName')'"
    Assert-That (Test-Path $Exe) "the app is built: $Exe"

    Write-Host ''

    if ($failures -eq 0) { Write-Host 'Self test passed.' }
    else { Write-Host "Self test: $failures failure(s)." }

    exit $failures
}

# ---------------------------------------------------------------------------------------------
# A run
# ---------------------------------------------------------------------------------------------

# Asks the app it started to close, answers Discard if it asks about changes, and waits for that
# process to exit. Never force-kills. Returns 'Exited' or 'NotVerified', and adds what happened to $Notes.
function Close-StartedApp
{
    param([System.Diagnostics.Process] $Process, $Root, [System.Collections.Generic.List[string]] $Notes)

    $Process.Refresh()

    if ($Process.HasExited)
    {
        return 'Exited'
    }

    if ($null -eq $Root -and $Process.MainWindowHandle -ne [IntPtr]::Zero)
    {
        try { $Root = [System.Windows.Automation.AutomationElement]::FromHandle($Process.MainWindowHandle) }
        catch { $Notes.Add("Couldn't reach the window through UI Automation: $($_.Exception.Message)") }
    }

    if (-not $Process.CloseMainWindow())
    {
        $Notes.Add("The app's window didn't take the close request.")
    }

    $discardText = Get-ResourceText 'SaveChangesDiscard'
    $closeClock = [System.Diagnostics.Stopwatch]::StartNew()
    $answered = $false

    while (-not $Process.HasExited -and $closeClock.Elapsed.TotalSeconds -lt $CloseTimeoutSeconds)
    {
        if (-not $answered -and $null -ne $Root -and -not [string]::IsNullOrEmpty($discardText))
        {
            try
            {
                $nameCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty, $discardText)
                $button = $Root.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $nameCondition)

                if ($null -ne $button)
                {
                    $invoke = Get-Pattern $button ([System.Windows.Automation.InvokePattern]::Pattern)

                    if ($null -ne $invoke)
                    {
                        $invoke.Invoke()
                        $answered = $true
                        $Notes.Add('Answered Discard.')
                    }
                }
            }
            catch [System.Windows.Automation.ElementNotAvailableException]
            {
                # The window went away while it was being searched. The exit check below covers it.
            }
            catch [System.InvalidOperationException]
            {
                # The button was disabled or went away. Try again on the next pass.
            }
        }

        Start-Sleep -Milliseconds 200
        $Process.Refresh()
    }

    if ($Process.HasExited)
    {
        return 'Exited'
    }

    $Notes.Add("The app didn't exit within $CloseTimeoutSeconds seconds. It was left running.")
    return 'NotVerified'
}

function Invoke-OneRun
{
    param([int] $Number)

    $result = [ordered]@{ Run = $Number; ProcessId = $null; Error = $null }
    $notes = New-Object System.Collections.Generic.List[string]
    $cleanup = [ordered]@{ Playback = 'NotStarted'; Ping = 'NotStarted'; Sliders = 'NotMoved'; Close = 'NotStarted' }
    $process = $null
    $ping = $null
    $root = $null
    $playPattern = $null
    $playRequested = $false
    $sliders = @()
    $slidersMoved = $false
    $measured = $false
    $marks = [ordered]@{}
    $edits = [ordered]@{ MixerSlidersMoved = 0; SliderScope = $null; SliderNames = @(); ScrollSteps = 0; ScrollTarget = $null; UiaErrors = 0 }

    try
    {
        $clock = [System.Diagnostics.Stopwatch]::StartNew()
        $process = Start-Process -FilePath $Exe -ArgumentList '--sample' -PassThru
        $result.ProcessId = $process.Id

        $window = [IntPtr]::Zero
        $windowMs = $null
        $sampleMs = $null

        while ($clock.Elapsed.TotalSeconds -lt $StartupTimeoutSeconds)
        {
            $process.Refresh()

            if ($process.HasExited)
            {
                throw "The app exited during startup (exit code $($process.ExitCode))."
            }

            if ($process.MainWindowHandle -ne [IntPtr]::Zero)
            {
                if ($null -eq $windowMs)
                {
                    $windowMs = [Math]::Round($clock.Elapsed.TotalMilliseconds, 0)
                    $window = $process.MainWindowHandle
                }

                if ($process.MainWindowTitle -like "*$SampleName*")
                {
                    $sampleMs = [Math]::Round($clock.Elapsed.TotalMilliseconds, 0)
                    break
                }
            }

            Start-Sleep -Milliseconds 10
        }

        $result.WindowShownMs = $windowMs
        $result.SampleShownMs = $sampleMs

        if ($null -eq $sampleMs)
        {
            throw "The sample did not appear within $StartupTimeoutSeconds seconds."
        }

        $root = [System.Windows.Automation.AutomationElement]::FromHandle($window)
        $result.CpuSecondsAtSample = [Math]::Round($process.TotalProcessorTime.TotalSeconds, 3)

        # The same window size every time, never maximized.
        if ([SequencerPerfNative]::IsZoomed($window)) { [SequencerPerfNative]::ShowWindow($window, 9) | Out-Null }
        [SequencerPerfNative]::MoveWindow($window, $X, $Y, $Width, $Height, $true) | Out-Null

        Start-Sleep -Seconds $SettleSeconds
        $result.MemoryAfterOpen = Get-ProcessSample $process

        # Ping for the rest of the run.
        $ping = New-Object PingRun($window, $PingIntervalMilliseconds, 2000)
        $ping.Start()
        $cleanup.Ping = 'Running'

        $marks.IdleStart = $ping.ElapsedMilliseconds
        $cpuIdleStart = $process.TotalProcessorTime.TotalSeconds
        Start-Sleep -Seconds $IdleSeconds
        $process.Refresh()
        $marks.IdleEnd = $ping.ElapsedMilliseconds
        $result.IdleCpuPercentOfOneCore = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuIdleStart) / $IdleSeconds * 100, 1)

        $play = Find-ById $root 'PlayButton'

        if ($null -ne $play) { $playPattern = Get-Pattern $play ([System.Windows.Automation.TogglePattern]::Pattern) }

        if ($null -eq $playPattern)
        {
            throw 'Could not find the Play button through UI Automation (AutomationId PlayButton).'
        }

        # Set first: if Toggle throws after the app has started playing, cleanup still stops it.
        $playRequested = $true
        $playPattern.Toggle()
        Start-Sleep -Milliseconds 1500
        $result.PlayStateAfterToggle = [string]$playPattern.Current.ToggleState

        if ($playPattern.Current.ToggleState -ne [System.Windows.Automation.ToggleState]::On)
        {
            throw "Play didn't turn on (it shows $($result.PlayStateAfterToggle))."
        }

        # Playback alone.
        $half = [Math]::Max(1, [int]($PlaySeconds / 2))
        $process.Refresh()
        $cpuPlayStart = $process.TotalProcessorTime.TotalSeconds
        $marks.PlayStart = $ping.ElapsedMilliseconds
        Start-Sleep -Seconds $half
        $process.Refresh()
        $marks.PlayEnd = $ping.ElapsedMilliseconds
        $result.PlayingCpuPercentOfOneCore = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuPlayStart) / $half * 100, 1)

        # Playback with the Mixer open and UI Automation moving its sliders and scrolling.
        $mixerToggle = Find-ById $root 'MixerToggle'
        $mixerPattern = $null

        if ($null -ne $mixerToggle) { $mixerPattern = Get-Pattern $mixerToggle ([System.Windows.Automation.TogglePattern]::Pattern) }

        if ($null -ne $mixerPattern -and $mixerPattern.Current.ToggleState -ne [System.Windows.Automation.ToggleState]::On)
        {
            $mixerPattern.Toggle()
            Start-Sleep -Milliseconds 1000
        }

        # Never substitute unrelated controls if the Mixer isn't exposed through UI Automation.
        $sliderRoot = Find-ById $root 'MixerPanel'
        $edits.SliderScope = 'MixerPanel'

        if ($null -eq $sliderRoot)
        {
            throw 'MixerPanel was not found through UI Automation. No other sliders were substituted.'
        }

        $sliderCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Slider)

        foreach ($candidate in $sliderRoot.FindAll([System.Windows.Automation.TreeScope]::Descendants, $sliderCondition))
        {
            $range = Get-Pattern $candidate ([System.Windows.Automation.RangeValuePattern]::Pattern)

            if ($null -ne $range -and -not $range.Current.IsReadOnly -and $sliders.Count -lt 4)
            {
                $sliders += [pscustomobject]@{ Range = $range; Original = $range.Current.Value }
                $edits.SliderNames += "$($candidate.Current.Name) (id '$($candidate.Current.AutomationId)')"
            }
        }

        if ($sliders.Count -eq 0)
        {
            throw 'No writable Mixer sliders were found through UI Automation.'
        }

        $scroller = $null
        $scrollCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::IsScrollPatternAvailableProperty, $true)
        $biggest = 0.0

        foreach ($candidate in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, $scrollCondition))
        {
            $box = $candidate.Current.BoundingRectangle

            if (-not $box.IsEmpty -and ($box.Width * $box.Height) -gt $biggest)
            {
                $biggest = $box.Width * $box.Height
                $scroller = $candidate
            }
        }

        $scrollPattern = $null

        if ($null -ne $scroller)
        {
            $scrollPattern = Get-Pattern $scroller ([System.Windows.Automation.ScrollPattern]::Pattern)
            $edits.ScrollTarget = "$($scroller.Current.ControlType.ProgrammaticName) '$($scroller.Current.Name)' id '$($scroller.Current.AutomationId)'"
        }

        $process.Refresh()
        $cpuEditStart = $process.TotalProcessorTime.TotalSeconds
        $marks.EditStart = $ping.ElapsedMilliseconds
        $editSeconds = [Math]::Max(1, $PlaySeconds - $half)
        $editClock = [System.Diagnostics.Stopwatch]::StartNew()
        $step = 0

        while ($editClock.Elapsed.TotalSeconds -lt $editSeconds)
        {
            $phase = [Math]::Sin($step / 4.0)

            foreach ($slider in $sliders)
            {
                try
                {
                    $minimum = $slider.Range.Current.Minimum
                    $maximum = $slider.Range.Current.Maximum
                    $slidersMoved = $true
                    $slider.Range.SetValue($minimum + ($maximum - $minimum) * (0.5 + 0.3 * $phase))
                    $edits.MixerSlidersMoved++
                }
                catch { $edits.UiaErrors++; throw }
            }

            if ($null -ne $scrollPattern)
            {
                try
                {
                    $direction = [System.Windows.Automation.ScrollAmount]::SmallDecrement

                    if ($phase -ge 0) { $direction = [System.Windows.Automation.ScrollAmount]::SmallIncrement }

                    if ($scrollPattern.Current.VerticallyScrollable)
                    {
                        $scrollPattern.Scroll([System.Windows.Automation.ScrollAmount]::NoAmount, $direction)
                    }
                    else
                    {
                        $scrollPattern.Scroll($direction, [System.Windows.Automation.ScrollAmount]::NoAmount)
                    }

                    $edits.ScrollSteps++
                }
                catch { $edits.UiaErrors++; throw }
            }

            $step++
            Start-Sleep -Milliseconds 100
        }

        $process.Refresh()
        $marks.EditEnd = $ping.ElapsedMilliseconds
        $result.EditingCpuPercentOfOneCore = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuEditStart) / $editClock.Elapsed.TotalSeconds * 100, 1)
        $result.MemoryAfterPlayback = Get-ProcessSample $process
        $measured = $true
    }
    catch
    {
        $result.Error = $_.Exception.Message
    }
    finally
    {
        # Each step runs on its own and reports on its own, so one failure doesn't hide the others.
        # Nothing here kills the app.

        # 1. Playback. Stop sends the note-offs; only the app can do that.
        try
        {
            if (-not $playRequested)
            {
                $cleanup.Playback = 'NotStarted'
            }
            else
            {
                $process.Refresh()

                if ($process.HasExited)
                {
                    $cleanup.Playback = 'NotVerified'
                    $notes.Add("The app exited on its own while it was playing (exit code $($process.ExitCode)). The script can't tell whether its last notes were ended.")
                }
                else
                {
                    $stopElement = Find-ById $root 'StopButton'
                    $stopPattern = $null

                    if ($null -ne $stopElement) { $stopPattern = Get-Pattern $stopElement ([System.Windows.Automation.InvokePattern]::Pattern) }

                    if ($null -ne $stopPattern)
                    {
                        $stopPattern.Invoke()
                    }
                    elseif ($playPattern.Current.ToggleState -eq [System.Windows.Automation.ToggleState]::On)
                    {
                        $notes.Add('Stop button not found; turned Play off instead.')
                        $playPattern.Toggle()
                    }

                    # Play shows on only while the app is playing (UpdateTransport in MainWindowPlayback.cpp).
                    $stopClock = [System.Diagnostics.Stopwatch]::StartNew()
                    $cleanup.Playback = 'NotVerified'

                    while ($stopClock.Elapsed.TotalSeconds -lt $StopTimeoutSeconds)
                    {
                        if ($playPattern.Current.ToggleState -eq [System.Windows.Automation.ToggleState]::Off)
                        {
                            $cleanup.Playback = 'Stopped'
                            break
                        }

                        Start-Sleep -Milliseconds 100
                    }

                    if ($cleanup.Playback -ne 'Stopped')
                    {
                        $notes.Add("Play still showed on $StopTimeoutSeconds seconds after Stop.")
                    }
                }
            }
        }
        catch
        {
            $cleanup.Playback = 'NotVerified'
            $notes.Add("Stopping playback failed: $($_.Exception.Message)")
        }

        $result.PlayStateAtEnd = $cleanup.Playback

        # 2. The ping thread.
        if ($null -ne $ping)
        {
            try
            {
                $cleanup.Ping = 'NotVerified'

                if ($ping.Stop()) { $cleanup.Ping = 'Stopped' }
                else { $notes.Add("The ping thread didn't finish in time. It can't keep PowerShell open.") }
            }
            catch
            {
                $cleanup.Ping = 'NotVerified'
                $notes.Add("Stopping the ping failed: $($_.Exception.Message)")
            }
        }

        $playbackSafe = $cleanup.Playback -eq 'NotStarted' -or $cleanup.Playback -eq 'Stopped'

        # 3. Mixer sliders back where they were. The changes are discarded when the app closes anyway.
        $slidersRestored = -not $slidersMoved

        try
        {
            if ($slidersMoved)
            {
                $cleanup.Sliders = 'Skipped'

                if ($playbackSafe -and $null -ne $process -and -not $process.HasExited)
                {
                    $restored = 0

                    foreach ($slider in $sliders)
                    {
                        try
                        {
                            $slider.Range.SetValue($slider.Original)
                            if ($slider.Range.Current.Value -ne $slider.Original) { throw 'The slider did not return to its original value.' }
                            $restored++
                        }
                        catch { $notes.Add("Couldn't put a slider back: $($_.Exception.Message)") }
                    }

                    $slidersRestored = $restored -eq $sliders.Count
                    $cleanup.Sliders = "Restored $restored of $($sliders.Count)"
                }
            }
        }
        catch
        {
            $cleanup.Sliders = 'NotVerified'
            $notes.Add("Restoring sliders failed: $($_.Exception.Message)")
        }

        # 4. Close the app this run started, but only once playback is known to be stopped. If it
        # isn't, the app is left running so the person at the PC can stop it from the app.
        if ($null -ne $process)
        {
            try
            {
                $process.Refresh()

                if ($process.HasExited)
                {
                    $cleanup.Close = 'Exited'
                }
                elseif (-not $playbackSafe)
                {
                    $cleanup.Close = 'NotAttempted'
                    $notes.Add('Not closed: playback was not confirmed stopped.')
                }
                else
                {
                    $cleanup.Close = Close-StartedApp $process $root $notes
                }
            }
            catch
            {
                $cleanup.Close = 'NotVerified'
                $notes.Add("Closing the app failed: $($_.Exception.Message)")
            }
        }

        $appExited = $true

        if ($null -ne $process)
        {
            try { $process.Refresh(); $appExited = $process.HasExited }
            catch { $appExited = $false }
        }

        $result.AppExited = $appExited
        $result.LeftRunningProcessId = $null

        if (-not $appExited) { $result.LeftRunningProcessId = $process.Id }
        elseif ($null -ne $process) { try { $result.ExitCode = $process.ExitCode } catch { } }

        $result.CleanupVerified = $playbackSafe -and $appExited -and $slidersRestored -and ($cleanup.Ping -eq 'NotStarted' -or $cleanup.Ping -eq 'Stopped')
        $result.Cleanup = $cleanup
        $result.CleanupNotes = @($notes | ForEach-Object { [string]$_ })
        $result.Edits = $edits
    }

    if ($measured -and $cleanup.Ping -eq 'Stopped')
    {
        try
        {
            $times = $ping.Times()
            $latencies = $ping.Latencies()

            $result.PingFailures = $ping.Failures
            $result.Idle = Get-LatencyStats $times $latencies $marks.IdleStart $marks.IdleEnd
            $result.Playing = Get-LatencyStats $times $latencies $marks.PlayStart $marks.PlayEnd
            $result.PlayingWithMixerAndScroll = Get-LatencyStats $times $latencies $marks.EditStart $marks.EditEnd
        }
        catch { $result.Error = "Computing ping statistics failed: $($_.Exception.Message)" }
    }
    elseif ($measured)
    {
        $result.Error = 'The ping thread did not stop, so its numbers were not used.'
    }

    return $result
}

# ---------------------------------------------------------------------------------------------
# Comparing and summarizing
# ---------------------------------------------------------------------------------------------

function Get-MetricTable
{
    param($Runs)

    $good = @($Runs | Where-Object { -not $_.Error -and $_.CleanupVerified })
    $rows = [ordered]@{}

    $add = {
        param([string] $Name, [scriptblock] $Pick)

        $values = @($good | ForEach-Object { & $Pick $_ } | Where-Object { $null -ne $_ } | ForEach-Object { [double]$_ })

        if ($values.Count -gt 0) { $rows[$Name] = [Math]::Round((Get-Median $values), 2) }
    }

    & $add 'Window shown (ms)' { param($r) $r.WindowShownMs }
    & $add 'Sample shown (ms)' { param($r) $r.SampleShownMs }
    & $add 'Memory after open: working set (MB)' { param($r) $r.MemoryAfterOpen.WorkingSetMB }
    & $add 'Memory after open: private working set (MB)' { param($r) $r.MemoryAfterOpen.PrivateWorkingSetMB }
    & $add 'Memory after open: private bytes (MB)' { param($r) $r.MemoryAfterOpen.PrivateBytesMB }
    & $add 'Handles after open' { param($r) $r.MemoryAfterOpen.Handles }
    & $add 'Threads after open' { param($r) $r.MemoryAfterOpen.Threads }
    & $add 'Idle CPU (% of one core)' { param($r) $r.IdleCpuPercentOfOneCore }
    & $add 'Idle ping median (ms)' { param($r) $r.Idle.P50 }
    & $add 'Idle ping P99 (ms)' { param($r) $r.Idle.P99 }
    & $add 'Playing CPU (% of one core)' { param($r) $r.PlayingCpuPercentOfOneCore }
    & $add 'Playing ping median (ms)' { param($r) $r.Playing.P50 }
    & $add 'Playing ping P95 (ms)' { param($r) $r.Playing.P95 }
    & $add 'Playing ping P99 (ms)' { param($r) $r.Playing.P99 }
    & $add 'Playing ping max (ms)' { param($r) $r.Playing.Max }
    & $add 'Playing pings over 50 ms' { param($r) $r.Playing.Over50 }
    & $add 'Mixer and scroll CPU (% of one core)' { param($r) $r.EditingCpuPercentOfOneCore }
    & $add 'Mixer and scroll ping median (ms)' { param($r) $r.PlayingWithMixerAndScroll.P50 }
    & $add 'Mixer and scroll ping P95 (ms)' { param($r) $r.PlayingWithMixerAndScroll.P95 }
    & $add 'Mixer and scroll ping P99 (ms)' { param($r) $r.PlayingWithMixerAndScroll.P99 }
    & $add 'Mixer and scroll ping max (ms)' { param($r) $r.PlayingWithMixerAndScroll.Max }
    & $add 'Mixer and scroll pings over 50 ms' { param($r) $r.PlayingWithMixerAndScroll.Over50 }
    & $add 'Memory after playback: working set (MB)' { param($r) $r.MemoryAfterPlayback.WorkingSetMB }
    & $add 'Memory after playback: private bytes (MB)' { param($r) $r.MemoryAfterPlayback.PrivateBytesMB }

    return $rows
}

function Show-Comparison
{
    param($Before, $After)

    Write-Host ''
    Write-Host ('{0,-48} {1,12} {2,12} {3,10}' -f 'Metric', 'Before', 'After', 'Change')

    foreach ($name in $After.Keys)
    {
        $old = $Before[$name]
        $new = $After[$name]
        $change = ''

        if ($null -ne $old -and $old -ne 0)
        {
            $change = '{0:+0.#;-0.#;0}%' -f (($new - $old) / $old * 100)
        }

        Write-Host ('{0,-48} {1,12} {2,12} {3,10}' -f $name, $old, $new, $change)
    }
}

function Read-Medians
{
    param([string] $Path)

    $medians = [ordered]@{}
    (Get-Content -Raw $Path | ConvertFrom-Json).Medians.PSObject.Properties | ForEach-Object { $medians[$_.Name] = $_.Value }

    return $medians
}

# ---------------------------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------------------------

$CompareFiles = @($CompareFiles | ForEach-Object { $_ -split ',' } | Where-Object { $_ -ne '' })

if ($CompareFiles.Count -gt 0)
{
    if ($CompareFiles.Count -ne 2)
    {
        throw '-CompareFiles needs exactly two files: the earlier result, then the later result.'
    }

    Show-Comparison (Read-Medians $CompareFiles[0]) (Read-Medians $CompareFiles[1])
    exit 0
}

# Exit codes: 0 done, 2 no consent, 3 preflight refused, 4 a measurement or report failed without
# an unresolved cleanup failure, 5 cleanup wasn't verified or settings weren't put back.

# Checking a different key would not constrain the settings the app actually loads.
if ($SettingsKeyPath -ne 'Software\Microsoft\Windows MIDI Services\Tools\midisequencer')
{
    throw '-SettingsKeyPath must be the Sequencer settings key.'
}

if (-not [string]::IsNullOrEmpty($RestoreSettingsFrom))
{
    if (-not $ConsentGiven)
    {
        Write-Host 'This puts the app''s settings back from a snapshot file. Nothing was changed.'
        Write-Host 'Add -ConsentGiven when the person at the PC has asked for it.'
        exit 2
    }

    $running = Get-RunningSequencers

    if ($running.Count -gt 0)
    {
        Write-Host "Refused: a copy of the Sequencer is running (process $(($running | ForEach-Object { $_.Id }) -join ', ')). It writes its settings when it closes, so it would undo the restore. Ask the person at the PC to close it from the app first."
        exit 3
    }

    $saved = Read-SettingsSnapshot $RestoreSettingsFrom

    if ($saved.Path -ne $SettingsKeyPath)
    {
        Write-Host "Refused: the snapshot is for '$($saved.Path)', not '$SettingsKeyPath'."
        exit 3
    }

    $restored = $false

    try { $restored = Restore-Settings $saved }
    catch { Write-Host "Restoring failed: $($_.Exception.Message)" }

    if ($restored)
    {
        Write-Host "The settings were put back from $RestoreSettingsFrom and checked."
        exit 0
    }

    Write-Host "The settings don't match the snapshot after restoring. Keep $RestoreSettingsFrom and ask the person at the PC what to do."
    exit 5
}

if ($CheckOnly)
{
    if (-not $ConsentGiven)
    {
        Write-Host 'Checking the app settings needs approval for this named action. Nothing was read or launched.'
        exit 2
    }

    $refusals = Get-RunRefusals (Read-Settings $SettingsKeyPath)

    if ($refusals.Count -eq 0)
    {
        Write-Host 'No extra MIDI routes were found in the checked settings. The reviewed sample targets the General MIDI Synth.'
        Write-Host 'This does not verify the build or isolate messages. Refuse the run if routing or concurrent changes cannot be accounted for.'
        Write-Host 'This was a check only. Nothing was launched or changed.'
        exit 0
    }

    Write-Host 'A run would be refused:'
    $refusals | ForEach-Object { Write-Host "  - $_" }
    Write-Host 'This was a check only. Nothing was launched or changed.'
    exit 3
}

else
{
    if (-not $ConsentGiven)
    {
        Write-Host "This script launches the Sequencer once for '$Label'. It opens a Windows MIDI Services session and plays the sample sequence out loud through the General MIDI Synth. Nothing was started."
        Write-Host 'Add -ConsentGiven only after approval for this one named launch. Another launch needs a new invocation and fresh approval.'
        exit 2
    }

    $snapshot = Read-Settings $SettingsKeyPath
    $refusals = Get-RunRefusals $snapshot

    if ($refusals.Count -gt 0)
    {
        Write-Host 'Refused. Nothing was launched or changed:'
        $refusals | ForEach-Object { Write-Host "  - $_" }
        exit 3
    }

    New-Item -ItemType Directory -Path $OutputFolder -Force | Out-Null
    $stamp = (Get-Date).ToString('yyyyMMdd-HHmmss')
    $settingsFile = Join-Path $OutputFolder "$Label-$stamp-settings.json"
    $jsonPath = Join-Path $OutputFolder "$Label-$stamp.json"

    try
    {
        Save-SettingsSnapshot $snapshot $settingsFile
    }
    catch
    {
        Write-Host "Refused: couldn't save and check the settings snapshot ($($_.Exception.Message)). Nothing was launched or changed."
        exit 3
    }

    Write-Host "Settings snapshot: $settingsFile"

    # Real pixels: without this, window sizes are scaled and the placement differs between PCs.
    [SequencerPerfNative]::SetThreadDpiAwarenessContext([IntPtr](-4)) | Out-Null

    $backgroundCpu = $null

    try
    {
        $cpuSamples = Get-Counter '\Processor(_Total)\% Processor Time' -SampleInterval 1 -MaxSamples 3 -ErrorAction Stop |
            ForEach-Object { $_.CounterSamples.CookedValue }
        $backgroundCpu = [Math]::Round(($cpuSamples | Measure-Object -Average).Average, 1)
    }
    catch { }

    if ($null -ne $backgroundCpu -and $backgroundCpu -gt 40)
    {
        Write-Warning "The PC is busy ($backgroundCpu percent CPU). Timings will be noisy; note that in the report."
    }

    $processor = Get-CimInstance Win32_Processor | Select-Object -First 1
    $exeInfo = Get-Item $Exe

    $report = [ordered]@{
        Label                = $Label
        Date                 = (Get-Date).ToString('s')
        Exe                  = $Exe
        ExeLastWriteTime     = $exeInfo.LastWriteTime.ToString('s')
        ExeSizeBytes         = $exeInfo.Length
        Computer             = $env:COMPUTERNAME
        Processor            = $processor.Name
        LogicalCores         = $processor.NumberOfLogicalProcessors
        OperatingSystem      = [System.Environment]::OSVersion.VersionString
        PowerPlan            = ((powercfg /getactivescheme) -join ' ').Trim()
        BackgroundCpuPercent = $backgroundCpu
        WindowSize           = "$Width x $Height at $X,$Y"
        Settings             = [ordered]@{ Runs = 1; IdleSeconds = $IdleSeconds; SettleSeconds = $SettleSeconds; PlaySeconds = $PlaySeconds; PingIntervalMilliseconds = $PingIntervalMilliseconds; StopTimeoutSeconds = $StopTimeoutSeconds; CloseTimeoutSeconds = $CloseTimeoutSeconds }
        SettingsSnapshot     = $settingsFile
        Runs                 = @()
    }

    $stopReason = $null
    $appLeftRunning = $null
    $cleanupUnverified = $false
    $needRestore = $false
    $settingsRestored = $null
    $restoreNote = $null

    try
    {
        if ((ConvertTo-SettingsJson (Read-Settings $SettingsKeyPath)) -ne (ConvertTo-SettingsJson $snapshot))
        {
            throw 'Before launch: the settings no longer match the snapshot.'
        }

        $refusals = Get-RunRefusals $snapshot

        if ($refusals.Count -gt 0)
        {
            throw "Before launch: $($refusals -join ' ')"
        }

        Write-Host "One launch: $Label ..."

        # One approval permits one call. There is deliberately no loop or retry.
        $needRestore = $true
        $cleanupUnverified = $true
        $result = Invoke-OneRun -Number 1
        $report.Runs += $result
        $cleanupUnverified = -not $result.CleanupVerified
        $appLeftRunning = $result.LeftRunningProcessId

        Write-Host ("  playback {0}, ping {1}, sliders {2}, close {3}" -f $result.Cleanup.Playback, $result.Cleanup.Ping, $result.Cleanup.Sliders, $result.Cleanup.Close)

        if (-not $result.CleanupVerified)
        {
            $stopReason = "Cleanup was not verified ($(@($result.CleanupNotes) -join ' '))"
        }
        elseif ($result.Error)
        {
            $stopReason = "The run failed: $($result.Error)"
        }
    }
    catch
    {
        $stopReason = "The script failed: $($_.Exception.Message)"
    }
    finally
    {
        # Settings go back only when no copy of the Sequencer is running, because the app writes
        # them when it closes.
        if ($needRestore)
        {
            try
            {
                $running = Get-RunningSequencers

                if ($null -eq $appLeftRunning -and $running.Count -eq 0)
                {
                    $settingsRestored = Restore-Settings $snapshot

                    if (-not $settingsRestored) { $restoreNote = "The settings don't match the snapshot after restoring." }
                }
                else
                {
                    $settingsRestored = $false
                    $restoreNote = 'Not restored: a copy of the Sequencer is still running and would write its settings when it closes.'
                }
            }
            catch
            {
                $settingsRestored = $false
                $restoreNote = "Checking running apps or restoring settings failed: $($_.Exception.Message)"
            }
        }

        $report.StopReason = $stopReason
        $report.CleanupVerified = -not $cleanupUnverified
        $report.AppLeftRunningProcessId = $appLeftRunning
        $report.SettingsRestored = $settingsRestored
        $report.SettingsRestoreNote = $restoreNote
        $report.RunsAttempted = $report.Runs.Count

        try { $report.Medians = Get-MetricTable $report.Runs }
        catch
        {
            $report.Medians = [ordered]@{}
            $stopReason = "Summarizing the result failed: $($_.Exception.Message)"
            $report.StopReason = $stopReason
        }

        try
        {
            $report | ConvertTo-Json -Depth 10 | Set-Content -Path $jsonPath -Encoding UTF8
            Write-Host ''
            Write-Host "Result: $jsonPath"
        }
        catch
        {
            $stopReason = "Couldn't write the result file: $($_.Exception.Message)"
            Write-Host $stopReason
        }

        if ($cleanupUnverified -or $null -ne $appLeftRunning -or $settingsRestored -eq $false)
        {
            Write-Host ''
            Write-Host 'STOPPED. Ask the person at the PC what to do next. Do not kill the app, send a panic or restart a service.'

            if ($cleanupUnverified -and $report.Runs.Count -gt 0)
            {
                $lastRun = $report.Runs[$report.Runs.Count - 1]
                Write-Host ("  Last run: playback {0}, ping {1}, close {2}." -f $lastRun.Cleanup.Playback, $lastRun.Cleanup.Ping, $lastRun.Cleanup.Close)

                if ($lastRun.Cleanup.Playback -eq 'NotVerified')
                {
                    Write-Host '  Playback was not confirmed stopped. Notes may still be sounding on the General MIDI Synth.'
                }
            }
            elseif ($cleanupUnverified)
            {
                Write-Host '  No cleanup result was returned. App and playback state are unknown; do not start another run.'
            }

            if ($null -ne $appLeftRunning)
            {
                Write-Host "  The Sequencer this script started is still running: process $appLeftRunning. It was left as it is."
            }

            if ($settingsRestored -eq $false)
            {
                Write-Host "  The app's settings were not put back. $restoreNote"
                Write-Host "  The snapshot is $settingsFile."
                Write-Host '  Once the app is closed, and only when the person at the PC asks for it, put them back with:'
                Write-Host "  .\Measure-SequencerBaseline.ps1 -RestoreSettingsFrom `"$settingsFile`" -ConsentGiven"
            }
        }
    }

    if ($null -ne $stopReason)
    {
        Write-Warning $stopReason
    }

    $report.Medians.GetEnumerator() | ForEach-Object { '{0,-48} {1}' -f $_.Key, $_.Value }

    if ($cleanupUnverified -or $null -ne $appLeftRunning -or $settingsRestored -eq $false)
    {
        exit 5
    }

    if ($null -ne $stopReason)
    {
        exit 4
    }
}

if (-not [string]::IsNullOrEmpty($CompareWith) -and $null -ne $report)
{
    Show-Comparison (Read-Medians $CompareWith) $report.Medians
}
