using System.Globalization;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Windows.UI;

namespace Aiz.Gui;

public sealed partial class TimelineView : UserControl
{
    private sealed class DeviceHistory
    {
        internal DeviceHistory(string name)
        {
            Name = name;
            Usage = new TimelineSeries(Strings.Get("GpuUsage"), Color.FromArgb(255, 100, 210, 255));
            Sm = new TimelineSeries(Strings.Get("SmActivity"), Color.FromArgb(255, 197, 138, 249));
            Pcie = new TimelineSeries(Strings.Get("PcieActivity"), Color.FromArgb(255, 255, 100, 130));
        }
        internal string Name { get; }
        internal TimelineSeries Usage { get; }
        internal TimelineSeries Sm { get; }
        internal TimelineSeries Pcie { get; }
        internal Dictionary<(char Group, string Unit, string Name), TimelineSeries> Metrics { get; } = [];
    }

    private sealed class CardBinding
    {
        internal required TextBlock Subtitle { get; init; }
        internal required TimelineChart Chart { get; init; }
        internal TimelineChart? SecondaryChart { get; init; }
        internal required Func<string> Summary { get; init; }
        internal required Func<IEnumerable<TimelineSeries>> Series { get; init; }
        internal Func<IEnumerable<TimelineSeries>>? SecondarySeries { get; init; }
    }

    private readonly Dictionary<string, DeviceHistory> devices = new();
    private readonly List<CardBinding> bindings = [];
    private readonly TimelineSeries cpu = new(Strings.Get("CpuUsage"), Color.FromArgb(255, 100, 210, 255));
    private readonly TimelineSeries hottest = new(Strings.Get("HottestCore"), Color.FromArgb(255, 255, 100, 130));
    private readonly TimelineSeries ram = new("RAM", Color.FromArgb(255, 157, 234, 118));
    private readonly Dictionary<(uint Group, uint Index), TimelineSeries> coreSeries = [];
    private readonly TimelineSeries diskRead = new(Strings.Get("DiskRead"), Color.FromArgb(255, 157, 234, 118));
    private readonly TimelineSeries diskWrite = new(Strings.Get("DiskWrite"), Color.FromArgb(255, 255, 190, 100));
    private readonly TimelineSeries netRx = new(Strings.Get("NetRx"), Color.FromArgb(255, 100, 210, 255));
    private readonly TimelineSeries netTx = new(Strings.Get("NetTx"), Color.FromArgb(255, 197, 138, 249));
    private Snapshot? latest;
    private string[] deviceIds = [];
    private readonly HashSet<char> selectedGroups = [];
    private bool changingDevices, changingGroups, showCores;
    private bool paused;

    public TimelineView()
    {
        InitializeComponent();
        UpdateGroupLabel();
    }

    internal bool Paused => paused;
    internal int ChartCount => bindings.Count;
    internal int SelectedGroupCount => selectedGroups.Count;
    internal int SensorHistoryCount => devices.Values.Sum(device => device.Metrics.Count);
    internal bool HasRamHistory => ram.Points.Any(point => point.Value.HasValue);
    internal void ShowPage() { if (!paused) Render(); }

