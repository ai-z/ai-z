using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text;
using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.Windows.Storage.Pickers;

namespace Aiz.Gui;

internal sealed class DmonColumn(string name, string unit, double minimumWidth, Style cellStyle,
    TextAlignment alignment = TextAlignment.Right) : INotifyPropertyChanged
{
    public string Name => name;
    public string Unit => unit;
    public Visibility UnitVisibility => unit.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
    public Style CellStyle => cellStyle;
    public TextAlignment Alignment => alignment;
    public double MinimumWidth { get; } = minimumWidth;
    public double Width { get; private set; } = minimumWidth;
    public event PropertyChangedEventHandler? PropertyChanged;
    internal void Resize(double width)
    {
        if (width == Width) return;
        Width = width;
        PropertyChanged?.Invoke(this, new(nameof(Width)));
    }
}

internal sealed class DmonSampleBand(bool alternate) : INotifyPropertyChanged
{
    internal bool Alternate => alternate;
    public Visibility Band => alternate ? Visibility.Visible : Visibility.Collapsed;
    public Visibility Latest { get; private set; } = Visibility.Visible;
    public event PropertyChangedEventHandler? PropertyChanged;
    internal void MarkHistorical()
    {
        Latest = Visibility.Collapsed;
        PropertyChanged?.Invoke(this, new(nameof(Latest)));
    }
}

internal sealed record DmonCell(string Text, DmonColumn Column);
internal sealed record DmonRowModel(DmonSampleBand Sample, DmonCell[] Cells);

public sealed partial class DmonView : UserControl
{
    private readonly record struct MetricColumn(string Group, string Name, string Unit)
    {
        public double MinimumWidth => Math.Max(54, Math.Max(Name.Length, Unit.Length) * 8 + 16);
        public string Read(Gpu gpu)
        {
            foreach (var metric in gpu.Metrics)
                if (metric.Group == Group && metric.Name == Name && metric.Unit == Unit && metric.Available)
                    return metric.Value;
            return "-";
        }
    }

