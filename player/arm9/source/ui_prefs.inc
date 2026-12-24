// Both input paths use the same page, row and option numbers. Only the
// selected row's hint is rendered, leaving all touch targets visible.
#define PREF_X 82
#define PREF_Y 49
#define PREF_H(page) ((page) == PAGE_SOUND ? 23 : 28)
#define PREF_TOP(page, row) (PREF_Y + (row) * PREF_H(page) + ((page) == PAGE_SOUND ? 1 : 4))
#define BIND_Y 24
#define BIND_END 164
#define SET_H 20

typedef struct { const char *ko, *en; } label_t;
static const char *local_label(label_t s) { return language_en ? s.en : s.ko; }

static const label_t pages[PAGE_COUNT] = {
    {"소리", "Sound"}, {"화면", "Display"}, {"조작", "Input"}, {"기기", "Device"}
};
static const struct {
    label_t name, tip, detail;
    int count;
    label_t options[5];
} rows[ROW_COUNT] = {
    [ROW_HEADROOM] = {
        {"헤드룸","Headroom"}, {"큰 소리에서 왜곡을 줄입니다","Leave room for signal peaks."},
        {"EQ로 저음을 키울 때 -3dB 권장","Try -3dB when boosting bass."},
        3, {{"0dB","0dB"},{"-1dB","-1dB"},{"-3dB","-3dB"}}},
    [ROW_GAIN] = {
        {"음량 보정","ReplayGain"}, {"ReplayGain 태그로 음량을 맞춥니다","Match levels with ReplayGain tags."},
        {"앨범은 곡 사이의 음량 차이를 유지","Album keeps relative track levels."},
        3, {{"끔","Off"},{"곡","Track"},{"앨범","Album"}}},
    [ROW_EFFECTS] = {
        {"효과음","UI sounds"}, {"대기는 음악이 멈췄을 때만 재생","Idle plays only when music is stopped."},
        {"약 · 보통은 음악을 들을 때도 재생","Soft and On also play over music."},
        4, {{"끔","Off"},{"대기","Idle"},{"약","Soft"},{"보통","On"}}},
    [ROW_START] = {
        {"시작 소리","Start sound"}, {"켤 때 그림과 함께 나는 소리","The sound of the opening picture."},
        {"끄면 그림만 조용히 나옵니다","Off shows the picture in silence."}, 2},
    [ROW_SLEEP] = {
        {"취침 예약","Sleep"}, {"예약한 시간에 재생과 화면을 끕니다","Pause music and turn off both screens."},
        {"예약 시간은 이번 실행에만 적용","The timer lasts for this session."},
        4, {{"끔","Off"},{"15분","15m"},{"30분","30m"},{"60분","60m"}}},
    [ROW_EQ] = {
        {"이퀄라이저","EQ"}, {"음장과 10개 대역을 조절합니다","Presets, ten bands, sound modes."},
        {"방향키로 이동과 조절 · B 돌아가기","D-pad selects and adjusts. B returns."}, 1},
    [ROW_THEME] = {
        {"테마","Theme"}, {"테마 이름을 눌러 미리 보기","Tap the name to browse themes."},
        {"양쪽 화살표는 바로 적용","Use the arrows to apply directly."}, 3},
    [ROW_LIGHT] = {
        {"밝기","Brightness"}, {"두 화면의 밝기를 함께 바꿉니다","Change both backlights together."},
        {"낮은 밝기는 전력 소모를 줄입니다","Lower brightness saves power."},
        5, {{"1","1"},{"2","2"},{"3","3"},{"4","4"},{"5","5"}}},
    [ROW_TOP] = {
        {"위 화면","Top screen"}, {"◀ ▶ 또는 오른쪽 버튼으로 바로 선택","Use arrows or tap a view to show it."},
        {"Y로 넘겨 볼 화면은 따로 고릅니다","Choose which views to cycle with Y."},
        4, {{"표지","Art"},{"가사","Lyrics"},{"진단","Info"},{"분석","Scope"}}},
    [ROW_MOTION] = {
        {"움직임","Motion"}, {"테마의 작은 움직임과 전환 효과","Animate the theme and tab changes."},
        {"절전 중에는 움직임이 멈춥니다","Power save pauses decorations."}, 2},
    [ROW_SAVER] = {
        {"화면 보호기","Saver"}, {"좌우로 선택 · 이름을 눌러 미리 보기","Use arrows. Tap name to preview."},
        {"화면 보호기 꺼짐","Off. It never appears by itself."},
        0},
    [ROW_LANGUAGE] = {
        {"언어","Language"}, {"언어는 메뉴와 안내에만 적용됩니다","Change menus and hints."},
        {"곡 제목과 가사는 그대로 표시","Titles and lyrics stay as written."},
        2, {{"한국어","한국어"},{"English","English"}}},
    [ROW_KEYS] = {
        {"버튼 지정","Buttons"}, {"재생 화면의 버튼 기능을 바꿉니다","Assign actions for the player."},
        {"START 설정    SELECT 화면 끄기·잠금","START settings. SELECT screen / lock."},
        1, {{"버튼 선택  ▶","Edit buttons  ▶"}}},
    [ROW_LOCK] = {
        {"덮개 잠금","Lid lock"}, {"덮으면 L과 R을 포함해 입력을 차단","Block all keys while closed, even L/R."},
        {"열면 원래 잠금 상태로 복귀","Open the lid to restore manual lock."}, 2},
    [ROW_BROWSER] = {
        {"파일 보기","Browser"}, {"폴더의 앨범 표지 또는 파일 목록","Show cover art or file names."},
        {"파일 목록에서 Y로 전환","In a folder, Y changes the view."},
        2, {{"커버","Covers"},{"목록","List"}}},
    [ROW_SIZE] = {
        {"목록 크기","Row size"}, {"한 화면에 보이는 곡 수를 바꿉니다","Set the height of each list entry."},
        {"손가락 모드는 줄 간격을 넓힙니다","Finger gives you larger targets."},
        2, {{"스타일러스","Stylus"},{"손가락","Finger"}}},
    [ROW_ECONOMY] = {
        {"절전","Power save"}, {"화면 갱신과 표지 읽기를 줄입니다","Reduce redraws and cover preloading."},
        {"음질과 음량은 그대로 유지","Music output stays unchanged."}, 2},
    [ROW_TIMEOUT] = {
        {"화면 끄기","Screen off"}, {"입력이 없으면 두 화면을 끕니다","Turn both screens off after inactivity."},
        {"음악은 계속 재생됩니다","Music keeps playing."},
        5, {{"끔","Off"},{"15초","15s"},{"30초","30s"},{"1분","1m"},{"2분","2m"}}},
    [ROW_DRIVES] = {
        {"저장 장치","Storage"}, {"연결된 저장 장치를 표시합니다","List available storage devices."},
        {"본체 SD와 카트리지의 음악 찾기","Browse SD and cartridge folders."},
        1, {{"장치 선택  ▶","Choose drive  ▶"}}},
    [ROW_BLOCK] = {
        {"읽기 KiB","Read KiB"}, {"다음 곡부터 읽기 단위를 적용합니다","Read size takes effect on next open."},
        {"자동은 저장 장치에 맞춰 선택","Auto adapts to the storage device."},
        5, {{"자동","Auto"},{"16","16"},{"32","32"},{"64","64"},{"128","128"}}},
    [ROW_CHECK] = {
        {"읽기 검사","Read test"}, {"고른 곡 비교, 또는 카드의 속도 측정","Compare one file, or time the card."},
        {"카드 속도는 음악을 튼 채로 재요","Leave the music on for the card speed."},
        2, {{"고른 곡","File"},{"카드 속도","Card speed"}}}
};

