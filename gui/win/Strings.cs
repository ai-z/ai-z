using Microsoft.Windows.ApplicationModel.Resources;
namespace Aiz.Gui;

internal static class Strings
{
    private static readonly ResourceLoader Loader = new();
    internal static string Get(string key) => Loader.GetString(key.Replace(" ", "").Replace("/", ""));
}
