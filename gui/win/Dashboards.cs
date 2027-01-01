// SPDX-License-Identifier: MIT
using System.Text.Json;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Aiz.Gui;

public sealed partial class MainWindow
{
    private DashboardView? dashboard;
    private DashboardFrame? frame;
    private readonly SemaphoreSlim dashboardGate = new(1, 1);
    private readonly Windows.UI.ViewManagement.AccessibilitySettings accessibility = new();
    private int pageGeneration;
    private bool selectingGpu, serverBusy;

    private void Notice(string text)
    {
        DashboardNotice.Text = text;
        DashboardNotice.Visibility = text.Length > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    // Serialize commands with refreshes. A slow response for a previous
    // page must never replace the page the user has just opened.
    private async Task<DashboardFrame?> ReadDashboard(string command = "")
    {
        int generation = pageGeneration;
        await dashboardGate.WaitAsync();
        try
        {
            if (closed || !OnDashboard || generation != pageGeneration || engine is not { IsInvalid: false } current)
                return null;
            int width = (int)Math.Max(320, DashboardBody.ActualWidth);
            string page = activePage;
            var next = await Task.Run(() => current.Dashboard(page, width, command));
            if (closed || generation != pageGeneration) return null;
            dashboard ??= new DashboardView(DashboardBody, (Style)Layout.Resources["Panel"], DashboardAction);
            dashboard.Update(next.Root, Layout.ActualTheme == ElementTheme.Dark, accessibility.HighContrast);
            if (frame == null || frame.Title != next.Title)
                PageTitle.Text = next.Title == "" ? Strings.Get(page) : next.Title;
            if (frame == null || frame.Gpu != next.Gpu || !frame.Gpus.SequenceEqual(next.Gpus))
            {
                selectingGpu = true;
                GpuFilter.ItemsSource = new[] { Strings.Get("AllGpus") }
                    .Concat(next.Gpus.Select((gpu, i) => $"GPU {i}  {gpu}")).ToArray();
                GpuFilter.SelectedIndex = next.Gpu;
                GpuFilter.Visibility = next.Gpus.Length > 1 ? Visibility.Visible : Visibility.Collapsed;
                selectingGpu = false;
            }
            if (frame == null || !SameToolbar(frame, next)) BuildToolbar(next);
            if (frame?.Picker != next.Picker || frame.Title != next.Title) DashboardScroll.ChangeView(0, 0, null, true);
            frame = next;
            Notice(next.Connection?.Reply is { Status: "error" } reply ? reply.Message : latest?.Error ?? next.Message);
            return next;
        }
        catch (Exception error)
        {
            if (!closed && generation == pageGeneration) Notice(error.Message);
            return null;
        }
        finally { dashboardGate.Release(); }
    }

    private void SelectGpu(object sender, SelectionChangedEventArgs args)
    {
        if (!selectingGpu && GpuFilter.SelectedIndex >= 0) DashboardAction($"device {GpuFilter.SelectedIndex}");
    }

    private void DashboardAction(string action)
    {
        switch (action)
        {
            case "3": Nav.SelectedItem = NavDmon; break;
            case "6": Nav.SelectedItem = NavInference; break;
            case "F5": Nav.SelectedItem = NavProcesses; break;
            default: _ = ReadDashboard(action); break;
        }
    }

    private static bool SameToolbar(DashboardFrame a, DashboardFrame b) =>
        a.Picker == b.Picker && a.Status == b.Status && a.Server == b.Server && a.Manual == b.Manual &&
        a.Tools.SelectMany(t => t).SequenceEqual(b.Tools.SelectMany(t => t)) &&
        a.Servers.SelectMany(t => t).SequenceEqual(b.Servers.SelectMany(t => t)) &&
        a.Connection?.Active == b.Connection?.Active &&
        (a.Connection == null || a.Connection.Profiles.SequenceEqual(b.Connection!.Profiles));

    private void BuildToolbar(DashboardFrame model)
    {
        var tools = DashboardTools.Children;
        tools.Clear();
        void ButtonFor(string label, Action action)
        {
            var button = new Button { Content = label };
            button.Click += (_, _) => action();
            tools.Add(button);
        }
        if (model.Connection is { } connection)
        {
            var menu = new MenuFlyout();
            void Item(string label, Action action)
            {
                var item = new MenuFlyoutItem { Text = label };
                item.Click += (_, _) => action();
                menu.Items.Add(item);
            }
            Item(Strings.Get("AddServer"), () => EditServer("", ""));
            if (connection.Active.Length > 0) Item(Strings.Get("Disconnect"), () => DashboardAction("server disconnect"));
            string active = connection.Active;
            foreach (var (url, name) in connection.Profiles)
            {
                string title = name.Length > 0 ? name : url;
                if (url == connection.Active) active = title;
                var profile = new MenuFlyoutSubItem { Text = (url == connection.Active ? "✓  " : "") + title };
                void Option(string key, Action action)
                {
                    var item = new MenuFlyoutItem { Text = Strings.Get(key) };
                    item.Click += (_, _) => action();
                    profile.Items.Add(item);
                }
                Option("Connect", () => EditServer(url, name, true));
                Option("Edit", () => EditServer(url, name));
                Option("Forget", () => ForgetServer(url));
                menu.Items.Add(profile);
            }
            if (connection.Active.Length != 0 && !connection.Profiles.ContainsKey(connection.Active))
                Item(Strings.Get("Edit"), () => EditServer(connection.Active, ""));
            if (connection.Profiles.Count == 0 && active == "")
                ButtonFor(Strings.Get("ServerMenu"), () => EditServer("", ""));
            else tools.Add(new DropDownButton { Content = active == "" ? Strings.Get("ServerMenu") : active,
                MaxWidth = 260, Flyout = menu });
            if (model.Servers.Length > 0)
            {
                var sources = new MenuFlyout();
                void Source(string label, string id)
                {
                    var item = new MenuFlyoutItem { Text = (id == model.Server ? "✓  " : "") + label };
                    item.Click += (_, _) => DashboardAction("server select " + id);
                    sources.Items.Add(item);
                }
                if (model.Manual != "") Source(active, model.Manual);
                foreach (var source in model.Servers) Source(source[0], source[1]);
                tools.Add(new DropDownButton { Content = Strings.Get("SourceMenu"), Flyout = sources });
            }
            ButtonFor(Strings.Get("Configure"), ConfigureInference);
        }
        if (model.Picker) ButtonFor(Strings.Get("ImportView"), ImportView);
        foreach (var tool in model.Tools)
            if (tool[1] != "copy") ButtonFor(tool[0], () => DashboardAction(tool[1]));
        if (model.Status != "") tools.Add(new TextBlock { Text = model.Status, VerticalAlignment = VerticalAlignment.Center });
        ToolbarScroll.Visibility = tools.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
    }

    private ContentDialog Dialog(string title, object content, string primary = "") => new()
    {
        XamlRoot = Layout.XamlRoot, RequestedTheme = Layout.RequestedTheme, Title = Strings.Get(title),
        Content = content, CloseButtonText = Strings.Get("Cancel"),
        PrimaryButtonText = primary.Length > 0 ? Strings.Get(primary) : ""
    };

    private static string Payload(Dictionary<string, string> values) =>
        JsonSerializer.Serialize(values, SnapshotJson.Default.DictionaryStringString);

    private async void EditServer(string previous, string label, bool connect = false)
    {
        var name = new TextBox { Header = Strings.Get("ServerName"), MaxLength = 256, Text = label };
        var address = new TextBox { Header = "URL", PlaceholderText = "http://localhost:8080", MaxLength = 2048, Text = previous };
        var status = new TextBlock { TextWrapping = TextWrapping.Wrap };
        var test = new Button { Content = Strings.Get("Test") };
        var save = new Button { Content = Strings.Get("SaveConnect"), Style = (Style)Application.Current.Resources["AccentButtonStyle"] };
        var actions = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, Children = { test, save } };
        var dialog = Dialog("ServerMenu", new StackPanel { Spacing = 10, Children = { name, address, status, actions } });
        bool dismissed = false;
        async void Probe(string verb)
        {
            if (serverBusy) return;
            serverBusy = true;
            name.IsEnabled = address.IsEnabled = test.IsEnabled = save.IsEnabled = false;
            status.Text = Strings.Get("Connecting");
            try
            {
                var profile = Payload(new() { ["name"] = name.Text.Trim(), ["url"] = address.Text.Trim(), ["previous"] = previous });
                var result = await ReadDashboard($"server {verb} {profile}");
                while (!dismissed && !closed && result?.Connection is { Reply: null })
                {
                    await Task.Delay(150);
                    if (!dismissed) result = await ReadDashboard();
                }
                if (dismissed || closed) return;
                if (result?.Connection?.Reply is { Status: "done" }) dialog.Hide();
                else status.Text = result?.Connection?.Reply?.Message ?? Strings.Get("ReadFailed");
            }
            finally
            {
                serverBusy = false;
                if (!closed) name.IsEnabled = address.IsEnabled = test.IsEnabled = save.IsEnabled = true;
            }
        }
        test.Click += (_, _) => Probe("test");
        save.Click += (_, _) => Probe("connect");
        dialog.Closing += (_, _) =>
        {
            dismissed = true;
            if (serverBusy) _ = ReadDashboard("server cancel");
        };
        if (connect) dialog.Opened += (_, _) => Probe("connect");
        await dialog.ShowAsync();
    }