static const char *const bind_keys[BIND_COUNT] = {
    "A","B","X","Y","◀","▶","▲","▼","L","R","L +","R +"
};
static const label_t bind_labels[FN_COUNT] = {
    {"기본","Default"}, {"재생","Play"}, {"목록","Files"}, {"메뉴","Menu"}, {"위 화면","View"},
    {"-10초","-10s"}, {"+10초","+10s"}, {"음량 +","Vol +"}, {"음량 -","Vol -"},
    {"이전 곡","Previous"}, {"다음 곡","Next"}, {"대기열","Queue"}, {"즐겨찾기","Favorite"},
    {"반복","Repeat"}, {"섞기","Shuffle"}, {"구간","A-B"}, {"사용 안 함","None"},
    {"서랍","Drawer"}, {"빠른 메모","Memo"}, {"장난감","Toys"}
};
static const label_t yes_no[2] = {{"끔","Off"},{"켬","On"}};

static const char *eq_preset_name(int p)
{
    static const char *const names[] = {"Flat","Rock","Pop","Jazz","Classical","Dance",
        "Hip-Hop","Acoustic","Vocal","Bass boost","Treble boost","Loudness"};
    if ((unsigned)p >= (unsigned)eq_preset_count) return TX("사용자 지정","Custom");
    return language_en && p < (int)(sizeof(names)/sizeof(*names)) ? names[p] : eq_presets[p].name;
}

