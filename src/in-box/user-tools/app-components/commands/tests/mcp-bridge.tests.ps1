# Copyright (c) Microsoft Corporation and Contributors.
# Licensed under the MIT License.
#requires -Version 7.2

[CmdletBinding()]
param([Parameter(Mandatory)] [string] $BridgePath)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$timeout = [TimeSpan]::FromSeconds(10)
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$appId = 'sequencer-test-' + [guid]::NewGuid().ToString('N')
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$start = [Diagnostics.ProcessStartInfo]::new((Get-Item -LiteralPath $BridgePath).FullName)
$start.ArgumentList.Add('--app')
$start.ArgumentList.Add($appId)
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardInput = $start.RedirectStandardOutput = $start.RedirectStandardError = $true
$start.StandardInputEncoding = $start.StandardOutputEncoding = $utf8

# The fake app has its own pipe. Never connect to a running Sequencer or read its approvals.
$server = [IO.Pipes.NamedPipeServerStream]::new("Microsoft.WindowsMidi.$appId.Mcp.$sid", 'InOut', 1, 'Byte', 'Asynchronous, CurrentUserOnly')
$bridge = $reader = $writer = $null
try {
    $connection = $server.WaitForConnectionAsync()
    $bridge = [Diagnostics.Process]::Start($start)
    $errors = $bridge.StandardError.ReadToEndAsync()
    [void]$connection.WaitAsync($timeout).GetAwaiter().GetResult()
    $reader = [IO.StreamReader]::new($server, $utf8, $false, 1024, $true)
    $writer = [IO.StreamWriter]::new($server, $utf8, 1024, $true)
    $writer.NewLine = "`n"
    $writer.AutoFlush = $true

    $greeting = $reader.ReadLineAsync().WaitAsync($timeout).GetAwaiter().GetResult() | ConvertFrom-Json
    if ($greeting.bridge -ne 1 -or $greeting.host -ne [Environment]::ProcessPath) {
        throw 'The bridge did not identify its client process to the app.'
    }

    $request = '{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"sequence.inspect"}}'
    $bridge.StandardInput.WriteLine($request)
    if ($reader.ReadLineAsync().WaitAsync($timeout).GetAwaiter().GetResult() -cne $request) {
        throw 'The app did not receive the client request unchanged.'
    }

    $reply = '{"jsonrpc":"2.0","id":1,"result":{"content":[{"type":"text","text":"Song ' + [char]0x266A + '"}]}}'
    $writer.WriteLine($reply)
    if ($bridge.StandardOutput.ReadLineAsync().WaitAsync($timeout).GetAwaiter().GetResult() -cne $reply) {
        throw 'The client did not receive the UTF-8 reply unchanged.'
    }

    $remaining = $bridge.StandardOutput.ReadToEndAsync()
    $bridge.StandardInput.Close()
    if (!$bridge.WaitForExit([int]$timeout.TotalMilliseconds)) { throw 'Closing stdin did not stop the bridge.' }
    $diagnostic = $errors.WaitAsync($timeout).GetAwaiter().GetResult()
    if ($bridge.ExitCode -ne 0 -or $diagnostic -or $remaining.WaitAsync($timeout).GetAwaiter().GetResult()) {
        throw "Unexpected bridge output or exit code ($($bridge.ExitCode)): $diagnostic"
    }
    Write-Output 'Passed: bridge greeting, request, UTF-8 reply, and shutdown on stdin close.'
}
finally {
    if ($bridge) {
        if (!$bridge.HasExited) { Stop-Process -Id $bridge.Id -Force }
        $bridge.Dispose()
    }
    if ($writer) { $writer.Dispose() }
    if ($reader) { $reader.Dispose() }
    $server.Dispose()
}
