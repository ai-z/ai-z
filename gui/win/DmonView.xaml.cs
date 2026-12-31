using System.Collections.ObjectModel;
using System.Text;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.Windows.Storage.Pickers;

namespace Aiz.Gui;

internal sealed record DmonCell(string Text, double Width);
internal sealed record DmonRowModel(string Time, string Gpu, DmonCell[] Cells);

public sealed partial class DmonView : UserControl
{
    private sealed record MetricColumn(string Name, string Unit, double Width);

    private static readonly char[] GroupOrder = "pucmtevfbrlahxiq".ToCharArray();
    private readonly List<Snapshot> samples = [];
    private readonly ObservableCollection<DmonRowModel> rows = [];
    private readonly HashSet<char> selectedGroups = ['p', 'u', 'c'];
    private MetricColumn[] columns = [];
    private Snapshot? latest;
    private string[] deviceIds = [];
    private string schemaKey = "";
    private long lastRendered;
    private bool changingDevices, changingGroups, paused;

    internal WindowId WindowId { get; set; }
    internal bool Paused => paused;
    internal int RowCount => rows.Count;
    internal int ColumnCount => columns.Length + 2;
    internal void ShowPage() { if (!paused) RefreshTable(); }

    public DmonView()
    {
        InitializeComponent();
        Rows.ItemsSource = rows;
        MetricsButton.Content = string.Format(Strings.Get("MetricGroups"), string.Join("", GroupOrder.Where(selectedGroups.Contains)));
    }

    internal void AddSample(Snapshot sample)
    {
        latest = sample;
        samples.Add(sample);
        if (samples.Count > 500) samples.RemoveAt(0);
        var ids = sample.Devices.Select(gpu => gpu.Id).ToArray();
        if (!ids.SequenceEqual(deviceIds))
        {
            deviceIds = ids;
            UpdateDeviceItems();
        }
        if (Visibility == Visibility.Visible && !paused) RefreshTable();
    }

    private void UpdateDeviceItems()
    {
        changingDevices = true;
        int selected = DeviceFilter.SelectedIndex;
        DeviceFilter.Items.Clear();
        DeviceFilter.Items.Add(Strings.Get("AllGpus"));
        for (int i = 0; i < deviceIds.Length; i++)
            DeviceFilter.Items.Add($"GPU {i} · {latest?.Devices[i].Name}");
        DeviceFilter.SelectedIndex = Math.Clamp(selected, 0, deviceIds.Length);
        changingDevices = false;
    }

    private int SelectedDevice => DeviceFilter.SelectedIndex - 1;
    private bool IncludeDevice(int index) => SelectedDevice < 0 || SelectedDevice == index;

    private void ChangeDevice(object sender, SelectionChangedEventArgs args)
    {
        if (!changingDevices) RefreshTable();
    }

    private void ToggleGroup(object sender, RoutedEventArgs args)
    {
        if (changingGroups || sender is not ToggleMenuFlyoutItem item || item.Tag is not string group || group.Length != 1) return;
        if (item.IsChecked) selectedGroups.Add(group[0]);
        else selectedGroups.Remove(group[0]);
        UpdateGroupLabel();
        RefreshTable();
    }

    private void SelectAllGroups(object sender, RoutedEventArgs args)
    {
        changingGroups = true;
        selectedGroups.Clear();
        selectedGroups.UnionWith(GroupOrder);
        foreach (var item in GroupMenu.Items.OfType<ToggleMenuFlyoutItem>()) item.IsChecked = true;
        changingGroups = false;
        UpdateGroupLabel();
        RefreshTable();
    }

    private void UpdateGroupLabel() => MetricsButton.Content = selectedGroups.Count == GroupOrder.Length
        ? Strings.Get("AllMetrics") : string.Format(Strings.Get("MetricGroups"), string.Join("", GroupOrder.Where(selectedGroups.Contains)));

    internal void TogglePause(object sender, RoutedEventArgs args)
    {
        paused = !paused;
        PauseButton.Content = Strings.Get(paused ? "Resume" : "Pause");
        if (!paused) RefreshTable();
        UpdateStatus();
    }

    private MetricColumn[] BuildColumns()
    {
        if (latest is null) return [];
        var result = new List<MetricColumn>();
        var seen = new HashSet<string>();
        for (int index = 0; index < latest.Devices.Length; index++)
        {
            if (!IncludeDevice(index)) continue;
            foreach (var metric in latest.Devices[index].Metrics)
            {
                if (metric.Group.Length != 1 || !selectedGroups.Contains(metric.Group[0]) || !metric.Available) continue;
                if (!seen.Add($"{metric.Group}:{metric.Name}:{metric.Unit}")) continue;
                double width = Math.Clamp(Math.Max(metric.Name.Length, metric.Unit.Length + 2) * 7 + 20, 64, 156);
                result.Add(new MetricColumn(metric.Name, metric.Unit, width));
            }
        }
        return result.ToArray();
    }

