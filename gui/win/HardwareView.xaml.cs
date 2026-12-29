using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Aiz.Gui;

public sealed partial class HardwareView : UserControl
{
    internal bool HasHardware { get; private set; }
    internal bool HasContent => ContentPanel.Children.Count != 0;
    internal int CardCount { get; private set; }
    internal int FieldCount { get; private set; }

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

    internal void Show(HardwareInventory inventory)
    {
        Reset();
        HasHardware = true;
        FieldCount = inventory.Cpu.Fields.Length + inventory.System.Fields.Length + inventory.Drivers.Length +
            inventory.Gpus.Sum(device => device.Fields.Length) + inventory.Npus.Sum(device => device.Fields.Length) +
            inventory.Networks.Sum(device => device.Fields.Length) + inventory.Disks.Sum(device => device.Fields.Length);

        for (int i = 0; i < inventory.Gpus.Length; ++i)
        {
            var gpu = inventory.Gpus[i];
            AddCard(DeviceCard($"GPU {i}", Symbol.Video, gpu.Name, gpu.Fields, 3));
        }
        for (int i = 0; i < inventory.Npus.Length; ++i)
        {
            var npu = inventory.Npus[i];
            AddCard(DeviceCard($"NPU {i}", Symbol.OtherUser, npu.Name, npu.Fields, 3));
        }

        ContentPanel.Children.Add(CardGrid(
            DeviceCard(Strings.Get("Processor"), Symbol.Setting, inventory.Cpu.Name, inventory.Cpu.Fields),
            DeviceCard(Strings.Get("System"), Symbol.Home, inventory.System.Name, inventory.System.Fields)));

        if (inventory.Networks.Length != 0 || inventory.Disks.Length != 0)
        {
            FrameworkElement network = inventory.Networks.Length == 0
                ? EmptyCard(Strings.Get("Network"), Symbol.Globe)
                : CollectionCard(Strings.Get("Network"), Symbol.Globe, inventory.Networks);
            FrameworkElement storage = inventory.Disks.Length == 0
                ? EmptyCard(Strings.Get("Storage"), Symbol.Save)
                : CollectionCard(Strings.Get("Storage"), Symbol.Save, inventory.Disks);
            ContentPanel.Children.Add(CardGrid(network, storage));
        }

        if (inventory.Drivers.Length != 0)
            AddCard(Card(Strings.Get("DriversApis"), Symbol.View, DetailGrid(inventory.Drivers, 3)));
    }

    private void Reset()
    {
        HasHardware = false;
        CardCount = 0;
        FieldCount = 0;
        ContentPanel.Children.Clear();
    }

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

    private Border DeviceCard(string title, Symbol symbol, string name, IEnumerable<HardwareField> fields, int columns = 2)
    {
        var body = new StackPanel { Spacing = 16 };
        body.Children.Add(new TextBlock { Text = name, Style = (Style)Resources["HardwareHeadline"] });
        var values = fields.ToList();
        if (values.Count != 0) body.Children.Add(DetailGrid(values, columns));
        return Card(title, symbol, body);
    }

    private Border CollectionCard(string title, Symbol symbol, IEnumerable<HardwareComponent> devices)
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
            if (device.Fields.Length != 0) item.Children.Add(DetailGrid(device.Fields, 1));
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

    private Grid DetailGrid(IEnumerable<HardwareField> fields, int columns)
    {
        var grid = new Grid { ColumnSpacing = 20, RowSpacing = 14 };
        for (int column = 0; column < columns; column++) grid.ColumnDefinitions.Add(new ColumnDefinition());
        int index = 0;
        foreach (var field in fields)
        {
            if (index % columns == 0) grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var item = new StackPanel { Spacing = 4 };
            item.Children.Add(new TextBlock { Text = field.Name, Style = (Style)Resources["HardwareDetailLabel"] });
            item.Children.Add(new TextBlock
            {
                Text = field.Value.Length == 0 ? "—" : field.Value,
                Style = (Style)Resources["HardwareDetailValue"],
                TextWrapping = TextWrapping.Wrap
            });
            Grid.SetRow(item, index / columns);
            Grid.SetColumn(item, index % columns);
            grid.Children.Add(item);
            index++;
        }
        return grid;
    }
}
