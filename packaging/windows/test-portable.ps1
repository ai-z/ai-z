param(
    [Parameter(Mandatory)][string]$Archive,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference = 'Stop'
$zip = (Resolve-Path -LiteralPath $Archive).Path
$reader = [IO.Compression.ZipFile]::OpenRead($zip)
try {
    foreach ($entry in 'ai-z.exe', 'gui/Aiz.Gui.exe', 'gui/ai-z-gui-core.dll') {
        if (!$reader.GetEntry($entry)) { throw "Missing ZIP entry $entry" }
    }
    if ($reader.Entries.FullName -match '^\.[/\\]') { throw 'The ZIP contains Explorer-incompatible ./ entries' }
} finally {
    $reader.Dispose()
}
if (Test-Path -LiteralPath $Destination) { throw "Extraction directory already exists: $Destination" }
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $Destination)
$gui = Join-Path $Destination 'gui/Aiz.Gui.exe'
$app = Start-Process $gui -WorkingDirectory (Split-Path $gui) -ArgumentList '--smoke' -PassThru -WindowStyle Hidden
if (!$app.WaitForExit(60000)) { $app.Kill(); throw 'Extracted GUI timed out' }
if ($app.ExitCode) { throw "Extracted GUI smoke failed ($($app.ExitCode))" }
& (Join-Path $Destination 'ai-z.exe') dmon --help
if ($LASTEXITCODE) { throw 'Extracted CLI failed' }