    private async void ForgetServer(string url)
    {
        if (await Dialog("Forget", url, "Forget").ShowAsync() == ContentDialogResult.Primary)
            DashboardAction("server forget " + url);
    }

    private async void ConfigureInference()
    {
        if (frame?.Connection == null) return;
        var options = frame.Settings;
        var fields = new StackPanel { Spacing = 10 };
        var editors = new Dictionary<string, TextBox>();
        foreach (var (key, title) in new[] { ("logFile", "LogFile"), ("generationCounter", "GenCounter"), ("promptCounter", "PromptCounter") })
        {
            var editor = new TextBox { Header = Strings.Get(title), Text = options[key], MaxLength = 2048 };
            editors.Add(key, editor);
            fields.Children.Add(editor);
        }
        if (await Dialog("Configure", fields, "Save").ShowAsync() == ContentDialogResult.Primary)
            DashboardAction("configure " + Payload(editors.ToDictionary(pair => pair.Key, pair => pair.Value.Text.Trim())));
    }

    private async void ImportView()
    {
        var input = new TextBox { Header = Strings.Get("Location"), MaxLength = 2048 };
        if (await Dialog("ImportView", input, "ImportView").ShowAsync() == ContentDialogResult.Primary && input.Text.Trim() != "")
            DashboardAction("import " + input.Text.Trim());
    }
}
