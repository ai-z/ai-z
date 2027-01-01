using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.Windows.Storage.Pickers;
using VirtualKey = Windows.System.VirtualKey;

namespace Aiz.Gui;

public sealed partial class MainWindow
{
    private string activePage = "Overview";
    private bool readingProcesses, readingHardware;
    private long nextProcesses, nextDashboard;
    private bool OnDashboard => activePage is "Overview" or "Custom" or "Inference" or "MemoryMap";

    private void Navigate(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (args.SelectedItemContainer?.Tag is string page && PerformancePage != null && page != "Quit")
            ShowPage(page);
    }

    private void InvokePage(NavigationView sender, NavigationViewItemInvokedEventArgs args)
    {
        if (args.InvokedItemContainer == NavQuit) Close();
        else if (args.InvokedItemContainer == NavOverview && activePage == "Performance") ShowPage("Overview");
    }

    private void OpenPerformance(object sender, RoutedEventArgs args)
    {
        if (activePage == "Performance") { ShowPage("Overview"); return; }
        int device = GpuFilter.SelectedIndex - 1;
        ShowPage("Performance");
        if (device >= 0 && device < deviceIds.Length) Adapters.SelectedIndex = device;
    }

    private void ShowPage(string page)
    {
        ++pageGeneration;
        activePage = page;
        PageTitle.Text = Strings.Get(page);
        foreach (var (key, view) in new (string, FrameworkElement)[] {
            ("Performance", PerformancePage), ("Timelines", TimelinesPage), ("Dmon", DmonPage),
            ("Processes", ProcessesPage), ("Help", HelpPage), ("Hardware", HardwarePage),
            ("Benchmarks", BenchmarksPage), ("Settings", SettingsPage) })
            view.Visibility = page == key ? Visibility.Visible : Visibility.Collapsed;
        DashboardPage.Visibility = OnDashboard ? Visibility.Visible : Visibility.Collapsed;
        GpuFilter.Visibility = ToolbarScroll.Visibility = DashboardNotice.Visibility = Visibility.Collapsed;
        DetailsButton.Visibility = page is "Overview" or "Performance" ? Visibility.Visible : Visibility.Collapsed;
        DetailsButton.Content = Strings.Get(page == "Overview" ? "Performance" : "Overview");
        Speed.Visibility = page is "Overview" or "Performance" or "Timelines" or "Dmon" or "Processes"
            ? Visibility.Visible : Visibility.Collapsed;
        dashboard?.Clear();
        DashboardScroll.ChangeView(0, 0, null, true);
        frame = null;
        nextDashboard = nextProcesses = 0;
        if (page == "Timelines") TimelinesPage.ShowPage();
        if (page == "Dmon") DmonPage.ShowPage();
        if (page == "Hardware" && !HardwareView.HasContent) ReadHardware();
        if (page == "Benchmarks")
        {
            BenchCategories.Focus(FocusState.Keyboard);
            if (!checkedReports) ShowBenchmarkCategory();
        }
        if (page == "Performance") RefreshDetails();
        if (page == "Help" && HelpContent.Children.Count == 0)
        {
            foreach (var (title, body) in new[] { ("Overview", "DashboardHelp"), ("Inference", "ServerHelp"), ("Custom", "ViewHelp") })
            {
                var panel = new StackPanel { Spacing = 5 };
                panel.Children.Add(new TextBlock { Text = Strings.Get(title), FontSize = 17, FontWeight = Microsoft.UI.Text.FontWeights.SemiBold });
                panel.Children.Add(new TextBlock { Text = Strings.Get(body), TextWrapping = TextWrapping.Wrap });
                HelpContent.Children.Add(new Border { Style = (Style)Layout.Resources["Panel"], Child = panel });
            }
        }
        UpdateActivePage();
    }

    private void PageShortcut(object sender, KeyRoutedEventArgs args)
    {
        if (args.Handled || args.OriginalSource is TextBox or PasswordBox or ComboBox or AutoSuggestBox ||
            Microsoft.UI.Input.InputKeyboardSource.GetKeyStateForCurrentThread(VirtualKey.Control)
                .HasFlag(Windows.UI.Core.CoreVirtualKeyStates.Down) ||
            Microsoft.UI.Input.InputKeyboardSource.GetKeyStateForCurrentThread(VirtualKey.Menu)
                .HasFlag(Windows.UI.Core.CoreVirtualKeyStates.Down)) return;
        var target = args.Key switch
        {
            VirtualKey.Number1 => NavOverview, VirtualKey.Number2 => NavTimelines,
            VirtualKey.Number3 => NavDmon, VirtualKey.Number4 or VirtualKey.Number5 => NavCustom,
            VirtualKey.Number6 => NavInference, VirtualKey.Number7 => NavMemoryMap,
            VirtualKey.F1 => NavHelp, VirtualKey.F2 => NavHardware, VirtualKey.F3 => NavBenchmarks,
            VirtualKey.F4 => NavSettings, VirtualKey.F5 => NavProcesses, _ => null
        };
        if (target != null)
        {
            if (target == NavOverview && activePage == "Performance") ShowPage("Overview");
            else Nav.SelectedItem = target;
            if (args.Key == VirtualKey.Number5) DashboardAction("5");
            if (args.Key == VirtualKey.Number4 && frame is { Picker: false }) DashboardAction("menu");
        }
        else if (args.Key == VirtualKey.F10) Close();
        else if (args.Key == VirtualKey.Space)
        {
            switch (activePage)
            {
                case "Timelines": TimelinesPage.TogglePause(this, args); break;
                case "Dmon": DmonPage.TogglePause(this, args); break;
                case "Processes": ProcessesPage.TogglePause(this, args); break;
                case "MemoryMap": case "Inference": DashboardAction("space"); break;
                default: return;
            }
        }
        else if (args.Key == VirtualKey.V && frame?.Connection != null) ConfigureInference();
        else return;
        args.Handled = true;
    }

    private async void UpdateActivePage()
    {
        if (closed || minimized || engine is not { IsInvalid: false } current) return;
        long now = Environment.TickCount64;
        if (OnDashboard && !serverBusy && dashboardGate.CurrentCount != 0 && now >= nextDashboard)
        {
            nextDashboard = now + Interval;
            _ = ReadDashboard();
        }
        bool wantProcesses = activePage is "Overview" or "Custom" || (activePage == "Processes" && !ProcessesPage.Paused);
        if (wantProcesses && !readingProcesses && now >= nextProcesses)
        {
            readingProcesses = true;
            nextProcesses = now + (activePage == "Processes" ? Interval : Math.Max(1000u, Interval));
            try
            {
                var rows = await Task.Run(current.Processes);
                if (!closed && activePage == "Processes") ProcessesPage.Update(rows);
            }
            catch (Exception e) { if (!closed && activePage == "Processes") ProcessesPage.ShowError(e.Message); }
            finally { readingProcesses = false; }
        }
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
            "inference" => "InferenceWorkload", "memory" => "MemoryWorkload",
            "projections" => "ProjectionsWorkload",
            "streaming" => "StreamingWorkload",
            "attention" => "AttentionWorkload",
            "blocks" => "BlocksWorkload",
            _ => "BasicWorkload" });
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
