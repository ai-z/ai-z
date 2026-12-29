# Runs on the disposable Windows desktop used by CI.
param([Parameter(Mandatory)][string]$GuiPath)
$ErrorActionPreference = 'Stop'
Add-Type @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class ContrastTest {
    [StructLayout(LayoutKind.Sequential)]
    public struct Settings { public uint size, flags; public IntPtr scheme; }
    [DllImport("user32", EntryPoint="SystemParametersInfoW", SetLastError=true)]
    private static extern bool SystemParametersInfo(uint action, uint size, ref Settings value, uint flags);
    public static Settings Read() {
        var result = new Settings {size = (uint)Marshal.SizeOf<Settings>()};
        if (!SystemParametersInfo(0x42, result.size, ref result, 0)) throw new Win32Exception();
        return result;
    }
    public static void Set(uint flags) {
        var value = Read();
        value.flags = flags;
        if (!SystemParametersInfo(0x43, value.size, ref value, 2)) throw new Win32Exception();
    }
}
'@
$original = [ContrastTest]::Read().flags
$previous = $env:AI_Z_GUI_TEST_HIGH_CONTRAST
$previousNoGpu = $env:AI_Z_GUI_TEST_NO_GPU
$stdout = [IO.Path]::GetTempFileName()
$stderr = [IO.Path]::GetTempFileName()
try {
    [ContrastTest]::Set($original -bor 1)
    $env:AI_Z_GUI_TEST_HIGH_CONTRAST = '1'
    $env:AI_Z_GUI_TEST_NO_GPU = '1'
    $app = Start-Process (Resolve-Path -LiteralPath $GuiPath).Path -ArgumentList '--ui-smoke' -PassThru -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if (!$app.WaitForExit(90000)) { $app.Kill(); throw 'Contrast theme UI smoke timed out' }
    if ($app.ExitCode) {
        $details = (Get-Content -LiteralPath $stdout -Raw) + (Get-Content -LiteralPath $stderr -Raw)
        throw "Contrast theme UI smoke failed ($($app.ExitCode))`n$details"
    }
} finally {
    $env:AI_Z_GUI_TEST_HIGH_CONTRAST = $previous
    $env:AI_Z_GUI_TEST_NO_GPU = $previousNoGpu
    [ContrastTest]::Set($original)
    Remove-Item -LiteralPath $stdout, $stderr -Force -ErrorAction SilentlyContinue
}
