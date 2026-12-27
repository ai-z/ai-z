using Microsoft.UI.Xaml;

namespace Aiz.Gui;

public partial class App : Application
{
    private MainWindow? window;

    public App() => InitializeComponent();

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        window = new MainWindow();
        window.Activate();
        if (Environment.GetCommandLineArgs().Contains("--ui-smoke")) window.RunUiSmoke();
    }
}
