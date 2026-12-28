using System.Text.Json;
using System.Text.Json.Serialization;

namespace Aiz.Gui;

internal sealed class GuiSettings
{
    public string Theme { get; set; } = "System";
}

[JsonSourceGenerationOptions(PropertyNamingPolicy = JsonKnownNamingPolicy.CamelCase)]
[JsonSerializable(typeof(GuiSettings))]
internal partial class GuiSettingsJson : JsonSerializerContext { }

internal static class GuiSettingsStore
{
    private static string SettingsPath => Environment.GetEnvironmentVariable("AI_Z_GUI_SETTINGS_PATH") ??
        Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AI-Z", "gui-settings.json");

    internal static string LoadTheme()
    {
        try
        {
            if (!File.Exists(SettingsPath)) return "System";
            var settings = JsonSerializer.Deserialize(File.ReadAllText(SettingsPath), GuiSettingsJson.Default.GuiSettings);
            return Normalize(settings?.Theme);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException)
        {
            return "System";
        }
    }

    internal static void SaveTheme(string theme)
    {
        string? directory = Path.GetDirectoryName(SettingsPath);
        if (!string.IsNullOrEmpty(directory)) Directory.CreateDirectory(directory);
        var settings = new GuiSettings { Theme = Normalize(theme) };
        File.WriteAllText(SettingsPath, JsonSerializer.Serialize(settings, GuiSettingsJson.Default.GuiSettings));
    }

    internal static string Normalize(string? theme) => theme is "Light" or "Dark" ? theme : "System";
}