static const char *theme_label(int theme)
{
    return skin_count() ? skin_name(theme) : theme ? TX("어둡게","Dark") : TX("밝게","Light");
}

static int pref_value(const app_model_t *m, int item)
{
    switch (item)
    {
    case ROW_HEADROOM: return m->headroom_step;
    case ROW_GAIN: return m->replaygain;
    case ROW_EFFECTS: return m->prefs.effects;
    case ROW_START: return m->prefs.start_sound;
    case ROW_SLEEP: return !m->sleep_min ? 0 : m->sleep_min <= 15 ? 1 : m->sleep_min <= 30 ? 2 : 3;
    case ROW_EQ: return m->eq_on;
    case ROW_THEME: return m->theme;
    case ROW_LIGHT: return m->brightness - 1;
    case ROW_TOP: return m->top_view;
    case ROW_MOTION: return !m->prefs.still;
    case ROW_SAVER: return m->prefs.saver;
    case ROW_LANGUAGE: return language_en;
    case ROW_LOCK: return m->prefs.lid_lock;
    case ROW_BROWSER: return !m->list_flow;
    case ROW_SIZE: return m->list_big;
    case ROW_ECONOMY: return m->economy;
    case ROW_TIMEOUT: return m->idle;
    case ROW_BLOCK: return m->block;
    default: return -1;
    }
}

static const label_t savers[SAVER_COUNT] = {
    {"끔","Off"}, {"디지털","Digital"}, {"곡 정보","Track"},
    {"아날로그","Analog"}, {"레코드","Vinyl"}, {"별밤","Night"}, {"카세트","Cassette"}
};
_Static_assert(SAVER_COUNT + 1 < PREF_STRIDE, "saver preview must fit in a touch row");

static const char *pref_label(int item, int i)
{
    if (i < 0) return TX("시스템","System");
    if (item == ROW_SAVER) return local_label(savers[i]);
    if (!rows[item].options[0].ko) return local_label(yes_no[i != 0]);
    return local_label(rows[item].options[i]);
}

static uint32_t pref_key(const app_model_t *m)
{
    uint32_t key = hi(hi(hi(101, m->settings_page), m->settings_row), language_en);
    key = hi(hi(hi(hi(key, m->eq_avail), m->eq_preset), m->tone), m->save_failed);
    for (int i = 0; i < page_rows(m->settings_page); i++)
        key = hi(key, pref_value(m, page_item(m->settings_page, i)));
    key = hi(hi(key, m->bind_slot), m->bind_choice);
    key = hi(hi(key, m->cycle_row), m->prefs.top_cycle);
    if (m->bind_slot >= 0)
        for (int i = 0; i < BIND_COUNT; i++) key = hi(key, m->prefs.binding[i]);
    return key;
}

