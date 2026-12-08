<#
.SYNOPSIS
Measures how the Windows MIDI Sequencer starts, how much memory it uses, and how well its window keeps up while a song plays.

.DESCRIPTION
This script launches the Sequencer, so it needs the person at the PC to agree before each run. Read performance-baseline.md in this folder first.

For each run it:
  1. Starts the app with the sample sequence and times how long the window, then the sample, takes to appear.
  2. Waits for things to settle and records memory, handles and threads.
  3. Pings the window's thread about every 20 ms for the whole run. A ping is a WM_NULL message sent with SendMessageTimeout. It
     measures how long the window's message loop takes to answer, which is how long the screen would be stuck. A ping does not
     use the keyboard, the mouse or the foreground window.
  4. Presses Play through UI Automation, then (second half of playback) opens the MIDI Mixer, moves a few Mixer sliders and scrolls the
     biggest scrollable area through UI Automation patterns. This does not use the keyboard or the mouse either.
  5. Stops playback, closes the app (discarding the changes it made) and puts the app's saved settings back the way they were.

The sample plays to the General MIDI Synth, so it is audible for about -PlaySeconds seconds per run.

Drawing notes and pointer-only gestures cannot be measured without taking the mouse, so they are not part of this script.

.PARAMETER Label
A short name for the result, for example baseline-423fe43.

.PARAMETER ConsentGiven
Required to launch the app. Without it the script stops before starting anything. Add it only when the person at the PC has said yes to this specific run.

.PARAMETER SelfTest
Tests the helpers (statistics, the ping, the settings snapshot, reading the resource file) without launching the app. It creates a hidden message-only window inside the PowerShell process to test the ping, so it needs -ConsentGiven too.

.PARAMETER CompareWith
Path to an earlier result .json file. Runs the app as usual, then prints the medians of both side by side.

.PARAMETER CompareFiles
Two result .json files (before, then after). Prints their medians side by side without launching the app.

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -SelfTest -ConsentGiven
.EXAMPLE
.\Measure-SequencerBaseline.ps1 -Label baseline-423fe43 -ConsentGiven

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -Label after-step-4 -ConsentGiven -CompareWith C:\Temp\SequencerBaseline\baseline-423fe43.json

