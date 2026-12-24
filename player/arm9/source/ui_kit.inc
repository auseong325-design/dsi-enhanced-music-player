// What ui_kit.h offers. Only pages of the DSi-only area call these.
#define KIT __attribute__((section(".twl.text.kit"), noinline))

KIT const theme_t *kit_theme(void) { return T; }
KIT bool kit_skinned(void) { return use_skin; }
KIT void kit_text(int s, int font, int x, int y, int w, const char *t, uint16_t c, int align, bool shadow)
{
    str(s, font, x, y, w, t, c, align, shadow);
}
KIT void kit_status(const app_model_t *m) { draw_status(m); }
KIT bool kit_chrome(int s, const char *name) { return use_chrome(s, name); }
KIT void kit_stamp(int s, int x, int y, uint16_t c) { skin_stamp(s, x, y, c); }
KIT void kit_triangle(int s, int x, int y, int w, int h, int dir, uint16_t c) { triangle(s, x, y, w, h, dir, c); }
KIT uint16_t kit_ink(uint16_t face) { return type_ink(face); }

KIT void kit_key(int id, int page, bool shifted, int focus, const char *enter)
{
    library_view_t v = {.key = focus, .keyboard = page, .shifted = shifted, .enter = enter};
    type_key(id, &v);
}

KIT uint16_t kit_cap(int id, int x, int y, int w, int h, bool mark, bool control)
{
    return type_cap(id, x, y, w, h, mark, mark, control, false);
}

KIT void kit_box(int s, const char *base, int x, int y, int w, int h, bool on)
{
    char name[24];
    snprintf(name, sizeof(name), "%s_%s", base, on ? "on" : "off");
    const skin_img_t *im = use_skin ? skin_get(name) : NULL;
    if (!im)
    {
        rrect(s, x, y, w, h, on ? T->accent : T->button);
        return;
    }
    gfx_dirty(s, x, y, w, h);
    uint16_t *fb = utext_fb(s);
    const gfx_clip_t *c = &gfx_clip_rect;
    const int iw = im->w, ih = im->h;
    // The corners of the image, less of them on a button smaller than it.
    const int right = w < iw ? w / 2 : iw / 2, below = h < ih ? h / 2 : ih / 2;
    for (int j = 0; j < h; j++)
    {
        if (y + j < c->y0 || y + j >= c->y1) continue;
        int row = h - 1 - j < below ? ih - h + j : j < ih - ih / 2 ? j : ih - ih / 2 - 1;
        const uint16_t *px = im->px + row * iw;
        const uint8_t *al = im->alpha ? im->alpha + row * iw : NULL;
        uint16_t *d = fb + (y + j) * 256 + x;
        for (int i = 0; i < w; i++)
        {
            if (x + i < c->x0 || x + i >= c->x1) continue;
            int col = w - 1 - i < right ? iw - w + i : i < iw - iw / 2 ? i : iw - iw / 2 - 1;
            if (!al || al[col] == 255) d[i] = px[col];
            else if (al[col]) d[i] = blend(d[i], px[col], al[col]);
        }
    }
}

KIT void kit_button(int s, int x, int y, int w, int h, bool on, const char *label)
{
    // The image whose own size is nearest, so that rounding and gloss fit.
    const char *base = h >= 25 ? "btn4" : h >= 18 ? (w > 66 ? "seg82" : w > 46 ? "seg54" : "seg40") :
                       w > 60 ? "pill76" : "pill48";
    kit_box(s, base, x, y, w, h, on);
    if (label) str(s, FONT_12, x + 2, y + (h - 12) / 2 - (use_skin && h > 20 ? 1 : 0), w - 4, label,
                   on ? T->btn_on_text : T->btn_text, CENTER, !on);
}
