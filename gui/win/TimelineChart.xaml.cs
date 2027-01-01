using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Windows.UI;
using VirtualKey = Windows.System.VirtualKey;

namespace Aiz.Gui;

internal sealed record TimelinePoint(long TimeMs, double? Value);

internal sealed class TimelineSeries
{
    internal TimelineSeries(string name, Color color) { Name = name; Color = color; }
    internal TimelineSeries(string name, string tone) { Name = name; Tone = tone; }
    internal string? Tone { get; }
    internal string Name { get; }
    internal Color Color { get; }
    internal List<TimelinePoint> Points { get; } = [];
    internal bool HasValues => Points.Any(point => point.Value.HasValue);
}

public sealed partial class TimelineChart : UserControl
{
    private IReadOnlyList<TimelineSeries> series = [];
    private int windowSeconds = 60;
    private double maximum = 100;
    private long? inspectedTime;

    internal int WindowSeconds
    {
        get => windowSeconds;
        set { windowSeconds = value; StartTime.Text = string.Format(Strings.Get("SecondsAgo"), value); Redraw(); }
    }

    internal string Unit { get; set; } = "%";
    internal bool PercentScale { get; set; } = true;
    internal double ChartHeight { get => Canvas.Height; set => Canvas.Height = value; }
    internal bool Compact
    {
        set
        {
            Legend.Visibility = Visibility.Collapsed;
            StartTime.Visibility = Visibility.Collapsed;
            ScaleText.Visibility = Visibility.Collapsed;
            Canvas.Height = value ? 62 : 154;
        }
    }

    public TimelineChart()
    {
        InitializeComponent();
        StartTime.Text = string.Format(Strings.Get("SecondsAgo"), windowSeconds);
        Microsoft.UI.Xaml.Automation.AutomationProperties.SetHelpText(Canvas, Strings.Get("ChartKeys"));
    }

    private Color SeriesColor(TimelineSeries item) => item.Tone == null ? item.Color :
        DashboardView.MetricColor(item.Tone, ActualTheme == ElementTheme.Dark);

    internal void SetSeries(IEnumerable<TimelineSeries> values)
    {
        series = values.Where(value => value.HasValues).ToArray();
        Legend.Children.Clear();
        foreach (var item in series)
        {
            Legend.Children.Add(new TextBlock
            {
                Text = $"{item.Name}  {Format(LastValue(item), Unit)}",
                Foreground = new SolidColorBrush(SeriesColor(item))
            });
        }
        Redraw();
    }

    private static double? LastValue(TimelineSeries series) =>
        series.Points.LastOrDefault(point => point.Value.HasValue)?.Value;

    private static string Format(double? value, string unit) => value is double number
        ? $"{number:0.#} {unit}" : "—";

    private long EndTime => series.SelectMany(item => item.Points).Select(point => point.TimeMs)
        .DefaultIfEmpty(DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()).Max();

    private void Redraw()
    {
        double peak = series.SelectMany(item => item.Points)
            .Where(point => point.TimeMs >= EndTime - windowSeconds * 1000L && point.Value.HasValue)
            .Select(point => point.Value!.Value).DefaultIfEmpty(0).Max();
        maximum = PercentScale ? 100 : NiceMaximum(peak);
        ScaleText.Text = string.Format(Strings.Get("ChartScale"), Format(maximum, Unit));
        UpdateInspection();
        Canvas.Invalidate();
    }

    private static double NiceMaximum(double peak)
    {
        if (peak <= 0) return 1;
        double magnitude = Math.Pow(10, Math.Floor(Math.Log10(peak)));
        double step = peak / magnitude;
        return magnitude * (step <= 1 ? 1 : step <= 2 ? 2 : step <= 5 ? 5 : 10);
    }

    private void InspectChart(object sender, PointerRoutedEventArgs args)
    {
        if (Canvas.ActualWidth <= 0) return;
        double position = Math.Clamp(args.GetCurrentPoint(Canvas).Position.X / Canvas.ActualWidth, 0, 1);
        inspectedTime = EndTime - (long)((1 - position) * windowSeconds * 1000L);
        UpdateInspection();
        Canvas.Invalidate();
    }

    private void LeaveChart(object sender, RoutedEventArgs args)
    {
        inspectedTime = null;
        UpdateInspection();
        Canvas.Invalidate();
    }

    private void ChartKey(object sender, KeyRoutedEventArgs args)
    {
        if (args.Key == VirtualKey.Escape) { LeaveChart(sender, args); args.Handled = true; return; }
        if (args.Key is not (VirtualKey.Left or VirtualKey.Right)) return;
        var times = series.SelectMany(item => item.Points).Select(point => point.TimeMs).Distinct().OrderBy(value => value).ToArray();
        if (times.Length == 0) return;
        long time = inspectedTime ?? times[^1];
        inspectedTime = args.Key == VirtualKey.Left
            ? times.Reverse().FirstOrDefault(value => value < time, times[0])
            : times.FirstOrDefault(value => value > time, times[^1]);
        UpdateInspection();
        Canvas.Invalidate();
        args.Handled = true;
    }

    private void UpdateInspection()
    {
        if (inspectedTime is not long time) { Inspected.Text = ""; return; }
        var values = series.Select(item =>
        {
            if (item.Points.Count == 0) return null;
            var point = item.Points.MinBy(point => Math.Abs(point.TimeMs - time));
            return $"{item.Name} {Format(point!.Value, Unit)}";
        });
        var stamp = DateTimeOffset.FromUnixTimeMilliseconds(time).ToLocalTime();
        Inspected.Text = $"{stamp:T}   {string.Join("   ", values)}";
    }

    private void DrawChart(CanvasControl sender, CanvasDrawEventArgs args)
    {
        float width = (float)sender.ActualWidth, height = (float)sender.ActualHeight;
        if (width <= 0 || height <= 0) return;
        var ds = args.DrawingSession;
        var grid = ((SolidColorBrush)GridColor.Background).Color;
        for (int i = 0; i <= 4; i++) ds.DrawLine(0, height * i / 4, width, height * i / 4, grid);
        for (int i = 0; i <= 6; i++) ds.DrawLine(width * i / 6, 0, width * i / 6, height, grid);
        long end = EndTime;
        long start = end - windowSeconds * 1000L;
        foreach (var item in series)
        {
            Color color = SeriesColor(item);
            TimelinePoint? previous = null;
            float lastX = 0, lastY = 0;
            foreach (var point in item.Points)
            {
                if (point.TimeMs < start || point.TimeMs > end || point.Value is not double value) { previous = null; continue; }
                float x = width * (1 - (float)(end - point.TimeMs) / (windowSeconds * 1000f));
                float y = height * (1 - (float)Math.Clamp(value / maximum, 0, 1));
                if (previous is { } prior && point.TimeMs - prior.TimeMs <= 3000)
                    ds.DrawLine(lastX, lastY, x, y, color, 2);
                else ds.FillCircle(x, y, 1.5f, color);
                lastX = x;
                lastY = y;
                previous = point;
            }
        }
        if (inspectedTime is long time)
        {
            float x = width * (1 - (float)(end - time) / (windowSeconds * 1000f));
            ds.DrawLine(x, 0, x, height, grid, 1);
        }
    }
}
