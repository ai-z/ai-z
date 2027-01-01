using System.Diagnostics;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Windows.Graphics.Imaging;
using Windows.Storage.Streams;

namespace Aiz.Gui;

// Interactive validation run by Aiz.Gui.exe --ui-smoke on a desktop session.
public sealed partial class MainWindow
{
    internal async void RunUiSmoke()
    {
        try
        {
            if (Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_HIGH_CONTRAST") == "1" &&
                !new Windows.UI.ViewManagement.AccessibilitySettings().HighContrast)
                throw new InvalidOperationException("Windows contrast theme is inactive");
            var timeout = Stopwatch.StartNew();
            while (latest == null && timeout.Elapsed.TotalSeconds < 30) await Task.Delay(100);
            if (latest == null || latest.Error != null) throw new InvalidOperationException("Missing live telemetry");
            await CheckLiveEndpoint();
            Nav.SelectedItem = NavProcesses;
            timer.Stop();
            while (readingProcesses) await Task.Delay(50);
            await ProcessesPage.ExerciseTable();
            Nav.SelectedItem = NavOverview;
            await CheckDashboard("1", "OVERVIEW");
            Nav.SelectedItem = NavCustom;
            await CheckDashboard("4", "CUSTOM");
            if (frame?.Picker != true) throw new InvalidOperationException("Custom picker missing");
            Nav.SelectedItem = NavInference;
            await CheckDashboard("6", "LLM");
            if (frame?.Connection == null) throw new InvalidOperationException("Missing server menu");
            Nav.SelectedItem = NavMemoryMap;
            await CheckDashboard("7", "MEMORY_MAP");
            if ((await ReadDashboard("space"))?.Tools[0][0] != "Resume")
                throw new InvalidOperationException("Memory Map did not pause");
            await ReadDashboard("space");
            Nav.SelectedItem = NavHelp;
            if (HelpContent.Children.Count == 0) throw new InvalidOperationException("Missing help");
            Nav.SelectedItem = NavOverview;
            var actual = latest;
            var adapter = new Gpu("smoke-adapter", "Test adapter", 0, null, null, null, null,
                null, null, null, null, null, null, null)
            {
                Metrics = [new DmonMetric("pwr", "p", "W", "42", true),
                    new DmonMetric("used", "m", "MiB", "4096", true),
                    new DmonMetric("pclk", "c", "MHz", "1000", true),
                    new DmonMetric("pstate", "b", "-", "P0", true)]
            };
            ApplySnapshot(actual with { Devices = [..actual.Devices, adapter] });
            if (TimelinesPage.SensorHistoryCount < 3 || !TimelinesPage.HasRamHistory)
                throw new InvalidOperationException("Timeline sensor histories were not collected");
            Adapters.SelectedIndex = deviceIds.Length - 1;
            ApplySnapshot(actual);
            if (history.ContainsKey(adapter.Id) ||
                deviceIds.Contains(adapter.Id) || Adapters.SelectedIndex != (deviceIds.Length == 0 ? -1 : 0))
                throw new InvalidOperationException("Removed adapter remained in the view");
            Nav.SelectedItem = NavTimelines;
            timer.Start();
            await Task.Delay(1600);
            timer.Stop();
            if (TimelinesPage.ChartCount < 2) throw new InvalidOperationException("Timelines cards unavailable");
            if (TimelinesPage.SelectedGroupCount != 0)
                throw new InvalidOperationException("Timelines did not open on the Activity preset");
            string? timelinesScreenshot = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_TIMELINES_SCREENSHOT");
            if (!string.IsNullOrWhiteSpace(timelinesScreenshot)) await CaptureWindow(timelinesScreenshot);
            TimelinesPage.ExerciseControls();
            var beforeDmon = latest;
            ApplySnapshot(beforeDmon with { TimeMs = beforeDmon.TimeMs + 1, Devices = [..beforeDmon.Devices, adapter with { Metrics = [
                new DmonMetric("Power", "p", "W", "42", true),
                new DmonMetric("Usage", "u", "%", "25", true),
                new DmonMetric("Clock", "c", "MHz", "1000", true)
            ] }] });
            Nav.SelectedItem = NavDmon;
            await Task.Delay(250);
            string? dmonScreenshot = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_DMON_SCREENSHOT");
            if (!string.IsNullOrWhiteSpace(dmonScreenshot)) await CaptureWindow(dmonScreenshot);
            if (DmonPage.RowCount == 0 || DmonPage.ColumnCount < 5)
                throw new InvalidOperationException($"DMON table unavailable: rows={DmonPage.RowCount}, columns={DmonPage.ColumnCount}, native metrics={latest.Devices.FirstOrDefault()?.Metrics.Length}");
            await DmonPage.ExerciseControls(adapter);
            ApplySnapshot(beforeDmon);
            Nav.SelectedItem = NavHardware;
            while (readingHardware && timeout.Elapsed.TotalSeconds < 45) await Task.Delay(100);
            if (readingHardware || !HardwareView.HasHardware || HardwareView.CardCount == 0 || HardwareView.FieldCount < 5)
                throw new InvalidOperationException("Hardware unavailable");
            string? hardwareScreenshot = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_HARDWARE_SCREENSHOT");
            if (!string.IsNullOrWhiteSpace(hardwareScreenshot)) await CaptureWindow(hardwareScreenshot);
            int originalTheme = ThemeChoices.SelectedIndex;
            Nav.SelectedItem = NavSettings;
            if (activePage != "Settings") throw new InvalidOperationException("Settings navigation failed");
            ThemeChoices.SelectedIndex = 1;
            await Task.Delay(100);
            if (Layout.RequestedTheme != ElementTheme.Light || GuiSettingsStore.LoadTheme() != "Light")
                throw new InvalidOperationException("Light theme was not applied and saved");
            ThemeChoices.SelectedIndex = 2;
            await Task.Delay(100);
            if (Layout.RequestedTheme != ElementTheme.Dark || GuiSettingsStore.LoadTheme() != "Dark")
                throw new InvalidOperationException("Dark theme was not applied and saved");
            string? settingsScreenshot = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_SETTINGS_SCREENSHOT");
            if (!string.IsNullOrWhiteSpace(settingsScreenshot)) await CaptureWindow(settingsScreenshot);
            ThemeChoices.SelectedIndex = originalTheme;
            Nav.SelectedItem = NavOverview;
            ShowPage("Performance");
            if (latest.Devices.Length != 0)
            {
                var point = new PointSample(latest.TimeMs, 0, 2.5, null, 500);
                Series.SelectedIndex = 1;
                if (Reading(point) != 2.5 || ChartUnit != "GiB") throw new InvalidOperationException("VRAM series mismatch");
                Series.SelectedIndex = 2;
                if (Reading(point).HasValue || ChartUnit != "W") throw new InvalidOperationException("Missing power became a measurement");
                Series.SelectedIndex = 0;
                if (Reading(point) != 0 || chartMaximum != 100) throw new InvalidOperationException("Zero utilization mismatch");
                inspectedTime = latest.TimeMs;
                UpdateInspection();
                if (Inspected.Text.Length == 0) throw new InvalidOperationException("Missing chart inspection");
                ClearInspection();
            }
            string? report = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_REPORT");
            Nav.SelectedItem = NavBenchmarks;
            BenchCategories.SelectedIndex = 1;
            if (benchmarkCategory != "inference" || !BenchmarkWorkload.Text.Contains("OpenCL"))
                throw new InvalidOperationException("Inference category did not select its workloads");
            BenchCategories.SelectedIndex = 2;
            if (benchmarkCategory != "memory" || !BenchmarkWorkload.Text.Contains("KiB"))
                throw new InvalidOperationException("Memory category did not select its workloads");
            string[] suites = ["projections", "streaming", "attention", "blocks"];
            for (int index = 0; index < suites.Length; ++index)
            {
                BenchCategories.SelectedIndex = 3 + index;
                if (benchmarkCategory != suites[index] || string.IsNullOrWhiteSpace(BenchmarkWorkload.Text))
                    throw new InvalidOperationException($"Missing {suites[index]} workloads");
            }
            BenchCategories.SelectedIndex = 0;
            if (!string.IsNullOrEmpty(report))
            {
                int version = ++reportVersion;
                DisplayReport(await BenchmarkSession.LoadAsync(report), version);
            }
            else
            {
                ++reportVersion;
                Results.Show(BenchmarkReport.ParseHtml("""
                    <table>
                    <tr class="section"><th>GPU0 - Test adapter A</th></tr>
                    <tr><td>Vulkan FP32</td><td>150.00 GFLOPS</td></tr>
                    <tr><td>OpenCL FP32</td><td>n/a (driver unavailable)</td></tr>
                    <tr class="section"><th>GPU1 - Test adapter B</th></tr>
                    <tr><td>Vulkan FP32</td><td>300.00 GFLOPS</td></tr>
                    </table>
                    """));
            }
            await Results.ExerciseReport();
            string? screenshot = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_SCREENSHOT");
            if (!string.IsNullOrWhiteSpace(screenshot)) await CaptureWindow(screenshot);
            Layout.RequestedTheme = ElementTheme.Light;
            await Task.Delay(100);
            Layout.RequestedTheme = ElementTheme.Dark;
            await Task.Delay(100);
            RefreshDetails();
        }
        catch (Exception e)
        {
            Console.Error.WriteLine(e);
            Environment.ExitCode = 5;
        }
        finally { Close(); }
    }
    private async Task CheckDashboard(string page, string name)
    {
        var current = await ReadDashboard();
        if (current?.Page != page || current.Root.Children.Length == 0 || DashboardBody.Children.Count == 0)
            throw new InvalidOperationException($"Dashboard {name} unavailable: {DashboardNotice.Text}");
        var path = Environment.GetEnvironmentVariable($"AI_Z_GUI_TEST_{name}_SCREENSHOT");
        if (!string.IsNullOrWhiteSpace(path))
        {
            await Task.Delay(250);
            await CaptureWindow(path);
        }
    }

