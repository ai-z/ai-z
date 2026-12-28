using System.Text.RegularExpressions;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Aiz.Gui;

public sealed partial class HardwareView : UserControl
{
    private sealed record Field(string Label, string Value);

    private sealed class Device
    {
        internal Device(string label, string name) { Label = label; Name = name; }
        internal string Label { get; }
        internal string Name { get; }
        internal List<Field> Fields { get; } = [];
    }

    private sealed class Inventory
    {
        internal string CpuName { get; set; } = "—";
        internal string OsName { get; set; } = "—";
        internal string Memory { get; set; } = "";
        internal List<Field> CpuFields { get; } = [];
        internal List<Field> SystemFields { get; } = [];
        internal List<Field> ApiFields { get; } = [];
        internal List<Device> Graphics { get; } = [];
        internal List<Device> Npus { get; } = [];
        internal List<Device> Networks { get; } = [];
        internal List<Device> Disks { get; } = [];
    }

    internal bool HasHardware { get; private set; }
    internal bool HasContent => ContentPanel.Children.Count != 0;
    internal int CardCount { get; private set; }

    public HardwareView() => InitializeComponent();

    internal void ShowLoading()
    {
        Reset();
        ContentPanel.Children.Add(new TextBlock
        {
            Text = Strings.Get("Detecting"),
            Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["TextFillColorSecondaryBrush"]
        });
    }

    internal void ShowError(string message)
    {
        Reset();
        ContentPanel.Children.Add(new TextBlock { Text = message, TextWrapping = TextWrapping.Wrap });
    }

    internal void Show(string[] lines)
    {
        Reset();
        var inventory = Parse(lines);
        HasHardware = true;

        foreach (var gpu in inventory.Graphics)
            AddCard(DeviceCard(FriendlyName(gpu.Label), Symbol.Video, gpu.Name, gpu.Fields, 3));
        foreach (var npu in inventory.Npus)
            AddCard(DeviceCard(FriendlyName(npu.Label), Symbol.OtherUser, npu.Name, npu.Fields, 3));

        var systemFields = inventory.SystemFields.ToList();
        if (inventory.Memory.Length != 0) systemFields.Add(new(Strings.Get("Memory"), inventory.Memory));
        var summary = CardGrid(
            DeviceCard(Strings.Get("Processor"), Symbol.Setting, inventory.CpuName, inventory.CpuFields),
            DeviceCard(Strings.Get("System"), Symbol.Home, inventory.OsName, systemFields));
        ContentPanel.Children.Add(summary);

        if (inventory.Networks.Count != 0 || inventory.Disks.Count != 0)
        {
            FrameworkElement network = inventory.Networks.Count == 0
                ? EmptyCard(Strings.Get("Network"), Symbol.Globe)
                : CollectionCard(Strings.Get("Network"), Symbol.Globe, inventory.Networks);
            FrameworkElement storage = inventory.Disks.Count == 0
                ? EmptyCard(Strings.Get("Storage"), Symbol.Save)
                : CollectionCard(Strings.Get("Storage"), Symbol.Save, inventory.Disks);
            ContentPanel.Children.Add(CardGrid(network, storage));
        }

        if (inventory.ApiFields.Count != 0)
        {
            var details = DetailGrid(inventory.ApiFields, 3);
            AddCard(Card(Strings.Get("DriversApis"), Symbol.View, details));
        }
    }

    private void Reset()
    {
        HasHardware = false;
        CardCount = 0;
        ContentPanel.Children.Clear();
    }

    private static Inventory Parse(string[] lines)
    {
        var result = new Inventory();
        var processor = false;
        Device? current = null;
        foreach (string line in lines)
        {
            if (string.IsNullOrWhiteSpace(line))
            {
                processor = true;
                current = null;
                continue;
            }
            var field = Split(line);
            if (field.Label == "CPU")
            {
                result.CpuName = field.Value;
                processor = true;
                current = null;
            }
            else if (field.Label == "RAM" && processor)
            {
                result.Memory = field.Value;
            }
            else if (IsDevice(field.Label, "GPU"))
            {
                current = new Device(field.Label, field.Value);
                result.Graphics.Add(current);
                processor = false;
            }
            else if (IsDevice(field.Label, "NPU"))
            {
                current = new Device(field.Label, field.Value);
                result.Npus.Add(current);
                processor = false;
            }
            else if (IsDevice(field.Label, "NIC"))
            {
                current = new Device(field.Label, field.Value);
                result.Networks.Add(current);
                processor = false;
            }
            else if (IsDevice(field.Label, "Disk"))
            {
                current = new Device(field.Label, field.Value);
                result.Disks.Add(current);
                processor = false;
            }
            else if (processor && current is null)
            {
                result.CpuFields.Add(field);
            }
            else if (current is not null)
            {
                current.Fields.Add(field);
            }
            else if (field.Label == "OS")
            {
                result.OsName = field.Value;
            }
            else if (field.Label is "Kernel" or "GPU Driver")
            {
                result.SystemFields.Add(field);
            }
            else
            {
                result.ApiFields.Add(field);
            }
        }
        return result;
    }

