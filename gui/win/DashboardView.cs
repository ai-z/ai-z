// SPDX-License-Identifier: MIT
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Windows.UI;

namespace Aiz.Gui;

// Keep the visual tree (including focus and scroll positions) between samples.
// A structural change only replaces the affected card or group.
internal sealed class DashboardView(Grid host, Style cardStyle, Action<string> invoke)
{
    private DashboardNode? previous;
    private readonly List<DashboardView> children = [];
    private readonly List<Action<DashboardNode>> bindings = [];
    private CanvasControl? graph;
    private readonly Dictionary<string, SolidColorBrush> colors = [];
    private bool contrast;
    private bool dark;

    internal void Clear()
    {
        foreach (var child in children) child.Clear();
        children.Clear();
        if (graph != null)
        {
            graph.Draw -= Draw;
            graph.RemoveFromVisualTree();
            graph = null;
        }
        host.Children.Clear();
        bindings.Clear();
        colors.Clear();
        previous = null;
    }

    private static bool SameLayout(DashboardNode a, DashboardNode b) =>
        a.Kind == b.Kind && a.Color == b.Color && a.Action == b.Action && a.Folded == b.Folded &&
        a.Children.Length == b.Children.Length && a.Fields.Length == b.Fields.Length &&
        a.Columns.SequenceEqual(b.Columns) && a.Rows.Length == b.Rows.Length && a.Recent == b.Recent &&
        a.Plot?.Bar == b.Plot?.Bar && a.Plot?.Height == b.Plot?.Height &&
        a.Tools.SelectMany(x => x).SequenceEqual(b.Tools.SelectMany(x => x)) &&
        HasHeader(a) == HasHeader(b);

    private static bool HasHeader(DashboardNode n) =>
        n.Title != "" || n.Value != "" || n.Detail != "" || n.Extra != "" || n.Tools.Length > 0;

    internal void Update(DashboardNode next, bool darkTheme, bool highContrast)
    {
        if (previous == null || dark != darkTheme || contrast != highContrast || !SameLayout(previous, next))
        {
            Clear();
            dark = darkTheme;
            contrast = highContrast;
            Build(next);
        }
        previous = next;
        foreach (var bind in bindings) bind(next);
        for (int i = 0; i < children.Count; ++i) children[i].Update(next.Children[i], dark, contrast);
        graph?.Invalidate();
    }

    private SolidColorBrush Ink(string tone)
    {
        if (colors.TryGetValue(tone, out var brush)) return brush;
        if (contrast) return colors[tone] = new SolidColorBrush(
            new Windows.UI.ViewManagement.UISettings().GetColorValue(Windows.UI.ViewManagement.UIColorType.Foreground));
        return colors[tone] = new SolidColorBrush(MetricColor(tone, dark));
    }