    private async Task CheckLiveEndpoint()
    {
        string? address = Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_ENDPOINT");
        if (string.IsNullOrWhiteSpace(address) || engine is not { } current) return;
        // The smoke endpoint must never overwrite a user's saved connection.
        var since = Stopwatch.StartNew();
        while (since.Elapsed < TimeSpan.FromSeconds(30))
        {
            var rows = await Task.Run(() => current.Inference(address));
            if (rows.Any(s => s.Engine == "llama.cpp" && (s.Generation > 0 || s.Prompt > 0))) return;
            await Task.Delay(1000);
        }
        throw new InvalidOperationException("No live model rate");
    }

    private async Task CaptureWindow(string path)
    {
        await Task.Delay(300);
        var image = new RenderTargetBitmap();
        await image.RenderAsync((UIElement)Content);
        var pixels = await image.GetPixelsAsync();
        using var reader = DataReader.FromBuffer(pixels);
        var data = new byte[pixels.Length];
        reader.ReadBytes(data);
        using var file = File.Create(path);
        using var target = file.AsRandomAccessStream();
        var png = await BitmapEncoder.CreateAsync(BitmapEncoder.PngEncoderId, target);
        png.SetPixelData(BitmapPixelFormat.Bgra8, BitmapAlphaMode.Premultiplied,
            (uint)image.PixelWidth, (uint)image.PixelHeight, 96, 96, data);
        await png.FlushAsync();
    }

}

