// MediaWorker tests. Usage: dotnet run --project tools/desktop-tests/media [-- <DSi-Media.exe>]
// Defaults to artifacts/music/PC/DSi-Media.exe. Scratch files go under .local/desktop-tests/media/run-*.
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.Text;
using DsiMusic.Desktop;

namespace DsiMusic.Desktop.Tests;

internal static class Program
{
    private static int failed;
    private static int skipped;

    private static async Task<int> Main(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        string root = FindRoot();
        string engine = args.Length > 0 ? Path.GetFullPath(args[0])
            : Path.Combine(root, "artifacts", "music", "engine", "DSi-Media.exe");
        string run = Path.Combine(root, ".local", "desktop-tests", "media", "run-" + Guid.NewGuid().ToString("N")[..8]);
        Directory.CreateDirectory(run);
        try
        {
            await Check("인수 검사", () => Arguments(engine, run));
            await Check("엔진 없음", () => MissingEngine(run));
            if (File.Exists(engine))
            {
                await Check("UTF-8 경로·순서·중복·부분 실패·덮어쓰기 금지", () => Batch(engine, run));
                await Check("취소 시 자식 프로세스와 임시 폴더 정리", () => Cancel(engine, run));
            }
            else
            {
                skipped += 2;
                Console.WriteLine($"SKIP 실제 엔진 시험 2건: {engine} 없음");
            }
        }
        finally
        {
            try { Directory.Delete(run, recursive: true); }
            catch (Exception err) { Console.WriteLine($"정리 실패 {run}: {err.Message}"); }
        }
        Console.WriteLine(failed == 0 ? $"OK  (생략 {skipped})" : $"FAILED {failed}");
        return failed == 0 ? 0 : 1;
    }

    private static async Task Check(string name, Func<Task> test)
    {
        var watch = Stopwatch.StartNew();
        try
        {
            await test();
            Console.WriteLine($"PASS {name}  ({watch.ElapsedMilliseconds} ms)");
        }
        catch (Exception err)
        {
            failed++;
            Console.WriteLine($"FAIL {name}: {err}");
        }
    }

    private static void Assert(bool condition, string message)
    {
        if (!condition) throw new Exception(message);
    }

    private static async Task Throws<T>(Func<Task> action) where T : Exception
    {
        try { await action(); }
        catch (T) { return; }
        throw new Exception($"{typeof(T).Name} 예외가 없었습니다.");
    }

    private sealed class Log : IProgress<string>
    {
        public readonly List<string> Lines = [];
        public Action<string>? OnLine;
        public void Report(string value)
        {
            lock (Lines) Lines.Add(value);
            OnLine?.Invoke(value);
        }
        public string Text { get { lock (Lines) return string.Join("\n", Lines); } }
    }

    private static async Task Arguments(string engine, string run)
    {
        var log = new Log();
        string png = Path.Combine(run, "arg.png");
        await Throws<ArgumentException>(() => MediaWorker.ConvertAsync(engine, [png], run, "fast", 20, log, default));
        await Throws<ArgumentOutOfRangeException>(() => MediaWorker.ConvertAsync(engine, [png], run, "balanced", 0, log, default));
        await Throws<ArgumentOutOfRangeException>(() => MediaWorker.ConvertAsync(engine, [png], run, "balanced", 21, log, default));
        await Throws<ArgumentException>(() => MediaWorker.ConvertAsync(engine, [""], run, "balanced", 20, log, default));
        using var cancelled = new CancellationTokenSource();
        cancelled.Cancel();
        if (File.Exists(engine))
        {
            await Throws<OperationCanceledException>(() =>
                MediaWorker.ConvertAsync(engine, [png], run, "balanced", 20, log, cancelled.Token));
            string[] none = await MediaWorker.ConvertAsync(engine, [], run, "balanced", 20, log, default);
            Assert(none.Length == 0 && log.Lines.Count == 0, "빈 입력에서 결과나 진행 메시지가 있습니다.");
        }
    }

