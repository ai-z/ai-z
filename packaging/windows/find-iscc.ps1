$command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
if ($command) { return $command.Source }
foreach ($root in $env:ProgramFiles, ${env:ProgramFiles(x86)}, "$env:LOCALAPPDATA/Programs") {
    foreach ($version in 7, 6) {
        $path = Join-Path $root "Inno Setup $version/ISCC.exe"
        if (Test-Path -LiteralPath $path -PathType Leaf) { return $path }
    }
}
throw 'Inno Setup compiler ISCC.exe was not found'