public sealed partial class TimelineView
{
    internal void ExerciseControls()
    {
        SelectAllGroups(this, new RoutedEventArgs());
        if (selectedGroups.Count != 16) throw new InvalidOperationException("Timeline sensor selection failed");
        ToggleCores(this, new RoutedEventArgs());
        if (!showCores) throw new InvalidOperationException("Per-core timeline selection failed");
        ToggleCores(this, new RoutedEventArgs());
        if (showCores) throw new InvalidOperationException("Per-core timeline did not collapse");
        if (!NumericValue(new DmonMetric("link", "x", "%", "~42.5", true), out double value) || value != 42.5 ||
            NumericValue(new DmonMetric("pstate", "b", "-", "P0", true), out _))
            throw new InvalidOperationException("Timeline numeric parsing failed");
        WindowFilter.SelectedIndex = 2;
        if (bindings.Count == 0 || bindings[0].Chart.WindowSeconds != 300)
            throw new InvalidOperationException("Timeline duration did not change");
        TogglePause(this, new RoutedEventArgs());
        if (!paused) throw new InvalidOperationException("Timeline did not pause");
        TogglePause(this, new RoutedEventArgs());
        if (paused) throw new InvalidOperationException("Timeline did not resume");
    }
}

public sealed partial class DmonView
{
    internal async Task ExerciseControls(Gpu adapter)
    {
        SelectAllGroups(this, new RoutedEventArgs());
        if (selectedGroups.Count != GroupOrder.Length || columns.Length == 0)
            throw new InvalidOperationException("DMON metric selection failed");
        TogglePause(this, new RoutedEventArgs());
        if (!paused) throw new InvalidOperationException("DMON did not pause");
        TogglePause(this, new RoutedEventArgs());
        if (paused) throw new InvalidOperationException("DMON did not resume");

        var sample = latest! with { TimeMs = latest!.TimeMs + 1, Devices = [adapter] };
        AddSample(sample);
        var header = Header.ItemsSource;
        var measured = rows[^1];
        var missing = sample with { Devices = [adapter with { Metrics = [] }] };
        AddSample(missing with { TimeMs = sample.TimeMs + 1 });
        if (Rows.ItemContainerTransitions.Count != 0 || !ReferenceEquals(Header.ItemsSource, header) ||
            !ReferenceEquals(rows[^2], measured) || rows[^1].Cells.Skip(2).Any(cell => cell.Text != "-") ||
            measured.Sample.Latest != Visibility.Collapsed || rows[^1].Sample.Latest != Visibility.Visible)
            throw new InvalidOperationException("DMON replaced its history or animated rows during a missing reading");

        for (int i = 2; i <= 205; i++) AddSample(sample with { TimeMs = sample.TimeMs + i });
        await Task.Delay(250);
        if (rows.Count != 200 || !rows[^1].Cells.Any(cell => cell.Text == "42") ||
            Rows.ItemsPanelRoot is not ItemsStackPanel panel || panel.LastVisibleIndex != rows.Count - 1)
            throw new InvalidOperationException("DMON lost the latest sample while scrolling through a full history");

        TableViewport.Width = 300;
        TableViewport.UpdateLayout();
        TableViewport.ChangeView(48, null, null, true);
        await Task.Delay(150);
        var heading = (FrameworkElement)Header.ContainerFromIndex(0);
        var row = (FrameworkElement)Rows.ContainerFromIndex(rows.Count - 1);
        double Left(FrameworkElement element) =>
            element.TransformToVisual(TableViewport).TransformPoint(new Windows.Foundation.Point()).X;
        if (TableViewport.HorizontalOffset < 1 || Math.Abs(Left(heading) - Left(row)) > 1 ||
            Math.Abs(Left(heading) + TableViewport.HorizontalOffset) > 1)
            throw new InvalidOperationException("DMON headings and samples scrolled out of alignment");
        TableViewport.ClearValue(WidthProperty);
    }
}