    private static readonly char[] GroupOrder = "pucmtevfbrlahxiq".ToCharArray();
    private readonly List<Snapshot> samples = [];
    private readonly ObservableCollection<DmonRowModel> rows = [];
    private readonly Dictionary<string, HashSet<MetricColumn>> reportedColumns = [];
    private readonly HashSet<char> selectedGroups = ['p', 'u', 'c'];
    private MetricColumn[] columns = [];
    private DmonColumn[] tableColumns = [];
    private DmonSampleBand? newestBand;
    private Snapshot? latest;
    private string[] deviceIds = [];
    private int renderedDevice = int.MinValue;
    private bool columnsChanged = true;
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
        UpdateDeviceItems();
        UpdateGroupLabel();
    }

    internal void AddSample(Snapshot sample)
    {
        latest = sample;
        samples.Add(sample);
        if (samples.Count > 500) samples.RemoveAt(0);
        var ids = sample.Devices.Select(gpu => gpu.Id).ToArray();
        if (!ids.SequenceEqual(deviceIds))
        {
            foreach (var removed in deviceIds.Except(ids)) reportedColumns.Remove(removed);
            deviceIds = ids;
            UpdateDeviceItems();
            columnsChanged = true;
        }
        foreach (var gpu in sample.Devices)
        {
            if (!reportedColumns.TryGetValue(gpu.Id, out var reported))
                reportedColumns[gpu.Id] = reported = [];
            foreach (var metric in gpu.Metrics)
                if (metric.Available && metric.Group.Length == 1 && reported.Add(new(metric.Group, metric.Name, metric.Unit)))
                    columnsChanged = true;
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
        columnsChanged = true;
        UpdateGroupLabel();
        RefreshTable();
    }

    private void SelectAllGroups(object sender, RoutedEventArgs args)
    {
        changingGroups = true;
        selectedGroups.Clear();
        selectedGroups.UnionWith(GroupOrder);
        columnsChanged = true;
        foreach (var item in GroupMenu.Items.OfType<ToggleMenuFlyoutItem>()) item.IsChecked = true;
        changingGroups = false;
        UpdateGroupLabel();
        RefreshTable();
    }

    private void UpdateGroupLabel() => MetricsButton.Content = selectedGroups.Count == GroupOrder.Length
        ? Strings.Get("AllMetrics") : string.Format(Strings.Get("MetricGroups"), selectedGroups.Count);

    internal void TogglePause(object sender, RoutedEventArgs args)
    {
        paused = !paused;
        PauseButton.Content = Strings.Get(paused ? "Resume" : "Pause");
        if (!paused) RefreshTable();
        UpdateStatus();
    }

    private void RefreshTable()
    {
        if (latest is null || Rows is null) return;
        if (columnsChanged || renderedDevice != SelectedDevice)
        {
            var next = deviceIds.Where((id, index) => IncludeDevice(index))
                .SelectMany(id => reportedColumns[id])
                .Where(column => selectedGroups.Contains(column.Group[0])).Distinct().ToArray();
            if (renderedDevice != SelectedDevice || !columns.SequenceEqual(next))
            {
                renderedDevice = SelectedDevice;
                columns = next;
                BuildHeader();
                rows.Clear();
                newestBand = null;
                lastRendered = 0;
            }
            columnsChanged = false;
        }
        RenderRows(samples.Where(sample => sample.TimeMs > lastRendered));
        UpdateDeviceSummary();
        UpdateStatus();
    }

    private void BuildHeader()
    {
        Style CellStyle(string key) => (Style)Resources[key];
        tableColumns = [
            new(Strings.Get("DmonTime"), "", 116, CellStyle("TimeCell"), TextAlignment.Left),
            new(Strings.Get("GPU"), "", 46, CellStyle("NumberCell")),
            ..columns.Select(column => new DmonColumn(column.Name, column.Unit == "-" ? "" : column.Unit,
                column.MinimumWidth, CellStyle(column.Name switch {
                    "util" => "UtilCell", "rxpci" => "RxCell", "txpci" => "TxCell", _ => "NumberCell"
                })))];
        FitColumns(TableViewport.ActualWidth);
        Header.ItemsSource = tableColumns;
    }

    private void ResizeTable(object sender, SizeChangedEventArgs args) => FitColumns(args.NewSize.Width);

    private void FitColumns(double viewportWidth)
    {
        if (tableColumns.Length <= 2) return;
        double extra = Math.Max(0, viewportWidth - tableColumns.Sum(column => column.MinimumWidth));
        int count = tableColumns.Length - 2;
        for (int i = 0; i < count; i++)
        {
            var column = tableColumns[i + 2];
            column.Resize(column.MinimumWidth + Math.Floor(extra * (i + 1) / count) - Math.Floor(extra * i / count));
        }
    }

    private void RenderRows(IEnumerable<Snapshot> pending)
    {
        foreach (var sample in pending)
        {
            DmonSampleBand? band = null;
            string time = DateTimeOffset.FromUnixTimeMilliseconds(sample.TimeMs).ToLocalTime().ToString("HH:mm:ss.fff");
            for (int index = 0; index < sample.Devices.Length; index++)
            {
                if (!IncludeDevice(index)) continue;
                var gpu = sample.Devices[index];
                if (band == null)
                {
                    newestBand?.MarkHistorical();
                    band = new DmonSampleBand(newestBand is { Alternate: false });
                    newestBand = band;
                }
                rows.Add(new DmonRowModel(band, [
                    new(time, tableColumns[0]), new(index.ToString(), tableColumns[1]),
                    ..columns.Select((column, i) => new DmonCell(column.Read(gpu), tableColumns[i + 2]))]));
                if (rows.Count > 200) rows.RemoveAt(0);
            }
            lastRendered = Math.Max(lastRendered, sample.TimeMs);
        }
    }

    private void UpdateDeviceSummary()
    {
        if (latest is null) { DeviceSummary.Text = Strings.Get("Detecting"); return; }
        var names = latest.Devices.Select((gpu, index) => (gpu, index)).Where(item => IncludeDevice(item.index))
            .Select(item => $"GPU {item.index} · {item.gpu.Name}" +
                (item.gpu.MemoryTotal is double memory ? $" ({memory:0.#} GiB)" : ""));
        string summary = latest.Devices.Length == 0 ? Strings.Get("NoAdapters") : string.Join("\u2003\u2003", names);
        if (DeviceSummary.Text != summary) DeviceSummary.Text = summary;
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
                    var values = columns.Select(column => column.Read(gpu));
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
