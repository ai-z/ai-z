using System.Globalization;
using System.Text.RegularExpressions;
using System.Xml.Linq;
using System.Text.Json;

namespace Aiz.Gui;

public sealed record BenchmarkMeasurement(string Test, string Backend, string Value, string Notes,
    bool Available, double? Rate, string Unit, string ComparisonKey)
{
    public bool ShowDetails { get; init; }
    public bool ShowBackend { get; init; } = true;
    public Microsoft.UI.Xaml.Visibility DetailVisibility => Notes.Length > 0 && (ShowDetails || !Available)
        ? Microsoft.UI.Xaml.Visibility.Visible : Microsoft.UI.Xaml.Visibility.Collapsed;
    public Microsoft.UI.Xaml.Visibility BackendVisibility => Backend.Length > 0 && ShowBackend
        ? Microsoft.UI.Xaml.Visibility.Visible : Microsoft.UI.Xaml.Visibility.Collapsed;
    public double? Tx { get; init; }
    public bool Emulated { get; init; }
    internal string? ReportFamily { get; init; }
    internal string Category { get; init; } = "basic";
    public string DisplayValue => Rate is not double n ? Value : Tx is double tx
        ? $"RX {n:N2} / TX {tx:N2} {Unit}"
        : $"{n:N2} {Unit}{(Emulated ? " (" + Strings.Get("Emulated") + ")" : "")}";

    internal IEnumerable<(string Key, double Rate)> ComparisonRates()
    {
        if (!Available || Rate is not double rate) yield break;
        if (Tx is double tx)
        {
            yield return (ComparisonKey + " · RX", rate);
            yield return (ComparisonKey + " · TX", tx);
        }
        else yield return (ComparisonKey, rate);
    }
    public string DetailText => Notes.Replace(") (", " · ").Trim('(', ')');
    public string Description => $"{Backend} {Test}   {DisplayValue}   {DetailText}".Trim();
    internal string Family => ReportFamily ?? LegacyFamily;
    private string LegacyFamily => Test.Contains("memory", StringComparison.OrdinalIgnoreCase) ||
        Test.Contains("VRAM", StringComparison.OrdinalIgnoreCase) || Test.Contains("PCIe", StringComparison.OrdinalIgnoreCase) ||
        Test.Contains("transfer", StringComparison.OrdinalIgnoreCase)
        ? "MemoryTransfers"
        : Regex.IsMatch(Test, "FP[0-9]|INT[0-9]|MatMul|GEMM", RegexOptions.IgnoreCase) ? "ComputeTests" : "OtherTests";
}
public sealed record MeasurementGroup(string Name, IReadOnlyList<BenchmarkMeasurement> Tests);
public sealed record BenchmarkDevice(string Name, IReadOnlyList<BenchmarkMeasurement> Tests)
{
    public override string ToString() => Name;
}

internal sealed record BenchmarkReport(DateTime? Generated, IReadOnlyList<BenchmarkDevice> Devices)
{
    internal string Category => Devices.SelectMany(d => d.Tests).FirstOrDefault()?.Category ?? "basic";
    internal static BenchmarkReport Read(string path)
    {
        var text = File.ReadAllText(path);
        return Path.GetExtension(path).Equals(".json", StringComparison.OrdinalIgnoreCase)
            ? ParseMeasurements(text) : ParseHtml(text);
    }

    private sealed record Measurement(string Metric, string Backend, string Version, string Family,
        string Unit, string Status, string Summary, bool Emulated, string Workload, double? Rate, double? Tx,
        string? Category = null);
    private sealed record DeviceData(string Name, Measurement[] Tests);
    private sealed record ReportData(int SchemaVersion, long GeneratedMs, DeviceData[] Devices);

    internal static BenchmarkReport ParseMeasurements(string text)
    {
        var data = JsonSerializer.Deserialize<ReportData>(text, JsonSerializerOptions.Web);
        if (data is not { SchemaVersion: 1, Devices.Length: > 0 })
            throw new InvalidDataException(Strings.Get("InvalidReport"));
        var devices = data.Devices.Select(device => new BenchmarkDevice(DeviceLabel(device.Name),
            device.Tests.Select(ParseMeasurement).ToArray())).ToArray();
        return new(DateTimeOffset.FromUnixTimeMilliseconds(data.GeneratedMs).LocalDateTime, devices);
    }

    private static BenchmarkMeasurement ParseMeasurement(Measurement m)
    {
        if (m.Status is not ("measured" or "unavailable" or "failed") ||
            string.IsNullOrWhiteSpace(m.Metric) || m.Backend == null || m.Version == null ||
            m.Summary == null || m.Workload == null || m.Unit == null || m.Family == null ||
            (m.Rate is double rate && (!double.IsFinite(rate) || rate <= 0)) ||
            (m.Tx is double tx && (!double.IsFinite(tx) || tx <= 0 || !m.Rate.HasValue)))
            throw new InvalidDataException(Strings.Get("InvalidReport"));
        var backend = string.Join(" ", new[] { m.Backend, m.Version }.Where(s => s.Length > 0));
        var key = $"{backend} {m.Metric} · {m.Unit}";
        if (m.Emulated) key += " (" + Strings.Get("Emulated") + ")";
        if (m.Workload.Length > 0) key += $" ({m.Workload})";
        // The summary is display-only. Rates, units and comparability come from typed fields.
        int detailsAt = m.Summary.IndexOf(" (", StringComparison.Ordinal);
        string notes = m.Status == "measured" && detailsAt >= 0 ? m.Summary[(detailsAt + 1)..] : "";
        return new BenchmarkMeasurement(m.Metric, backend, m.Summary, notes, m.Status == "measured",
            m.Rate, m.Unit, key) { Tx = m.Tx, Emulated = m.Emulated, ReportFamily = m.Family,
                                   Category = m.Category is "inference" or "memory" or "projections" or "streaming" or "attention" or "blocks" ? m.Category : "basic" };
    }