public sealed partial class ProcessView
{
    internal async Task ExerciseTable()
    {
        static T? Child<T>(DependencyObject? element) where T : DependencyObject
        {
            if (element == null) return null;
            for (int i = 0; i < VisualTreeHelper.GetChildrenCount(element); i++)
            {
                var child = VisualTreeHelper.GetChild(element, i);
                if (child is T match) return match;
                if (Child<T>(child) is T nested) return nested;
            }
            return null;
        }
        var synthetic = Enumerable.Range(0, 1000).Select(i => new ProcessData(
            (uint)i + 1, (ulong)i + 1, $"Worker {i:D4}", "", i % 100, 1024, null, null, null, null)).ToArray();
        Update(synthetic);
        if (List.ItemContainerTransitions.Count != 0)
            throw new InvalidOperationException("Process refresh animations are enabled");
        var firstRow = (ListViewItem?)List.ContainerFromIndex(0);
        if (firstRow == null) { await Task.Delay(120); firstRow = (ListViewItem?)List.ContainerFromIndex(0); }
        var template = firstRow?.ContentTemplateRoot as FrameworkElement;
        var firstCell = template?.FindName("ProcessNameCell") as TextBlock ?? throw new InvalidOperationException("Missing process cells");
        Widths.Resize(0, 40);
        await Task.Delay(100);
        var cells = (StackPanel)template!;
        var origin = new Windows.Foundation.Point(0, 0);
        double nextColumn = cells.Children[1].TransformToVisual(cells).TransformPoint(origin).X;
        if (Math.Abs(nextColumn - Widths.Name) > 1 || Math.Abs(Headers.Children[0].ActualSize.X - Widths.Name) > 1)
            throw new InvalidOperationException($"Column resize failed: cell width {firstCell.Width}, next column {nextColumn}, expected {Widths.Name}");
        Widths.Resize(0, -40);
        SetSort(1);
        var target = visible[500];
        List.SelectedItem = target;
        List.ScrollIntoView(target, ScrollIntoViewAlignment.Leading);
        await Task.Delay(250);
        var scroll = Child<ScrollViewer>(List) ?? throw new InvalidOperationException("Missing table viewport");
        double start = scroll.VerticalOffset;
        if (start <= 0) throw new InvalidOperationException("Table is not virtualizing or scrolling");
        Search.Focus(FocusState.Keyboard);
        for (int tick = 0; tick < 5; tick++)
        {
            for (int i = 0; i < synthetic.Length; i++)
                synthetic[i] = synthetic[i] with { Cpu = (i + tick) % 100 };
            Update(synthetic);
            if (List.SelectedItem != target || Math.Abs(scroll.VerticalOffset - start) > 2 ||
                Search.FocusState == FocusState.Unfocused) throw new InvalidOperationException("Lost view state on refresh");
            await Task.Delay(200);
        }
        SetSort(2);
        await Task.Delay(100);
        if (List.SelectedItem != target) throw new InvalidOperationException("Lost selection on sort");
        Search.Text = "Worker 0420";
        await Task.Delay(100);
        if (visible.Count != 1 || visible[0].Pid != 421) throw new InvalidOperationException("Filter failed");
        Search.Text = "";
        await Task.Delay(100);
        List.SelectedItem = rows[(421u, 421ul)];
        synthetic[420] = synthetic[420] with { Created = ulong.MaxValue };
        Update(synthetic);
        if (List.SelectedItem != null) throw new InvalidOperationException("Selection followed a reused PID");
        synthetic[0] = synthetic[0] with { GpuMemory = 1.25 };
        GpuOnly.IsChecked = true;
        Update(synthetic);
        if (visible.Count != 1 || visible[0].Pid != 1) throw new InvalidOperationException("GPU process filter failed");
        TogglePause(this, new RoutedEventArgs());
        Update([]);
        if (visible.Count != 1) throw new InvalidOperationException("Process list did not pause");
        TogglePause(this, new RoutedEventArgs());
        GpuOnly.IsChecked = false;
        Update([]);
    }
}