static const char *theme_caption(int n)
{
    static const struct { const char *id; label_t caption; } notes[] = {
        {"crystal",{"투명한 유리 버튼","Glass keys"}},
        {"matte",{"무광 블랙 오디오","Matte hi-fi"}},
        {"pulse",{"네온 파형","Neon waveform"}},
        {"tape",{"휴대용 카세트","Pocket cassette"}},
        {"lagoon",{"바닷빛 CD 플레이어","Ocean blue CD"}},
        {"matrix",{"녹색 액정의 MD","Green LCD MiniDisc"}},
        {"berry",{"딸기색 폰 장식","Berry phone charm"}},
        {"arcade",{"오락실의 도트 화면","Arcade pixels"}},
        {"metro",{"휴대용 라디오","Pocket radio"}},
        {"stride",{"타일식 음악 메뉴","Music tiles"}},
        {"ion",{"푸른 전자파","Electric blue"}},
        {"pop",{"물방울 무늬","Polka dots"}},
        {"studio",{"스튜디오 콘솔","Mixing desk"}},
        {"prism",{"무지갯빛 종이비행기","Paper glider"}},
        {"folder",{"하늘색 폴더폰","Sky blue flip phone"}},
        {"soda",{"한여름의 해변","Summer beach"}},
        {"orbit",{"검은 다이얼","Black dial"}},
        {"classicamp",{"90년대 PC 오디오","90s PC audio"}},
        {"luna",{"파란 작업 표시줄","Blue taskbar"}},
        {"diner",{"45회전 주크박스","45 rpm jukebox"}},
        {"itunes",{"은빛 음악 보관함","Silver jukebox"}},
        {"ipod",{"클릭 휠 플레이어","Click wheel"}}
    };
    for (unsigned i=0;i<sizeof(notes)/sizeof(*notes);i++)
        if (!strcmp(skin_id(n),notes[i].id)) return local_label(notes[i].caption);
    return skin_id(n);
}

