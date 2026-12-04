using System.Diagnostics;
using System.Reflection;

namespace DarkBasicCompiler;

static class Entry
{
    const string Usage = """
        dgkc - DarkBASIC Professional to C++ compiler for DarkGameKit

        usage: dgkc <program.dba | project.dbpro> [options]

          -o <file.cpp>     write the C++ translation to this file
          --build           build an executable with CMake (needs CMake and a C++ compiler)
          --run             build, then run the program in its source folder
          --debug           build the debug configuration (default: release)
          --dgk <dir>       the DarkGameKit checkout (default: DGK_ROOT, or found from dgkc's folder)
          --build-dir <dir> the CMake project for the builds (default: in local application data)
          --check           only check the program
          --unsaved <source> <file>
                            read <source> from <file> (an editor's unsaved text); repeatable
          --debugger        add the hooks of the IDE's debugger (the program runs as usual
                            unless DGK_DEBUGGER is set; it builds as <name>_dbg)
          --export <dir>    build the release, then put it into <dir> with its media (the
                            project's media1=, media2=, ... or else the program's folder) and,
                            on Windows, the C++ runtime libraries: DBPro's "Build Final"

        Without -o, --build or --run the translation is written next to the source (<name>.cpp).
        """;

    static int Main(string[] args)
    {
        string? source = null, output = null, dgk = null, buildDir = null, export = null;
        var unsaved = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        bool build = false, run = false, debug = false, check = false, debugger = false;
        for (int i = 0; i < args.Length; i++)
        {
            string a = args[i];
            string Next() => i + 1 < args.Length ? args[++i] : throw new ArgumentException($"{a} needs a value");
            try
            {
                switch (a)
                {
                    case "-o": output = Next(); break;
                    case "--build": build = true; break;
                    case "--run": build = run = true; break;
                    case "--debug": debug = true; break;
                    case "--dgk": dgk = Next(); break;
                    case "--build-dir": buildDir = Next(); break;
                    case "--check": check = true; break;
                    case "--debugger": debugger = true; break;
                    case "--export": export = Next(); build = true; break;
                    case "--unsaved":
                        string unsavedSource = Path.GetFullPath(Next());
                        unsaved[unsavedSource] = Next();
                        break;
                    case "-h": case "--help": case "/?": Console.WriteLine(Usage); return 0;
                    case "--version":
                        Console.WriteLine("dgkc " + typeof(Entry).Assembly.GetName().Version);
                        return 0;
                    default:
                        if (a.StartsWith('-') || source != null)
                            throw new ArgumentException($"unknown option {a}");
                        source = a;
                        break;
                }
            }
            catch (ArgumentException e)
            {
                Console.Error.WriteLine("dgkc: " + e.Message);
                return 2;
            }
        }
        if (export != null && (debug || debugger || run))
        {
            Console.Error.WriteLine("dgkc: --export builds the release; it does not go with --debug, --debugger or --run");
            return 2;
        }
        if (source == null)
        {
            Console.Error.WriteLine(Usage);
            return 2;
        }
        if (!File.Exists(source))
        {
            Console.Error.WriteLine($"dgkc: {source} not found");
            return 2;
        }

        dgk ??= FindDarkGameKit();
        string? libraryDir = dgk != null ? Path.Combine(dgk, "DarkGameKit_Lib") : null;
        if (libraryDir == null || !File.Exists(Path.Combine(libraryDir, "DarkGameKit.h")))
        {
            Console.Error.WriteLine("dgkc: DarkGameKit not found; pass --dgk <checkout> or set DGK_ROOT");
            return 2;
        }

        var diag = new Diagnostics();
        var commands = CommandTable.Load(libraryDir);
        var project = DbproProject.Load(source, diag);
        var compiler = new Compiler(commands, diag);
        foreach (var (file, content) in unsaved)
            compiler.Unsaved[file] = content;
        string? cpp = compiler.Compile(project, debugger);
        string? icon = project.IconFile(diag);
        diag.Print(Console.Error);
        if (cpp == null || diag.Errors > 0)
        {
            Console.Error.WriteLine($"dgkc: {diag.Errors} error(s), {diag.Warnings} warning(s)");
            return 1;
        }
        if (check)
            return 0;

        if (output != null || !build)
        {
            output ??= Path.ChangeExtension(project.MainFile, ".cpp");
            File.WriteAllText(output, cpp);
            File.WriteAllText(Path.Combine(Path.GetDirectoryName(Path.GetFullPath(output))!, "DBProRuntime.h"), RuntimeHeader());
            Console.WriteLine($"dgkc: wrote {output}");
        }
        if (!build)
            return 0;

        var builder = new Builder(dgk!, buildDir, Console.Out);
        string target = Builder.TargetName(project.MainFile) + (debugger ? "_dbg" : "");
        string? exe = builder.Build(target, cpp, RuntimeHeader(), debug, icon);
        if (exe == null)
            return 1;
        Console.WriteLine($"dgkc: built {exe}");
        if (export != null)
        {
            var exportDiag = new Diagnostics();
            try
            {
                Exporter.Export(project, exe, builder.RuntimeLibraries(), export, exportDiag, Console.Out);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                exportDiag.Error(new Location(project.ProjectFile ?? project.MainFile, 1, 1), "export failed: " + e.Message);
            }
            exportDiag.Print(Console.Error);
            return exportDiag.Errors > 0 ? 1 : 0;
        }
        if (!run)
            return 0;
        var psi = new ProcessStartInfo(exe) { WorkingDirectory = project.Folder, UseShellExecute = false };
        using var process = Process.Start(psi)!;
        process.WaitForExit();
        return process.ExitCode;
    }

    public static string RuntimeHeader()
    {
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("DBProRuntime.h")!;
        using var reader = new StreamReader(stream);
        return reader.ReadToEnd();
    }

    /// <summary>DGK_ROOT, else the first folder above dgkc's own that holds DarkGameKit_Lib/DarkGameKit.h.</summary>
    static string? FindDarkGameKit()
    {
        string? env = Environment.GetEnvironmentVariable("DGK_ROOT");
        if (!string.IsNullOrEmpty(env))
            return env;
        foreach (var start in new[] { AppContext.BaseDirectory, Environment.CurrentDirectory })
            for (var dir = new DirectoryInfo(start); dir != null; dir = dir.Parent)
                if (File.Exists(Path.Combine(dir.FullName, "DarkGameKit_Lib", "DarkGameKit.h")))
                    return dir.FullName;
        return null;
    }
}
