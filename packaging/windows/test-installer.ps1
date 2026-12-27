# Used by CI on a fresh Windows runner with the portable distribution extracted.
param([Parameter(Mandatory)][string]$SourceDir, [Parameter(Mandatory)][string]$TestDir)
$ErrorActionPreference = 'Stop'
$compiler = & "$PSScriptRoot/find-iscc.ps1"
$source = (Resolve-Path -LiteralPath $SourceDir).Path
$stage = (New-Item -ItemType Directory -Force -Path $TestDir).FullName
$install = Join-Path $stage 'installed'
$programs = [Environment]::GetFolderPath('Programs')
$shortcut = Join-Path $programs 'AI-Z.lnk'
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{9A4E9F4C-CC9A-4B58-B7C6-87CE1A0A8D7C}_is1'
if ((Test-Path $install) -or (Test-Path $shortcut) -or (Test-Path $uninstallKey)) {
    throw 'The installer validation runner already contains an AI-Z installation'
}
$shell = New-Object -ComObject WScript.Shell

foreach ($version in '0.0.1', '0.0.2') {
    & $compiler "/DSourceDir=$source" "/DOutputDir=$stage" "/DAppVersion=$version" "/DOutputBaseFilename=setup-$version" "$PSScriptRoot/ai-z.iss"
    if ($LASTEXITCODE) { throw "Compiler failed ($LASTEXITCODE)" }
    $setup = Start-Process "$stage/setup-$version.exe" -ArgumentList @('/VERYSILENT', '/CURRENTUSER', '/NORESTART', "/DIR=`"$install`"") -Wait -PassThru -WindowStyle Hidden
    if ($setup.ExitCode) { throw "Installation failed ($($setup.ExitCode))" }
    $exe = Join-Path $install 'gui/Aiz.Gui.exe'
    $link = $shell.CreateShortcut($shortcut)
    if ($link.TargetPath -ne $exe -or $link.Arguments) { throw 'Incorrect Start menu entry' }
    if ((Get-ItemProperty $uninstallKey).DisplayVersion -ne $version) { throw 'Incorrect installed version' }
    $gui = Start-Process $exe -ArgumentList '--smoke' -Wait -PassThru -WindowStyle Hidden
    if ($gui.ExitCode) { throw "Installed GUI failed ($($gui.ExitCode))" }
    $entries = [Environment]::GetEnvironmentVariable('Path', 'User') -split ';'
    if (@($entries | Where-Object { $_ -eq $install }).Count -ne 1) { throw 'Installed ai-z is missing from PATH or duplicated' }
    & "$install/ai-z.exe" dmon --help
    if ($LASTEXITCODE) { throw 'Installed CLI failed' }
    if ($version -eq '0.0.1') {
        # Exercise replacement of the terminal shortcut used by earlier releases.
        $link.TargetPath = "$env:SystemRoot/System32/cmd.exe"
        $link.Arguments = '/K ai-z.exe'
        $link.Save()
    }
}
$uninstaller = Get-ChildItem -LiteralPath $install -Filter 'unins*.exe' | Select-Object -First 1
$removed = Start-Process $uninstaller.FullName -ArgumentList '/VERYSILENT /NORESTART' -Wait -PassThru -WindowStyle Hidden
if ($removed.ExitCode -or (Test-Path $shortcut) -or (Test-Path "$install/gui/Aiz.Gui.exe")) {
    throw 'Uninstall failed to remove the app and its Start menu entry'
}

if (([Environment]::GetEnvironmentVariable('Path', 'User') -split ';') -contains $install) { throw 'Uninstall left ai-z on PATH' }