.EXAMPLE
.\Measure-SequencerBaseline.ps1 -CompareFiles before.json, after.json
#>
[CmdletBinding()]
param(
    [string] $Label = 'baseline',
    [string] $Exe = '',
    [string] $OutputFolder = (Join-Path $env:TEMP 'SequencerBaseline'),
    [int] $Runs = 3,
    [int] $IdleSeconds = 5,
    [int] $SettleSeconds = 5,
    [int] $PlaySeconds = 20,
    [int] $StartupTimeoutSeconds = 60,
    [int] $PingIntervalMilliseconds = 20,
    [int] $X = 100,
    [int] $Y = 100,
    [int] $Width = 1240,
    [int] $Height = 900,
    [string] $SampleName = 'Night Drive Sketch',
    [string] $SettingsKeyPath = 'Software\Microsoft\Windows MIDI Services\Tools\midisequencer',
    [string] $CompareWith = '',
    [string[]] $CompareFiles = @(),
    [switch] $ConsentGiven,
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

    public void Stop()
    {
        m_stop = true;

        if (m_thread != null)
        {
            m_thread.Join();
            m_thread = null;
        }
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

function Get-KeyTree
{
    param([Microsoft.Win32.RegistryKey] $Key)

    $values = @()

    foreach ($name in $Key.GetValueNames())
    {
        $values += [pscustomobject]@{
            Name = $name
            Kind = $Key.GetValueKind($name)
            Data = $Key.GetValue($name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        }
    }

    $children = @{}

    foreach ($child in $Key.GetSubKeyNames())
    {
        $opened = $Key.OpenSubKey($child)

        try { $children[$child] = Get-KeyTree $opened }
        finally { $opened.Close() }
    }

    return [pscustomobject]@{ Values = $values; Children = $children }
}

function Set-KeyTree
{
    param([Microsoft.Win32.RegistryKey] $Key, $Tree)

    foreach ($value in $Tree.Values)
    {
        $Key.SetValue($value.Name, $value.Data, $value.Kind)
    }

    foreach ($name in $Tree.Children.Keys)
    {
        $child = $Key.CreateSubKey($name)

        try { Set-KeyTree $child $Tree.Children[$name] }
        finally { $child.Close() }
    }
}

function Save-Settings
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

function Restore-Settings
{
    param($Snapshot)

    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($Snapshot.Path, $false)

    if (-not $Snapshot.Existed)
    {
        return
    }

    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($Snapshot.Path)

    try { Set-KeyTree $key $Snapshot.Tree }
    finally { $key.Close() }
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
        Write-Host 'The self test creates a hidden window inside this PowerShell process. Nothing was started.'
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
    $ping.Stop()
    $window.Close()
    $latencies = $ping.Latencies()
    Assert-That ($latencies.Count -ge 20) "got $($latencies.Count) pings in one second"
    Assert-That ($ping.Failures -eq 0) 'no failed pings against an idle window'
    Assert-That ((Get-Median $latencies) -lt 20) "idle median is $([Math]::Round((Get-Median $latencies), 2)) ms"

    Write-Host 'Settings snapshot'
    $testPath = 'Software\Microsoft\Windows MIDI Services\Tools\SequencerBaselineSelfTest'
    [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($testPath, $false)
    $before = Save-Settings $testPath
    Assert-That (-not $before.Existed) 'test key starts missing'

    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($testPath)
    $key.SetValue('Number', 42, [Microsoft.Win32.RegistryValueKind]::DWord)
    $key.SetValue('Text', 'hello', [Microsoft.Win32.RegistryValueKind]::String)
    $child = $key.CreateSubKey('Child')
    $child.SetValue('Bytes', [byte[]](1, 2, 3), [Microsoft.Win32.RegistryValueKind]::Binary)
    $child.Close()
    $key.Close()

    $saved = Save-Settings $testPath

    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath, $true)
    $key.SetValue('Number', 7, [Microsoft.Win32.RegistryValueKind]::DWord)
    $key.SetValue('Extra', 'x', [Microsoft.Win32.RegistryValueKind]::String)
    $key.Close()

    Restore-Settings $saved
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath)
    $bytes = $null

    if ($null -ne $key)
    {
        $childKey = $key.OpenSubKey('Child')
        if ($null -ne $childKey) { $bytes = $childKey.GetValue('Bytes'); $childKey.Close() }
    }

    Assert-That ($null -ne $key -and $key.GetValue('Number') -eq 42 -and $key.GetValue('Text') -eq 'hello' -and $null -eq $key.GetValue('Extra')) 'restore brings back values and removes new ones'
    Assert-That ($null -ne $bytes -and ($bytes -join ',') -eq '1,2,3') 'restore brings back a child key'

    if ($null -ne $key) { $key.Close() }

    Restore-Settings $before
    Assert-That ($null -eq [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testPath)) 'restoring a missing key deletes it'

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

function Invoke-OneRun
{
    param([int] $Number)

    $result = [ordered]@{ Run = $Number }
    $process = $null
    $ping = $null

    try
    {
        $clock = [System.Diagnostics.Stopwatch]::StartNew()
        $process = Start-Process -FilePath $Exe -ArgumentList '--sample' -PassThru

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

        $result.CpuSecondsAtSample = [Math]::Round($process.TotalProcessorTime.TotalSeconds, 3)

        # The same window size every time, never maximized.
        if ([SequencerPerfNative]::IsZoomed($window)) { [SequencerPerfNative]::ShowWindow($window, 9) | Out-Null }
        [SequencerPerfNative]::MoveWindow($window, $X, $Y, $Width, $Height, $true) | Out-Null

        Start-Sleep -Seconds $SettleSeconds
        $result.MemoryAfterOpen = Get-ProcessSample $process

        # Ping for the rest of the run.
        $ping = New-Object PingRun($window, $PingIntervalMilliseconds, 2000)
        $ping.Start()

        $marks = [ordered]@{}
        $marks.IdleStart = $ping.ElapsedMilliseconds
        $cpuIdleStart = $process.TotalProcessorTime.TotalSeconds
        Start-Sleep -Seconds $IdleSeconds
        $process.Refresh()
        $marks.IdleEnd = $ping.ElapsedMilliseconds
        $result.IdleCpuPercentOfOneCore = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuIdleStart) / $IdleSeconds * 100, 1)

        $root = [System.Windows.Automation.AutomationElement]::FromHandle($window)
        $play = Find-ById $root 'PlayButton'
        $playPattern = if ($null -ne $play) { Get-Pattern $play ([System.Windows.Automation.TogglePattern]::Pattern) } else { $null }

        if ($null -eq $playPattern)
        {
            throw 'Could not find the Play button through UI Automation (AutomationId PlayButton).'
        }

        $playPattern.Toggle()
        Start-Sleep -Milliseconds 1500
        $result.PlayStateAfterToggle = [string]$playPattern.Current.ToggleState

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
        $edits = [ordered]@{ MixerSlidersMoved = 0; ScrollSteps = 0; ScrollTarget = $null; UiaErrors = 0 }
        $mixerToggle = Find-ById $root 'MixerToggle'
        $mixerPattern = if ($null -ne $mixerToggle) { Get-Pattern $mixerToggle ([System.Windows.Automation.TogglePattern]::Pattern) } else { $null }

        if ($null -ne $mixerPattern -and $mixerPattern.Current.ToggleState -ne [System.Windows.Automation.ToggleState]::On)
        {
            $mixerPattern.Toggle()
            Start-Sleep -Milliseconds 1000
        }

        $sliders = @()
        $sliderCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ControlTypeProperty, [System.Windows.Automation.ControlType]::Slider)

        foreach ($candidate in $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, $sliderCondition))
        {
            $range = Get-Pattern $candidate ([System.Windows.Automation.RangeValuePattern]::Pattern)

            if ($null -ne $range -and -not $range.Current.IsReadOnly -and $sliders.Count -lt 4)
            {
                $sliders += [pscustomobject]@{ Range = $range; Original = $range.Current.Value }
            }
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
                    $slider.Range.SetValue($minimum + ($maximum - $minimum) * (0.5 + 0.3 * $phase))
                    $edits.MixerSlidersMoved++
                }
                catch { $edits.UiaErrors++ }
            }

            if ($null -ne $scrollPattern)
            {
                try
                {
                    $direction = if ($phase -ge 0) { [System.Windows.Automation.ScrollAmount]::SmallIncrement } else { [System.Windows.Automation.ScrollAmount]::SmallDecrement }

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
                catch { $edits.UiaErrors++ }
            }

            $step++
            Start-Sleep -Milliseconds 100
        }

        $process.Refresh()
        $marks.EditEnd = $ping.ElapsedMilliseconds
        $result.EditingCpuPercentOfOneCore = [Math]::Round(($process.TotalProcessorTime.TotalSeconds - $cpuEditStart) / $editClock.Elapsed.TotalSeconds * 100, 1)

        foreach ($slider in $sliders)
        {
            try { $slider.Range.SetValue($slider.Original) } catch { }
        }

        $result.MemoryAfterPlayback = Get-ProcessSample $process

        # Stop playback.
        $stop = Find-ById $root 'StopButton'
        $stopPattern = if ($null -ne $stop) { Get-Pattern $stop ([System.Windows.Automation.InvokePattern]::Pattern) } else { $null }

        if ($null -ne $stopPattern) { $stopPattern.Invoke() }
        elseif ($playPattern.Current.ToggleState -eq [System.Windows.Automation.ToggleState]::On) { $playPattern.Toggle() }

        Start-Sleep -Milliseconds 500
        $result.PlayStateAtEnd = [string]$playPattern.Current.ToggleState

        $ping.Stop()

        $times = $ping.Times()
        $latencies = $ping.Latencies()

        $result.PingFailures = $ping.Failures
        $result.Idle = Get-LatencyStats $times $latencies $marks.IdleStart $marks.IdleEnd
        $result.Playing = Get-LatencyStats $times $latencies $marks.PlayStart $marks.PlayEnd
        $result.PlayingWithMixerAndScroll = Get-LatencyStats $times $latencies $marks.EditStart $marks.EditEnd
        $result.Edits = $edits

        # Close the app, discarding the changes the sliders made.
        $process.CloseMainWindow() | Out-Null
        $discardText = Get-ResourceText 'SaveChangesDiscard'
        $closeClock = [System.Diagnostics.Stopwatch]::StartNew()
        $answered = $false

        while (-not $process.HasExited -and $closeClock.Elapsed.TotalSeconds -lt 15)
        {
            if (-not $answered -and -not [string]::IsNullOrEmpty($discardText))
            {
                $nameCondition = New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::NameProperty, $discardText)
                $button = $root.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $nameCondition)

                if ($null -ne $button)
                {
                    $invoke = Get-Pattern $button ([System.Windows.Automation.InvokePattern]::Pattern)

                    if ($null -ne $invoke) { $invoke.Invoke(); $answered = $true }
                }
            }

            Start-Sleep -Milliseconds 200
            $process.Refresh()
        }

        $result.ClosedCleanly = $process.HasExited
        $result.DiscardAnswered = $answered
    }
    catch
    {
        $result.Error = $_.Exception.Message
    }
    finally
    {
        if ($null -ne $ping) { $ping.Stop() }

        if ($null -ne $process -and -not $process.HasExited)
        {
            $result.KilledAtEnd = $true
            Stop-Process -Id $process.Id -Force
        }
    }

    return $result
}