static void draw_pref_help(const app_model_t *m)
{
    int item = page_item(m->settings_page, m->settings_row);
    uint32_t key = hi(pref_key(m), m->theme_cursor);
    if (item == ROW_SLEEP) key = hi(key, (m->sleep_left_s + 59) / 60);
    if (item == ROW_SAVER || item == ROW_TIMEOUT) key = hi(hi(key, m->idle), m->prefs.saver);
    if (item == ROW_CHECK || item == ROW_BLOCK) key = hi(key, decoder_block_kib());
    if (m->eq_page) key = hi(hi(key, m->eq_sel), m->eq_gain[m->eq_sel]);
    if (!changed(TOP, 2, key)) return;
    if (m->theme_cursor < 0 && changed(TOP, 1, 811))
    {
        fill(TOP, 8, 24, ART, ART, T->bg);
        draw_art(NULL, false, false);
    }
    clear_title_panel();
    fill(TOP, 0, 124, 256, 30, T->bg);
    char head[60], value[80], line[96];
    snprintf(head, sizeof(head), "%s   %d / %d", local_label(pages[m->settings_page]),
             m->settings_page + 1, PAGE_COUNT);
    const char *title = local_label(rows[item].name);
    const char *tip = local_label(rows[item].tip);
    const char *detail = local_label(rows[item].detail);
    const char *keys = TX("X 다음 탭    B 뒤로    START 닫기", "X Next tab    B Back    START Close");
    const char *action = TX("◀ ▶ 변경   A 선택","◀ ▶ Change    A Set");
    const char *current;
    if (m->cycle_row >= 0)
    {
        title = TX("위 화면 순환","View cycle");
        current = pref_label(ROW_TOP,m->cycle_row);
        bool included = (view_mask(&m->prefs) & (1u << m->cycle_row)) != 0;
        action = included ? TX("순환에 포함","Included") : TX("순환에서 제외","Skipped");
        keys = TX("A 켬/끔   X 모두 켜기   B 뒤로","A Toggle    X All on    B Back");
        tip = TX("재생 중 켜 둔 화면만 차례로 봅니다","Cycle through the enabled views.");
        detail = TX("하나만 켜면 그 화면에 고정됩니다","Leave one on to keep a single view.");
    }
    else if (m->bind_slot >= 0)
    {
        int slot = m->bind_slot;
        int fn = m->bind_choice >= 0 ? m->bind_choice + 1 : binding_action(&m->prefs, slot);
        snprintf(value, sizeof(value), "%s    %s", bind_keys[slot], local_label(bind_labels[fn]));
        current = value;
        title = m->bind_choice >= 0 ? TX("동작 선택","Pick action") : TX("버튼 선택","Pick button");
        tip = TX("L +, R +는 0.5초 길게 누르기","L + and R + mean hold for 0.5 sec.");
        detail = TX("X로 이 버튼만 원래대로","X resets the selected button only.");
        keys = TX("A 선택    B 뒤로    X 초기화","A Select    B Back    X Reset");
        action = TX("재생 화면 전용","Player only");
    }
    else if (m->theme_cursor >= 0)
    {
        int n = m->theme_cursor;
        snprintf(head,sizeof(head),"%s   %d / %d",title,n+1,skin_count());
        title=theme_label(n);
        current=theme_caption(n);
        action=n==m->theme ? TX("사용 중","In use") : TX("A 적용","A Apply");
        snprintf(line,sizeof(line),TX("현재 테마    %s","Current theme    %s"),theme_label(m->theme));
        tip=line;
        detail=TX("표지를 누르면 바로 바뀝니다","Tap a cover to switch themes.");
        keys=TX("방향키 이동    A 적용    B 취소","D-pad Move    A Apply    B Cancel");
    }
    else if (item == ROW_THEME)
        current = theme_label(m->theme);
    else if (item == ROW_TOP)
    {
        current = pref_label(ROW_TOP,m->top_view);
        action = TX("A 순환 설정","A Edit cycle");
    }
    else if (item == ROW_EQ)
    {
        current = m->eq_avail ? eq_preset_name(m->eq_preset) : TX("지원 안 함","Unavailable");
        action = m->eq_on ? TX("EQ 켬","EQ on") : TX("EQ 끔","EQ off");
        if (m->eq_page)
        {
            snprintf(value, sizeof(value), "%s Hz   %+d dB", eq_band_label[m->eq_sel], m->eq_gain[m->eq_sel]);
            action = value;
            keys = TX("A 켬/끔   X 프리셋   Y 음장   B 뒤로","A On/Off   X Preset   Y Mode   B Back");
        }
    }
    else if (item == ROW_CHECK || item == ROW_BLOCK)
    {
        snprintf(value, sizeof(value), TX("읽기 단위  %u KiB","Read size  %u KiB"), decoder_block_kib());
        current = value;
        if (item == ROW_CHECK) action = TX("◀ 고른 곡   ▶ 속도","◀ File   ▶ Speed");
    }
    else if (item == ROW_SLEEP && m->sleep_left_s)
    {
        snprintf(value, sizeof(value), TX("%d분 남음","%d min left"), (m->sleep_left_s + 59) / 60);
        current = value;
    }
    else if (rows[item].count == 1)
    {
        current = local_label(rows[item].options[0]);
        action = TX("A 열기","A Open");
    }
    else
    {
        current = pref_label(item, pref_value(m, item));
        if (item == ROW_SAVER || item == ROW_TIMEOUT)
        {
            if (m->prefs.saver)
            {
                if (item == ROW_SAVER)
                    snprintf(line, sizeof(line), TX("%d초 뒤 시작    끔으로 해제","Starts in %ds. Pick Off to stop it."),
                             saver_delay(m->idle));
                else
                    snprintf(line, sizeof(line), TX("보호기 %d초 후   화면 끄기 %s","Saver in %ds    Screen off  %s"),
                             saver_delay(m->idle), pref_label(ROW_TIMEOUT, m->idle));
                detail = line;
            }
            if (item == ROW_SAVER) action = TX("A 미리 보기","A Preview");
        }
    }
    if (m->settings_page == PAGE_DISPLAY && m->theme_cursor < 0 && m->cycle_row < 0)
        keys = TX("X 다음 탭    Y 위 화면 순환    B 뒤로","X Next tab   Y View cycle   B Back");
    if (m->save_failed) detail = TX("설정 저장 실패 · 다시 시도 중","Save failed. Retrying.");
    skin_stamp(TOP,116,26,T->accent);
    stext(TOP,FONT_12,134,26,114,head,T->sub);
    stext(TOP, FONT_16, 116, 45, 132, title, T->text);
    stext(TOP, FONT_12, 116, 68, 132, current, T->text);
    stext(TOP, FONT_12, 116, 87, 132, action, T->sub);
    int w=m->theme_cursor>=0 ? 240*(m->theme_cursor+1)/skin_count() :
          m->bind_choice>=0 ? 240*(m->bind_choice+1)/(FN_COUNT-1) :
          m->bind_slot>=0 ? 240*(m->bind_slot+1)/BIND_COUNT :
          m->cycle_row>=0 ? 240*(m->cycle_row+1)/TOP_VIEWS : 240*(m->settings_row+1)/page_rows(m->settings_page);
    if (!put_bar(TOP, "prog_fill", 8, 128, w))
    {
        rrect(TOP, 8, 128, 240, 6, T->line);
        rrect(TOP,8,128,w,6,T->accent);
    }
    str(TOP, FONT_12, 5, 138, 246, keys, T->text, CENTER, true);
    draw_info_panel(tip, detail);
}