    internal static Color MetricColor(string tone, bool dark)
    {
        int rgb = tone switch
        {
            "cpu" => dark ? 0x78b5ff : 0x195bb4,
            "memory" => dark ? 0xe393ce : 0x933b81,
            "read" => dark ? 0x55d6ff : 0x006480,
            "write" => dark ? 0xc79cff : 0x7039ae,
            "gen" => dark ? 0xffc164 : 0x995300,
            "hot" => dark ? 0xff8987 : 0xb33131,
            _ => dark ? 0x4cdec1 : 0x00695a
        };
        return Color.FromArgb(255, (byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb);
    }

    private TextBlock Label(Func<DashboardNode, string> value, int size = 13, bool strong = false)
    {
        var label = new TextBlock { FontSize = size, VerticalAlignment = VerticalAlignment.Center,
            TextTrimming = TextTrimming.CharacterEllipsis };
        if (strong) label.FontWeight = FontWeights.SemiBold;
        bindings.Add(node =>
        {
            string text = value(node);
            if (label.Text != text) label.Text = text;
        });
        return label;
    }

    private static void Place(Grid grid, FrameworkElement item, int col, int row = 0)
    {
        Grid.SetColumn(item, col);
        Grid.SetRow(item, row);
        grid.Children.Add(item);
    }

    private Grid Header(DashboardNode node)
    {
        var header = new Grid { ColumnSpacing = 6 };
        for (int i = 0; i < 5; ++i)
            header.ColumnDefinitions.Add(new ColumnDefinition { Width = i == 1 ? new GridLength(1, GridUnitType.Star) : GridLength.Auto });
        if (node.Action == "")
        {
            var title = Label(n => n.Title, 15, true);
            title.TextWrapping = TextWrapping.Wrap;
            title.MaxWidth = 310;
            Place(header, title, 0);
        }
        else
        {
            string prefix = node.Action.StartsWith("fold ") ? (node.Folded ? "▸  " : "▾  ") : "↗  ";
            var button = new Button { Padding = new Thickness(3, 0, 3, 0), MinHeight = 24, MaxWidth = 280,
                Content = Label(n => prefix + n.Title, 15, true), Style = (Style)Application.Current.Resources["SubtleButtonStyle"] };
            button.Click += (_, _) => invoke(node.Action);
            Place(header, button, 0);
        }
        var detail = Label(n => n.Detail);
        bindings.Add(n => ToolTipService.SetToolTip(detail, n.Detail == "" ? null : n.Detail));
        detail.Opacity = contrast ? 1 : 0.78;
        Place(header, detail, 1);
        var extra = Label(n => n.Extra);
        extra.MaxWidth = 150;
        if (node.Color == "cpu") extra.Foreground = Ink("hot");
        Place(header, extra, 2);
        var value = Label(n => n.Value, 15, true);
        if (node.Color != "") value.Foreground = Ink(node.Color);
        Place(header, value, 3);
        var actions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        foreach (var tool in node.Tools)
        {
            var button = new Button { Content = tool[0] };
            button.Click += (_, _) => invoke(tool[1]);
            actions.Children.Add(button);
        }
        Place(header, actions, 4);
        return header;
    }

    private void Build(DashboardNode node)
    {
        var stack = new StackPanel { Spacing = node.Kind is "column" or "card" ? 9 : 5 };
        if (node.Kind is "row" or "column" or "reading") host.Children.Add(stack);
        else host.Children.Add(new Border { Style = cardStyle, Child = stack });
        if (HasHeader(node)) stack.Children.Add(Header(node));
        if (node.Plot is { } plot)
        {
            graph = new CanvasControl { Height = plot.Bar ? 7 : plot.Height > 0 ? plot.Height : 44 };
            graph.Draw += Draw;
            stack.Children.Add(graph);
            bindings.Add(n => ToolTipService.SetToolTip(graph, n.Plot!.Summary));
        }
        if (node.Fields.Length > 0)
        {
            var fields = new Grid { ColumnSpacing = 10, RowSpacing = 3 };
            fields.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto, MaxWidth = 230 });
            fields.ColumnDefinitions.Add(new ColumnDefinition());
            for (int i = 0; i < node.Fields.Length; ++i)
            {
                int index = i;
                fields.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                var label = Label(n => n.Fields[index][0]);
                label.TextWrapping = TextWrapping.Wrap;
                label.Opacity = contrast ? 1 : 0.8;
                Place(fields, label, 0, i);
                var value = Label(n => n.Fields[index][1]);
                value.TextWrapping = TextWrapping.Wrap;
                if (node.Kind == "reading" || node.Action == "6") value.TextAlignment = TextAlignment.Right;
                Place(fields, value, 1, i);
            }
            stack.Children.Add(fields);
        }
        if (node.Columns.Length != 0 && !node.Folded) stack.Children.Add(Table(node));
        var row = new Grid { ColumnSpacing = 12 };
        if (node.Kind == "row") stack.Children.Add(row);
        foreach (var _ in node.Children)
        {
            var child = new Grid { VerticalAlignment = VerticalAlignment.Top };
            if (node.Kind == "row")
            {
                row.ColumnDefinitions.Add(new ColumnDefinition());
                Place(row, child, children.Count);
            }
            else stack.Children.Add(child);
            children.Add(new DashboardView(child, cardStyle, invoke));
        }
    }

    private ScrollViewer Table(DashboardNode node)
    {
        var table = new Grid { ColumnSpacing = 9, RowSpacing = 4 };
        foreach (string _ in node.Columns) table.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        for (int i = -1; i < node.Rows.Length; ++i)
        {
            int r = i;
            table.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            bool recent = r >= node.Rows.Length - node.Recent;
            for (int j = 0; j < node.Columns.Length; ++j)
            {
                int c = j;
                var cell = Label(n => r < 0 ? n.Columns[c] : n.Rows[r].ElementAtOrDefault(c) ?? "", 13, r < 0 || recent);
                if (r >= 0)
                {
                    cell.FontFamily = new FontFamily("Consolas");
                    var tone = node.Columns[c].Split('\n')[0] switch
                    {
                        "util" or "GPU % ↓" => "gpu", "rxpci" => "read", "txpci" => "write", _ => ""
                    };
                    if (tone != "") cell.Foreground = Ink(tone);
                    if (node.Recent > 0 && !recent && !contrast) cell.Opacity = 0.83;
                }
                if (j > 0) cell.TextAlignment = TextAlignment.Right;
                Place(table, cell, j, i + 1);
            }
        }
        return new ScrollViewer { Content = table, HorizontalScrollBarVisibility = ScrollBarVisibility.Auto,
            HorizontalScrollMode = ScrollMode.Enabled, VerticalScrollMode = ScrollMode.Disabled,
            VerticalScrollBarVisibility = ScrollBarVisibility.Disabled };
    }

    private void Draw(CanvasControl sender, CanvasDrawEventArgs args)
    {
        if (previous?.Plot is not { } plot) return;
        var ds = args.DrawingSession;
        float width = (float)sender.ActualWidth, height = (float)sender.ActualHeight;
        if (width <= 0 || height <= 0) return;
        var ink = Ink(previous.Color).Color;
        ds.Clear(Color.FromArgb(22, ink.R, ink.G, ink.B));
        if (plot.Bar)
        {
            if (plot.Values.FirstOrDefault() is double used)
                ds.FillRectangle(0, 0, width * (float)Math.Clamp(used, 0, 1), height, ink);
            return;
        }
        void Series(double?[] values, Color color, bool overlay)
        {
            if (values.Length == 0) return;
            float step = width / values.Length;
            float? last = null;
            var fill = Color.FromArgb(overlay ? (byte)120 : (byte)74, color.R, color.G, color.B);
            for (int i = 0; i < values.Length; ++i)
            {
                if (values[i] is not double sample) { last = null; continue; }
                float x = step * i, y = (height - 1) * (1 - (float)Math.Clamp(sample, 0, 1));
                ds.FillRectangle(x, y, step, height - y, fill);
                if (!overlay)
                {
                    if (last.HasValue) ds.DrawLine(x, last.Value, x, y, color, 1.4f);
                    ds.DrawLine(x, y, x + step, y, color, 1.4f);
                }
                last = y;
            }
        }
        Series(plot.Upper, Ink("hot").Color, true);
        Series(plot.Values, ink, false);
    }
}
