using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.Windows.Storage.Pickers;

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
        var page = args.IsSettingsSelected ? "Settings" : args.SelectedItemContainer?.Tag as string;
        if (page is null || PerformancePage is null) return;
        activePage = page;
        PageTitle.Text = Strings.Get(page);
        foreach (var (key, view) in new (string, FrameworkElement)[] {
            ("Overview", OverviewPage), ("Performance", PerformancePage), ("Timelines", TimelinesPage),
            ("Dmon", DmonPage), ("Processes", ProcessesPage), ("Inference", InferencePage),
            ("Hardware", HardwarePage), ("Benchmarks", BenchmarksPage), ("Settings", SettingsPage) })
            view.Visibility = page == key ? Visibility.Visible : Visibility.Collapsed;
        Speed.Visibility = page is "Overview" or "Performance" or "Timelines" or "Dmon" or "Processes"
            ? Visibility.Visible : Visibility.Collapsed;
        if (page == "Timelines") TimelinesPage.ShowPage();
        if (page == "Dmon") DmonPage.ShowPage();
        if (page == "Hardware" && !HardwareView.HasContent) ReadHardware();
        if (page == "Benchmarks")
        {
            BenchCategories.Focus(FocusState.Keyboard);
            if (!checkedReports) ShowBenchmarkCategory();
        }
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
        if (value.Length != 0)
        {
            if (!Uri.TryCreate(value, UriKind.Absolute, out var uri) || uri.Scheme is not ("http" or "https") ||
                uri.UserInfo.Length != 0 || uri.Query.Length != 0 || uri.Fragment.Length != 0)
            {
                Servers.Text = Strings.Get("EndpointInvalid");
                return;
            }
            value = uri.AbsoluteUri;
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
        HardwareView.ShowLoading();
        try
        {
            var lines = await Task.Run(Telemetry.Hardware);
            if (!closed) HardwareView.Show(lines);
        }
        catch (Exception e) { if (!closed) HardwareView.ShowError(e.Message); }
        finally { readingHardware = false; if (!closed) RefreshHardware.IsEnabled = true; }
    }

    private readonly BenchmarkSession benchmarks = new(
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AI-Z", "Reports"),
        Environment.ProcessPath!);
    private bool checkedReports;
    private int reportVersion;
    private string benchmarkCategory = "basic";
    private readonly Dictionary<string, LoadedReport> categoryReports = new();

    private void SetBenchmarkCategory(string category)
    {
        benchmarkCategory = category;
        BenchCategories.SelectedItem = BenchCategories.Items.OfType<ListViewItem>().First(item => (string)item.Tag == category);
        BenchmarkWorkload.Text = Strings.Get(category switch {
            "inference" => "InferenceWorkload", "memory" => "MemoryWorkload", _ => "BasicWorkload" });
    }

    private void ChooseBenchmarkCategory(object sender, SelectionChangedEventArgs args)
    {
        if (Results == null || BenchCategories.SelectedItem is not ListViewItem { Tag: string category } ||
            category == benchmarkCategory) return;
        SetBenchmarkCategory(category);
        ShowBenchmarkCategory();
    }

    private void SetBenchmarkStatus(string message)
    {
        BenchmarkStatus.Text = message;
        BenchmarkStatus.Visibility = Visibility.Visible;
    }

    private void DisplayReport(LoadedReport loaded, int version)
    {
        if (closed || version != reportVersion) return;
        categoryReports[loaded.Report.Category] = loaded;
        SetBenchmarkCategory(loaded.Report.Category);
        Results.Show(loaded.Report);
        SetBenchmarkStatus(loaded.Report.Generated is DateTime stamp
            ? string.Format(Strings.Get("ReportGenerated"), stamp) : Path.GetFileName(loaded.Path));
        ToolTipService.SetToolTip(BenchmarkStatus, loaded.Path);
    }

    private async void ShowBenchmarkCategory()
    {
        checkedReports = true;
        int version = ++reportVersion;
        string category = benchmarkCategory;
        SetBenchmarkCategory(category);
        Results.Clear();
        BenchmarkStatus.Visibility = Visibility.Collapsed;
        ToolTipService.SetToolTip(BenchmarkStatus, null);
        try
        {
            if (categoryReports.TryGetValue(category, out var cached)) DisplayReport(cached, version);
            else if (await benchmarks.LoadLatestAsync(category) is { } loaded) DisplayReport(loaded, version);
        }
        catch (Exception e) { if (!closed && version == reportVersion) SetBenchmarkStatus(e.Message); }
    }

    private async void RunSuite(object sender, RoutedEventArgs args)
    {
        if (benchmarks.Running) { benchmarks.Cancel(); return; }
        int version = ++reportVersion;
        var progress = new Progress<BenchmarkProgress>(step =>
        {
            if (closed || version != reportVersion || !benchmarks.Running) return;
            SuiteProgress.Maximum = step.Total;
            SuiteProgress.Value = step.Index - 1;
            SuiteProgress.Visibility = Visibility.Visible;
            SetBenchmarkStatus(string.Format(Strings.Get("SuiteStep"), step.Index, step.Total, step.Device.Trim(), step.Test));
        });
        try
        {
            SetBenchmarkStatus(Strings.Get("RunningSuite"));
            BenchmarkProgress.IsActive = true;
            OpenReport.IsEnabled = false;
            BenchCategories.IsEnabled = false;
            RunBenchmark.Content = Strings.Get("Cancel");
            DisplayReport(await benchmarks.RunAsync(progress, benchmarkCategory), version);
        }
        catch (OperationCanceledException) { if (!closed) SetBenchmarkStatus(Strings.Get("RunStopped")); }
        catch (Exception e) { if (!closed) SetBenchmarkStatus(e.Message); }
        finally
        {
            if (!closed)
            {
                RunBenchmark.Content = Strings.Get("RunBenchmarks");
                BenchmarkProgress.IsActive = false;
                SuiteProgress.Visibility = Visibility.Collapsed;
                OpenReport.IsEnabled = true;
                BenchCategories.IsEnabled = true;
            }
        }
    }

    private async void ChooseReport(object sender, RoutedEventArgs args)
    {
        try
        {
            var picker = new FileOpenPicker(AppWindow.Id);
            picker.FileTypeFilter.Add(".html");
            picker.FileTypeFilter.Add(".json");
            var file = await picker.PickSingleFileAsync();
            if (file == null) return;
            int version = ++reportVersion;
            DisplayReport(await BenchmarkSession.LoadAsync(file.Path), version);
        }
        catch (Exception e)
        {
            if (!closed) SetBenchmarkStatus(e.Message);
        }
    }

}