static void draw_bindings(const app_model_t *m)
{
    bool picking = m->bind_choice >= 0;
    int h = (BIND_END - BIND_Y) / (picking ? 5 : 3);
    for (int i = 0; i < (picking ? FN_COUNT - 1 : BIND_COUNT); i++)
    {
        int x = 3 + (i % 4) * 63, y = BIND_Y + (i / 4) * h;
        bool on = i == (picking ? m->bind_choice : m->bind_slot);
        int fn = picking ? i + 1 : binding_action(&m->prefs, i);
        if (picking)
        {
            kit_box(BOT,"btn4",x,y,61,26,on);
        }
        else if (!put_wide(BOT,on ? "seg54_on" : "seg54_off",x+3,y+3,54))
            rrect(BOT,x+3,y+3,54,20,on ? T->accent : T->button);
        uint16_t fg=on ? T->btn_on_text : T->btn_text;
        if (!picking)
        {
            text_center(BOT,FONT_12,x,y+7,61,bind_keys[i],fg);
            if (m->prefs.binding[i]) rect(BOT,x+48,y+8,4,4,fg);
        }
        text_center(BOT,FONT_12,x,y+(picking ? 7 : 26),61,
                    local_label(bind_labels[fn]),picking ? fg : T->text);
    }
    button(BOT, "seg82", 4, 167, 82, SET_H, false, TX("B 뒤로","B Back"));
    skin_stamp(BOT,99,171,T->accent);
    str(BOT,FONT_12,113,171,44,bind_keys[m->bind_slot],T->text,CENTER,true);
    button(BOT, "seg82", 170, 167, 82, SET_H, false, TX("X 초기화","X Reset"));
}

static int pref_width(int count)
{
    static const int widths[] = {0, 168, 82, 54, 40, 32};
    return widths[count];
}

// Use each skin's existing segmented keycaps. Keep both ends intact so
// even older packs retain their bevels, borders and pressed highlights.
static void pref_button(int x, int y, int w, bool on, const char *label)
{
    const char *base = w < 82 ? (on ? "seg54_on" : "seg54_off")
                              : (on ? "seg82_on" : "seg82_off");
    if (!put_wide(BOT, base, x, y, w))
        rrect(BOT, x, y, w, SET_H, on ? T->accent : T->button);
    str(BOT, FONT_12, x, y + (use_skin ? 3 : 4), w, label,
        on ? T->btn_on_text : T->btn_text, CENTER, !on);
}

