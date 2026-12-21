namespace DsiMusic.Desktop;

// English display of Korean results/errors from tools/wifi. Only known whole messages and anchored
// prefixes are replaced; paths, titles and unknown text are kept, unknown messages returned verbatim.
internal static class LinkMessages
{
    private const string Sep = "  ·  ";
    private static readonly Dictionary<string, string> Exact = new()
    {
        // Connection and pairing (DeviceLink)
        ["Wi-Fi 등록 정보를 열 수 없습니다. 원래 등록한 Windows 계정과 백업을 확인하세요."] = "Cannot open the Wi-Fi pairing data. Check the Windows account used for pairing and your backup.",
        ["연결 대기를 멈춘 뒤 카드를 등록해 주세요."] = "Stop listening before pairing the card.",
        ["SD 등록과 확인을 마쳤습니다."] = "SD card paired and verified.",
        ["저장 폴더가 없습니다."] = "The save folder does not exist.",
        ["전송을 마친 뒤 폴더를 변경해 주세요."] = "Change the folder after the transfer finishes.",
        ["같은 공유기의 사설 주소를 선택해 주세요."] = "Choose a private address on the same router.",
        ["이미 대기 중입니다."] = "Already listening.",
        ["먼저 SD 카드를 등록해 주세요."] = "Pair the SD card first.",
        ["연결 시간이 초과되었습니다."] = "The connection timed out.",
        ["인증 실패 · 카드 등록과 WPA2 연결을 확인해 주세요."] = "Authentication failed · Check the card pairing and the WPA2 connection.",
        ["DSi 연결이 종료되었습니다."] = "The DSi connection was closed.",
        ["선택한 네트워크 연결이 변경되었습니다."] = "The selected network connection changed.",
        ["자동 검색을 사용할 수 없습니다. DSi에서 IP를 지정해 주세요."] = "Automatic discovery is unavailable. Enter the PC's IP on the DSi.",
        ["DSi 연결을 종료했습니다."] = "Disconnected from the DSi.",
        ["대기를 중지했습니다."] = "Stopped listening.",
        ["DSi와 먼저 연결해 주세요."] = "Connect to the DSi first.",
        ["한 번에 최대 512개까지 예약할 수 있습니다."] = "Up to 512 items can be queued at once.",
        ["열 수 없는 폴더입니다."] = "This folder cannot be opened.",
        ["전송이 끝나면 조작할 수 있습니다."] = "Controls are available after the transfer finishes.",
        ["통합판을 실행한 DSi와 연결해 주세요."] = "Connect to a DSi running the full edition.",
        ["테마 이름을 확인해 주세요."] = "Check the theme name.",
        ["전송이 끝난 뒤 적용해 주세요."] = "Apply after the transfer finishes.",
        ["폴더를 확인해 주세요."] = "Check the folder.",
        ["PC 파일을 열 수 없습니다."] = "Cannot open the PC file.",
        ["재생할 곡 하나를 선택해 주세요."] = "Select one track to play.",
        ["현재 폴더의 MP3 또는 FLAC 파일을 선택해 주세요."] = "Select MP3 or FLAC files in the current folder.",
        ["현재 폴더에서 받을 파일을 선택해 주세요."] = "Select files to receive from the current folder.",
        ["전송 중단 중"] = "Stopping transfer",
        ["대기열을 비웠습니다."] = "Queue cleared.",
        // Protocol and transfers (Wire)
        ["지원하지 않는 파일 이름이나 경로입니다."] = "Unsupported file name or path.",
        ["등록된 SD 카드가 아닙니다."] = "This SD card is not paired.",
        ["잘못된 응답입니다."] = "Invalid response.",
        ["DSi에서 요청을 처리할 수 없습니다."] = "The DSi cannot handle this request.",
        ["허용되지 않은 이름이나 폴더입니다."] = "Name or folder not allowed.",
        ["SD 카드를 읽거나 쓸 수 없습니다."] = "Cannot read or write the SD card.",
        ["DSi에 같은 이름의 파일이 있습니다. 이름을 변경해 주세요."] = "A file with the same name exists on the DSi. Rename it.",
        ["파일 내용이 일치하지 않아 저장하지 않았습니다."] = "File contents did not match, so it was not saved.",
        ["DSi에서 전송을 취소했습니다."] = "The DSi cancelled the transfer.",
        ["SD 카드의 여유 공간이 부족합니다."] = "Not enough free space on the SD card.",
        ["재생할 수 있는 곡이 없습니다."] = "No playable tracks.",
        ["DSi가 전송을 거부했습니다."] = "The DSi refused the transfer.",
        ["DSi에서 테마를 열지 못했습니다. SD 카드의 테마 설치를 확인해 주세요."] = "The DSi could not open the theme. Check the theme install on the SD card.",
        ["테마 응답이 너무 깁니다."] = "The theme response is too long.",
        ["DSi에서 테마 적용을 확인하지 못했습니다."] = "The DSi did not confirm the theme change.",
        ["MP3 또는 FLAC 파일을 선택해 주세요."] = "Select an MP3 or FLAC file.",
        ["폴더 이름을 확인해 주세요."] = "Check the folder name.",
        ["폴더 항목이 너무 많거나 잘못된 응답입니다."] = "Too many folder entries or an invalid response.",
        ["폴더가 너무 큽니다."] = "The folder is too large.",
        ["잘못된 전송 경로입니다."] = "Invalid transfer path.",
        ["파일당 최대 크기는 2 GiB 미만입니다."] = "Each file must be smaller than 2 GiB.",
        ["보내기를 취소했습니다."] = "Sending cancelled.",
        ["받기를 취소했습니다."] = "Receiving cancelled.",
        ["저장 폴더에 같은 이름이 있습니다. 다른 폴더를 선택해 주세요."] = "The save folder already has this name. Choose another folder.",
        ["파일 크기가 바뀌었습니다. 목록을 새로 고쳐 주세요."] = "The file size changed. Refresh the list.",
        // Pairing files (Pairing)
        ["PC 등록 파일의 크기가 맞지 않습니다."] = "The PC pairing file has the wrong size.",
        ["PC 등록 파일이 손상되었습니다."] = "The PC pairing file is damaged.",
        ["PC 인증서에 개인 키가 없습니다."] = "The PC certificate has no private key.",
        ["이미 다른 등록 정보가 있거나 파일을 확인할 수 없습니다. 카드를 확인해 주세요."] = "Other pairing data already exists or the files cannot be checked. Check the card.",
        ["플레이어를 설치한 FAT32 이동식 SD 카드의 루트를 선택해 주세요."] = "Select the root of the removable FAT32 SD card with the player installed.",
        ["이 위치에서 플레이어와 _dsimusic 폴더를 확인할 수 없습니다."] = "Cannot find the player and the _dsimusic folder here.",
        ["이미 등록한 카드입니다. 원래 등록한 Windows 계정을 사용해 주세요."] = "This card is already paired. Use the Windows account it was paired with.",
        ["등록 정보를 읽을 수 없습니다."] = "Cannot read the pairing data.",
        ["등록 인증서가 너무 큽니다."] = "The pairing certificate is too large.",
        ["카드의 난수 초기화 파일이 손상되었습니다."] = "The card's random seed file is damaged.",
    };

