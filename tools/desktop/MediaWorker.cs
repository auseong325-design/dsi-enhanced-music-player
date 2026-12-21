using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

namespace DsiMusic.Desktop;

// One extraction and one engine process for an entire batch. No command-line
// length limit, no dependence on human-readable converter messages.
internal static class MediaWorker
{
    internal static readonly string[] Presets =
        ["balanced", "compact", "light", "smooth", "detail", "pocket", "mp4", "keep"];
    private static readonly UTF8Encoding Utf8 = new(false);

    public static Task<string[]> ConvertAsync(string engine, string[] files, string outputDirectory,
        string preset, int minutes, IProgress<string> progress, CancellationToken cancellationToken,
        bool english = false, Action<string, string>? onOutput = null)
    {
        ArgumentException.ThrowIfNullOrWhiteSpace(engine);
        ArgumentNullException.ThrowIfNull(files);
        ArgumentException.ThrowIfNullOrWhiteSpace(outputDirectory);
        ArgumentNullException.ThrowIfNull(preset);
        if (!Presets.Contains(preset)) throw new ArgumentException("Invalid preset", nameof(preset));
        ArgumentOutOfRangeException.ThrowIfLessThan(minutes, 1);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(minutes, 20);
        ArgumentOutOfRangeException.ThrowIfGreaterThan(files.Length, 512);
        if (Array.Exists(files, string.IsNullOrWhiteSpace))
            throw new ArgumentException("Empty file path", nameof(files));
        string enginePath = Path.GetFullPath(engine);
        if (!File.Exists(enginePath))
            throw new FileNotFoundException(english ? "Converter not found." : "변환 엔진을 찾을 수 없습니다.", enginePath);
        string output = Path.GetFullPath(outputDirectory);
        string[] inputs = Array.ConvertAll(files, f => Path.GetFullPath(f));
        cancellationToken.ThrowIfCancellationRequested();
        if (inputs.Length == 0) return Task.FromResult(Array.Empty<string>());
        return Task.Run(async () =>
        {
            Directory.CreateDirectory(output);
            string scratch = Path.Combine(output, ".dsimusic-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(scratch);
            string? runtime = null;
            try
            {
                runtime = Directory.CreateTempSubdirectory("DSiWorker-").FullName;
                return await RunAsync(enginePath, inputs, output, scratch, runtime, preset, minutes, progress,
                    cancellationToken, english, onOutput).ConfigureAwait(false);
            }
            finally
            {
                RemovePrivateDirectory(scratch);
                if (runtime != null) RemovePrivateDirectory(runtime);
            }
        }, cancellationToken);
    }

    private static async Task<string[]> RunAsync(string engine, string[] inputs, string output, string scratch, string runtime,
        string preset, int minutes, IProgress<string> progress, CancellationToken token, bool english,
        Action<string, string>? onOutput)
    {
        var info = new ProcessStartInfo(engine)
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardInput = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardInputEncoding = Utf8,
            StandardOutputEncoding = Utf8,
            StandardErrorEncoding = Utf8,
            WorkingDirectory = Path.GetDirectoryName(engine)!,
        };
        if (Path.GetFileName(engine).Equals("python.exe", StringComparison.OrdinalIgnoreCase))
        {
            info.ArgumentList.Add("-s");
            info.ArgumentList.Add("-X");
            info.ArgumentList.Add("utf8");
            info.ArgumentList.Add(Path.Combine(AppContext.BaseDirectory, "Converter", "prepare_media.py"));
            info.Environment.Remove("PYTHONPATH");
            info.Environment.Remove("PYTHONHOME");
        }
        foreach (string arg in new[] { "--no-pause", "--preset", preset, "--minutes",
                     minutes.ToString(System.Globalization.CultureInfo.InvariantCulture), "-o", output,
                     "--desktop-batch",scratch })
            info.ArgumentList.Add(arg);
        info.Environment["PYTHONIOENCODING"] = "utf-8";
        info.Environment["PYTHONUTF8"] = "1";
        info.Environment["TMP"] = info.Environment["TEMP"] = runtime;
        token.ThrowIfCancellationRequested();
        using var process = Process.Start(info) ?? throw new IOException("Cannot start converter");
        ChildJob.Assign(process);
        var outputs = new List<string>();
        var failures = new List<string>();
        int index = 0;
        bool inFile = false;
        string error = "";
        void OnEvent(string line)
        {
            if (index >= inputs.Length) throw new InvalidDataException("Unexpected converter response.");
            using var json = JsonDocument.Parse(line);
            var msg = json.RootElement;
            string name = Path.GetFileName(inputs[index]);
            if (msg.TryGetProperty("start", out var start))
            {
                if (inFile || start.GetInt32() != index) throw new InvalidDataException("Unexpected source index.");
                inFile = true;
                progress.Report($"[{index + 1}/{inputs.Length}] {name}");
                return;
            }
            if (!inFile) throw new InvalidDataException("Missing source index.");
            if (msg.TryGetProperty("files", out var paths))
            {
                if (paths.GetArrayLength() == 0) throw new InvalidDataException("No output files.");
                foreach (var part in paths.EnumerateArray())
                {
                    string? leaf = part.GetString();
                    if (string.IsNullOrWhiteSpace(leaf) || leaf != Path.GetFileName(leaf) || leaf.Contains(':'))
                        throw new InvalidDataException("Invalid output name.");
                    string file = Path.Combine(output, leaf);
                    if (!File.Exists(file)) throw new FileNotFoundException("Missing output file.", file);
                    outputs.Add(file);
                    onOutput?.Invoke(inputs[index], file);
                    progress.Report("  OK   " + leaf);
                }
            }
            else
            {
                string? reason = msg.TryGetProperty("exists", out _) ?
                    (english ? "File exists, skipped." : "같은 이름이 있어 건너뜁니다.") : msg.GetProperty("error").GetString();
                string description = (english ? "  Failed  " : "  실패  ") + name + ": " + reason;
                failures.Add(description);
                progress.Report(description);
            }
            inFile = false;
            index++;
        }
        Task stderr = PumpAsync(process.StandardError, line =>
        {
            if (line.Length == 0) return;
            error = line.Length > 512 ? line[..512] : line;
            if (!line.StartsWith("  OK   ", StringComparison.Ordinal)) progress.Report(error);
        });
        Task stdout = PumpAsync(process.StandardOutput, OnEvent);
        try
        {
            await JsonSerializer.SerializeAsync(process.StandardInput.BaseStream, inputs, cancellationToken: token);
            process.StandardInput.Close();
            // If a malformed event breaks the reader, terminate before the pipe fills up.
            await stdout.WaitAsync(token).ConfigureAwait(false);
            await process.WaitForExitAsync(token).ConfigureAwait(false);
            await stderr.WaitAsync(token).ConfigureAwait(false);
            if (process.ExitCode != 0 || index != inputs.Length || inFile)
                throw new IOException((english ? "Conversion stopped. " : "변환 엔진이 중단되었습니다. ") + error);
        }
        catch
        {
            KillTree(process);
            try { await Task.WhenAll(stderr, stdout).WaitAsync(TimeSpan.FromSeconds(5)).ConfigureAwait(false); }
            catch (Exception) { /* Preserve the original cancellation or protocol error. */ }
            if (token.IsCancellationRequested)
            {
                progress.Report((english ? "  Cancelled  " : "  취소됨  ") + Path.GetFileName(inputs[Math.Min(index, inputs.Length - 1)]));
                token.ThrowIfCancellationRequested();
            }
            throw;
        }
        progress.Report(english ? $"Converted {inputs.Length - failures.Count}   Failed {failures.Count}" :
            $"완료 {inputs.Length - failures.Count}개   실패 {failures.Count}개");
        return outputs.ToArray();
    }

