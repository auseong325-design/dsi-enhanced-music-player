// Why a song did not open, in the language of the screen. The decoders speak
// English; what they say falls into these groups.
#include <stdio.h>
#include <string.h>
#include "decoder.h"

const char *decoder_reason(const char *text, bool english)
{
    // The first match counts.
    static const char *const words[][2] = {
        {"Out of memory", "메모리가 부족합니다"},
        {"too heavy", "이 기기에는 너무 무거운 파일입니다"},
        {"oo many channels", "지원하지 않는 채널 구성입니다"},
        {"oo many", "파일이 너무 많거나 깁니다"},
        {"oo large", "메모리보다 큰 파일입니다"},
        {"oversized", "비었거나 너무 큰 파일입니다"},
        {"rotected", "암호나 DRM이 걸린 파일입니다"},
        {"ncrypted", "암호나 DRM이 걸린 파일입니다"},
        {"needs a DSi", "DSi에서만 재생할 수 있습니다"},
        {"Copy _dsmusic", "카드에 _dsmusic/codecs를 넣으세요"},
        {"another version", "_dsmusic/codecs의 버전이 다릅니다"},
        {"Queue:", "재생 목록을 만들 메모리가 부족합니다"},
        {"playlist", "재생 목록이 비었거나 잘못되었습니다"},
        {"CUE", "CUE의 위치가 잘못되었습니다"},
        {"eek", "원하는 위치로 옮기지 못했습니다"},
        {"skipped", "재생 중 오류로 건너뛰었습니다"},
        {"No ", "재생할 음악이 없는 파일입니다"},
        {" has no ", "재생할 음악이 없는 파일입니다"},
        {"amaged", "손상된 파일입니다"},
        {"nvalid", "손상된 파일입니다"},
        {"Bad ", "손상된 파일입니다"},
        {" missing in ", "손상된 파일입니다"},
        {"Not a", "이름과 내용이 다른 파일입니다"},
        {"nsupported", "지원하지 않는 형식입니다"},
        {"not supported", "지원하지 않는 형식입니다"},
        {"Unknown", "지원하지 않는 형식입니다"},
        {"Only ", "지원하지 않는 형식입니다"},
        {"Unusual", "지원하지 않는 형식입니다"},
        {"Wrong kind", "지원하지 않는 형식입니다"},
        {"Read error", "파일을 읽지 못했습니다"},
        {"Cannot reopen", "파일을 다시 열지 못했습니다"},
        {"Cannot ", "파일을 읽지 못했습니다"},
        {"too long", "파일 이름이 너무 깁니다"},
        {"too old", "지원하지 않는 형식입니다"},
    };
    if (!text || english) return text;
    static const char *const files[] = {"Missing file ", "Missing library "};
    for (int i = 0; i < 2; i++)
    {
        size_t n = strlen(files[i]);
        if (strncmp(text, files[i], n)) continue;
        static char line[96];
        snprintf(line, sizeof(line), "없는 파일: %.60s", text + n);
        return line;
    }
    for (unsigned i = 0; i < sizeof(words) / sizeof(*words); i++)
        if (strstr(text, words[i][0])) return words[i][1];
    return text;
}
