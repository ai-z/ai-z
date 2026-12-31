using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Aiz.Gui;

public sealed record BenchmarkResultCell(BenchmarkMeasurement? Measurement, bool Transmit = false)
{
    public string Value
    {
        get
        {
            if (Measurement == null) return "—";
            double? rate = Transmit ? Measurement.Tx : Measurement.Rate;
            if (rate is not double value) return Measurement.Value;
            return $"{value:N2}{(Measurement.Emulated ? "*" : "")}";
        }
    }
    public string DetailText => Measurement?.DetailText ?? "";
    public string Description => Measurement?.Description ?? "";
    public Visibility DetailVisibility => Measurement?.DetailVisibility ?? Visibility.Collapsed;
}

public sealed record BenchmarkResultRow(string Test, string Unit, IReadOnlyList<BenchmarkResultCell> Cells);
public sealed record BenchmarkDeviceTable(string Name, string Summary,
    IReadOnlyList<string> Backends, IReadOnlyList<BenchmarkResultRow> Rows);

public sealed partial class BenchmarkResults : UserControl
{
    private BenchmarkReport? report;
    internal int DeviceCount => report?.Devices.Count ?? 0;
    public BenchmarkResults() => InitializeComponent();

    internal void Clear()
    {
        report = null;
        Empty.Visibility = Visibility.Visible;
        ResultsCard.Visibility = Visibility.Collapsed;
        DeviceTables.ItemsSource = null;
    }

    internal void Show(BenchmarkReport result)
    {
        report = result;
        Empty.Visibility = Visibility.Collapsed;
        ResultsCard.Visibility = Visibility.Visible;
        ShowTables();
    }

    private void ChangeDetails(object sender, RoutedEventArgs args) => ShowTables();

    private void ShowTables()
    {
        if (Details == null || report == null) return;
        DeviceTables.ItemsSource = report.Devices.Select(device =>
        {
            var tests = device.Tests.Where(test => Details.IsChecked == true || test.Available).ToArray();
            var backends = tests.Select(test => test.Backend).Distinct().ToArray();
            var rows = tests.GroupBy(test => test.Test).SelectMany(group =>
            {
                bool duplex = group.Any(test => test.Tx.HasValue);
                int rowCount = duplex ? 2 : 1;
                return Enumerable.Range(0, rowCount).Select(direction =>
                {
                    var first = group.First();
                    string name = duplex ? $"{first.Test} {(direction == 0 ? "RX" : "TX")}" : first.Test;
                    var cells = backends.Select(backend => new BenchmarkResultCell(
                        group.FirstOrDefault(test => test.Backend == backend && (!duplex || test.Tx.HasValue)) is { } test
                            ? test with { ShowDetails = Details.IsChecked == true } : null, direction == 1)).ToArray();
                    return new BenchmarkResultRow(name, first.Unit, cells);
                });
            }).ToArray();
            return new BenchmarkDeviceTable(device.Name,
                string.Format(Strings.Get("MeasurementCount"), device.Tests.Count(test => test.Available), device.Tests.Count),
                backends, rows);
        }).ToArray();
    }
}
