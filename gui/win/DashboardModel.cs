// SPDX-License-Identifier: MIT
namespace Aiz.Gui;

// Mirrors the bounded, single-page document from gui/desktop.
internal sealed record DashboardFrame
{
    public string Page { get; init; } = "";
    public string Title { get; init; } = "";
    public string Status { get; init; } = "";
    public string Message { get; init; } = "";
    public string[] Gpus { get; init; } = [];
    public int Gpu { get; init; }
    public bool Picker { get; init; }
    public string[][] Tools { get; init; } = [];
    public string[][] Servers { get; init; } = [];
    public string Server { get; init; } = "";
    public string Manual { get; init; } = "";
    public ServerConnection? Connection { get; init; }
    public Dictionary<string, string> Settings { get; init; } = [];
    public DashboardNode Root { get; init; } = new();
}

internal sealed record ServerConnection(string Active, Dictionary<string, string> Profiles, ServerReply? Reply);
internal sealed record ServerReply(string Status, string Message);

internal sealed record DashboardNode
{
    public string Kind { get; init; } = "";
    public string Title { get; init; } = "";
    public string Detail { get; init; } = "";
    public string Value { get; init; } = "";
    public string Extra { get; init; } = "";
    public string Action { get; init; } = "";
    public string Color { get; init; } = "";
    public bool Folded { get; init; }
    public string[][] Tools { get; init; } = [];
    public string[][] Fields { get; init; } = [];
    public string[] Columns { get; init; } = [];
    public string[][] Rows { get; init; } = [];
    public int Recent { get; init; }
    public DashboardPlot? Plot { get; init; }
    public DashboardNode[] Children { get; init; } = [];
}

internal sealed record DashboardPlot
{
    public string Summary { get; init; } = "";
    public bool Bar { get; init; }
    public int Height { get; init; }
    public double?[] Values { get; init; } = [];
    public double?[] Upper { get; init; } = [];
}
