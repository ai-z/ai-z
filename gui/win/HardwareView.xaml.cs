using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Text;

namespace Aiz.Gui;

public sealed partial class HardwareView : UserControl
{
    private readonly List<(Border Card, int Weight)> cards = [];
    internal bool HasHardware => cards.Count != 0;
    internal bool HasContent => ContentPanel.Children.Count != 0;
    internal int CardCount => cards.Count;
    internal int FieldCount { get; private set; }

    public HardwareView() => InitializeComponent();

    internal void ShowLoading() => ShowError(Strings.Get("Detecting"));

    internal void ShowError(string message)
    {
        Reset();
        ContentPanel.Children.Add(new TextBlock { Text = message, TextWrapping = TextWrapping.Wrap });
    }

    internal void Show(HardwareInventory inventory)
    {
        Reset();
        void Devices(string type, HardwareComponent[] items)
        {
            for (int i = 0; i < items.Length; ++i) AddCard($"{type} {i}", items[i]);
        }
        Devices("GPU", inventory.Gpus);
        Devices("NPU", inventory.Npus);
        AddCard(Strings.Get("Processor"), inventory.Cpu);
        AddCard(Strings.Get("System"), inventory.System);
        Devices(Strings.Get("Network"), inventory.Networks);
        Devices(Strings.Get("Storage"), inventory.Disks);
        if (inventory.Drivers.Length != 0)
            AddCard(Strings.Get("DriversApis"), new HardwareComponent("", inventory.Drivers));
        ArrangeCards();
    }

    private void Reset()
    {
        ContentPanel.Children.Clear();
        ContentPanel.ColumnDefinitions.Clear();
        cards.Clear();
        FieldCount = 0;
    }

    private void Reflow(object sender, SizeChangedEventArgs args) => ArrangeCards();

    private void ArrangeCards()
    {
        int count = Math.Min(cards.Count, Math.Max(1, (int)((ContentPanel.ActualWidth + 14) / 334)));
        if (count == ContentPanel.ColumnDefinitions.Count) return;
        foreach (var old in ContentPanel.Children.OfType<StackPanel>()) old.Children.Clear();
        ContentPanel.Children.Clear();
        ContentPanel.ColumnDefinitions.Clear();
        var heights = new int[count];
        for (int i = 0; i < count; ++i)
        {
            ContentPanel.ColumnDefinitions.Add(new ColumnDefinition());
            var column = new StackPanel { Spacing = 10 };
            Grid.SetColumn(column, i);
            ContentPanel.Children.Add(column);
        }
        // Use expanded heights so collapsing a device never moves its neighbors.
        foreach (var (card, weight) in cards)
        {
            int index = Array.IndexOf(heights, heights.Min());
            ((StackPanel)ContentPanel.Children[index]).Children.Add(card);
            heights[index] += weight;
        }
    }

    private void AddCard(string title, HardwareComponent device)
    {
        var body = new StackPanel { Spacing = 6 };
        var fields = new Grid { ColumnSpacing = 12, RowSpacing = 4 };
        fields.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto, MaxWidth = 132 });
        fields.ColumnDefinitions.Add(new ColumnDefinition());
        var heading = new TextBlock { Text = "▾   " + title, FontSize = 15, FontWeight = FontWeights.SemiBold };
        var header = new Grid { ColumnSpacing = 10 };
        header.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        header.ColumnDefinitions.Add(new ColumnDefinition());
        header.Children.Add(heading);
        var name = new TextBlock { Text = device.Name, TextWrapping = TextWrapping.Wrap, FontSize = 13,
            VerticalAlignment = VerticalAlignment.Center };
        Grid.SetColumn(name, 1);
        header.Children.Add(name);
        var toggle = new Button { Content = header, Style = (Style)Application.Current.Resources["SubtleButtonStyle"],
            HorizontalAlignment = HorizontalAlignment.Stretch, HorizontalContentAlignment = HorizontalAlignment.Stretch,
            MinHeight = 26, Padding = new Thickness(0), IsEnabled = device.Fields.Length > 0 };
        toggle.Click += (_, _) =>
        {
            bool collapse = fields.Visibility == Visibility.Visible;
            heading.Text = (collapse ? "▸   " : "▾   ") + title;
            fields.Visibility = collapse ? Visibility.Collapsed : Visibility.Visible;
        };
        body.Children.Add(toggle);
        for (int i = 0; i < device.Fields.Length; ++i)
        {
            var field = device.Fields[i];
            fields.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var label = new TextBlock { Text = field.Name, Style = (Style)Resources["HardwareDetailLabel"] };
            var value = new TextBlock { Text = field.Value, FontSize = 13, TextWrapping = TextWrapping.Wrap,
                IsTextSelectionEnabled = true };
            Grid.SetRow(label, i);
            Grid.SetRow(value, i);
            Grid.SetColumn(value, 1);
            fields.Children.Add(label);
            fields.Children.Add(value);
        }
        body.Children.Add(fields);
        FieldCount += device.Fields.Length;
        cards.Add((new Border { Style = (Style)Resources["HardwareCard"], Child = body }, 4 + device.Fields.Length));
    }
}