    private static async Task MissingEngine(string run)
    {
        string missing = Path.Combine(run, "없는 엔진.exe");
        await Throws<FileNotFoundException>(() =>
            MediaWorker.ConvertAsync(missing, [Path.Combine(run, "a.png")], run, "balanced", 20, new Log(), default));
    }

    private static async Task Batch(string engine, string run)
    {
        string src = Path.Combine(run, "원본 [한글] ①");
        string output = Path.Combine(run, "결과 폴더 ♪");
        Directory.CreateDirectory(src);
        Directory.CreateDirectory(output);
        string first = Png(Path.Combine(src, "사진 ① -첫번째.png"), Color.Red);
        string second = Png(Path.Combine(src, "-대시로 시작.png"), Color.Blue);
        string kept = Png(Path.Combine(src, "기존 결과.png"), Color.Green);
        string missing = Path.Combine(src, "없는 파일.png");
        string existing = Path.Combine(output, "기존 결과.dspg");
        byte[] marker = Encoding.UTF8.GetBytes("user data, do not replace");
        File.WriteAllBytes(existing, marker);

        var log = new Log();
        Task<string[]> pending = MediaWorker.ConvertAsync(engine,
            [first, missing, first, kept, second], output, "balanced", 20, log, default);
        Assert(!pending.IsCompleted, "ConvertAsync가 호출 스레드에서 끝까지 실행되었습니다.");
        string[] results = await pending;

        string[] expected = [Path.Combine(output, "사진 ① -첫번째.dspg"), Path.Combine(output, "-대시로 시작.dspg")];
        Assert(results.SequenceEqual(expected, StringComparer.Ordinal),
            "결과 경로나 순서가 다릅니다:\n" + string.Join("\n", results) + "\n---\n" + log.Text);
        foreach (string path in results)
            Assert(Path.IsPathFullyQualified(path) && new FileInfo(path).Length > 16, "결과 파일이 없습니다: " + path);
        Assert(File.ReadAllBytes(existing).SequenceEqual(marker), "기존 결과 파일이 바뀌었습니다.");
        Assert(!Directory.EnumerateDirectories(output, ".prepare-*").Any(), "임시 폴더가 남았습니다.");
        string text = log.Text;
        Assert(text.Contains("완료 2개   실패 3개", StringComparison.Ordinal), "요약이 없습니다:\n" + text);
        Assert(text.Contains("실패  없는 파일.png:", StringComparison.Ordinal), "없는 파일 실패 표시가 없습니다:\n" + text);
        Assert(text.Contains("실패  사진 ① -첫번째.png: 같은 이름이", StringComparison.Ordinal), "중복 실패 표시가 없습니다:\n" + text);
        Assert(text.Contains("실패  기존 결과.png: 같은 이름이", StringComparison.Ordinal), "덮어쓰기 거부 표시가 없습니다:\n" + text);
        Assert(text.Contains("[5/5] -대시로 시작.png", StringComparison.Ordinal), "진행 표시가 없습니다:\n" + text);
    }

