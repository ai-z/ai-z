using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.Storage.Pickers;

namespace Aiz.Gui;

public sealed partial class MainWindow
{
    private string activePage = "Performance";
    private string endpoint = "";
    private bool readingProcesses, readingInference, readingHardware;
    private long nextProcesses, nextInference;
    private readonly Dictionary<string, Button> overviewButtons = new();
    private TextBlock? systemSummary;

    private void Navigate(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (args.SelectedItemContainer?.Tag is not string page || PerformancePage is null) return;
        activePage = page;
        PageTitle.Text = Strings.Get(page);
        foreach (var (key, view) in new (string, FrameworkElement)[] {
            ("Overview", OverviewPage), ("Performance", PerformancePage), ("Processes", ProcessesPage),
            ("Inference", InferencePage), ("Hardware", HardwarePage), ("Benchmarks", BenchmarksPage) })
            view.Visibility = page == key ? Visibility.Visible : Visibility.Collapsed;
        Speed.Visibility = page is "Overview" or "Performance" or "Processes" ? Visibility.Visible : Visibility.Collapsed;
        if (page == "Hardware" && HardwareInfo.Text.Length == 0) ReadHardware();
        if (page == "Benchmarks" && !checkedReports) LoadLastReport();
        if (page == "Performance") RefreshDetails();
        if (page == "Overview" && latest != null) UpdateOverview(latest);
        UpdateActivePage();
    }

