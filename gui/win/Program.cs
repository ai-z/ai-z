using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using System.Runtime.InteropServices;

namespace Aiz.Gui;

internal static class Program
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern int MessageBoxW(nint window, string text, string caption, uint type);

    [STAThread]
    static int Main(string[] args)
    {
        if (!OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000))
        {
            const string message = "AI-Z requires Windows 11 (build 22000 or later).";
            Console.Error.WriteLine(message);
            if (args.Length == 0) MessageBoxW(0, message, "AI-Z", 0x10);
            return 1;
        }
        if (args is ["--benchmark-worker"]) return Telemetry.RunBenchmarks("basic");
        if (args is ["--benchmark-worker", var category]) return Telemetry.RunBenchmarks(category);
        if (args is ["--smoke"]) return SmokeTest();
        WinRT.ComWrappersSupport.InitializeComWrappers();
        Application.Start(init =>
        {
            SynchronizationContext.SetSynchronizationContext(
                new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread()));
            _ = new App();
        });
        return Environment.ExitCode;
    }

    private static int SmokeTest()
    {
        try
        {
            BenchmarkSessionSmoke.Run().GetAwaiter().GetResult();
            using var engine = Telemetry.Start();
            if (engine.IsInvalid) return 1;
            engine.SetInterval(200);
            var clock = System.Diagnostics.Stopwatch.StartNew();
            int samples = 0;
            while (clock.Elapsed < TimeSpan.FromSeconds(30) && samples < 2)
            {
                if (engine.Read() is { } s)
                {
                    if (s.Error != null || s.TimeMs <= 0 || s.Devices.Any(d => string.IsNullOrEmpty(d.Id) || d.Metrics.Length == 0) ||
                        s.Devices.Select(d => d.Id).Distinct().Count() != s.Devices.Length) return 2;
                    ++samples;
                }
                Thread.Sleep(50);
            }
            foreach (var (screen, id) in new[] { ("Overview", "1"), ("Custom", "4"), ("Inference", "6"), ("MemoryMap", "7") })
            {
                var frame = engine.Dashboard(screen, 1100);
                if (frame.Page != id || frame.Root.Children.Length == 0) return 5;
                // Optional keys are omitted by the native page model.
                if (frame.Title == null || frame.Gpus == null || frame.Tools == null ||
                    frame.Root.Fields == null || frame.Root.Tools == null || frame.Root.Rows == null) return 7;
            }
            if (engine.Dashboard("MemoryMap", 420, "space").Tools[0][0] != "Resume") return 6;
            var first = engine.Processes().Single(p => p.Pid == Environment.ProcessId);
            Thread.Sleep(200);
            var second = engine.Processes().Single(p => p.Pid == Environment.ProcessId);
            return samples == 2 && first.Created.HasValue && first.Created == second.Created && second.Cpu.HasValue ? 0 : 3;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error);
            return 4;
        }
    }
}
