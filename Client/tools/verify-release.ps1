[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [string]$Tag = '',
    [switch]$RequireSignature,
    [switch]$Launch
)
$ErrorActionPreference = 'Stop'
$exe = Get-Item -LiteralPath $Executable
$client = Split-Path $PSScriptRoot -Parent
$cmake = Get-Content (Join-Path $client 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'project\(Chatter VERSION (\d+\.\d+\.\d+) ') { throw 'Cannot read project version.' }
$version = $Matches[1]
[xml]$manifest = Get-Content (Join-Path $client 'res/Chatter.manifest') -Raw
if ($manifest.assembly.assemblyIdentity.version -ne "$version.0" -or
    $exe.VersionInfo.ProductVersion -ne $version -or $exe.VersionInfo.FileVersion -ne "$version.0" -or
    $exe.VersionInfo.ProductName -ne 'Bindly' -or $exe.Name -ne 'Chatter.exe') {
    throw "Inconsistent executable or manifest metadata for Bindly $version."
}
if ($Tag -and $Tag -cne "v$version") { throw "Tag $Tag does not match v$version." }
if ($RequireSignature) {
    $signature = Get-AuthenticodeSignature -LiteralPath $exe.FullName
    if ($signature.Status -ne 'Valid' -or !$signature.TimeStamperCertificate -or $signature.SignatureType -ne 'Authenticode') {
        throw "A trusted, timestamped Authenticode signature is required. Status: $($signature.Status)"
    }
    Write-Host "Verified publisher: $($signature.SignerCertificate.Subject)"
}
Write-Host "Verified Bindly $version build metadata."
if (!$Launch) { return }

# Run only on a disposable Windows account: never open or migrate someone's settings.
$roaming = [Environment]::GetFolderPath('ApplicationData')
if (!$roaming -or (Test-Path "$roaming\Chatter") -or (Test-Path "$roaming\ChatPad")) {
    throw 'The launch gate requires a fresh Windows profile.'
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class LaunchGate {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
}
'@
# Keep disposable launch checks out of usage totals.
$choice = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Bindly\usage-consent.txt'
if (Test-Path $choice) { throw 'The launch gate requires a fresh analytics preference.' }
[void][IO.Directory]::CreateDirectory((Split-Path $choice -Parent))
[IO.File]::WriteAllText($choice, 'disabled')
$process = Start-Process -FilePath $exe.FullName -WorkingDirectory $exe.DirectoryName -PassThru
try {
    if (!$process.WaitForInputIdle(20000)) { throw 'Desktop did not initialize.' }
    $process.Refresh()
    $hwnd = $process.MainWindowHandle
    $name = New-Object Text.StringBuilder 128
    [void][LaunchGate]::GetClassName($hwnd, $name, $name.Capacity)
    if ($name.ToString() -ne 'Chatter.MainWindow') { throw "Expected first-run window, got $name." }
    if (![LaunchGate]::PostMessage($hwnd, 0x16, [IntPtr]1, [IntPtr]::Zero) -or
        !$process.WaitForExit(30000) -or $process.ExitCode -ne 0) { throw 'Unclean shutdown.' }
    $config = Get-Content "$roaming\Chatter\config.json" -Raw | ConvertFrom-Json
    if ($config.settings.firstRun -ne $true) { throw 'Interrupted setup was not retained.' }
    Write-Host 'Clean Windows startup and shutdown verified.'
} finally {
    if (!$process.HasExited) { $process.Kill() }
    $process.Dispose()
    Remove-Item -LiteralPath $choice
}
