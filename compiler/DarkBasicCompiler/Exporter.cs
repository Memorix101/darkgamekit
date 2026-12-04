using System.Text;

namespace DarkBasicCompiler;

/// <summary>
/// dgkc --export: DBPro's "Build Final". Puts a built program into a folder that runs on another
/// PC: the executable, the project's media and (Windows) the C++ runtime libraries it needs.
/// DBPro packed the media into the executable; here they lie next to it, at the same relative
/// paths, which is where DBPro's executable unpacked them to.
/// </summary>
static class Exporter
{
    /// <summary>Files of the program's folder that are not media.</summary>
    static readonly HashSet<string> SourceExtensions = new(StringComparer.OrdinalIgnoreCase)
    {
        ".dba", ".dbpro", ".cpp", ".c", ".h", ".hpp", ".pdb", ".ilk", ".obj", ".exp", ".lib",
    };

    /// <summary>Folders of the program's folder that are not media (besides those starting with a dot).</summary>
    static readonly HashSet<string> SkippedFolders = new(StringComparer.OrdinalIgnoreCase)
    {
        "build", "node_modules",
    };

    static readonly StringComparison PathComparison =
        OperatingSystem.IsWindows() || OperatingSystem.IsMacOS() ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;

    /// <summary>Exports; returns the exported executable's path.</summary>
    public static string Export(DbproProject project, string exe, IReadOnlyList<string> runtimeLibraries,
        string folder, Diagnostics diag, TextWriter log)
    {
        string destination = Path.GetFullPath(folder);
        Directory.CreateDirectory(destination);
        string exported = Path.Combine(destination, ExecutableName(project));
        File.Copy(exe, exported, overwrite: true);

        int media;
        if (project.Media.Count > 0)
            media = CopyMediaList(project, destination, diag);
        else if (SamePath(project.Folder, destination))
            media = 0; // the media are there already
        else
        {
            // no media list: everything in the program's folder that is not a source or build file
            var skip = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { Path.GetFileName(exported) };
            foreach (var library in runtimeLibraries)
                skip.Add(Path.GetFileName(library));
            media = CopyFolder(project.Folder, destination, destination, skip);
        }
        int libraries = CopyRuntimeLibraries(exe, runtimeLibraries, destination);
        log.WriteLine($"dgkc: exported {exported} with {media} media file(s) and {libraries} runtime libraries");
        return exported;
    }

    /// <summary>executable= if it names a file (not the editor's %temp% run file), else the main file's name.</summary>
    public static string ExecutableName(DbproProject project)
    {
        string name = Path.GetFileNameWithoutExtension(project.MainFile);
        if (project.Executable != null && !project.Executable.Contains('%'))
        {
            string given = Path.GetFileNameWithoutExtension(project.Executable.Replace('\\', '/').Split('/')[^1]);
            if (given != "")
                name = given;
        }
        return OperatingSystem.IsWindows() ? name + ".exe" : name;
    }

    /// <summary>media1=, media2=, ...: files or wildcards relative to the media root.</summary>
    static int CopyMediaList(DbproProject project, string destination, Diagnostics diag)
    {
        string root = project.MediaFolder;
        int count = 0;
        foreach (var (entry, line) in project.Media)
        {
            var at = new Location(project.ProjectFile!, line, 1);
            string relative = entry;
            if (Path.IsPathRooted(entry))
            {
                // DBPro takes absolute paths only inside the media root
                string full = Path.GetFullPath(entry);
                if (!IsUnder(full, root))
                {
                    diag.Warning(at, $"media {entry} is outside the media root {root} and is not exported");
                    continue;
                }
                relative = Path.GetRelativePath(root, full);
            }
            relative = relative.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar);
            if (relative.Contains('*') || relative.Contains('?'))
            {
                string directory = Path.GetDirectoryName(relative) ?? "";
                int found = CopyWildcard(root, directory, Path.GetFileName(relative), destination);
                if (found == 0)
                    diag.Warning(at, $"no media match {entry}");
                count += found;
            }
            else if (File.Exists(Path.Combine(root, relative)))
            {
                CopyFile(Path.Combine(root, relative), Path.Combine(destination, relative));
                count++;
            }
            else
                diag.Warning(at, $"media {entry} not found in {root}");
        }
        return count;
    }

    /// <summary>
    /// The files in root/directory that match the pattern; folders that match are searched with the
    /// same pattern, as DBPro did (so *.* takes a whole tree).
    /// </summary>
    static int CopyWildcard(string root, string directory, string pattern, string destination)
    {
        string source = Path.Combine(root, directory);
        if (!Directory.Exists(source))
            return 0;
        int count = 0;
        var options = new EnumerationOptions { MatchType = MatchType.Win32, IgnoreInaccessible = true };
        foreach (var entry in Directory.EnumerateFileSystemEntries(source, pattern, options))
        {
            string relative = Path.Combine(directory, Path.GetFileName(entry));
            if (Directory.Exists(entry))
            {
                if (!SamePath(entry, destination))
                    count += CopyWildcard(root, relative, pattern, destination);
            }
            else
            {
                CopyFile(entry, Path.Combine(destination, relative));
                count++;
            }
        }
        return count;
    }

    static int CopyFolder(string source, string target, string destination, HashSet<string> skip)
    {
        int count = 0;
        foreach (var file in Directory.EnumerateFiles(source))
        {
            string name = Path.GetFileName(file);
            if (SourceExtensions.Contains(Path.GetExtension(file)) || skip.Contains(name))
                continue;
            CopyFile(file, Path.Combine(target, name));
            count++;
        }
        foreach (var directory in Directory.EnumerateDirectories(source))
        {
            string name = Path.GetFileName(directory);
            if (name.StartsWith('.') || SkippedFolders.Contains(name) || SamePath(directory, destination))
                continue;
            count += CopyFolder(directory, Path.Combine(target, name), destination, skip);
        }
        return count;
    }

    /// <summary>
    /// The runtime libraries the executable imports (their names appear in it as text), copied next
    /// to it: Microsoft allows this "app-local" deployment of the Visual C++ runtime.
    /// </summary>
    static int CopyRuntimeLibraries(string exe, IReadOnlyList<string> libraries, string destination)
    {
        if (libraries.Count == 0)
            return 0;
        string text = Encoding.Latin1.GetString(File.ReadAllBytes(exe)).ToLowerInvariant();
        int count = 0;
        foreach (var library in libraries)
        {
            string name = Path.GetFileName(library);
            if (!text.Contains(name.ToLowerInvariant()))
                continue;
            CopyFile(library, Path.Combine(destination, name));
            count++;
        }
        return count;
    }

    static void CopyFile(string source, string target)
    {
        if (SamePath(source, target))
            return;
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        File.Copy(source, target, overwrite: true);
    }

    static bool SamePath(string a, string b) =>
        string.Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(a)),
            Path.TrimEndingDirectorySeparator(Path.GetFullPath(b)), PathComparison);

    static bool IsUnder(string path, string folder)
    {
        string f = Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder)) + Path.DirectorySeparatorChar;
        return Path.GetFullPath(path).StartsWith(f, PathComparison);
    }
}