    private void UpdateOverview(Snapshot sample)
    {
        if (systemSummary == null)
        {
            systemSummary = new TextBlock { Style = (Style)Application.Current.Resources["SubtitleTextBlockStyle"],
                TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0,0,0,10) };
            OverviewCards.Children.Add(systemSummary);
        }
        systemSummary.Text = $"CPU   {Format(sample.Cpu, "%")}     ·     {Strings.Get("Memory")}   {Memory(sample.UsedGiB, sample.TotalGiB)}";
        foreach (var gpu in sample.Devices)
        {
            if (!overviewButtons.TryGetValue(gpu.Id, out var button))
            {
                button = new Button { HorizontalAlignment = HorizontalAlignment.Stretch,
                    HorizontalContentAlignment = HorizontalAlignment.Left, Padding = new Thickness(20,14,20,14) };
                string id = gpu.Id;
                button.Click += (_, _) => { Nav.SelectedItem = NavPerformance; Adapters.SelectedIndex = Array.IndexOf(deviceIds, id); };
                OverviewCards.Children.Add(button);
                overviewButtons[id] = button;
            }
            button.Content = $"{gpu.Name}\n{Format(gpu.Util, "%")}     {Memory(gpu.MemoryUsed, gpu.MemoryTotal)}     {Format(gpu.Temperature, "°C")}";
        }
    }

    private async void UpdateActivePage()
    {
        if (closed || minimized || engine is not { IsInvalid: false } current) return;
        long now = Environment.TickCount64;
        if (activePage == "Processes" && !readingProcesses && now >= nextProcesses)
        {
            readingProcesses = true;
            nextProcesses = now + Interval;
            try
            {
                var rows = await Task.Run(current.Processes);
                if (!closed && activePage == "Processes") ProcessesPage.Update(rows);
            }
            catch (Exception e) { if (!closed) ProcessesPage.ShowError(e.Message); }
            finally { readingProcesses = false; }
        }
        if (activePage == "Inference" && !readingInference && now >= nextInference)
        {
            readingInference = true;
            string requested = endpoint;
            nextInference = now + 2000;
            try
            {
                var rows = await Task.Run(() => current.Inference(requested));
                if (!closed && requested == endpoint)
                    Servers.Text = rows.Length == 0 ? Strings.Get("NoEndpoint") :
                        string.Join("\n\n", rows.Select(s => $"{s.Engine}   {s.Model}\n{s.Address}   ·   {(s.Source == "unavailable" ? Strings.Get("Unavailable") : s.Source)}\n" +
                            $"{Strings.Get("Generation")}   {Format(s.Generation, "tok/s")}     {Strings.Get("Prompt")}   {Format(s.Prompt, "tok/s")}\n" +
                            $"TTFT   {Format(s.Ttft, "ms")}     {Strings.Get("Queued")}   {Format(s.Queued, "")}"));
            }
            catch (Exception e) { if (!closed) Servers.Text = e.Message; }
            finally { readingInference = false; }
        }
    }

    private void Connect(object sender, RoutedEventArgs args)
    {
        var value = Endpoint.Text.Trim();
        if (value.Length != 0 && (!Uri.TryCreate(value, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https")))
        {
            Servers.Text = Strings.Get("EndpointInvalid");
            return;
        }
        endpoint = value;
        nextInference = 0;
        Servers.Text = Strings.Get("Connecting");
        UpdateActivePage();
    }

    private void ProbeHardware(object sender, RoutedEventArgs args) => ReadHardware();
    private async void ReadHardware()
    {
        if (readingHardware) return;
        RefreshHardware.IsEnabled = false;
        readingHardware = true;
        HardwareInfo.Text = Strings.Get("Detecting");
        try
        {
            var lines = await Task.Run(Telemetry.Hardware);
            if (!closed) HardwareInfo.Text = string.Join("\n", lines);
        }
        catch (Exception e) { if (!closed) HardwareInfo.Text = e.Message; }
        finally { readingHardware = false; if (!closed) RefreshHardware.IsEnabled = true; }
    }

    private static readonly string ReportsDirectory = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AI-Z", "Reports");
    private bool checkedReports;
    private int reportVersion;
    private bool cancelRequested;

    private void SetBenchmarkStatus(string message)
    {
        BenchmarkStatus.Text = message;
        BenchmarkStatus.Visibility = Visibility.Visible;
    }

    private async Task DisplayReport(string file, int version)
    {
        var report = await Task.Run(() => BenchmarkReport.Read(file));
        if (closed || version != reportVersion) return;
        Results.Show(report);
        SetBenchmarkStatus(report.Generated is DateTime stamp
            ? string.Format(Strings.Get("ReportGenerated"), stamp) : Path.GetFileName(file));
        ToolTipService.SetToolTip(BenchmarkStatus, file);
    }

    private async void LoadLastReport()
    {
        checkedReports = true;
        int version = ++reportVersion;
        try
        {
            var file = await Task.Run(() => Directory.Exists(ReportsDirectory)
                ? Directory.EnumerateFiles(ReportsDirectory, "ai-z-bench-*.html", SearchOption.AllDirectories)
                    .OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault() : null);
            if (file != null && !closed && version == reportVersion) await DisplayReport(file, version);
        }
        catch (Exception e) { if (!closed && version == reportVersion) SetBenchmarkStatus(e.Message); }
    }

    private System.Diagnostics.Process? benchmark;

    private void StopBenchmark()
    {
        if (benchmark is { HasExited: false } job)
        {
            try { job.Kill(); } catch (InvalidOperationException) { } // Already finished.
        }
    }

    private async Task ReadBenchmarkProgress(System.Diagnostics.Process worker, int version)
    {
        const string prefix = "AI-Z-BENCH ";
        while (await worker.StandardOutput.ReadLineAsync() is string line)
        {
            if (closed || version != reportVersion || !line.StartsWith(prefix, StringComparison.Ordinal)) continue;
            using var update = System.Text.Json.JsonDocument.Parse(line[prefix.Length..]);
            var fields = update.RootElement;
            int index = fields.GetProperty("index").GetInt32();
            int total = fields.GetProperty("total").GetInt32();
            SuiteProgress.Maximum = total;
            SuiteProgress.Value = index - 1;
            SuiteProgress.Visibility = Visibility.Visible;
            SetBenchmarkStatus(string.Format(Strings.Get("SuiteStep"), index, total,
                fields.GetProperty("device").GetString()?.Trim(), fields.GetProperty("test").GetString()));
        }
    }

    private async void RunSuite(object sender, RoutedEventArgs args)
    {
        if (benchmark != null) { cancelRequested = true; StopBenchmark(); return; }
        cancelRequested = false;
        int version = ++reportVersion;
        var directory = Path.Combine(ReportsDirectory, DateTime.Now.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            Directory.CreateDirectory(directory);
            var start = new System.Diagnostics.ProcessStartInfo(Environment.ProcessPath!, "--benchmark-worker")
                { UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = directory,
                  RedirectStandardOutput = true, StandardOutputEncoding = System.Text.Encoding.UTF8 };
            benchmark = System.Diagnostics.Process.Start(start) ?? throw new InvalidOperationException(Strings.Get("ReportFailed"));
            SetBenchmarkStatus(Strings.Get("RunningSuite"));
            BenchmarkProgress.IsActive = true;
            OpenReport.IsEnabled = false;
            RunBenchmark.Content = Strings.Get("Cancel");
            await Task.WhenAll(ReadBenchmarkProgress(benchmark, version), benchmark.WaitForExitAsync());
            if (closed) return;
            if (benchmark.ExitCode != 0)
            {
                SetBenchmarkStatus(cancelRequested ? Strings.Get("RunStopped") : string.Format(Strings.Get("SuiteFailed"), benchmark.ExitCode));
                return;
            }
            var file = Directory.EnumerateFiles(directory, "ai-z-bench-*.html").Single();
            await DisplayReport(file, version);
        }
        catch (Exception e)
        {
            if (!closed) SetBenchmarkStatus(e.Message);
        }
        finally
        {
            benchmark?.Dispose();
            benchmark = null;
            if (!closed)
            {
                RunBenchmark.Content = Strings.Get("RunBenchmarks");
                BenchmarkProgress.IsActive = false;
                SuiteProgress.Visibility = Visibility.Collapsed;
                OpenReport.IsEnabled = true;
            }
        }
    }

    private async void ChooseReport(object sender, RoutedEventArgs args)
    {
        var picker = new FileOpenPicker();
        WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        picker.FileTypeFilter.Add(".html");
        try
        {
            var file = await picker.PickSingleFileAsync();
            if (file == null) return;
            await DisplayReport(file.Path, ++reportVersion);
        }
        catch (Exception e)
        {
            if (!closed) SetBenchmarkStatus(e.Message);
        }
    }

}
