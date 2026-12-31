using System.Collections.ObjectModel;
using System.ComponentModel;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Input;
using Windows.Storage;
using Windows.System;

namespace Aiz.Gui;

internal sealed record ProcessData(uint Pid, ulong? Created, string Name, string Path, double? Cpu,
    ulong? WorkingSet, double? Gpu, double? GpuMemory, double? Read, double? Write);

public sealed class ProcessRow : INotifyPropertyChanged
{
    internal ProcessData Data { get; private set; }
    public ProcessWidths LayoutWidths { get; }
    internal ProcessRow(ProcessData data, ProcessWidths widths)
    {
        Data = data;
        LayoutWidths = widths;
    }
    public string Name => Data.Name;
    public uint Pid => Data.Pid;
    public override string ToString() => $"{Name}, PID {Pid}";
    public string Path => Data.Path;
    public string Cpu => Number(Data.Cpu, "%");
    public string Memory => Number(Data.WorkingSet / 1048576.0, "MiB");
    public string Gpu => Number(Data.Gpu, "%");
    public string GpuMemory => Number(Data.GpuMemory * 1024, "MiB");
    public string Read => Number(Data.Read / 1048576.0, "MiB/s");
    public string Write => Number(Data.Write / 1048576.0, "MiB/s");
    private static string Number(double? n, string unit) => n.HasValue ? $"{n:0.#} {unit}" : "—";
    public event PropertyChangedEventHandler? PropertyChanged;

    internal void Update(ProcessData data)
    {
        var old = Data;
        Data = data;
        void Notify(string name) => PropertyChanged?.Invoke(this, new(name));
        if (Name != old.Name) Notify(nameof(Name));
        if (Path != old.Path) Notify(nameof(Path));
        if (old.Cpu != data.Cpu) Notify(nameof(Cpu));
        if (old.WorkingSet != data.WorkingSet) Notify(nameof(Memory));
        if (old.Gpu != data.Gpu) Notify(nameof(Gpu));
        if (old.GpuMemory != data.GpuMemory) Notify(nameof(GpuMemory));
        if (old.Read != data.Read) Notify(nameof(Read));
        if (old.Write != data.Write) Notify(nameof(Write));
    }
}

public sealed class ProcessWidths : INotifyPropertyChanged
{
    private readonly double[] sizes = [190, 64, 84, 110, 84, 120, 112, 112];
    internal static readonly string[] Properties = [nameof(Name), nameof(Pid), nameof(Cpu), nameof(Memory),
        nameof(Gpu), nameof(GpuMemory), nameof(Read), nameof(Write)];
    public double Name => sizes[0];
    public double Pid => sizes[1];
    public double Cpu => sizes[2];
    public double Memory => sizes[3];
    public double Gpu => sizes[4];
    public double GpuMemory => sizes[5];
    public double Read => sizes[6];
    public double Write => sizes[7];
    internal double Width(int index) => sizes[index];
    internal void Resize(int index, double change)
    {
        double width = Math.Clamp(sizes[index] + change, 48, 700);
        if (width == sizes[index]) return;
        sizes[index] = width;
        PropertyChanged?.Invoke(this, new(Properties[index]));
    }
    public event PropertyChangedEventHandler? PropertyChanged;
}

public sealed partial class ProcessView : UserControl
{
    private readonly ObservableCollection<ProcessRow> visible = [];
    private readonly Dictionary<(uint, ulong?), ProcessRow> rows = [];
    private static readonly string[] columns = ["Name", "PID", "CPU", "Working set", "GPU", "GPU memory", "I/O read", "I/O write"];
    private readonly List<Button> sortButtons = [];
    private readonly ProcessWidths Widths = new();
    private readonly InputSystemCursor resizeCursor = InputSystemCursor.Create(InputSystemCursorShape.SizeWestEast);
    private int sort = 2;
    private bool descending = true;
    internal bool Paused { get; private set; }

