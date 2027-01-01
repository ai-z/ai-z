using System.Diagnostics;
using System.Text;
using System.Text.Json;

namespace Aiz.Gui;

internal sealed record BenchmarkProgress(int Index, int Total, string Device, string Test);
internal sealed record LoadedReport(string Path, BenchmarkReport Report);

internal sealed class BenchmarkSession(string directory, string executable)
{
    private readonly object state = new();
    private CancellationTokenSource? cancellation;
    internal bool Running { get { lock (state) return cancellation != null; } }
    internal void Cancel() { lock (state) cancellation?.Cancel(); }

    internal static Task<LoadedReport> LoadAsync(string path) =>
        Task.Run(() => new LoadedReport(path, BenchmarkReport.Read(path)));

    private string CategoryDirectory(string category) => category switch
    {
        "basic" => directory,
        "inference" or "memory" or "projections" or "streaming" or "attention" or "blocks" => Path.Combine(directory, category),
        _ => throw new ArgumentOutOfRangeException(nameof(category))
    };

    internal Task<LoadedReport?> LoadLatestAsync(string category = "basic") => Task.Run(() =>
    {
        string root = CategoryDirectory(category);
        if (!Directory.Exists(root)) return null;
        var file = Directory.EnumerateDirectories(root)
            .Where(d => !Path.GetFileName(d).StartsWith(".pending-", StringComparison.Ordinal))
            .SelectMany(d => Directory.EnumerateFiles(d, "ai-z-bench-*"))
            .Where(f => Path.GetExtension(f) == ".json" ||
                        (Path.GetExtension(f) == ".html" && !File.Exists(Path.ChangeExtension(f, ".json"))))
            .MaxBy(File.GetLastWriteTimeUtc);
        return file == null ? null : new LoadedReport(file, BenchmarkReport.Read(file));
    });

    internal async Task<LoadedReport> RunAsync(IProgress<BenchmarkProgress> progress, string category = "basic")
    {
        string root = CategoryDirectory(category);
        using var source = new CancellationTokenSource();
        lock (state)
        {
            if (cancellation != null) throw new InvalidOperationException("A benchmark is already running.");
            cancellation = source;
        }
        string id = Guid.NewGuid().ToString("N");
        string staging = Path.Combine(root, ".pending-" + id);
        string completed = Path.Combine(root, id);
        try
        {
            Directory.CreateDirectory(staging);
            var start = new ProcessStartInfo(executable)
            {
                UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = staging,
                RedirectStandardOutput = true, StandardOutputEncoding = Encoding.UTF8
            };
            start.ArgumentList.Add("--benchmark-worker");
            start.ArgumentList.Add(category);
            using (var worker = Process.Start(start) ?? throw new IOException("Could not start the benchmark worker."))
            {
                void Stop()
                {
                    try { if (!worker.HasExited) worker.Kill(); }
                    catch (InvalidOperationException) { } // Exit raced with cancellation.
                }
                using var registration = source.Token.Register(Stop);
                try
                {
                    const string prefix = "AI-Z-BENCH ";
                    while (await worker.StandardOutput.ReadLineAsync().ConfigureAwait(false) is string line)
                    {
                        if (!line.StartsWith(prefix, StringComparison.Ordinal)) continue;
                        var step = JsonSerializer.Deserialize<BenchmarkProgress>(line[prefix.Length..], JsonSerializerOptions.Web);
                        if (step != null) progress.Report(step);
                    }
                    await worker.WaitForExitAsync().ConfigureAwait(false);
                    source.Token.ThrowIfCancellationRequested();
                    if (worker.ExitCode != 0) throw new IOException(string.Format(Strings.Get("SuiteFailed"), worker.ExitCode));
                }
                finally
                {
                    Stop();
                    await worker.WaitForExitAsync().ConfigureAwait(false);
                }
            }
            string path = Directory.EnumerateFiles(staging, "ai-z-bench-*.json").Single();
            var loaded = await LoadAsync(path).ConfigureAwait(false);
            source.Token.ThrowIfCancellationRequested();
            Directory.Move(staging, completed);
            return loaded with { Path = Path.Combine(completed, Path.GetFileName(path)) };
        }
        finally
        {
            lock (state) cancellation = null;
            if (Directory.Exists(staging)) Directory.Delete(staging, recursive: true);
        }
    }
}
