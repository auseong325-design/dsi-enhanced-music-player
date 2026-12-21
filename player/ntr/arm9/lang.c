#include "lang.h"

static const char *const ko[T_COUNT] = {
    [T_FAVORITES] = "즐겨찾기",
    [T_SETTINGS] = "설정",
    [T_EMPTY] = "음악 파일이 없습니다",
    [T_NO_CARD] = "카드를 읽을 수 없습니다 (DLDI)",
    [T_TRUNCATED] = "목록의 일부만 읽었습니다",
    [T_CANNOT_PLAY] = "재생할 수 없는 파일입니다",
    [T_DECODE_ERROR] = "손상된 부분을 건너뛰었습니다",
    [T_FAV_ADDED] = "즐겨찾기에 추가했습니다",
    [T_FAV_REMOVED] = "즐겨찾기에서 뺐습니다",
    [T_FAV_FULL] = "즐겨찾기가 가득 찼습니다",
    [T_SAVE_FAILED] = "카드에 저장하지 못했습니다",
    [T_SHUFFLE_ON] = "셔플 켬",
    [T_SHUFFLE_OFF] = "셔플 끔",
    [T_REPEAT_OFF] = "반복 끔",
    [T_REPEAT_ALL] = "전체 반복",
    [T_REPEAT_ONE] = "한 곡 반복",
    [T_RESUMED] = "이어 듣기",
    [T_NOTHING] = "재생 중인 곡이 없습니다",
    [T_LOW_MEMORY] = "메모리가 부족합니다",
    [T_SET_LANGUAGE] = "언어",
    [T_SET_RESUME] = "이어 듣기",
    [T_SET_LID] = "덮개를 닫으면",
    [T_SET_SOUND] = "출력",
    [T_SET_SCREEN] = "화면 자동 끄기",
    [T_SET_PALETTE] = "색상",
    [T_SET_SHUFFLE] = "셔플",
    [T_SET_REPEAT] = "반복",
    [T_V_LANGUAGE] = "한국어",
    [T_V_OFF] = "끔",
    [T_V_ON] = "켬",
    [T_V_RESUME_PAUSED] = "일시정지로 시작",
    [T_V_RESUME_PLAY] = "바로 재생",
    [T_V_LID_KEEP] = "계속 재생",
    [T_V_LID_SLEEP] = "일시정지 후 절전",
    [T_V_SOUND_SRC] = "32 kHz 고음질",
    [T_V_SOUND_DIRECT] = "원본 속도 (저전력)",
    [T_V_NEVER] = "안 함",
    [T_V_30S] = "30초",
    [T_V_1M] = "1분",
    [T_V_3M] = "3분",
    [T_V_REPEAT_ALL] = "전체",
    [T_V_REPEAT_ONE] = "한 곡",
    [T_INFO_CPU] = "CPU",
    [T_INFO_MEMORY] = "메모리",
    [T_INFO_VERSION] = "버전",
    [T_BUFFERING_SLOW] = "카드 읽기가 느립니다",
};

static const char *const en[T_COUNT] = {
    [T_FAVORITES] = "Favorites",
    [T_SETTINGS] = "Settings",
    [T_EMPTY] = "No music files",
    [T_NO_CARD] = "Cannot read the card (DLDI)",
    [T_TRUNCATED] = "Only part of the list loaded",
    [T_CANNOT_PLAY] = "Cannot play this file",
    [T_DECODE_ERROR] = "Skipped a damaged part",
    [T_FAV_ADDED] = "Added to favorites",
    [T_FAV_REMOVED] = "Removed from favorites",
    [T_FAV_FULL] = "Favorites are full",
    [T_SAVE_FAILED] = "Could not save to the card",
    [T_SHUFFLE_ON] = "Shuffle on",
    [T_SHUFFLE_OFF] = "Shuffle off",
    [T_REPEAT_OFF] = "Repeat off",
    [T_REPEAT_ALL] = "Repeat all",
    [T_REPEAT_ONE] = "Repeat one",
    [T_RESUMED] = "Resumed",
    [T_NOTHING] = "Nothing is playing",
    [T_LOW_MEMORY] = "Out of memory",
    [T_SET_LANGUAGE] = "Language",
    [T_SET_RESUME] = "Resume",
    [T_SET_LID] = "Lid closed",
    [T_SET_SOUND] = "Output",
    [T_SET_SCREEN] = "Screens off after",
    [T_SET_PALETTE] = "Colors",
    [T_SET_SHUFFLE] = "Shuffle",
    [T_SET_REPEAT] = "Repeat",
    [T_V_LANGUAGE] = "English",
    [T_V_OFF] = "Off",
    [T_V_ON] = "On",
    [T_V_RESUME_PAUSED] = "Start paused",
    [T_V_RESUME_PLAY] = "Play at once",
    [T_V_LID_KEEP] = "Keep playing",
    [T_V_LID_SLEEP] = "Pause and sleep",
    [T_V_SOUND_SRC] = "32 kHz high quality",
    [T_V_SOUND_DIRECT] = "Native rate (low power)",
    [T_V_NEVER] = "Never",
    [T_V_30S] = "30 s",
    [T_V_1M] = "1 min",
    [T_V_3M] = "3 min",
    [T_V_REPEAT_ALL] = "All",
    [T_V_REPEAT_ONE] = "One",
    [T_INFO_CPU] = "CPU",
    [T_INFO_MEMORY] = "Memory",
    [T_INFO_VERSION] = "Version",
    [T_BUFFERING_SLOW] = "The card is reading slowly",
};

static int lang_en;

void lang_set(int english)
{
    lang_en = english != 0;
}

const char *T(text_id_t id)
{
    if ((unsigned)id >= T_COUNT)
        return "";
    const char *s = (lang_en ? en : ko)[id];
    return s ? s : "";
}