public sealed partial class BenchmarkResults
{
    internal async Task ExerciseReport()
    {
        if (report == null || DeviceCount == 0) throw new InvalidOperationException("Missing benchmark devices");
        void CheckTables(bool details)
        {
            var tables = DeviceTables.Items.Cast<BenchmarkDeviceTable>().ToArray();
            if (tables.Length != DeviceCount) throw new InvalidOperationException("Missing terminal-style device table");
            for (int i = 0; i < report.Devices.Count; ++i)
            {
                var tests = report.Devices[i].Tests.Where(test => details || test.Available).ToArray();
                int backends = tests.Select(test => test.Backend).Distinct().Count();
                int rows = tests.GroupBy(test => test.Test).Sum(group => group.Any(test => test.Tx.HasValue) ? 2 : 1);
                int cells = tests.Sum(test => test.Tx.HasValue ? 2 : 1);
                if (tables[i].Backends.Count != backends || tables[i].Rows.Count != rows ||
                    tables[i].Rows.Any(row => row.Cells.Count != backends) ||
                    tables[i].Rows.Sum(row => row.Cells.Count(cell => cell.Measurement != null)) != cells)
                    throw new InvalidOperationException($"Terminal table mismatch for {report.Devices[i].Name}");
            }
        }
        Details.IsChecked = false;
        CheckTables(false);
        Details.IsChecked = true;
        CheckTables(true);
        if (DeviceTables.Items.Cast<BenchmarkDeviceTable>().SelectMany(table => table.Rows)
            .SelectMany(row => row.Cells).Any(cell => cell.Measurement is { ShowDetails: false }))
            throw new InvalidOperationException("Measurement details did not expand");
        Details.IsChecked = false;
        CheckTables(false);
        var current = report;
        Clear();
        if (DeviceCount != 0 || DeviceTables.Items.Count != 0 || Empty.Visibility != Visibility.Visible ||
            ResultsCard.Visibility != Visibility.Collapsed)
            throw new InvalidOperationException("Previous results remained visible after clearing the category");
        Show(current);
        CheckTables(false);
        await Task.Delay(150);
    }
}

