param(
    [Parameter(Mandatory)][string]$BuildDir,
    [Parameter(Mandatory)][string]$InstallPrefix,
    [Parameter(Mandatory)][string]$Archive
)
$ErrorActionPreference = 'Stop'
$prefix = [IO.Path]::GetFullPath($InstallPrefix)
$zip = [IO.Path]::GetFullPath($Archive)
if (Test-Path -LiteralPath $prefix) { throw "Staging requires a fresh install directory: $prefix" }
cmake --install $BuildDir --config Release --prefix $prefix
if ($LASTEXITCODE) { throw "CMake install failed ($LASTEXITCODE)" }

$stage = Join-Path $prefix 'bin'
Copy-Item (Join-Path $BuildDir 'Release/*.dll') -Destination $stage
foreach ($file in 'ai-z.exe', 'msvcp140.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
    if (!(Test-Path -LiteralPath (Join-Path $stage $file) -PathType Leaf)) { throw "Missing portable file: $file" }
}
Copy-Item (Join-Path $BuildDir 'vcpkg_installed/x64-windows/share/curl/copyright') (Join-Path $stage 'LICENSE-libcurl')
Copy-Item LICENSE, README.md -Destination $stage
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $false)
