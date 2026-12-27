using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace Aiz.Gui;

internal static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        if (args is ["--benchmark-worker"]) return Telemetry.RunBenchmarks();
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
                    if (s.Error != null || s.TimeMs <= 0 || s.Devices.Any(d => string.IsNullOrEmpty(d.Id)) ||
                        s.Devices.Select(d => d.Id).Distinct().Count() != s.Devices.Length) return 2;
                    ++samples;
                }
                Thread.Sleep(50);
            }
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