    internal void AddSample(Snapshot sample)
    {
        latest = sample;
        AddPoint(cpu, sample.TimeMs, sample.Cpu);
        var coreValues = sample.Cores.Select(core => core.Busy).Where(value => value.HasValue)
            .Select(value => value!.Value).ToArray();
        AddPoint(hottest, sample.TimeMs, coreValues.Length == 0 ? null : coreValues.Max());
        AddPoint(ram, sample.TimeMs, sample.UsedGiB.HasValue && sample.TotalGiB > 0
            ? sample.UsedGiB / sample.TotalGiB * 100 : null);
        foreach (var core in sample.Cores)
        {
            var id = (core.Group, core.Index);
            if (!coreSeries.TryGetValue(id, out var series))
                coreSeries[id] = series = new TimelineSeries($"Core {core.Group}:{core.Index}",
                    SeriesColor((int)(core.Group * 31 + core.Index)));
            AddPoint(series, sample.TimeMs, core.Busy);
        }
        AddPoint(diskRead, sample.TimeMs, sample.DiskRead);
        AddPoint(diskWrite, sample.TimeMs, sample.DiskWrite);
        AddPoint(netRx, sample.TimeMs, sample.NetRx);
        AddPoint(netTx, sample.TimeMs, sample.NetTx);
        foreach (var gpu in sample.Devices)
        {
            if (!devices.TryGetValue(gpu.Id, out var history))
                devices[gpu.Id] = history = new DeviceHistory(gpu.Name);
            AddPoint(history.Usage, sample.TimeMs, gpu.Util);
            AddPoint(history.Sm, sample.TimeMs, gpu.SmActive);
            AddPoint(history.Pcie, sample.TimeMs, gpu.PcieLoad);
            foreach (var metric in gpu.Metrics)
            {
                if (!metric.Available || metric.Unit == "-" || !NumericValue(metric, out double value)) continue;
                if (metric.Group.Length != 1) continue;
                (char Group, string Unit, string Name) key = (metric.Group[0], metric.Unit, metric.Name);
                if (!history.Metrics.TryGetValue(key, out var series))
                    history.Metrics[key] = series = new TimelineSeries(metric.Name, SeriesColor(history.Metrics.Count * 5 + key.Group));
                AddPoint(series, sample.TimeMs, value);
            }
        }

        foreach (var removed in deviceIds.Except(sample.Devices.Select(gpu => gpu.Id))) devices.Remove(removed);
        Trim(cpu, hottest, ram, diskRead, diskWrite, netRx, netTx);
        Trim(coreSeries.Values.ToArray());
        foreach (var history in devices.Values)
        {
            Trim(history.Usage, history.Sm, history.Pcie);
            Trim(history.Metrics.Values.ToArray());
        }

        var ids = sample.Devices.Select(gpu => gpu.Id).ToArray();
        if (!ids.SequenceEqual(deviceIds) || bindings.Count == 0)
        {
            deviceIds = ids;
            UpdateDeviceItems();
            BuildCards();
        }
        if (Visibility == Visibility.Visible && !paused) Render();
    }

    private static void AddPoint(TimelineSeries series, long time, double? value)
    {
        if (series.Points.Count != 0 && series.Points[^1].TimeMs == time) series.Points[^1] = new(time, value);
        else series.Points.Add(new(time, value));
    }

    private static void Trim(params TimelineSeries[] series)
    {
        long cutoff = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds() - 310000;
        foreach (var item in series) item.Points.RemoveAll(point => point.TimeMs < cutoff);
    }

    private static bool NumericValue(DmonMetric metric, out double value) =>
        double.TryParse(metric.Value.TrimStart('~'), NumberStyles.Float, CultureInfo.InvariantCulture, out value) &&
        double.IsFinite(value);

    private static Color SeriesColor(int seed)
    {
        int index = Math.Abs(seed) % 6;
        byte[][] colors = [[100, 210, 255], [197, 138, 249], [255, 190, 100], [157, 234, 118], [255, 100, 130], [100, 230, 200]];
        return Color.FromArgb(255, colors[index][0], colors[index][1], colors[index][2]);
    }

    private void UpdateDeviceItems()
    {
        changingDevices = true;
        int selected = DeviceFilter.SelectedIndex;
        DeviceFilter.Items.Clear();
        DeviceFilter.Items.Add(Strings.Get("AllGpus"));
        for (int i = 0; i < deviceIds.Length; i++)
            DeviceFilter.Items.Add($"GPU {i} · {devices[deviceIds[i]].Name}");
        DeviceFilter.SelectedIndex = Math.Clamp(selected, 0, deviceIds.Length);
        changingDevices = false;
    }

    private void ChangeDevice(object sender, SelectionChangedEventArgs args)
    {
        if (changingDevices || Cards is null) return;
        BuildCards();
        Render();
    }

    private void ToggleGroup(object sender, RoutedEventArgs args)
    {
        if (changingGroups || sender is not ToggleMenuFlyoutItem item || item.Tag is not string group || group.Length != 1) return;
        if (item.IsChecked) selectedGroups.Add(group[0]);
        else selectedGroups.Remove(group[0]);
        UpdateGroupLabel();
        BuildCards();
        Render();
    }

    private void SelectAllGroups(object sender, RoutedEventArgs args)
    {
        changingGroups = true;
        selectedGroups.UnionWith("pucmtevfbrlahxiq");
        foreach (var item in GroupMenu.Items.OfType<ToggleMenuFlyoutItem>().Where(item => item.Tag is string)) item.IsChecked = true;
        changingGroups = false;
        UpdateGroupLabel();
        BuildCards();
        Render();
    }

    private void ToggleCores(object sender, RoutedEventArgs args)
    {
        showCores = !showCores;
        BuildCards();
        Render();
    }

    private void UpdateGroupLabel() => MetricsButton.Content = selectedGroups.Count switch
    {
        0 => "Activity · Add sensors",
        16 => "All sensors",
        _ => $"Add sensors ({string.Join("", "pucmtevfbrlahxiq".Where(selectedGroups.Contains))})"
    };

