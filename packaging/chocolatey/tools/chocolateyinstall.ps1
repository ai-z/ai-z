$ErrorActionPreference = 'Stop'

$build = Get-ItemPropertyValue -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' -Name CurrentBuildNumber
if ([int]$build -lt 22000) {
    throw 'AI-Z requires Windows 11 (build 22000 or later).'
}

if ((Get-OSArchitectureWidth) -ne 64 -or $env:ChocolateyForceX86 -eq 'true') {
    throw 'AI-Z requires x64 Windows and does not provide a 32-bit build.'
}

$packageArgs = @{
    PackageName    = $env:ChocolateyPackageName
    UnzipLocation  = Split-Path -Parent $MyInvocation.MyCommand.Definition
    Url64bit       = 'https://github.com/ai-z/ai-z/releases/download/v@VERSION@/ai-z-v@VERSION@-windows-x64.zip'
    Checksum64     = '@SHA256@'
    ChecksumType64 = 'sha256'
}

Install-ChocolateyZipPackage @packageArgs

# Only the top-level ai-z.exe is a public terminal entry point.
$gui = Join-Path $packageArgs.UnzipLocation 'gui'
if (Test-Path -LiteralPath $gui) {
    Get-ChildItem -LiteralPath $gui -Recurse -Filter '*.exe' | ForEach-Object {
        New-Item -ItemType File -Path ($_.FullName + '.ignore') -Force | Out-Null
    }
}