    private static string DeviceLabel(string label) => Regex.Replace(label.Trim(), @"^(GPU|CPU|NPU)(\d+) - ", "$1 $2 · ");

    internal static BenchmarkReport ParseHtml(string html)
    {
        int start = html.IndexOf("<table>", StringComparison.Ordinal);
        int end = html.IndexOf("</table>", Math.Max(0, start), StringComparison.Ordinal);
        if (start < 0 || end < 0) throw new InvalidDataException(Strings.Get("InvalidReport"));
        var table = XElement.Parse(html[start..(end + 8)].Replace("<br/>", "\n"));
        var stamp = Regex.Match(html[..start], @"<small>Generated: ([^<]+)</small>");
        DateTime? generated = DateTime.TryParseExact(stamp.Groups[1].Value, "yyyy-MM-dd HH:mm:ss",
            CultureInfo.InvariantCulture, DateTimeStyles.None, out var date) ? date : null;
        var devices = new List<BenchmarkDevice>();
        List<BenchmarkMeasurement>? tests = null;
        foreach (var row in table.Elements("tr"))
        {
            if ((string?)row.Attribute("class") == "section")
            {
                tests = [];
                var label = (row.Element("th")?.Value ?? "").Trim();
                devices.Add(new(DeviceLabel(label), tests));
                continue;
            }
            var cells = row.Elements("td").ToArray();
            if (cells.Length != 2) continue;
            if (tests == null)
            {
                tests = [];
                devices.Add(new(Strings.Get("Results"), tests));
            }
            if (row.Attribute("data-metric") != null)
            {
                string Field(string key) => (string?)row.Attribute("data-" + key)
                    ?? throw new InvalidDataException(Strings.Get("InvalidReport"));
                tests.Add(ParseMeasurement(new Measurement(Field("metric"), Field("backend"), Field("version"),
                    Field("family"), Field("unit"), Field("status"), cells[1].Value, bool.Parse(Field("emulated")),
                    Field("workload"), (double?)row.Attribute("data-rate"), (double?)row.Attribute("data-tx"),
                    (string?)row.Attribute("data-category"))));
            }
            else tests.Add(Parse(cells[0].Value.Trim(), cells[1].Value.Trim()));
        }
        if (devices.All(d => d.Tests.Count == 0)) throw new InvalidDataException(Strings.Get("InvalidReport"));
        return new(generated, devices);
    }

    private static BenchmarkMeasurement Parse(string title, string result)
    {
        var backend = Regex.Match(title, @"^((?:Vulkan|OpenCL|CUDA|ROCm|oneAPI|Level Zero|SYCL|ONNX|DirectML)(?: [0-9]+(?:\.[0-9]+)*)?) (.+)$");
        string test = backend.Success ? backend.Groups[2].Value : title;
        string api = backend.Groups[1].Value;
        bool available = result.Length != 0 && !result.StartsWith("n/a", StringComparison.OrdinalIgnoreCase)
            && !result.StartsWith("--") && !result.StartsWith("FAIL:", StringComparison.OrdinalIgnoreCase);
        int notesAt = result.IndexOf(" (", StringComparison.Ordinal);
        string value = notesAt < 0 ? result : result[..notesAt];
        string notes = notesAt < 0 ? "" : result[(notesAt + 1)..];
        var scalar = Regex.Match(value, @"^(\d+(?:\.\d+)?) (GFLOPS|TFLOPS|GOPS|TOPS|GB/s|GiB/s)$");
        var duplex = Regex.Match(value, @"^RX:?\s*(\d+(?:\.\d+)?) GB/s,?\s+TX:?\s*(\d+(?:\.\d+)?) GB/s$");
        static double? Rate(Group group) => double.TryParse(group.Value, NumberStyles.AllowDecimalPoint,
            CultureInfo.InvariantCulture, out double n) && double.IsFinite(n) && n > 0 ? n : null;
        double? rate = Rate(duplex.Success ? duplex.Groups[1] : scalar.Groups[1]);
        double? tx = duplex.Success ? Rate(duplex.Groups[2]) : null;
        string unit = duplex.Success ? "GB/s" : scalar.Groups[2].Value;
        // Compare the same test, backend, unit and workload (including emulation and buffer size).
        string conditions = Regex.Replace(notes, @"\s*\(median of [^()]*\)", "").Trim();
        return new BenchmarkMeasurement(test, api, value, notes, available, rate, unit, $"{title} · {unit}{(conditions.Length > 0 ? " " + conditions : "")}") { Tx = tx, Emulated = notes.Contains("(emulated)", StringComparison.OrdinalIgnoreCase) };
    }
}
