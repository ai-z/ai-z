using System.Runtime.InteropServices;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Input;
using VirtualKey = Windows.System.VirtualKey;

namespace Aiz.Gui;

public sealed partial class MainWindow : Window
{
    private readonly DispatcherQueueTimer timer;
    private Telemetry? engine;
    private Snapshot? latest;
    private readonly Dictionary<string, List<PointSample>> history = new();
    private string[] deviceIds = [];
    private bool minimized;
    private bool closed;
    private bool started;
    private bool themeReady;
    private readonly record struct PointSample(long Time, double? Util, double? Dedicated, double? Power, uint Cadence);
    private long? inspectedTime;
    private double chartMaximum = 100;
    private uint Interval => Speed.SelectedIndex switch { 0 => 200, 2 => 2000, _ => 500 };
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr hwnd);

    public MainWindow()
    {
        InitializeComponent();
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(Chrome);
        string savedTheme = GuiSettingsStore.LoadTheme();
        ThemeChoices.SelectedIndex = savedTheme switch { "Light" => 1, "Dark" => 2, _ => 0 };
        ApplyTheme(savedTheme);
        themeReady = true;
        Nav.SelectedItem = NavOverview;
        DmonPage.WindowId = AppWindow.Id;
        AppWindow.SetIcon(Path.Combine(AppContext.BaseDirectory, "ai-z.ico"));
        if (DisplayArea.GetFromWindowId(AppWindow.Id, DisplayAreaFallback.Primary) is { } display)
        {
            var area = display.WorkArea;
            AppWindow.Resize(new Windows.Graphics.SizeInt32(Math.Min(area.Width, 1440), Math.Min(area.Height, 884)));
        }
        Layout.ActualThemeChanged += (_, _) => Chart.Invalidate();
        timer = DispatcherQueue.CreateTimer();
        timer.Interval = TimeSpan.FromMilliseconds(200);
        timer.Tick += (_, _) => Update();
        AppWindow.Changed += WindowChanged;
        AppWindow.Closing += CloseWindow;
        Closed += (_, _) => StopUpdates()?.Dispose();
    }

    private Telemetry? StopUpdates()
    {
        if (closed) return null;
        closed = true;
        timer.Stop();
        dashboard?.Clear();
        AppWindow.Changed -= WindowChanged;
        benchmarks.Cancel();
        var current = engine;
        engine = null;
        return current;
    }

    private async void CloseWindow(AppWindow sender, AppWindowClosingEventArgs args)
    {
        args.Cancel = true;
        if (closed) return;
        var current = StopUpdates();
        if (current != null) await Task.Run(current.Dispose);
        sender.Closing -= CloseWindow;
        Close();
    }

    private void Start(object sender, RoutedEventArgs args)
    {
        if (started) return;
        started = true;
        // The first layout can complete while the native worker discovers adapters.
        DispatcherQueue.TryEnqueue(DispatcherQueuePriority.Low, () =>
        {
            if (closed) return;
            try
            {
                engine = Telemetry.Start();
                if (engine.IsInvalid) throw new InvalidOperationException("Could not start the telemetry engine.");
                ApplySpeed();
            }
            catch (Exception error)
            {
                Status.Text = error.Message;
                Notice(error.Message);
            }
        });
    }

    private void WindowChanged(AppWindow sender, AppWindowChangedEventArgs args)
    {
        bool next = IsIconic(WinRT.Interop.WindowNative.GetWindowHandle(this));
        if (next == minimized) return;
        minimized = next;
        ApplySpeed();
    }

    private void ChangeSpeed(object sender, SelectionChangedEventArgs args) => ApplySpeed();

    private void ChooseAppearance(object sender, RoutedEventArgs args)
    {
        if (sender is MenuFlyoutItem item && int.TryParse(item.Tag as string, out int index))
            ThemeChoices.SelectedIndex = index;
    }

    private void ChangeTheme(object sender, SelectionChangedEventArgs args)
    {
        if (!themeReady) return;
        string theme = (ThemeChoices.SelectedItem as RadioButton)?.Tag as string ?? "System";
        ApplyTheme(theme);
        try
        {
            GuiSettingsStore.SaveTheme(theme);
            ThemeStatus.Text = Strings.Get("ThemeSaved");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            ThemeStatus.Text = Strings.Get("SettingsSaveFailed");
        }
    }

    private void ApplyTheme(string theme)
    {
        var requested = theme switch
        {
            "Light" => ElementTheme.Light,
            "Dark" => ElementTheme.Dark,
            _ => ElementTheme.Default
        };
        if (Content is FrameworkElement root) root.RequestedTheme = requested;
        Layout.RequestedTheme = requested;
        Chart.Invalidate();
    }

    private void ApplySpeed()
    {
        if (engine is null || engine.IsInvalid || closed) return;
        engine.SetInterval(minimized ? 0 : Interval);
        if (minimized) timer.Stop();
        else timer.Start();
    }

    private void Update()
    {
        if (minimized || closed || engine is null) return;
        UpdateActivePage();
        var next = engine.Read();
        if (next is null)
        {
            if (latest is not null && DateTimeOffset.UtcNow.ToUnixTimeMilliseconds() - latest.TimeMs > Math.Max(3000, Interval * 3))
            {
                Status.Text = string.Format(Strings.Get("LastSample"), DateTimeOffset.FromUnixTimeMilliseconds(latest.TimeMs).ToLocalTime());
                Chart.Invalidate();
            }
            return;
        }
        if (Environment.GetEnvironmentVariable("AI_Z_GUI_TEST_NO_GPU") == "1") next = next with { Devices = [] };
        ApplySnapshot(next);
    }

    private void ApplySnapshot(Snapshot next)
    {
        latest = next;
        TimelinesPage.AddSample(next);
        DmonPage.AddSample(next);
        Cpu.Text = Format(next.Cpu, "%");
        Ram.Text = Memory(next.UsedGiB, next.TotalGiB);
        foreach (var gpu in next.Devices)
        {
            if (!history.TryGetValue(gpu.Id, out var values))
                history[gpu.Id] = values = [];
            values.RemoveAll(point => point.Time < next.TimeMs - 60000 || point.Time > next.TimeMs);
            values.Add(new(next.TimeMs, gpu.Util, gpu.Dedicated, gpu.Power, Interval));
        }

        var ids = next.Devices.Select(gpu => gpu.Id).ToArray();
        if (!ids.SequenceEqual(deviceIds))
        {
            string? selected = deviceIds.ElementAtOrDefault(Adapters.SelectedIndex);
            foreach (var removed in deviceIds.Except(ids))
            {
                history.Remove(removed);
            }
            deviceIds = ids;
            Adapters.ItemsSource = next.Devices.Select(gpu => gpu.Name).ToArray();
            Adapters.SelectedIndex = ids.Length == 0 ? -1 : Math.Max(0, Array.IndexOf(ids, selected));
        }
        Status.Text = next.Error ?? (ids.Length == 0 ? Strings.Get("NoAdapters") :
            string.Format(Strings.Get("Updated"), DateTimeOffset.FromUnixTimeMilliseconds(next.TimeMs).ToLocalTime()));
        if (activePage == "Performance") RefreshDetails();
    }

    private static string Format(double? value, string unit) =>
        value is double number ? $"{number:0.#} {unit}" : "—";

    private static string Memory(double? used, double? total) =>
        used.HasValue && total.HasValue ? $"{used:0.0} / {total:0.0} GiB" : Format(used, "GiB");

    private Gpu? Selected => latest?.Devices.ElementAtOrDefault(Adapters.SelectedIndex);
    private void SelectDevice(object sender, SelectionChangedEventArgs args)
    {
        inspectedTime = null;
        RefreshDetails();
    }
    private List<PointSample>? SelectedHistory => Selected is { } gpu ? history.GetValueOrDefault(gpu.Id) : null;
    private string ChartUnit => Series.SelectedIndex switch { 1 => "GiB", 2 => "W", _ => "%" };
    private double? Reading(PointSample point) => Series.SelectedIndex switch
        { 1 => point.Dedicated, 2 => point.Power, _ => point.Util };

    private static double NiceMaximum(double peak)
    {
        if (peak <= 0) return 1;
        double magnitude = Math.Pow(10, Math.Floor(Math.Log10(peak)));
        double step = peak / magnitude;
        return magnitude * (step <= 1 ? 1 : step <= 2 ? 2 : step <= 5 ? 5 : 10);
    }

    private void InspectChart(object sender, PointerRoutedEventArgs e)
    {
        if (Chart.ActualWidth <= 0) return;
        double position = Math.Clamp(e.GetCurrentPoint(Chart).Position.X / Chart.ActualWidth, 0, 1);
        inspectedTime = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds() - (long)((1 - position) * 60000);
        UpdateInspection();
        Chart.Invalidate();
    }

    private void LeaveChart(object sender, PointerRoutedEventArgs e) => ClearInspection();
    private void ResetInspection(object sender, RoutedEventArgs e) => ClearInspection();
    private void ClearInspection()
    {
        inspectedTime = null;
        Inspected.Text = "";
        Chart.Invalidate();
    }

    private void ChartKey(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key == VirtualKey.Escape) { ClearInspection(); e.Handled = true; return; }
        if (e.Key is not (VirtualKey.Left or VirtualKey.Right) || SelectedHistory is not { Count: > 0 } points) return;
        long time = inspectedTime ?? points[^1].Time;
        int index = e.Key == VirtualKey.Left ? Math.Max(0, points.FindLastIndex(p => p.Time < time))
            : points.FindIndex(p => p.Time > time);
        inspectedTime = points[index < 0 ? points.Count - 1 : index].Time;
        UpdateInspection();
        Chart.Invalidate();
        e.Handled = true;
    }

    private void UpdateInspection()
    {
        string label = "";
        if (inspectedTime is long t && SelectedHistory is { Count: > 0 } points)
        {
            var point = points.MinBy(p => Math.Abs(p.Time - t));
            bool close = Math.Abs(point.Time - t) <= Math.Max(500, point.Cadence);
            var stamp = DateTimeOffset.FromUnixTimeMilliseconds(close ? point.Time : t).ToLocalTime();
            label = $"{stamp:T}   {Format(close ? Reading(point) : null, ChartUnit)}";
        }
        Inspected.Text = label;
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetHelpText(Chart, label.Length == 0 ? Strings.Get("ChartKeys") : label);
    }

    private void RefreshDetails()
    {
        if (Chart is null) return;
        var gpu = Selected;
        if (Series == null) return;
        var points = SelectedHistory;
        double peak = points is { Count: > 0 } ? points.Max(p => Reading(p) ?? 0) : 0;
        chartMaximum = Series.SelectedIndex switch {
            1 when gpu?.MemoryTotal is > 0 => Math.Max(peak, gpu.MemoryTotal.Value),
            1 or 2 => NiceMaximum(peak), _ => 100 };
        AxisTop.Text = Format(chartMaximum, ChartUnit);
        AxisMid.Text = Format(chartMaximum / 2, ChartUnit);
        AxisZero.Text = Format(0, ChartUnit);
        Util.Text = Format(Series.SelectedIndex switch { 1 => gpu?.Dedicated, 2 => gpu?.Power, _ => gpu?.Util }, ChartUnit);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(Chart,
            $"{gpu?.Name} · {(Series.SelectedItem as ComboBoxItem)?.Content} · {Util.Text}");
        UpdateInspection();
        VideoMemory.Text = Memory(gpu?.MemoryUsed, gpu?.MemoryTotal);
        Temperature.Text = Format(gpu?.Temperature, "°C");
        Power.Text = Format(gpu?.Power, "W");
        GpuClock.Text = Format(gpu?.Clock, "MHz");
        Shared.Text = Format(gpu?.Shared, "GiB");
        Dedicated.Text = Format(gpu?.Dedicated, "GiB");
        EngineValues.Text = $"{Format(gpu?.Compute, "%")} / {Format(gpu?.Copy, "%")}";
        Traffic.Text = $"{Format(gpu?.Rx, "MiB/s")} / {Format(gpu?.Tx, "MiB/s")}";
        Chart.Invalidate();
    }

    private void DrawChart(CanvasControl sender, CanvasDrawEventArgs args)
    {
        float width = (float)sender.ActualWidth, height = (float)sender.ActualHeight;
        if (width <= 0 || height <= 0) return;
        var ds = args.DrawingSession;
        var accent = ((SolidColorBrush)ChartColor.Background).Color;
        var grid = ((SolidColorBrush)GridColor.Background).Color;
        for (int i = 0; i <= 4; i++) ds.DrawLine(0, height * i / 4, width, height * i / 4, grid);
        for (int i = 0; i <= 6; i++) ds.DrawLine(width * i / 6, 0, width * i / 6, height, grid);
        if (Selected is not { } gpu || !history.TryGetValue(gpu.Id, out var points)) return;
        long end = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
        PointSample? previous = null;
        float lastX = 0, lastY = 0;
        foreach (var point in points)
        {
            if (Reading(point) is not double value) { previous = null; continue; }
            float x = width * (1 - (end - point.Time) / 60000f);
            float y = height * (1 - (float)Math.Clamp(value / chartMaximum, 0, 1));
            if (previous is { } prior && point.Time - prior.Time <= 2.5 * Math.Max(prior.Cadence, point.Cadence))
                ds.DrawLine(lastX, lastY, x, y, accent, 2);
            else ds.FillCircle(x, y, 1.5f, accent);
            lastX = x;
            lastY = y;
            previous = point;
        }
        if (inspectedTime is long time)
        {
            float x = width * (1 - (end - time) / 60000f);
            ds.DrawLine(x, 0, x, height, accent, 1);
        }
    }
}
