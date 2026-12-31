using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.Win32.SafeHandles;

namespace Aiz.Gui;

internal sealed record DmonMetric(string Name, string Group, string Unit, string Value, bool Available);
internal sealed record CpuCore(uint Group, uint Index, double? Busy);

internal sealed record Gpu(string Id, string Name, double? Util, double? Temperature,
    double? Power, double? MemoryUsed, double? MemoryTotal, double? Clock,
    double? Compute, double? Copy, double? Rx, double? Tx, double? Shared, double? Dedicated)
{
    public double? SmActive { get; init; }
    public double? PcieLoad { get; init; }
    public uint? PcieGen { get; init; }
    public uint? PcieLanes { get; init; }
    public DmonMetric[] Metrics { get; init; } = [];
}

internal sealed record Snapshot(long TimeMs, double? Cpu, double? UsedGiB, double? TotalGiB,
    Gpu[] Devices, string? Error)
{
    public CpuCore[] Cores { get; init; } = [];
    public double? DiskRead { get; init; }
    public double? DiskWrite { get; init; }
    public double? NetRx { get; init; }
    public double? NetTx { get; init; }
}

internal sealed record Server(string Engine, string Address, string Model, string Source, double? Generation,
    double? Prompt, double? Ttft, double? Queued);

internal sealed record HardwareField(string Name, string Value);
internal sealed record HardwareComponent(string Name, HardwareField[] Fields);
internal sealed record HardwareInventory(HardwareComponent Cpu, HardwareComponent System,
    HardwareComponent[] Gpus, HardwareComponent[] Npus, HardwareComponent[] Networks,
    HardwareComponent[] Disks, HardwareField[] Drivers);

[JsonSourceGenerationOptions(PropertyNamingPolicy = JsonKnownNamingPolicy.CamelCase)]
[JsonSerializable(typeof(ProcessData[]))]
[JsonSerializable(typeof(Server[]))]
[JsonSerializable(typeof(string[]))]
[JsonSerializable(typeof(HardwareInventory))]
[JsonSerializable(typeof(Snapshot))]
[JsonSerializable(typeof(DashboardFrame))]
[JsonSerializable(typeof(Dictionary<string, string>))]
internal partial class SnapshotJson : JsonSerializerContext { }

internal sealed class Telemetry : SafeHandleZeroOrMinusOneIsInvalid
{
    private const string Library = "ai-z-gui-core";
    private byte[] buffer = new byte[4096];
    private ulong generation;

    private Telemetry() : base(true) { }
    [DllImport(Library)] private static extern Telemetry aiz_create(uint version);
    [DllImport(Library)] private static extern uint aiz_latest(Telemetry engine, ref ulong generation,
        [Out] byte[] destination, uint capacity);
    [DllImport(Library)] private static extern void aiz_set_interval(Telemetry engine, uint ms);
    [DllImport(Library)] private static extern void aiz_destroy(IntPtr engine);

    public static Telemetry Start() => aiz_create(1);
    public void SetInterval(uint ms) => aiz_set_interval(this, ms);
    public Snapshot? Read()
    {
        while (true)
        {
            uint size = aiz_latest(this, ref generation, buffer, (uint)buffer.Length);
            if (size == 0) return null;
            if (size <= buffer.Length)
                return JsonSerializer.Deserialize(buffer.AsSpan(0, (int)size), SnapshotJson.Default.Snapshot);
            buffer = new byte[size];
        }
    }
    [DllImport(Library)] private static extern IntPtr aiz_dashboard(Telemetry engine,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string screen, int width,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string command);
    internal DashboardFrame Dashboard(string screen, int width, string command = "") =>
        Decode(aiz_dashboard(this, screen, width, command), SnapshotJson.Default.DashboardFrame);

    [DllImport(Library)] private static extern IntPtr aiz_processes(Telemetry engine);
    [DllImport(Library)] private static extern IntPtr aiz_hardware();
    [DllImport(Library, EntryPoint = "aiz_run_benchmark_category")]
    internal static extern int RunBenchmarks([MarshalAs(UnmanagedType.LPUTF8Str)] string category);
    [DllImport(Library)] private static extern IntPtr aiz_inference(Telemetry engine,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string endpoint);
    [DllImport(Library)] private static extern void aiz_free(IntPtr p);
    [DllImport(Library, EntryPoint = "aiz_end_task")] internal static extern uint EndTask(uint pid, ulong created);

    private static T Decode<T>(IntPtr p, System.Text.Json.Serialization.Metadata.JsonTypeInfo<T> type)
    {
        if (p == IntPtr.Zero) throw new InvalidOperationException(Strings.Get("ReadFailed"));
        try { return JsonSerializer.Deserialize(Marshal.PtrToStringUTF8(p)!, type)!; }
        finally { aiz_free(p); }
    }
    internal ProcessData[] Processes() => Decode(aiz_processes(this), SnapshotJson.Default.ProcessDataArray);
    internal Server[] Inference(string endpoint) => Decode(aiz_inference(this, endpoint), SnapshotJson.Default.ServerArray);
    internal static HardwareInventory Hardware() => Decode(aiz_hardware(), SnapshotJson.Default.HardwareInventory);
    protected override bool ReleaseHandle()
    {
        aiz_destroy(handle);
        return true;
    }
}