    private void RefreshTable()
    {
        if (latest is null || Rows is null) return;
        columns = BuildColumns();
        string nextSchema = $"{SelectedDevice}:{string.Join("", GroupOrder.Where(selectedGroups.Contains))}:" +
            string.Join("|", columns.Select(column => $"{column.Name}:{column.Unit}"));
        if (schemaKey != nextSchema)
        {
            schemaKey = nextSchema;
            BuildHeader();
            rows.Clear();
            lastRendered = 0;
        }
        RenderRows(samples.Where(sample => sample.TimeMs > lastRendered));
        UpdateDeviceSummary();
        UpdateStatus();
    }

    private void BuildHeader()
    {
        Header.Children.Clear();
        Header.Children.Add(HeaderCell("time\nHH:MM:SS.mmm", 104));
        Header.Children.Add(HeaderCell("gpu\nIdx", 46));
        foreach (var column in columns)
            Header.Children.Add(HeaderCell($"{column.Name}\n{column.Unit}", column.Width));
    }

    private static TextBlock HeaderCell(string text, double width) => new()
    {
        Text = text,
        Width = width,
        FontFamily = new Microsoft.UI.Xaml.Media.FontFamily("Consolas"),
        Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["AccentTextFillColorPrimaryBrush"]
    };

    private void RenderRows(IEnumerable<Snapshot> pending)
    {
        foreach (var sample in pending)
        {
            for (int index = 0; index < sample.Devices.Length; index++)
            {
                if (!IncludeDevice(index)) continue;
                var gpu = sample.Devices[index];
                var cells = columns.Select(column =>
                {
                    var metric = gpu.Metrics.FirstOrDefault(item => item.Name == column.Name && item.Unit == column.Unit);
                    return new DmonCell(metric?.Value ?? "-", column.Width);
                }).ToArray();
                rows.Add(new DmonRowModel(DateTimeOffset.FromUnixTimeMilliseconds(sample.TimeMs).ToLocalTime()
                    .ToString("HH:mm:ss.fff"), index.ToString(), cells));
                if (rows.Count > 200) rows.RemoveAt(0);
            }
            lastRendered = Math.Max(lastRendered, sample.TimeMs);
        }
        if (rows.Count != 0) Rows.ScrollIntoView(rows[^1], ScrollIntoViewAlignment.Leading);
    }

    private void UpdateDeviceSummary()
    {
        if (latest is null) { DeviceSummary.Text = Strings.Get("Detecting"); return; }
        DeviceSummary.Text = string.Join("\n", latest.Devices.Select((gpu, index) => (gpu, index))
            .Where(item => IncludeDevice(item.index)).Select(item =>
                $"GPU {item.index} = {item.gpu.Name} ({item.gpu.MemoryTotal?.ToString("0.#") ?? "—"} GiB)"));
    }

    private void UpdateStatus()
    {
        if (paused) { DmonStatus.Text = Strings.Get("PausedSampling"); return; }
        DmonStatus.Text = latest is null ? Strings.Get("Detecting") :
            string.Format(Strings.Get("Updated"), DateTimeOffset.FromUnixTimeMilliseconds(latest.TimeMs).ToLocalTime());
    }

    private async void ExportCsv(object sender, RoutedEventArgs args)
    {
        if (latest is null) return;
        try
        {
            var picker = new FileSavePicker(WindowId)
            {
                SuggestedFileName = $"ai-z-dmon-{DateTime.Now:yyyyMMdd-HHmmss}.csv",
                DefaultFileExtension = ".csv"
            };
            picker.FileTypeChoices.Add("CSV", [".csv"]);
            var file = await picker.PickSaveFileAsync();
            if (file is null) return;
            var lines = new List<string> { CsvRow(["time", "gpu", ..columns.Select(column =>
                column.Unit == "-" ? column.Name : $"{column.Name}[{column.Unit}]")]) };
            foreach (var sample in samples)
            {
                for (int index = 0; index < sample.Devices.Length; index++)
                {
                    if (!IncludeDevice(index)) continue;
                    var gpu = sample.Devices[index];
                    var values = columns.Select(column => gpu.Metrics.FirstOrDefault(item =>
                        item.Name == column.Name && item.Unit == column.Unit)?.Value ?? "-");
                    lines.Add(CsvRow([
                        DateTimeOffset.FromUnixTimeMilliseconds(sample.TimeMs).ToLocalTime().ToString("yyyy-MM-dd HH:mm:ss.fff"),
                        index.ToString(), ..values
                    ]));
                }
            }
            await File.WriteAllLinesAsync(file.Path, lines, new UTF8Encoding(false));
            DmonStatus.Text = file.Path;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            DmonStatus.Text = Strings.Get("ExportFailed");
        }
    }

    private static string CsvRow(IEnumerable<string> values) => string.Join(",", values.Select(value =>
        value.Contains(',') || value.Contains('"') || value.Contains('\n') ? $"\"{value.Replace("\"", "\"\"")}\"" : value));
}
