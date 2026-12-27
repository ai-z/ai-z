using System.Globalization;
using System.Text.RegularExpressions;
using System.Xml.Linq;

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
    public string DisplayValue => Rate is double n
        ? $"{n:N2} {Unit}{(Notes.Contains("(emulated)", StringComparison.OrdinalIgnoreCase) ? " (" + Strings.Get("Emulated") + ")" : "")}"
        : Value;
    public string DetailText => Notes.Replace(") (", " · ").Trim('(', ')');
    public string Description => $"{Backend} {Test}   {DisplayValue}   {DetailText}".Trim();
    internal string Family => Test.Contains("memory", StringComparison.OrdinalIgnoreCase) ||
        Test.Contains("VRAM", StringComparison.OrdinalIgnoreCase) || Test.Contains("PCIe", StringComparison.OrdinalIgnoreCase)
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
    internal static BenchmarkReport Read(string path) => ParseHtml(File.ReadAllText(path));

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
                devices.Add(new(Regex.Replace(label, @"^(GPU|CPU|NPU)(\d+) - ", "$1 $2 · "), tests));
                continue;
            }
            var cells = row.Elements("td").ToArray();
            if (cells.Length != 2) continue;
            if (tests == null)
            {
                tests = [];
                devices.Add(new(Strings.Get("Results"), tests));
            }
            tests.Add(Parse(cells[0].Value.Trim(), cells[1].Value.Trim()));
        }
        if (devices.All(d => d.Tests.Count == 0)) throw new InvalidDataException(Strings.Get("InvalidReport"));
        return new(generated, devices);
    }

    private static BenchmarkMeasurement Parse(string title, string result)
    {
        var backend = Regex.Match(title, @"^(Vulkan(?: [0-9.]+)?|OpenCL|CUDA|Level Zero|SYCL|ONNX|DirectML) (.+)$");
        string test = backend.Success ? backend.Groups[2].Value : title;
        string api = backend.Groups[1].Value;
        bool available = result.Length != 0 && !result.StartsWith("n/a", StringComparison.OrdinalIgnoreCase)
            && !result.StartsWith("--") && !result.StartsWith("FAIL:", StringComparison.OrdinalIgnoreCase);
        int notesAt = result.IndexOf(" (", StringComparison.Ordinal);
        string value = notesAt < 0 ? result : result[..notesAt];
        string notes = notesAt < 0 ? "" : result[(notesAt + 1)..];
        var scalar = Regex.Match(value, @"^(\d+(?:\.\d+)?) (GFLOPS|TFLOPS|GOPS|TOPS|GB/s|GiB/s)$");
        double? rate = scalar.Success && double.TryParse(scalar.Groups[1].Value, NumberStyles.AllowDecimalPoint,
            CultureInfo.InvariantCulture, out double number) && double.IsFinite(number) ? number : null;
        string unit = scalar.Groups[2].Value;
        // Compare the same test, backend, unit and workload (including emulation and buffer size).
        string conditions = Regex.Replace(notes, @"\s*\(median of [^()]*\)", "").Trim();
        return new(test, api, value, notes, available, rate, unit, $"{title} · {unit}{(conditions.Length > 0 ? " " + conditions : "")}");
    }
}