static void draw_cycle(const app_model_t *m)
{
    static const label_t views[TOP_VIEWS] = {
        {"앨범 표지","Cover art"}, {"가사","Lyrics"}, {"재생 진단","Playback info"}, {"주파수 분석","Spectrum"}
    };
    unsigned mask = view_mask(&m->prefs);
    int count = 0;
    for (int i = 0; i < TOP_VIEWS; ++i) count += (mask >> i) & 1u;
    char status[32];
    snprintf(status, sizeof(status), TX("%d / 4 켬","%d / 4 on"), count);
    stext(BOT, FONT_12, 9, 30, 160, TX("위 화면 순환","View cycle"), T->text);
    text_right(BOT, FONT_12, 170, 30, 77, status, T->sub);
    for (int i = 0; i < TOP_VIEWS; i++)
    {
        int y = PREF_TOP(PAGE_DISPLAY, i);
        if (i == m->cycle_row) triangle(BOT,3,y+6,5,9,1,T->accent);
        stext(BOT, FONT_12, 9, y+4, 123, local_label(views[i]), T->text);
        bool enabled = mask & (1u<<i);
        pref_button(138, y, 54, !enabled, local_label(yes_no[0]));
        pref_button(195, y, 54, enabled, local_label(yes_no[1]));
    }
    pref_button(7, 165, 82, false, TX("B 뒤로","B Back"));
    pref_button(138, 165, 111, false, TX("X 모두 켜기","X All on"));
}

static void draw_prefs(const app_model_t *m)
{
    if (!changed(BOT, 1, pref_key(m))) return;
    fill(BOT, 0, 22, 256, 170, T->bg);
    if (m->cycle_row >= 0) { draw_cycle(m); return; }
    if (m->bind_slot >= 0) { draw_bindings(m); return; }
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        bool on = i == m->settings_page;
        int x = i * 64;
        pref_button(x+2, 26, 60, on, local_label(pages[i]));
    }
    for (int i = 0; i < page_rows(m->settings_page); i++)
    {
        int item = page_item(m->settings_page, i);
        int y = PREF_TOP(m->settings_page, i);
        int n = rows[item].count;
        int sel = pref_value(m, item);
        if (i == m->settings_row) triangle(BOT,3,y+6,5,9,1,T->accent);
        if (item == ROW_TOP)
            pref_button(8, y, 70, false, TX("위 화면 ▶","Top ▶"));
        else
            stext(BOT, FONT_12, 9, y+4, 72, local_label(rows[item].name), T->text);
        if (item == ROW_THEME)
        {
            button(BOT, "seg32", PREF_X, y, 32, SET_H, false, "◀");
            button(BOT, "seg32", PREF_X + 136, y, 32, SET_H, false, "▶");
            const char *name = skin_count() ? skin_short_name(m->theme) : theme_label(m->theme);
            pref_button(PREF_X+34, y, 100, false, name);
        }
        else if (item == ROW_SAVER)
        {
            pref_button(PREF_X, y, 32, !sel, TX("끔","Off"));
            pref_button(PREF_X+34, y, 32, false, "◀");
            pref_button(PREF_X+68, y, 66, sel != 0, sel ? pref_label(item,sel) : TX("미리 보기","Preview"));
            pref_button(PREF_X+136, y, 32, false, "▶");
        }
        else if (n == 1)
        {
            bool toned = m->tone != TONE_OFF && !m->eq_on;
            const char *name = item == ROW_EQ ? m->eq_avail ? toned ? tone_name(m->tone) : eq_preset_name(m->eq_preset) :
                               TX("지원 안 함","Unavailable") : local_label(rows[item].options[0]);
            bool active = item == ROW_EQ && (m->eq_on || toned) && m->eq_avail;
            pref_button(PREF_X, y, 168, active, name);
            uint16_t c = active ? T->btn_on_text : T->btn_text;
            if (item == ROW_EQ && m->eq_avail) triangle(BOT, 235, y+5, 6, 10, 1, c);
        }
        else
        {
            const char *options[5];
            for (int j = 0; j < n; j++) options[j] = pref_label(item, j);
            segments(BOT, PREF_X, y, pref_width(n), SET_H, options, n, sel);
        }
    }
}

static app_action_t act(action_t a, int32_t arg);

