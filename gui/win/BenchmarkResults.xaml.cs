using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Aiz.Gui;

public sealed record ComparisonBar(string Device, string Value, double Percent);

public sealed partial class BenchmarkResults : UserControl
{
    private BenchmarkReport? report;
    internal int DeviceCount => report?.Devices.Count ?? 0;
    public BenchmarkResults() => InitializeComponent();

    internal void Clear()
    {
        report = null;
        Empty.Visibility = Visibility.Visible;
        ResultsCard.Visibility = CompareCard.Visibility = Visibility.Collapsed;
        Device.ItemsSource = null;
    }

    internal void Show(BenchmarkReport result)
    {
        report = result;
        Empty.Visibility = Visibility.Collapsed;
        ResultsCard.Visibility = Visibility.Visible;
        Device.ItemsSource = result.Devices;
        Device.SelectedItem = result.Devices.FirstOrDefault(d => d.Tests.Any(t => t.Available)) ?? result.Devices[0];
        var comparable = result.Devices
            .SelectMany(d => d.Tests.SelectMany(t => t.ComparisonRates()).Select(r => (Device: d.Name, r.Key)))
            .GroupBy(x => x.Key)
            .Where(g => g.Count() > 1 && g.Select(x => x.Device).Distinct().Count() == g.Count())
            .Select(g => g.Key).ToArray();
        CompareCard.Visibility = comparable.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
        Metric.ItemsSource = comparable;
        int fp32 = Array.FindIndex(comparable, s => s.Contains(" FP32 ·", StringComparison.Ordinal));
        Metric.SelectedIndex = comparable.Length == 0 ? -1 : Math.Max(0, fp32);
    }

    private void SelectComparison(object sender, SelectionChangedEventArgs args)
    {
        if (report == null || Metric.SelectedItem is not string key) return;
        var rows = report.Devices.SelectMany(d => d.Tests
            .SelectMany(t => t.ComparisonRates().Where(r => r.Key == key)
                .Select(r => (d.Name, Value: $"{r.Rate:N2} {t.Unit}", r.Rate)))).ToArray();
        if (rows.Length == 0) return;
        double max = rows.Max(r => r.Rate);
        Bars.ItemsSource = rows.Select(r => new ComparisonBar(r.Name, r.Value, max == 0 ? 0 : 100 * r.Rate / max)).ToArray();
    }

    private void SelectDevice(object sender, SelectionChangedEventArgs args) => ShowDevice();
    private void ChangeDetails(object sender, RoutedEventArgs args) => ShowDevice();

    private void ShowDevice()
    {
        if (Details == null || Device.SelectedItem is not BenchmarkDevice device) return;
        var measured = device.Tests.Where(t => t.Available).ToArray();
        var unavailable = device.Tests.Where(t => !t.Available).ToArray();
        Measured.ItemsSource = measured.GroupBy(test => test.Family)
            .OrderBy(g => g.Key == "ComputeTests" ? 0 : g.Key == "MemoryTransfers" ? 1 : 2)
            .Select(group => {
                var backends = group.Select(test => test.Backend).Distinct().ToArray();
                string name = Strings.Get(group.Key);
                if (backends.Length == 1 && backends[0].Length > 0) name += $"  ·  {backends[0]}";
                return new MeasurementGroup(name, group.Select(test => test with {
                    ShowDetails = Details.IsChecked == true, ShowBackend = backends.Length > 1 }).ToArray());
            }).ToArray();
        Summary.Text = string.Format(Strings.Get("MeasurementCount"), measured.Length, device.Tests.Count);
        OtherTests.ItemsSource = unavailable;
        Unavailable.Header = string.Format(Strings.Get("OtherResults"), unavailable.Length);
        Unavailable.IsExpanded = measured.Length == 0;
        Unavailable.Visibility = unavailable.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }
}
