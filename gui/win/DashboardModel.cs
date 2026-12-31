// SPDX-License-Identifier: MIT
namespace Aiz.Gui;

// The desktop model omits unused keys. Keep writable properties so the
// generated System.Text.Json reader preserves the defaults for absent keys.
internal sealed record DashboardFrame
{
    public string Page { get; set; } = "";
    public string Title { get; set; } = "";
    public string Status { get; set; } = "";
    public string Message { get; set; } = "";
    public string[] Gpus { get; set; } = [];
    public int Gpu { get; set; }
    public bool Picker { get; set; }
    public string[][] Tools { get; set; } = [];
    public string[][] Servers { get; set; } = [];
    public string Server { get; set; } = "";
    public string Manual { get; set; } = "";
    public ServerConnection? Connection { get; set; }
    public Dictionary<string, string> Settings { get; set; } = [];
    public DashboardNode Root { get; set; } = new();
}

internal sealed record ServerConnection(string Active, Dictionary<string, string> Profiles, ServerReply? Reply);
internal sealed record ServerReply(string Status, string Message);

internal sealed record DashboardNode
{
    public string Kind { get; set; } = "";
    public string Title { get; set; } = "";
    public string Detail { get; set; } = "";
    public string Value { get; set; } = "";
    public string Extra { get; set; } = "";
    public string Action { get; set; } = "";
    public string Color { get; set; } = "";
    public bool Folded { get; set; }
    public string[][] Tools { get; set; } = [];
    public string[][] Fields { get; set; } = [];
    public string[] Columns { get; set; } = [];
    public string[][] Rows { get; set; } = [];
    public int Recent { get; set; }
    public DashboardPlot? Plot { get; set; }
    public DashboardNode[] Children { get; set; } = [];
}

internal sealed record DashboardPlot
{
    public string Summary { get; set; } = "";
    public bool Bar { get; set; }
    public int Height { get; set; }
    public double?[] Values { get; set; } = [];
    public double?[] Upper { get; set; } = [];
}
