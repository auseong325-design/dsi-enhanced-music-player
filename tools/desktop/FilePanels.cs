using DsiMusic.Wifi;
using static DsiMusic.Desktop.Canvas;

namespace DsiMusic.Desktop;

internal sealed partial class StudioForm
{
    private static readonly string[] Presets = MediaWorker.Presets;
    private string[] PresetLabels() => prefs.English ?
        ["Balanced · 256 / 15 fps","Compact · 208 / 15 fps","Light · 192 / 12 fps","Smooth · 192 / 24 fps",
         "Detail · 256 / 18 fps","MPEG-4 · 256 / 15 fps","MP4 · 224 / 15 fps","Keep video · MKV / AAC"] :
        ["기본 · 256 / 15 fps","용량 절약 · 208 / 15 fps","저부하 · 192 / 12 fps","부드럽게 · 192 / 24 fps",
         "고화질 · 256 / 18 fps","MPEG-4 · 256 / 15 fps","MP4 · 224 / 15 fps","원본 영상 유지 · MKV / AAC"];
    private void DrawFiles(Canvas c)
    {
        bool receive = page == Sheet.Receive, transcode = page == Sheet.Convert;
        var s = skin;
        var table = Table;
        float x = table.Left, w = table.Width, r = table.Right, y = Body.Top;
        var selected = Selected();
        string title = page switch
        {
            Sheet.Music => T("내 음악", "My music"),
            Sheet.Send => T("PC → DSi", "PC → DSi"),
            Sheet.Receive => T("DSi → PC", "DSi → PC"),
            _ => T("미디어 변환", "Media converter")
        };
        c.Text(title, R(x, y + 8, w - 230, 36), s.Ink, 19, true);
        if (receive)
        {
            c.Key("parent", T("상위 폴더", "Parent"), R(r - 216, y + 11, 103, 31), BrowseParent,
                false, remote.Folder != "" && Idle);
            c.Key("refresh.files", T("새로고침", "Reload"), R(r - 106, y + 11, 106, 31),
                () => link.Browse(remote.Folder), false, remote.Connected && Idle);
        }
        else
        {
            bool ready = !transcode || converting == null;
            c.Key("add", T("+ 파일 추가", "+ Add files"), R(r - 216, y + 11, 103, 31), PickFiles, false, ready);
            c.Key("remove", T("목록에서 빼기", "Remove"), R(r - 106, y + 11, 106, 31), RemoveSelected,
                false, ready && selected.Length > 0, T("원본은 유지됩니다.", "Keeps originals on disk."), 12.4f);
        }
        var row = R(x, y + 47, w, 25);
        string note = page switch
        {
            Sheet.Music => T("MP3 · FLAC   /   더블 클릭으로 재생", "MP3 · FLAC   /   Double-click to play"),
            Sheet.Send => T("파일을 끌어 놓고 전송할 폴더를 선택하세요.", "Drop files here and choose a destination."),
            Sheet.Receive => remote.Connected ? "SD   /   " + remote.Folder.Replace("/", "   /   ") : T("Wi-Fi 연결 대기", "Waiting for Wi-Fi"),
            _ => T("동영상 · 사진 · 만화 · PDF · 전자책 · 문서", "Video · Photos · Comics · PDF · Books · Documents")
        };
        c.Text(note, R(row.X, row.Y, w - 93, row.Height), s.Subtle, 12.5f);
        c.Right($"{fileList.Items.Count}  {T("개", "files")}", row, s.Accent, 13, true);
        var head = R(x, table.Y - 25, w, 25);
        c.Grad(head, Mix(s.Background, s.Panel, .35), Mix(s.Background, s.Edge, .32));
        c.Frame(head, s.Edge);
        c.Mid("#", R(x + 2, head.Y, 40, 25), s.Subtle, 11, true, "Tahoma");
        c.Text(T("이름", "File"), R(x + 70, head.Y, w - 251, 25), s.Ink, 12, true);
        c.Text(page == Sheet.Send ? T("대상 폴더", "Destination") : T("형식", "Type"), R(r - 183, head.Y, 89, 25), s.Ink, 12, true);
        c.Right(T("크기", "Size"), R(r - 92, head.Y, 74, 25), s.Ink, 12, true);
        c.Fill(table, s.Panel);
        c.Frame(table, s.Edge);
        if (fileList.Items.Count == 0)
        {
            c.Sprite("bot_flow", In(table, 1), R(0, 41, 256, 101));
            float d = Math.Min(102, table.Height * .43f), mid = table.Left + table.Width / 2;
            c.Image(s[page == Sheet.Music ? "art_note" : "art_folder"],
                R(mid - d / 2, table.Top + table.Height * .43f - d / 2, d, d), pixel: s.Id == "arcade");
            string prompt = page switch
            {
                Sheet.Music => T("듣고 싶은 곡을 추가하세요", "Add a song to start listening"),
                Sheet.Send => T("DSi로 보낼 파일 추가", "Add files to send to DSi"),
                Sheet.Convert => T("변환할 파일 추가", "Add files to convert"),
                _ => !remote.Connected ? T("DSi 연결하기", "Connect a DSi") :
                    remote.Listing ? T("불러오는 중…", "Loading…") : T("빈 폴더   ·   상위로", "Empty folder   ·   Up")
            };
            c.Key("empty", prompt, R(mid - 119, table.Top + table.Height * .74f, 238, 34),
                () => { if (!receive) PickFiles(); else if (!remote.Connected) DevicePage(false); else BrowseParent(); },
                true, !receive || !remote.Listing);
        }
        float bottom = table.Bottom + 9;
        if (transcode)
        {
            var labels = PresetLabels();
            int preset = Array.IndexOf(Presets, prefs.Preset);
            bool ready = converting == null;
            c.Key("preset", labels[preset] + "   ▾", R(x, bottom, w - 155, 32),
                () => Pick("preset", labels, preset, i => prefs.Preset = Presets[i]), false, ready,
                T("동영상에만 적용", "For video only"));
            c.Key("minutes", prefs.Minutes + T("분씩 나누기  ▾", " min parts   ▾"), R(r - 147, bottom, 147, 32),
                () => Pick("minutes", Enumerable.Range(1, 20).Select(i => i + T("분", " min")).ToArray(),
                         prefs.Minutes - 1, i => prefs.Minutes = i + 1), false, ready);
            bottom += 39;
        }
        if (receive || transcode)
        {
            string folder = transcode ? ExportFolder : remote.Inbox;
            c.Text(folder, R(x, bottom, w - 162, 30), s.Ink, 12);
            c.Key("change.dir", T("바꾸기", "Change"), R(r - 154, bottom, 75, 29), () => PickFolder(transcode),
                false, transcode ? converting == null : Idle);
            c.Key("open.dir", T("열기", "Open"), R(r - 74, bottom, 74, 29), () => OpenFolder(folder));
        }
        else if (page == Sheet.Send)
        {
            string[] paths = ["auto", .. TransferPaths.Roots];
            string[] shown = [T("자동 분류", "Automatic"), .. TransferPaths.Roots.Select(p => "/" + p)];
            int index = Array.IndexOf(paths, destination);
            c.Key("target", shown[index] + "  ▾", R(x, bottom, 144, 29),
                () => Pick("target", shown, index, i => { destination = paths[i]; ShowFiles(); }));
            c.Right(T("같은 이름의 파일은 건너뜁니다.", "Existing files are skipped."), R(x + 151, bottom, w - 151, 29), s.Subtle, 12.5f);
        }
        else c.Text(T("곡을 골라 보내기 목록에 추가할 수 있습니다.", "Select tracks to add them to the send list."),
                    R(x, bottom, w, 30), s.Subtle, 12.5f);
        float by = bottom + 39, bw = (w - 14) / 3;
        RectangleF Btn(int i) => R(x + (bw + 7) * i, by, bw, 39);
        if (page == Sheet.Music)
        {
            c.Key("music.play", T("선택 재생", "Play selected"), Btn(0), OpenSelected, true, selected.Length > 0 && !USB);
            c.Key("music.send", T("보내기에 추가", "Add to Send"), Btn(1),
                () => QueueForSend(selected.Select(r => r.Path)), false, selected.Length > 0);
            c.Key("music.clear", T("목록 비우기", "Clear list"), Btn(2), () => { SelectAllRows(); RemoveSelected(); },
                false, music.Count != 0);
        }
        else if (page == Sheet.Send)
        {
            c.Key("send", remote.Connected ? T("모두 보내기", "Send all") : T("DSi 연결", "Connect DSi"), Btn(0), Send, true,
                !remote.Connected || Idle && send.Count != 0);
            c.Key("send.clear", T("목록 비우기", "Clear list"), Btn(1), () => { send.Clear(); ShowFiles(); }, false, send.Count > 0 && Idle);
            if (remote.Busy || remote.Pending > 0)
                c.Key("cancel.send", T("전송 취소", "Cancel"), Btn(2), link.Cancel);
            else c.Key("send.selected", T("선택 보내기", "Send selected"), Btn(2),
                () => SendFiles(selected.Select(r => r.Path).ToArray()), false, remote.Connected && Idle && selected.Length > 0);
        }
        else if (page == Sheet.Receive)
        {
            bool musicChosen = selected.Any(i => i.Entry is { Directory: false } && TransferPaths.Audio(i.Path));
            bool folder = selected.Length == 1 && selected[0].Entry is { Directory: true };
            c.Key("receive", folder ? T("폴더 열기", "Open folder") : T("선택 받기", "Download"), Btn(0),
                () => { if (folder) OpenSelected(); else Receive(); }, true,
                Idle && (folder || selected.Any(i => i.Entry is { Directory: false })));
            c.Key("remote.play", T("DSi에서 재생", "Play on DSi"), Btn(1), () => OnDevice(true), false, musicChosen && Idle);
            c.Key("remote.queue", T("대기열 추가", "Queue on DSi"), Btn(2), () => OnDevice(false), false, musicChosen && Idle);
        }
        else
        {
            c.Key("convert", converting == null ? T("변환 시작", "Convert") : T("변환 취소", "Cancel"), Btn(0),
                () => { if (converting == null) BeginConversion(); else converting.Cancel(); }, true, convert.Count > 0);
            c.Key("convert.send", T("보내기에 추가", "Queue results"), Btn(1), () => QueueForSend(converted),
                  false, converted.Count > 0 && converting == null);
            c.Key("convert.log", T("변환 기록", "Results"), Btn(2), () => MessageBox.Show(this, conversionSummary, Text),
                  false, conversionSummary != null);
        }
    }