    private static Field Split(string line)
    {
        int separator = line.IndexOf(':');
        return separator < 0
            ? new Field(Strings.Get("Details"), line.Trim())
            : new Field(line[..separator].Trim(), line[(separator + 1)..].Trim());
    }

    private static bool IsDevice(string label, string kind) =>
        label == kind || Regex.IsMatch(label, $"^{kind}\\d+$");

    private static string FriendlyName(string label) =>
        Regex.Replace(label, "^(GPU|NPU|NIC|Disk)(\\d+)$", "$1 $2");

    private static Grid CardGrid(FrameworkElement first, FrameworkElement second)
    {
        var grid = new Grid { ColumnSpacing = 16 };
        grid.ColumnDefinitions.Add(new ColumnDefinition());
        grid.ColumnDefinitions.Add(new ColumnDefinition());
        grid.Children.Add(first);
        Grid.SetColumn(second, 1);
        grid.Children.Add(second);
        return grid;
    }

    private Border DeviceCard(string title, Symbol symbol, string name, IEnumerable<Field> fields, int columns = 2)
    {
        var body = new StackPanel { Spacing = 16 };
        body.Children.Add(new TextBlock { Text = name, Style = (Style)Resources["HardwareHeadline"] });
        var values = fields.ToList();
        if (values.Count != 0) body.Children.Add(DetailGrid(values, columns));
        return Card(title, symbol, body);
    }

    private Border CollectionCard(string title, Symbol symbol, IEnumerable<Device> devices)
    {
        var body = new StackPanel { Spacing = 14 };
        foreach (var device in devices)
        {
            var item = new StackPanel { Spacing = 8 };
            item.Children.Add(new TextBlock
            {
                Text = device.Name,
                Style = (Style)Resources["HardwareDetailValue"],
                FontWeight = Microsoft.UI.Text.FontWeights.SemiBold
            });
            if (device.Fields.Count != 0) item.Children.Add(DetailGrid(device.Fields, 1));
            body.Children.Add(item);
        }
        return Card(title, symbol, body);
    }

    private Border EmptyCard(string title, Symbol symbol) =>
        Card(title, symbol, new TextBlock
        {
            Text = "—",
            Foreground = (Microsoft.UI.Xaml.Media.Brush)Application.Current.Resources["TextFillColorSecondaryBrush"]
        });

    private Border Card(string title, Symbol symbol, UIElement body)
    {
        var content = new StackPanel { Spacing = 18 };
        var header = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
        header.Children.Add(new Border
        {
            Style = (Style)Resources["HardwareGlyphBadge"],
            Child = new SymbolIcon { Symbol = symbol, Style = (Style)Resources["HardwareGlyph"] }
        });
        header.Children.Add(new TextBlock { Text = title, Style = (Style)Resources["HardwareCardTitle"] });
        content.Children.Add(header);
        content.Children.Add(body);
        return new Border { Style = (Style)Resources["HardwareCard"], Child = content };
    }

    private void AddCard(UIElement card)
    {
        CardCount++;
        ContentPanel.Children.Add(card);
    }

    private Grid DetailGrid(IEnumerable<Field> fields, int columns)
    {
        var grid = new Grid { ColumnSpacing = 20, RowSpacing = 14 };
        for (int column = 0; column < columns; column++) grid.ColumnDefinitions.Add(new ColumnDefinition());
        int index = 0;
        foreach (var field in fields)
        {
            if (index % columns == 0) grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var item = new StackPanel { Spacing = 4 };
            item.Children.Add(new TextBlock { Text = field.Label, Style = (Style)Resources["HardwareDetailLabel"] });
            item.Children.Add(new TextBlock { Text = field.Value.Length == 0 ? "—" : field.Value,
                Style = (Style)Resources["HardwareDetailValue"] });
            Grid.SetRow(item, index / columns);
            Grid.SetColumn(item, index % columns);
            grid.Children.Add(item);
            index++;
        }
        return grid;
    }
}