    private void ChangeWindow(object sender, SelectionChangedEventArgs args)
    {
        if (Cards is null) return;
        AxisStart.Text = string.Format(Strings.Get("SecondsAgo"), WindowSeconds);
        foreach (var binding in bindings)
        {
            binding.Chart.WindowSeconds = WindowSeconds;
            if (binding.SecondaryChart is not null) binding.SecondaryChart.WindowSeconds = WindowSeconds;
        }
        Render();
    }

    private int WindowSeconds => ((WindowFilter.SelectedItem as ComboBoxItem)?.Tag as string) switch
    {
        "30" => 30,
        "300" => 300,
        _ => 60
    };

    private void TogglePause(object sender, RoutedEventArgs args)
    {
        paused = !paused;
        PauseButton.Content = Strings.Get(paused ? "Resume" : "Pause");
        if (!paused) Render();
        UpdateStatus();
    }

    private void BuildCards()
    {
        Cards.Children.Clear();
        Cards.ColumnDefinitions.Clear();
        Cards.RowDefinitions.Clear();
        bindings.Clear();
        Cards.ColumnDefinitions.Add(new ColumnDefinition());
        int selected = DeviceFilter.SelectedIndex - 1;
        for (int i = 0; i < deviceIds.Length; i++)
        {
            if (selected >= 0 && selected != i) continue;
            string id = deviceIds[i];
            AddCard($"GPU {i} · {devices[id].Name}", () => GpuSummary(id),
                () => new[] { devices[id].Usage, devices[id].Pcie }, () => new[] { devices[id].Sm });
            var groups = devices[id].Metrics.Keys
                .Where(key => selectedGroups.Contains(key.Group) && !PrimaryMetric(key))
                .Select(key => (key.Group, key.Unit)).Distinct()
                .OrderBy(key => "pucmtevfbrlahxiq".IndexOf(key.Group)).ThenBy(key => key.Unit);
            foreach (var group in groups)
            {
                AddCard($"GPU {i} · {GroupName(group.Group)} · {group.Unit}",
                    () => MetricSummary(id, group.Group, group.Unit),
                    () => devices[id].Metrics.Where(item => item.Key.Group == group.Group && item.Key.Unit == group.Unit)
                        .Select(item => item.Value), null, group.Unit);
            }
        }
        AddCard(Strings.Get("CPU"), CpuSummary,
            () => showCores ? [cpu, hottest, ..coreSeries.Values] : [cpu, hottest], () => [ram]);
        AddCard(Strings.Get("DiskNetwork"), IoSummary, () => new[] { diskRead, diskWrite },
            () => new[] { netRx, netTx }, "MiB/s");
        AxisStart.Text = string.Format(Strings.Get("SecondsAgo"), WindowSeconds);
    }

