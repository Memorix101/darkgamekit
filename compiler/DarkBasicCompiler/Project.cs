using System.Text.RegularExpressions;

namespace DarkBasicCompiler;

/// <summary>
/// The program to compile: a .dba file, or a DBPro project (.dbpro) naming the main file,
/// the files to include (include1=, include2=, ...) and the display settings.
/// </summary>
sealed class DbproProject
{
    public required string MainFile { get; init; }
    public List<string> Includes { get; } = new();
    public string? Title { get; set; }
    public (int Width, int Height, int Depth) WindowResolution { get; set; }
    public (int Width, int Height, int Depth) FullscreenResolution { get; set; }
    public string? GraphicsMode { get; set; }   // fullscreen, window, desktop, fulldesktop, hidden
    /// <summary>The project file the settings came from (a .dbpro, or name.dba.dbpro), if any.</summary>
    public string? ProjectFile { get; set; }
    /// <summary>media1=, media2=, ... as written: relative to the media root, may hold wildcards.</summary>
    public List<(string Entry, int Line)> Media { get; } = new();
    public string? MediaRoot { get; set; }      // media root path=
    public string? Icon { get; set; }           // icon1=: the executable's icon (.ico)
    public int IconLine { get; set; }
    public string? Executable { get; set; }     // executable=
    public string Folder => Path.GetDirectoryName(Path.GetFullPath(MainFile))!;
    public string SettingsFolder => Path.GetDirectoryName(Path.GetFullPath(ProjectFile ?? MainFile))!;

    /// <summary>The resolution the program starts with: the full screen one in fullscreen mode.</summary>
    public (int Width, int Height, int Depth) StartResolution =>
        GraphicsMode == "fullscreen" && FullscreenResolution.Width > 0 ? FullscreenResolution
        : WindowResolution.Width > 0 ? WindowResolution : FullscreenResolution;

    /// <summary>The media root: media root path= (absolute or relative to the project), else the project's folder.</summary>
    public string MediaFolder =>
        string.IsNullOrWhiteSpace(MediaRoot) ? SettingsFolder : Path.GetFullPath(Path.Combine(SettingsFolder, MediaRoot));

    /// <summary>
    /// The executable's icon: a media file named icon.ico (DBPro's priority override), else icon1=.
    /// Null, with a warning, when the file is missing or not an .ico file.
    /// </summary>
    public string? IconFile(Diagnostics diag)
    {
        string? file = null;
        int line = IconLine;
        foreach (var (entry, entryLine) in Media)
            if (Path.GetFileName(entry).Equals("icon.ico", StringComparison.OrdinalIgnoreCase))
                (file, line) = (Path.Combine(MediaFolder, entry), entryLine);
        if (file == null && Icon != null)
            file = Path.Combine(SettingsFolder, Icon);
        if (file == null || ProjectFile == null)
            return null;
        var at = new Location(ProjectFile, Math.Max(line, 1), 1);
        if (!File.Exists(file))
        {
            diag.Warning(at, $"icon {file} not found");
            return null;
        }
        if (!file.EndsWith(".ico", StringComparison.OrdinalIgnoreCase))
        {
            diag.Warning(at, "only an .ico file can be the program's icon");
            return null;
        }
        return Path.GetFullPath(file);
    }

    public static DbproProject Load(string path, Diagnostics diag)
    {
        if (!path.EndsWith(".dbpro", StringComparison.OrdinalIgnoreCase))
        {
            var single = new DbproProject { MainFile = path };
            // the editor saves a project next to a program: name.dba.dbpro
            if (File.Exists(path + ".dbpro"))
                single.ReadSettings(path + ".dbpro", diag, readFiles: false);
            return single;
        }

        string folder = Path.GetDirectoryName(Path.GetFullPath(path))!;
        string? main = null;
        foreach (var (key, value, _) in Entries(path))
            if (key == "main")
                main = Path.Combine(folder, value);
        if (main == null)
        {
            // name.dba.dbpro without main=: the program is name.dba
            string guess = path[..^".dbpro".Length];
            main = File.Exists(guess) ? guess : Path.Combine(folder, Path.GetFileNameWithoutExtension(path) + ".dba");
        }
        var project = new DbproProject { MainFile = main };
        project.ReadSettings(path, diag, readFiles: true);
        return project;
    }

    void ReadSettings(string path, Diagnostics diag, bool readFiles)
    {
        ProjectFile = Path.GetFullPath(path);
        string folder = Path.GetDirectoryName(ProjectFile)!;
        var media = new SortedDictionary<int, (string, int)>();
        foreach (var (key, value, number) in Entries(path))
        {
            var mediaKey = Regex.Match(key, @"^media(\d+)$");
            if (mediaKey.Success && int.TryParse(mediaKey.Groups[1].Value, out int index))
            {
                media[index] = (value, number);
                continue;
            }
            if (readFiles && Regex.IsMatch(key, @"^include\d+$") && value != "")
            {
                string file = Path.Combine(folder, value);
                if (File.Exists(file))
                    Includes.Add(file);
                else
                    diag.Warning(new Location(path, number, 1), $"include file {value} not found");
            }
            else if (key == "app title")
                Title = value;
            else if (key == "graphics mode")
                GraphicsMode = value.ToLowerInvariant();
            else if (key == "window resolution")
                WindowResolution = Resolution(value);
            else if (key == "fullscreen resolution")
                FullscreenResolution = Resolution(value);
            else if (key == "media root path")
                MediaRoot = value;
            else if (key == "icon1" && value != "")
                (Icon, IconLine) = (value, number);
            else if (key == "executable" && value != "")
                Executable = value;
        }
        // like DBPro, the list ends at the first missing or empty entry
        for (int n = 1; media.TryGetValue(n, out var entry) && entry.Item1 != ""; n++)
            Media.Add(entry);
    }

    static (int, int, int) Resolution(string value)
    {
        var m = Regex.Match(value, @"^(\d+)x(\d+)(?:x(\d+))?");
        if (!m.Success)
            return default;
        return (int.Parse(m.Groups[1].Value), int.Parse(m.Groups[2].Value), m.Groups[3].Success ? int.Parse(m.Groups[3].Value) : 32);
    }

    static IEnumerable<(string Key, string Value, int Line)> Entries(string path)
    {
        int number = 0;
        foreach (var raw in File.ReadAllLines(path))
        {
            number++;
            string line = raw.Trim();
            if (line.StartsWith(';') || !line.Contains('='))
                continue;
            int eq = line.IndexOf('=');
            yield return (line[..eq].Trim().ToLowerInvariant(), line[(eq + 1)..].Trim(), number);
        }
    }
}