static app_action_t touch_prefs(const app_model_t *m, int px, int py)
{
    if (m->cycle_row >= 0)
    {
        if (py < PREF_Y) return act(ACT_NONE, 0);
        int row = (py - PREF_Y) / PREF_H(PAGE_DISPLAY);
        if (row < TOP_VIEWS)
            return act(ACT_CYCLE_SET, row * PREF_STRIDE + (px < 136 ? 0 : px < 194 ? 1 : 2));
        if (row == TOP_VIEWS && px < 94) return act(ACT_CYCLE_OPEN, 0);
        if (row == TOP_VIEWS && px >= 134) return act(ACT_CYCLE_ALL, 0);
        return act(ACT_NONE, 0);
    }
    if (m->bind_slot >= 0)
    {
        if (py >= BIND_END) return act(px < 88 ? ACT_BIND_BACK : px >= 168 ? ACT_BIND_RESET : ACT_NONE, 0);
        if (py < BIND_Y) return act(ACT_NONE, 0);
        bool picking = m->bind_choice >= 0;
        int h = (BIND_END - BIND_Y) / (picking ? 5 : 3);
        int idx = ((py-BIND_Y)/h)*4 + (px >= 254 ? 3 : px < 2 ? 0 : (px-2)/63);
        if (idx >= (picking ? FN_COUNT - 1 : BIND_COUNT)) return act(ACT_NONE, 0);
        return act(picking ? ACT_BIND_APPLY : ACT_BIND_CHOOSE, idx);
    }
    if (py < PREF_Y) return act(ACT_SETTINGS_PAGE, px / 64);
    int r = (py-PREF_Y) / PREF_H(m->settings_page);
    if (r >= page_rows(m->settings_page)) return act(ACT_NONE, 0);
    int item = page_item(m->settings_page, r), n = rows[item].count;
    int x = px - PREF_X;
    if (item == ROW_TOP && x < 0) return act(ACT_SETTINGS_TAP, r * PREF_STRIDE + TOP_VIEWS + 1);
    if (item == ROW_SAVER && x >= 0)
    {
        int current = m->prefs.saver;
        int option = x < 33 ? SAVER_OFF : x < 67 ? (current+SAVER_COUNT-1)%SAVER_COUNT :
                     x < 135 ? SAVER_COUNT : (current+1)%SAVER_COUNT;
        return act(ACT_SETTINGS_TAP, r * PREF_STRIDE + option + 1);
    }
    int choice = x < 0 ? 0 : item == ROW_THEME ? (x < 33 ? 1 : x < 135 ? 2 : 3) :
                 1 + (x+1) / (pref_width(n)+2);
    if (choice > n) choice = n;
    return act(ACT_SETTINGS_TAP, r * PREF_STRIDE + choice);
}

#ifdef MUSIC_UI_TEST
static bool fits_pref(const char *s, int pixels)
{
    int width = utext_width_font(FONT_12,s);
    if (width <= pixels) return true;
    fprintf(stderr, "Preference text needs %dpx, has %dpx: %s\n", width, pixels, s);
    return false;
}

bool ui_test_pref_labels(void)
{
    bool old = language_en, ok = true;
    for (int lang=0; lang<2; lang++)
    {
        language_en = lang;
        for (int item=0; item<ROW_COUNT; item++)
        {
            ok &= fits_pref(local_label(rows[item].name),72);
            ok &= fits_pref(local_label(rows[item].tip),232);
            ok &= fits_pref(local_label(rows[item].detail),232);
            int n = rows[item].count;
            for (int j=0; j<n && item!=ROW_EQ && item!=ROW_THEME; j++)
                ok &= fits_pref(pref_label(item,j),pref_width(n)-2);
        }
        for (int i=0; i<SAVER_COUNT; i++) ok &= fits_pref(local_label(savers[i]),64);
        for (int i=1; i<FN_COUNT; i++) ok &= fits_pref(local_label(bind_labels[i]),59);
        for (int i=0; i<PAGE_COUNT; i++) ok &= fits_pref(local_label(pages[i]),60);
    }
    language_en = old;
    return ok;
}
#endif