    private void AddCard(string title, Func<string> summary, Func<IEnumerable<TimelineSeries>> series,
        Func<IEnumerable<TimelineSeries>>? secondarySeries = null, string unit = "%")
    {
        bool percent = unit == "%";
        var row = new Grid { ColumnSpacing = 18 };
        row.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(230) });
        row.ColumnDefinitions.Add(new ColumnDefinition());
        var metrics = new StackPanel { Spacing = 12 };
        metrics.Children.Add(new TextBlock { Text = title, TextWrapping = TextWrapping.Wrap,
            Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"] });
        var subtitle = new TextBlock
        {
            TextWrapping = TextWrapping.Wrap,
            FontFamily = new Microsoft.UI.Xaml.Media.FontFamily("Consolas"),
            FontSize = 12,
            LineHeight = 22,
            Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["TextFillColorSecondaryBrush"]
        };
        metrics.Children.Add(subtitle);
        row.Children.Add(metrics);

        var charts = new StackPanel { Spacing = 8 };
        var chart = new TimelineChart { WindowSeconds = WindowSeconds, Unit = unit,
            PercentScale = percent, Compact = true };
        charts.Children.Add(chart);
        TimelineChart? secondaryChart = null;
        if (secondarySeries is not null)
        {
            secondaryChart = new TimelineChart { WindowSeconds = WindowSeconds, Unit = unit,
                PercentScale = percent, Compact = true };
            charts.Children.Add(secondaryChart);
        }
        Grid.SetColumn(charts, 1);
        row.Children.Add(charts);

        int index = bindings.Count;
        Cards.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
        var border = new Border { Style = (Style)Resources["TimelineCard"], Child = row };
        Grid.SetRow(border, index);
        Cards.Children.Add(border);
        bindings.Add(new CardBinding
        {
            Subtitle = subtitle,
            Chart = chart,
            SecondaryChart = secondaryChart,
            Summary = summary,
            Series = series,
            SecondarySeries = secondarySeries
        });
    }

    private void Render()
    {
        if (latest is null || Cards is null) return;
        foreach (var binding in bindings)
        {
            binding.Subtitle.Text = binding.Summary();
            binding.Chart.SetSeries(binding.Series());
            if (binding.SecondaryChart is not null && binding.SecondarySeries is not null)
            {
                bool show = binding.SecondarySeries().Any(series => series.HasValues);
                binding.SecondaryChart.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
                binding.Chart.ChartHeight = show ? 104 : 180;
                if (show) binding.SecondaryChart.SetSeries(binding.SecondarySeries());
            }
        }
        UpdateStatus();
    }

    private static bool PrimaryMetric((char Group, string Unit, string Name) key) =>
        key.Group == 'u' && key.Name is "util" or "sm" || key.Group == 'x' && key.Name == "link";

    private static string GroupName(char group) => group switch
    {
        'p' => "Power and temperatures", 'm' => "GPU memory", 'c' => "Clocks", 'u' => "Utilization",
        't' => "PCIe traffic", 'f' => "Fan", 'e' => "ECC errors", 'v' => "Throttling", 'b' => "Power policy",
        'r' => "Throttle durations", 'l' => "PCIe link", 'a' => "Media", 'h' => "AMD firmware",
        'i' => "Intel metrics", 'q' => "Intel RAS", _ => "Board extras"
    };

    private string MetricSummary(string id, char group, string unit)
    {
        if (!devices.TryGetValue(id, out var history)) return "—";
        return string.Join("\n", history.Metrics.Where(item => item.Key.Group == group && item.Key.Unit == unit)
            .Select(item => $"{item.Key.Name}   {Format(LastValue(item.Value), unit)}"));
    }

    private static double? LastValue(TimelineSeries series) =>
        series.Points.LastOrDefault(point => point.Value.HasValue)?.Value;

    private string GpuSummary(string id)
    {
        var gpu = latest?.Devices.FirstOrDefault(device => device.Id == id);
        if (gpu is null) return "—";
        string link = gpu.PcieGen.HasValue && gpu.PcieLanes.HasValue ? $"{gpu.PcieGen}.0 ×{gpu.PcieLanes}" : "—";
        return $"Usage     {Format(gpu.Util, "%")}\n" +
               $"SM        {Format(gpu.SmActive, "%")}\n" +
               $"VRAM      {Memory(gpu.MemoryUsed, gpu.MemoryTotal)}\n" +
               $"PCIe      {link}\n" +
               $"RX / TX   {Format(gpu.Rx, "MiB/s")} / {Format(gpu.Tx, "MiB/s")}\n" +
               $"Temp      {Format(gpu.Temperature, "°C")}\n" +
               $"Power     {Format(gpu.Power, "W")}\n" +
               $"Clock     {Format(gpu.Clock, "MHz")}";
    }

    private string CpuSummary()
    {
        if (latest is null) return "—";
        var coreValues = latest.Cores.Select(core => core.Busy).Where(value => value.HasValue)
            .Select(value => value!.Value).ToArray();
        double? peak = coreValues.Length == 0 ? null : coreValues.Max();
        return $"Usage     {Format(latest.Cpu, "%")}\n" +
               $"Hottest   {Format(peak, "%")}\n" +
               $"RAM       {Memory(latest.UsedGiB, latest.TotalGiB)}\n" +
               $"Cores     {latest.Cores.Length} {Strings.Get("LogicalCores")}";
    }

    private string IoSummary()
    {
        if (latest is null) return "—";
        return $"Disk read {Format(latest.DiskRead, "MiB/s")}\n" +
               $"Disk write {Format(latest.DiskWrite, "MiB/s")}\n" +
               $"Net RX    {Format(latest.NetRx, "MiB/s")}\n" +
               $"Net TX    {Format(latest.NetTx, "MiB/s")}";
    }

    private void UpdateStatus()
    {
        if (paused) { TimelineStatus.Text = Strings.Get("PausedSampling"); return; }
        TimelineStatus.Text = latest is null ? Strings.Get("Detecting") :
            string.Format(Strings.Get("Updated"), DateTimeOffset.FromUnixTimeMilliseconds(latest.TimeMs).ToLocalTime());
    }

    private static string Format(double? value, string unit) => value is double number ? $"{number:0.#} {unit}" : "—";
    private static string Memory(double? used, double? total) =>
        used.HasValue && total.HasValue ? $"{used:0.0} / {total:0.0} GiB" : Format(used, "GiB");
}