    private static async Task PumpAsync(StreamReader reader, Action<string> onLine)
    {
        while (await reader.ReadLineAsync().ConfigureAwait(false) is { } line)
            onLine(line);
    }

    private static void KillTree(Process process)
    {
        try
        {
            if (!process.HasExited)
                process.Kill(entireProcessTree: true);
        }
        catch (InvalidOperationException) { } // already exited
        catch (Win32Exception) { }            // exiting or access denied; the job object still covers it
        try { process.WaitForExit(10_000); }
        catch (InvalidOperationException) { }
    }

    private static void RemovePrivateDirectory(string path)
    {
        // This exact GUID directory belongs to this invocation. Never enumerate siblings.
        for (int attempt = 0; attempt < 5; attempt++)
        {
            try
            {
                if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) == 0)
                    Directory.Delete(path, recursive: true);
                return;
            }
            catch (FileNotFoundException) { return; }
            catch (DirectoryNotFoundException) { return; }
            catch (Exception err) when (err is IOException or UnauthorizedAccessException)
            {
                Thread.Sleep(150);
            }
        }
    }

    /// <summary>
    /// A Windows job object with KILL_ON_JOB_CLOSE. Its handle lives as long as this process,
    /// so engines and their ffmpeg children die with the app even if it exits or crashes mid-conversion.
    /// </summary>
    private static class ChildJob
    {
        private static readonly Lazy<IntPtr> Handle = new(Create);

        public static void Assign(Process process)
        {
            IntPtr job = Handle.Value;
            if (job != IntPtr.Zero)
                _ = AssignProcessToJobObject(job, process.Handle); // best effort; Kill(tree) remains
        }

        private static IntPtr Create()
        {
            IntPtr job = CreateJobObjectW(IntPtr.Zero, null);
            if (job == IntPtr.Zero) return IntPtr.Zero;
            var limits = new JobObjectExtendedLimitInformation
            {
                BasicLimitInformation = new JobObjectBasicLimitInformation { LimitFlags = JobObjectLimitKillOnJobClose },
            };
            if (!SetInformationJobObject(job, JobObjectExtendedLimitInformationClass, ref limits,
                    Marshal.SizeOf<JobObjectExtendedLimitInformation>()))
            {
                CloseHandle(job);
                return IntPtr.Zero;
            }
            return job;
        }

        private const int JobObjectExtendedLimitInformationClass = 9;
        private const uint JobObjectLimitKillOnJobClose = 0x2000;

        [StructLayout(LayoutKind.Sequential)]
        private struct JobObjectBasicLimitInformation
        {
            public long PerProcessUserTimeLimit;
            public long PerJobUserTimeLimit;
            public uint LimitFlags;
            public UIntPtr MinimumWorkingSetSize;
            public UIntPtr MaximumWorkingSetSize;
            public uint ActiveProcessLimit;
            public UIntPtr Affinity;
            public uint PriorityClass;
            public uint SchedulingClass;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct IoCounters
        {
            public ulong ReadOperationCount, WriteOperationCount, OtherOperationCount;
            public ulong ReadTransferCount, WriteTransferCount, OtherTransferCount;
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct JobObjectExtendedLimitInformation
        {
            public JobObjectBasicLimitInformation BasicLimitInformation;
            public IoCounters IoInfo;
            public UIntPtr ProcessMemoryLimit;
            public UIntPtr JobMemoryLimit;
            public UIntPtr PeakProcessMemoryUsed;
            public UIntPtr PeakJobMemoryUsed;
        }

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern IntPtr CreateJobObjectW(IntPtr attributes, string? name);

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool SetInformationJobObject(IntPtr job, int infoClass,
            ref JobObjectExtendedLimitInformation info, int length);

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);

        [DllImport("kernel32.dll", SetLastError = true)]
        [return: MarshalAs(UnmanagedType.Bool)]
        private static extern bool CloseHandle(IntPtr handle);
    }
}