internal static class BenchmarkSessionSmoke
{
    internal static async Task Run()
    {
        string directory = Directory.CreateTempSubdirectory("ai-z-session-").FullName;
        try
        {
            var session = new BenchmarkSession(directory, Environment.ProcessPath!);
            var run = session.RunAsync(new Progress<BenchmarkProgress>());
            session.Cancel();
            try { await run; throw new InvalidOperationException("Cancellation published a report"); }
            catch (OperationCanceledException) { }
            if (session.Running || Directory.EnumerateFileSystemEntries(directory).Any())
                throw new InvalidOperationException("Cancelled benchmark left an incomplete session");

            string saved = Directory.CreateDirectory(Path.Combine(directory, "saved")).FullName;
            string html = Path.Combine(saved, "ai-z-bench-test.html");
            await File.WriteAllTextAsync(html, """
                <table><tr class="section"><th>GPU0 - Test</th></tr>
                <tr><td>PCIe</td><td>RX: 4.5 GB/s, TX: 3.5 GB/s</td></tr>
                <tr><td>ROCm 6.4.1 HIP PCIe bandwidth</td><td>RX 12.34 GB/s  TX 10.00 GB/s</td></tr>
                <tr><td>oneAPI 1.8 Level Zero INT8</td><td>24.00 GOPS</td></tr>
                <tr><td>OpenCL 3.0 FP32</td><td>42.00 GFLOPS</td></tr>
                <tr data-metric="Host transfer" data-backend="CUDA" data-version="" data-family="MemoryTransfers"
                    data-unit="GB/s" data-status="measured" data-emulated="false" data-workload="256 MiB"
                    data-rate="4.56789" data-tx="3.45678"><td>CUDA host transfer</td><td>rounded results</td></tr>
                </table>
                """);
            var legacy = await session.LoadLatestAsync();
            if (legacy?.Path != html || legacy.Report.Devices[0].Tests[0].Tx != 3.5)
                throw new InvalidOperationException("Legacy report unavailable");
            var rows = legacy.Report.Devices[0].Tests;
            if (rows[1].Backend != "ROCm 6.4.1" || rows[1].Rate != 12.34 || rows[1].Tx != 10 ||
                rows[2].Backend != "oneAPI 1.8" || rows[3].Backend != "OpenCL 3.0" || rows[3].Test != "FP32")
                throw new InvalidOperationException("Legacy backend or transfer rate lost");
            if (rows[4].Rate != 4.56789 || rows[4].Tx != 3.45678 || !rows[4].ComparisonKey.Contains("256 MiB"))
                throw new InvalidOperationException("HTML measurement lost its exact rates or workload");
            string json = Path.ChangeExtension(html, ".json");
            await File.WriteAllTextAsync(json, """
                {"schemaVersion":1,"generatedMs":1,"devices":[{"name":"GPU0 - Test","tests":[
                  {"metric":"PCIe","backend":"Test","version":"1","family":"MemoryTransfers","unit":"GB/s",
                   "status":"measured","summary":"completed","emulated":false,"workload":"128 MiB","rate":6,"tx":5}]}]}
                """);
            var latest = await session.LoadLatestAsync();
            var rates = latest?.Report.Devices[0].Tests[0].ComparisonRates().ToArray();
            if (latest?.Path != json || rates is not { Length: 2 } || rates[0].Rate != 6 || rates[1].Rate != 5 ||
                rates[0].Key == rates[1].Key || !rates[0].Key.Contains("128 MiB"))
                throw new InvalidOperationException("Structured report lost comparison data");
            var memory = await session.RunAsync(new Progress<BenchmarkProgress>(), "memory");
            if (memory.Report.Category != "memory" ||
                !memory.Report.Devices.SelectMany(d => d.Tests).Any(t => t.Test == "Copy 1 MiB" && t.Rate > 0) ||
                (await session.LoadLatestAsync("memory"))?.Path != memory.Path ||
                (await session.LoadLatestAsync())?.Path != json)
                throw new InvalidOperationException("The memory suite or its category-specific report history failed");
        }
        finally { Directory.Delete(directory, recursive: true); }
    }
}
