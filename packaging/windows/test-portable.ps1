param(
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$TestLauncher,
    [switch]$LegacyCli,
    [string]$ExpectedVersion
)
$ErrorActionPreference = 'Stop'
$zip = (Resolve-Path -LiteralPath $Archive).Path
$reader = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    $required = @('ai-z.exe')
    if (!$LegacyCli) { $required += 'gui/Aiz.Gui.exe', 'gui/ai-z-gui-core.dll' }
    foreach ($entry in $required) {
        if (!$reader.GetEntry($entry)) { throw "Missing ZIP entry $entry" }
    }
    if ($reader.Entries.FullName -match '^\.[/\\]') { throw 'The ZIP contains Explorer-incompatible ./ entries' }
} finally {
    $reader.Dispose()
}
if (Test-Path -LiteralPath $Destination) { throw "Extraction directory already exists: $Destination" }
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $Destination)
$cli = (Resolve-Path -LiteralPath (Join-Path $Destination 'ai-z.exe')).Path
if ($LegacyCli) {
    $version = & $cli --version
    if ($LASTEXITCODE -or ($ExpectedVersion -and (($version -join ' ') -notmatch [regex]::Escape($ExpectedVersion)))) {
        throw "Extracted legacy CLI returned version '$version' (expected '$ExpectedVersion')"
    }
    return
}
$gui = Join-Path $Destination 'gui/Aiz.Gui.exe'
$app = Start-Process $gui -WorkingDirectory (Split-Path $gui) -ArgumentList '--smoke' -PassThru -WindowStyle Hidden
if (!$app.WaitForExit(60000)) { $app.Kill(); throw 'Extracted GUI timed out' }
if ($app.ExitCode) { throw "Extracted GUI smoke failed ($($app.ExitCode))" }
foreach ($command in 'dmon', 'benchmark') {
    & $cli $command --help
    if ($LASTEXITCODE) { throw "Extracted ai-z $command failed" }
}

if ($TestLauncher) {
    # Leave other AI-Z instances alone, even on a developer desktop.
    $launcher = Start-Process $cli -WorkingDirectory ([IO.Path]::GetTempPath()) -PassThru -WindowStyle Hidden
    if (!$launcher.WaitForExit(10000) -or $launcher.ExitCode) { throw 'Bare ai-z failed to launch the GUI' }
    $expected = (Resolve-Path -LiteralPath $gui).Path
    $child = Get-CimInstance Win32_Process -Filter "ParentProcessId=$($launcher.Id) AND Name='Aiz.Gui.exe'" |
        Where-Object { $_.ExecutablePath -eq $expected } | Select-Object -First 1
    if (!$child) { throw 'Bare ai-z did not open the packaged GUI' }
    $window = Get-Process -Id $child.ProcessId
    try {
        $deadline = [DateTime]::UtcNow.AddSeconds(45)
        while (!$window.HasExited -and !$window.MainWindowHandle -and [DateTime]::UtcNow -lt $deadline) {
            Start-Sleep -Milliseconds 200
            $window.Refresh()
        }
        if ($window.HasExited -or !$window.MainWindowHandle) { throw 'The GUI did not show a window' }
    } finally {
        if (!$window.HasExited) {
            [void]$window.CloseMainWindow()
            if (!$window.WaitForExit(10000)) { $window.Kill() }
        }
    }
}
