# Measure the unpackaged app through the normal Windows desktop entry point.
param(
    [Parameter(Mandatory)][string]$PublishDir,
    [ValidateRange(10, 86400)][int]$SoakSeconds = 1800,
    [ValidateRange(1, 100)][int]$RestoreCycles = 4,
    [ValidateRange(1, 3600)][int]$MinimizedSeconds = 120
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class AizWindowMeasurement {
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr window, int command);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
}
'@

$exe = (Resolve-Path (Join-Path $PublishDir 'Aiz.Gui.exe')).Path
$clock = [Diagnostics.Stopwatch]::StartNew()
$app = Start-Process -FilePath $exe -WorkingDirectory $PublishDir -PassThru
function Measure-App([int]$Seconds) {
    $app.Refresh()
    $cpu = $app.TotalProcessorTime.TotalSeconds
    $elapsed = [Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds $Seconds
    $app.Refresh()
    if ($app.HasExited) { throw "The desktop app exited during the soak ($($app.ExitCode))" }
    if (!$app.Responding) { throw "The desktop window stopped responding at $($clock.Elapsed)" }
    [pscustomobject]@{
        elapsedSeconds = [math]::Round($clock.Elapsed.TotalSeconds, 1)
        minimized = [AizWindowMeasurement]::IsIconic($app.MainWindowHandle)
        cpuPercent = [math]::Round(100 * ($app.TotalProcessorTime.TotalSeconds - $cpu) /
            ($elapsed.Elapsed.TotalSeconds * [Environment]::ProcessorCount), 2)
        workingSetMiB = [math]::Round($app.WorkingSet64 / 1MB, 1)
        handles = $app.HandleCount
    }
}
$measurementFailed = $false
try {
    $title = $null
    $ram = $null
    $firstPageMs = $null
    $scope = [Windows.Automation.TreeScope]::Descendants
    $idProperty = [Windows.Automation.AutomationElement]::AutomationIdProperty
    while ($clock.Elapsed.TotalSeconds -lt 45) {
        $app.Refresh()
        if ($app.HasExited) { throw "The desktop app exited ($($app.ExitCode))" }
        if ($app.MainWindowHandle -ne [IntPtr]::Zero) {
            $root = [Windows.Automation.AutomationElement]::FromHandle($app.MainWindowHandle)
            $title = $root.FindFirst($scope, [Windows.Automation.PropertyCondition]::new($idProperty, 'PageTitle'))
            if ($title -and $null -eq $firstPageMs) { $firstPageMs = $clock.ElapsedMilliseconds }
            $ram = $root.FindFirst($scope, [Windows.Automation.PropertyCondition]::new($idProperty, 'Ram'))
            if ($ram -and $ram.Current.Name -match '[0-9]') { break }
        }
        Start-Sleep -Milliseconds 100
    }
    if (!$title -or !$ram -or $ram.Current.Name -notmatch '[0-9]') { throw 'No live memory sample' }
    Write-Output "First accessible page $firstPageMs ms. First live memory reading $($clock.ElapsedMilliseconds) ms."
    Measure-App 10
    $window = $app.MainWindowHandle
    for ($cycle = 1; $cycle -le $RestoreCycles; $cycle++) {
        $null = [AizWindowMeasurement]::ShowWindowAsync($window, 6)
        $remaining = if ($cycle -eq $RestoreCycles) { $MinimizedSeconds } else { 2 }
        while ($remaining -gt 0) {
            $period = [math]::Min(30, $remaining)
            Measure-App $period
            if (![AizWindowMeasurement]::IsIconic($window)) { throw "Cycle $cycle failed to minimize" }
            $remaining -= $period
        }
        $null = [AizWindowMeasurement]::ShowWindowAsync($window, 9)
        Measure-App 2
        if ([AizWindowMeasurement]::IsIconic($window)) { throw "Cycle $cycle failed to restore" }
    }
    $remaining = $SoakSeconds
    while ($remaining -gt 0) {
        $period = [math]::Min(30, $remaining)
        Measure-App $period
        $remaining -= $period
    }
} catch {
    $measurementFailed = $true
    throw
} finally {
    $app.Refresh()
    if (!$app.HasExited) {
        $null = $app.CloseMainWindow()
        if (!$app.WaitForExit(10000)) {
            $app.Kill()
            $message = 'The test window did not shut down within 10 seconds and was terminated.'
            if ($measurementFailed) { Write-Warning $message } else { throw $message }
        }
    }
}
