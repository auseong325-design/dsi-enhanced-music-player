// The chooser draws the installed themes in pages of nine. Thumbnails live
// on the bottom bitmap. Moving the cursor never loads a second pack.
enum { PICK_X = 3, PICK_Y = 25, PICK_W = 82, PICK_H = 43, PICK_DX = 84, PICK_DY = 46 };

static bool theme_tiles_pending;

static void theme_border(int x, int y, uint16_t color)
{
    rect(BOT, x, y, PICK_W, 2, color);
    rect(BOT, x, y + PICK_H - 2, PICK_W, 2, color);
    rect(BOT, x, y + 2, 2, PICK_H - 4, color);
    rect(BOT, x + PICK_W - 2, y + 2, 2, PICK_H - 4, color);
}

// Reuse the 32x32 cell on the lower bitmap. The enlarged sample and mini
// transport cost no extra SD reads or heap, even during fast key repeat.
// Recover the whole preview when a delayed tile replaces the play glyph.
static void draw_theme_sample(int index, int slot, bool ready)
{
    if (!changed(TOP, 1, 820 + index * 2 + ready)) return;
    const skin_preview_t *p = skin_preview(index);
    int sx = PICK_X + slot % 3 * PICK_DX + 3;
    int sy = PICK_Y + slot / 3 * PICK_DY + 5;
    const uint16_t *tile = utext_fb(BOT) + sy * 256 + sx;
    uint16_t *out = utext_fb(TOP) + 28 * 256 + 24;
    rect(TOP, 8, 24, ART, ART, p->bg);
    uint16_t edge = blend(p->bg, p->text, 50);
    rrect(TOP, 22, 26, 68, 68, edge);
    for (int y = 0; y < 32; y++, tile += 256, out += 512)
        for (int x = 0; x < 32; x++)
        {
            uint16_t v = tile[x];
            out[2*x] = out[2*x+1] = out[256+2*x] = out[257+2*x] = v;
        }
    rect(TOP, 15, 96, 82, 3, edge);
    rect(TOP, 15, 96, 36, 3, p->accent);
    rect(TOP, 49, 95, 3, 5, p->text);
    rect(TOP, 21, 104, 2, 9, p->text);
    triangle(TOP, 23, 104, 8, 9, -1, p->text);
    triangle(TOP, 52, 102, 11, 13, 1, p->accent);
    triangle(TOP, 81, 104, 8, 9, 1, p->text);
    rect(TOP, 89, 104, 2, 9, p->text);
}

static void draw_theme_grid(const app_model_t *m)
{
    static int pending;
    int page = m->theme_cursor / 9;
    int first = page * 9, count = skin_count() - first;
    if (count > 9) count = 9;
    bool entering = changed(BOT, 1, hi(7931, page));
    if (entering)
    {
        fill(BOT, 0, TAB_H, 256, 192 - TAB_H, T->bg);
        for (int slot = 0; slot < count; slot++)
        {
            int x = PICK_X + slot % 3 * PICK_DX, y = PICK_Y + slot / 3 * PICK_DY;
            const skin_preview_t *p = skin_preview(first + slot);
            rect(BOT, x, y, PICK_W, PICK_H, p->bg);
            rect(BOT, x + 3, y + 5, 32, 32, p->accent);
            icon_play(BOT, x + 19, y + 21, p->bg);
            text_center(BOT, FONT_12, x + 37, y + 8, 43, skin_short_name(first + slot), p->text);
            const char *id=skin_id(first+slot);
            theme_mark(BOT,x+52,y+23,p->text,id,skin_motif(id));
            rect(BOT,x+36,y+5,1,32,blend(p->bg,p->text,50));
            if (m->theme == first + slot)
                triangle(BOT,x+70,y+24,6,9,1,p->accent);
        }
        pending = 0;
    }
    if (changed(BOT, 2, hi(7932, m->theme_cursor)) || entering)
    {
        for (int slot = 0; slot < count; slot++)
            theme_border(PICK_X + slot % 3 * PICK_DX, PICK_Y + slot / 3 * PICK_DY,
                         first + slot == m->theme_cursor ? T->accent : T->line);
        fill(BOT, 0, 163, 256, 29, T->bg);
        button(BOT, "seg54", 4, 166, 54, SET_H, false, TX("B 취소","B Back"));
        char prompt[72];
        bool applied = m->theme_cursor == skin_current();
        snprintf(prompt,sizeof(prompt),"%s    %d / %d",applied ? TX("사용 중","In use") : TX("A 적용","A Set"),
                 page+1,(skin_count()+8)/9);
        bool pages = skin_count() > 9;
        int width = pages ? 125 : 192;
        pref_button(60,166,width,applied,prompt);
        if (pages)
        {
            button(BOT, "seg32", 186, 166, 32, SET_H, false, "◀");
            button(BOT, "seg32", 220, 166, 32, SET_H, false, "▶");
        }
    }
    // One optional 8 KiB texture per eligible tick and no allocation.
    // The fallback glyph remains usable for incomplete or custom packs.
    if (pending < count && media_can_slow(m))
    {
        int slot = pending++;
        const uint16_t *tile = skin_thumbnail(first + slot, media_pump_audio);
        if (tile)
        {
            skin_img_t img = { .px = tile, .w = 32, .h = 32 };
            blit_cols(BOT, &img, PICK_X + slot % 3 * PICK_DX + 3,
                      PICK_Y + slot / 3 * PICK_DY + 5, 0, 32);
        }
    }
    int selected = m->theme_cursor - first;
    draw_theme_sample(m->theme_cursor, selected, pending > selected);
    theme_tiles_pending = pending < count;
}