    internal void TogglePause(object sender, RoutedEventArgs args)
    {
        Paused = !Paused;
        PauseButton.Content = Strings.Get(Paused ? "Resume" : "Pause");
    }

    private void ChangeFilter(object sender, RoutedEventArgs args) => Apply();

    public ProcessView()
    {
        InitializeComponent();
        List.ItemsSource = visible;
        for (int i = 0; i < columns.Length; ++i)
        {
            int column = i;
            var header = new Grid { Width = Widths.Width(i) };
            Widths.PropertyChanged += (_, e) => {
                if (e.PropertyName == ProcessWidths.Properties[column]) header.Width = Widths.Width(column);
            };
            header.ColumnDefinitions.Add(new ColumnDefinition());
            header.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(8) });
            var b = new Button { Padding = new Thickness(2,4,2,4), HorizontalAlignment = HorizontalAlignment.Stretch,
                HorizontalContentAlignment = i == 0 ? HorizontalAlignment.Left : HorizontalAlignment.Right,
                Style = (Style)Application.Current.Resources["SubtleButtonStyle"] };
            b.Click += (_, _) => SetSort(column);
            header.Children.Add(b);
            sortButtons.Add(b);
            var grip = new Thumb { Width = 8, MinHeight = 26, IsTabStop = true, Style = (Style)Resources["ColumnGrip"] };
            string resize = string.Format(Strings.Get("ResizeColumn"), Strings.Get(columns[i]));
            AutomationProperties.SetName(grip, resize);
            ToolTipService.SetToolTip(grip, resize);
            grip.PointerEntered += (_, _) => ProtectedCursor = resizeCursor;
            grip.PointerExited += (_, _) => ProtectedCursor = null;
            grip.DragDelta += (_, e) => Widths.Resize(column, e.HorizontalChange);
            grip.KeyDown += (_, e) => {
                if (e.Key is not (VirtualKey.Left or VirtualKey.Right)) return;
                Widths.Resize(column, e.Key == VirtualKey.Left ? -8 : 8);
                e.Handled = true;
            };
            Grid.SetColumn(grip, 1);
            header.Children.Add(grip);
            Headers.Children.Add(header);
        }
        var find = new KeyboardAccelerator { Key = VirtualKey.F, Modifiers = VirtualKeyModifiers.Control };
        find.Invoked += (_, e) => {
            if (Visibility != Visibility.Visible) return;
            Search.Focus(FocusState.Keyboard);
            Search.SelectAll();
            e.Handled = true;
        };
        KeyboardAccelerators.Add(find);
        UpdateHeaders();
        Apply();
    }

    internal void ShowError(string message) => Count.Text = message;

    internal void Update(ProcessData[] next)
    {
        if (Paused) return;
        HashSet<(uint, ulong?)> keys = [];
        foreach (var p in next)
        {
            var key = (p.Pid, p.Created);
            keys.Add(key);
            if (rows.TryGetValue(key, out var row)) row.Update(p);
            else rows[key] = new(p, Widths);
        }
        foreach (var key in rows.Keys.Where(k => !keys.Contains(k)).ToList()) rows.Remove(key);
        Apply();
    }

    private double? SortValue(ProcessData p) => sort switch {
        1 => p.Pid, 2 => p.Cpu, 3 => p.WorkingSet, 4 => p.Gpu, 5 => p.GpuMemory,
        6 => p.Read, 7 => p.Write, _ => null };

    private void SetSort(int column)
    {
        descending = column == sort ? !descending : column >= 2;
        sort = column;
        UpdateHeaders();
        Apply();
    }

    private void UpdateHeaders()
    {
        for (int i = 0; i < sortButtons.Count; ++i)
        {
            string name = Strings.Get(columns[i]);
            sortButtons[i].Content = name + (i == sort ? (descending ? " ↓" : " ↑") : "");
            AutomationProperties.SetName(sortButtons[i], i == sort
                ? $"{name}, {Strings.Get(descending ? "Descending" : "Ascending")}" : name);
        }
    }

    private void Apply()
    {
        var query = rows.Values.Where(r => r.Name.Contains(Search.Text, StringComparison.CurrentCultureIgnoreCase)
            || r.Pid.ToString().Contains(Search.Text));
        if (GpuOnly.IsChecked == true) query = query.Where(row => row.Data.Gpu > 0 || row.Data.GpuMemory > 0);
        IOrderedEnumerable<ProcessRow> sorted;
        if (sort == 0)
            sorted = descending ? query.OrderByDescending(r => r.Name, StringComparer.CurrentCultureIgnoreCase)
                                : query.OrderBy(r => r.Name, StringComparer.CurrentCultureIgnoreCase);
        else
        {
            sorted = query.OrderBy(r => !SortValue(r.Data).HasValue);
            sorted = descending ? sorted.ThenByDescending(r => SortValue(r.Data)) : sorted.ThenBy(r => SortValue(r.Data));
        }
        var next = sorted.ThenBy(r => r.Pid).ToArray();
        var retained = next.ToHashSet();
        var selected = List.SelectedItem as ProcessRow;
        for (int i = visible.Count - 1; i >= 0; --i)
            if (!retained.Contains(visible[i])) visible.RemoveAt(i);
        for (int i = 0; i < next.Length; ++i)
        {
            if (i < visible.Count && visible[i] == next[i]) continue;
            int from = visible.IndexOf(next[i]);
            if (from < 0) visible.Insert(i, next[i]);
            else visible.Move(from, i);
        }
        if (selected != null && retained.Contains(selected) && List.SelectedItem != selected) List.SelectedItem = selected;
        UpdateActions();
        Count.Text = string.Format(Strings.Get("ProcessesCount"), next.Length, rows.Count);
    }

    private void Filter(object sender, TextChangedEventArgs args) { if (List != null) Apply(); }
    private void SelectRow(object sender, SelectionChangedEventArgs args) => UpdateActions();
    private void UpdateActions()
    {
        var row = List.SelectedItem as ProcessRow;
        EndTask.IsEnabled = row?.Data.Created.HasValue == true && row.Pid != Environment.ProcessId;
        OpenLocation.IsEnabled = !string.IsNullOrWhiteSpace(row?.Path);
    }

    private async void LocateFile(object sender, RoutedEventArgs args)
    {
        if (List.SelectedItem is not ProcessRow row || string.IsNullOrWhiteSpace(row.Path)) return;
        try
        {
            var file = await StorageFile.GetFileFromPathAsync(row.Path);
            var folder = await file.GetParentAsync();
            var options = new FolderLauncherOptions();
            options.ItemsToSelect.Add(file);
            if (folder == null || !await Launcher.LaunchFolderAsync(folder, options))
                throw new IOException(Strings.Get("LocationUnavailable"));
        }
        catch (Exception e)
        {
            await new ContentDialog { XamlRoot = XamlRoot, Title = Strings.Get("LocationUnavailable"),
                Content = e.Message, CloseButtonText = Strings.Get("Close") }.ShowAsync();
        }
    }
    private async void ConfirmEnd(object sender, RoutedEventArgs args)
    {
        if (List.SelectedItem is not ProcessRow row || row.Data.Created is not ulong creation) return;
        var dialog = new ContentDialog { XamlRoot = XamlRoot, Title = string.Format(Strings.Get("EndTitle"), row.Name),
            Content = string.Format(Strings.Get("EndMessage"), row.Pid), PrimaryButtonText = Strings.Get("End task"),
            CloseButtonText = Strings.Get("Cancel"), DefaultButton = ContentDialogButton.Close };
        if (await dialog.ShowAsync() != ContentDialogResult.Primary) return;
        uint error = Telemetry.EndTask(row.Pid, creation);
        if (error != 0)
            await new ContentDialog { XamlRoot = XamlRoot, Title = Strings.Get("EndFailed"),
                Content = new Win32Exception((int)error).Message, CloseButtonText = Strings.Get("Close") }.ShowAsync();
    }
}