    // Result prefixes followed by a path or theme id that must stay unchanged.
    private static readonly (string Korean, string English)[] Prefixes =
    {
        ("DSi 테마 적용" + Sep, "Theme applied on DSi" + Sep),
        ("DSi에서 재생" + Sep, "Playing on DSi" + Sep),
        ("대기열에 추가" + Sep, "Added to queue" + Sep),
        ("보내기 완료" + Sep, "Sent" + Sep),
        ("받기 완료" + Sep, "Received" + Sep),
        ("대기 실패 · ", "Listening failed · "),
        ("PC 파일 오류 · ", "PC file error · "),
        ("받기  ", "Receiving  "),
        ("보내기  ", "Sending  "),
    };

    internal static string English(string message)
    {
        if (string.IsNullOrEmpty(message)) return message;
        if (Exact.TryGetValue(message, out var exact)) return exact;
        foreach (var (korean, english) in Prefixes)
            if (message.StartsWith(korean, StringComparison.Ordinal))
            {
                string rest = message[korean.Length..]; // only a listening failure wraps another message
                return english + (korean.StartsWith("대기 실패", StringComparison.Ordinal) ? English(rest) : rest);
            }
        // "{n}건 완료" or "{n}건 완료 · {m}건 실패 · {first error}"
        if (Count(message, "건 완료", out int done, out string tail))
        {
            string result = $"{done} done";
            if (tail.Length == 0) return result;
            if (tail.StartsWith(" · ", StringComparison.Ordinal) && Count(tail[3..], "건 실패", out int failed, out string error))
                return $"{result} · {failed} failed" + (error.StartsWith(" · ", StringComparison.Ordinal) ? " · " + English(error[3..]) : error);
            return message;
        }
        // "{known error}  ·  {path}" from a failed transfer job.
        int split = message.IndexOf(Sep, StringComparison.Ordinal);
        if (split > 0 && Exact.TryGetValue(message[..split], out var head)) return head + message[split..];
        return message;
    }

    private static bool Count(string text, string suffix, out int value, out string tail)
    {
        int digits = 0;
        while (digits < text.Length && char.IsAsciiDigit(text[digits])) digits++;
        tail = "";
        value = 0;
        if (digits == 0 || digits > 6 || !text.AsSpan(digits).StartsWith(suffix, StringComparison.Ordinal)) return false;
        value = int.Parse(text.AsSpan(0, digits));
        tail = text[(digits + suffix.Length)..];
        return true;
    }
}