    private static async Task Cancel(string engine, string run)
    {
        // 40 minutes of still frames: a 90 KB input that keeps ffmpeg busy for a few seconds.
        string src = Path.Combine(run, "취소 시험");
        string output = Path.Combine(run, "취소 결과");
        Directory.CreateDirectory(src);
        string video = Path.Combine(src, "느린 영상 ①.y4m");
        Y4m(video, 64, 48, 20, 120);
        string leftover = Path.Combine(output, ".prepare-user-owned");
        Directory.CreateDirectory(leftover); // pre-existing folders must survive cleanup

        HashSet<int> before = EngineProcesses().Select(p => p.Id).ToHashSet();
        using var cts = new CancellationTokenSource();
        var sawEngine = new TaskCompletionSource();
        var log = new Log
        {
            OnLine = line =>
            {
                // ffmpeg (a grandchild of the bootloader) is printing progress: the whole tree is alive.
                if (line.Contains("frame=", StringComparison.Ordinal)) sawEngine.TrySetResult();
            },
        };
        Task<string[]> pending = MediaWorker.ConvertAsync(engine, [video, video], output, "balanced", 20, log, cts.Token);
        Task first = await Task.WhenAny(sawEngine.Task, pending, Task.Delay(30_000));
        Assert(first == sawEngine.Task, "변환 진행이 시작되지 않았거나 너무 빨리 끝났습니다:\n" + log.Text);
        var alive = EngineProcesses().Where(p => !before.Contains(p.Id)).Select(p => p.ProcessName).ToArray();
        string concurrent = Directory.CreateDirectory(Path.Combine(output, ".prepare-other-batch")).FullName;
        cts.Cancel();
        await Throws<OperationCanceledException>(() => pending);

        var deadline = Stopwatch.StartNew();
        string[] remaining;
        do
        {
            remaining = EngineProcesses().Where(p => !before.Contains(p.Id)).Select(p => $"{p.ProcessName}({p.Id})").ToArray();
            if (remaining.Length == 0) break;
            await Task.Delay(100);
        } while (deadline.ElapsedMilliseconds < 5000);
        Assert(remaining.Length == 0, "자식 프로세스가 남았습니다: " + string.Join(", ", remaining));
        Assert(alive.Length >= 2, "취소 전 엔진 프로세스 트리를 확인하지 못했습니다: " + string.Join(", ", alive));
        Assert(Directory.Exists(leftover), "사용자 폴더가 지워졌습니다.");
        var temps = Directory.EnumerateDirectories(output, ".prepare-*").Where(d => d != leftover && d != concurrent).ToArray();
        Assert(Directory.Exists(concurrent), "다른 변환 작업을 지웠습니다.");
        Assert(!Directory.EnumerateDirectories(output, ".dsimusic-*").Any(), "개인 작업 폴더가 남았습니다.");
        Assert(temps.Length == 0, "엔진 임시 폴더가 남았습니다: " + string.Join(", ", temps));
        Assert(!Directory.EnumerateFiles(output).Any(), "취소한 변환의 결과가 남았습니다.");
        Assert(log.Text.Contains("취소됨  느린 영상 ①.y4m", StringComparison.Ordinal), "취소 표시가 없습니다:\n" + log.Text);
        Assert(!log.Text.Contains("[2/2]", StringComparison.Ordinal), "취소 뒤 다음 파일을 시작했습니다.");
        Console.WriteLine("     취소 전 프로세스: " + string.Join(", ", alive));
    }

    private static Process[] EngineProcesses() => Process.GetProcesses()
        .Where(p => p.ProcessName.StartsWith("DSi-Media", StringComparison.OrdinalIgnoreCase)
                    || p.ProcessName.StartsWith("ffmpeg", StringComparison.OrdinalIgnoreCase))
        .ToArray();

    private static string Png(string path, Color color)
    {
        using var bitmap = new Bitmap(64, 48);
        using (var g = Graphics.FromImage(bitmap)) g.Clear(color);
        bitmap.Save(path, ImageFormat.Png);
        return path;
    }

    private static void Y4m(string path, int w, int h, int frames, int secondsPerFrame)
    {
        using var file = File.Create(path);
        file.Write(Encoding.ASCII.GetBytes($"YUV4MPEG2 W{w} H{h} F1:{secondsPerFrame} Ip A1:1 C420jpeg\n"));
        var luma = new byte[w * h];
        var chroma = new byte[w * h / 2];
        Array.Fill(chroma, (byte)128);
        for (int i = 0; i < frames; i++)
        {
            Array.Fill(luma, (byte)(i * 11 % 256));
            file.Write("FRAME\n"u8);
            file.Write(luma);
            file.Write(chroma);
        }
    }

    private static string FindRoot()
    {
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir is not null; dir = dir.Parent)
            if (File.Exists(Path.Combine(dir.FullName, "AGENTS.md")) && Directory.Exists(Path.Combine(dir.FullName, "scripts")))
                return dir.FullName;
        throw new InvalidOperationException("저장소 루트를 찾지 못했습니다.");
    }
}