# ---------------------------------------------------------------------------------------------
# Comparing and summarizing
# ---------------------------------------------------------------------------------------------

function Get-MetricTable
{
    param($Runs)

    $good = @($Runs | Where-Object { -not $_.Error })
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

if ($Runs -gt 0)
{
    if (-not $ConsentGiven)
    {
        Write-Host "This script launches the Sequencer $Runs time(s) and plays the sample sequence out loud. Nothing was started."
        Write-Host 'Add -ConsentGiven when the person at the PC has said yes to this run.'
        exit 2
    }

    if (-not (Test-Path $Exe))
    {
        throw "The app isn't built: $Exe"
    }

    if (Get-Process -Name midisequencer -ErrorAction SilentlyContinue)
    {
        throw 'A copy of the Sequencer is already running. Close it first. This script never closes an app it did not start.'
    }

    # Real pixels: without this, window sizes are scaled and the placement differs between PCs.
    [SequencerPerfNative]::SetThreadDpiAwarenessContext([IntPtr](-4)) | Out-Null

    New-Item -ItemType Directory -Path $OutputFolder -Force | Out-Null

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
        Label            = $Label
        Date             = (Get-Date).ToString('s')
        Exe              = $Exe
        ExeLastWriteTime = $exeInfo.LastWriteTime.ToString('s')
        ExeSizeBytes     = $exeInfo.Length
        Computer         = $env:COMPUTERNAME
        Processor        = $processor.Name
        LogicalCores     = $processor.NumberOfLogicalProcessors
        OperatingSystem  = [System.Environment]::OSVersion.VersionString
        PowerPlan        = ((powercfg /getactivescheme) -join ' ').Trim()
        BackgroundCpuPercent = $backgroundCpu
        WindowSize       = "$Width x $Height at $X,$Y"
        Settings         = [ordered]@{ Runs = $Runs; IdleSeconds = $IdleSeconds; SettleSeconds = $SettleSeconds; PlaySeconds = $PlaySeconds; PingIntervalMilliseconds = $PingIntervalMilliseconds }
        Runs             = @()
    }

    $snapshot = Save-Settings $SettingsKeyPath

    try
    {
        for ($run = 1; $run -le $Runs; $run++)
        {
            Write-Host "Run $run of $Runs ..."
            $report.Runs += Invoke-OneRun -Number $run

            # Every run starts from the settings the app had before the first run.
            Restore-Settings $snapshot
        }
    }
    finally
    {
        Restore-Settings $snapshot
    }

    $report.Medians = Get-MetricTable $report.Runs

    $stamp = (Get-Date).ToString('yyyyMMdd-HHmmss')
    $jsonPath = Join-Path $OutputFolder "$Label-$stamp.json"
    $report | ConvertTo-Json -Depth 8 | Set-Content -Path $jsonPath -Encoding UTF8

    Write-Host ''
    Write-Host "Result: $jsonPath"
    $failed = @($report.Runs | Where-Object { $_.Error })

    if ($failed.Count -gt 0)
    {
        Write-Warning "$($failed.Count) run(s) had a problem: $(($failed | ForEach-Object { $_.Error }) -join '; ')"
    }

    $report.Medians.GetEnumerator() | ForEach-Object { '{0,-48} {1}' -f $_.Key, $_.Value }
}

if (-not [string]::IsNullOrEmpty($CompareWith) -and $null -ne $report)
{
    Show-Comparison (Read-Medians $CompareWith) $report.Medians
}