    private void SelectAllRows()
    {
        fileList.BeginUpdate();
        try { for (int i = 0; i < fileList.Items.Count; i++) fileList.SetSelected(i, true); }
        finally { fileList.EndUpdate(); }
    }

    private async void BeginConversion()
    {
        if (converting != null || convert.Count == 0) return;
        using var cancel = converting = new CancellationTokenSource();
        string[] batch = convert.ToArray();
        converted.Clear();
        var messages = new Queue<string>();
        var finished = new List<(string Source, string Output)>();
        conversionSummary = null;
        Notify(T("변환을 준비합니다.", "Preparing the converter."), 1400);
        try
        {
            IProgress<string> report = new Progress<string>(line =>
            {
                if (cancel != converting || IsDisposed) return;
                conversionText = line.Trim();
                if (!line.Contains("frame="))
                {
                    if (messages.Count >= 30) messages.Dequeue();
                    messages.Enqueue(line);
                }
                Invalidate();
            });
            using var engine = await Task.Run(() => new Engine(), cancel.Token);
            var results = await MediaWorker.ConvertAsync(engine.FileName, batch, ExportFolder, prefs.Preset, prefs.Minutes, report, cancel.Token,
                prefs.English, (src, dst) => finished.Add((src, dst)));
            string headline = T($"결과 파일 {results.Length}개   ·   변환 기록에서 확인할 수 있습니다.",
                              $"{results.Length} output files. See Results for details.");
            conversionSummary = headline + "\n\n" + string.Join("\n", messages.TakeLast(25));
            Notify(headline, 9000);
        }
        catch (OperationCanceledException) { Notify(T("변환을 취소했습니다.", "Conversion cancelled.")); }
        catch (Exception e)
        {
            conversionSummary = e.Message;
            Notify(e.Message, 10000);
        }
        finally
        {
            // Completed files survive a cancellation. Preserve the source type when
            // a converted photo and a book both have the .dspg extension.
            foreach (var file in finished)
            {
                converted.Add(file.Output);
                if (TransferPaths.Classify(file.Source) == "photo") photoResults.Add(file.Output);
                else photoResults.Remove(file.Output);
            }
            conversionText = "";
            converting = null;
            if (closeAfterConversion) { closeAfterConversion = false; Close(); }
            else Invalidate();
        }
    }
}
