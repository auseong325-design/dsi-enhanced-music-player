// Run inside the build's disposable fake SD root, never on a user's SD.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "config.h"
#include "skin.h"
#include "readcheck.h"
#include "storage.h"
#include <stdlib.h>
#include <unistd.h>
#include <sys/stat.h>

static bool cancel(int pass, uint32_t done, uint32_t size)
{
    assert(size == 130137);
    return pass < 1 && done <= size;
}

static bool read_result(const char *path, char *out, int len, readcheck_progress progress)
{
    read_report_t result;
    bool ok=readcheck_run(path,&result,progress);
    if (ok)
        for (int i=0;i<4;i++)
            assert(result.rows[i].state==READ_OK && result.rows[i].crc==result.reference);
    if (progress) assert(result.cancelled && !ok);
    readcheck_format(&result,out,len);
    return ok;
}

static void file_tests(void)
{
    char report[480];
    unsigned char *a = malloc(130137), *b = malloc(130137);
    assert(a && b);
    for (int i = 0; i < 130137; i++) a[i] = (i * 3 + i / 10) & 255;
    assert(store_crc(0, "123456789", 9) == 0xcbf43926u);
    assert(store_save("cache", a, 130137));
    assert(store_load("cache", b, 130137, false) == 130137 && !memcmp(a, b, 130137));
    assert(store_load("cache", b, 130136, false) == 0);
    assert(store_create("./probe.mp3", a, 130137));
    assert(!store_create("./probe.mp3", b, 10));
    assert(read_result("./probe.mp3", report, sizeof(report), NULL) && strstr(report, "no PC"));
    assert(!read_result("./probe.mp3", report, sizeof(report), cancel) && strstr(report, "Cancelled"));
    assert(!read_result("missing", report, 2, NULL) && !report[1]);
    assert(store_create("CRC32.txt", "12345678  probe.mp3\n", 20));
    assert(!read_result("./probe.mp3", report, sizeof(report), NULL) && strstr(report, "CRC ERROR"));
    assert(!unlink("CRC32.txt"));
    char crc[64];
    int len = snprintf(crc, sizeof(crc), "%08X *probe.mp3", store_crc(0, a, 130137));
    assert(store_create("CRC32.txt", crc, len));
    assert(read_result("./probe.mp3", report, sizeof(report), NULL) && strstr(report, "match PC"));
    free(a);
    free(b);
}

static void sector_tests(void)
{
    // Place the same payload at every legal two-byte offset in a sector.
    const char *path = "_dsimusic/themes/pulse/theme.pak";
    int other = skin_find("pulse");
    uint16_t expected[32 * 32];
    assert(skin_load(other, NULL));
    memcpy(expected, skin_thumbnail(other, NULL), sizeof(expected));
    const uint16_t *px = skin_get("cover_note")->px;
    assert(!rename(path, "original-pulse"));
    for (unsigned off = 512; off < 1024; off += 2)
    {
        uint8_t header[48] = { 'D','P','A','K',1 };
        memcpy(header+8, "cover_note", 11);
        header[36]=header[38]=64;
        header[44]=off; header[45]=off>>8;
        FILE *fp = fopen(path,"wb");
        assert(fp && fwrite(header,1,sizeof(header),fp)==sizeof(header));
        assert(!fseek(fp,off,SEEK_SET) && fwrite(px,1,8192,fp)==8192 && !fclose(fp));
        const uint16_t *tile = skin_thumbnail(other,NULL);
        assert(tile && !memcmp(tile,expected,sizeof(expected)));
        assert(!truncate(path,off+8191));
        assert(!skin_thumbnail(other,NULL));
    }
    assert(!rename("original-pulse",path));
    puts("Theme thumbnail PASS: all 256 sector offsets and 256 truncations");
}

static void theme_tests(void)
{
    int other = skin_find("pulse");
    const uint16_t *pixels = skin_get("cover_folder")->px;
    const char *path = "_dsimusic/themes/pulse/theme.pak";
    FILE *fp = fopen(path, "r+b");
    uint8_t saved[88], buf[88];
    assert(!skin_thumbnail(-1, NULL) && !skin_thumbnail(skin_count(), NULL));
    assert(!skin_preview(-1) && !skin_preview(skin_count()));
    assert(fp && fread(saved, 1, sizeof saved, fp) == sizeof saved);
    for (unsigned t = 0; t < 13; ++t)
    {
        memcpy(buf, saved, sizeof buf);
        switch (t)
        {
        case 0: memset(buf + 44, 255, 4); buf[44] = 0xfe; break; // offset wraps
        case 1: buf[38] = 1; break; // short background
        case 2: memcpy(buf + 48, buf + 8, 24); break; // duplicate
        case 3: memset(buf + 8, 'x', 24); break;
        case 4: buf[40] = 2; break;
        case 5: memset(buf + 44, 0, 4); break; // points into table
        case 6: memset(buf + 4, 0, 4); break;
        case 7: memset(buf + 4, 0xff, 4); break;
        default:
            memcpy(buf + 8, "cover_note", 11);
            buf[36] = buf[38] = 64;
            buf[37] = buf[39] = 0;
            if (t == 8) memset(buf + 44, 0, 4); // header instead of pixels
            if (t == 9) buf[44] |= 1;
            if (t == 10) buf[40] = 3;
            if (t == 11) buf[38] = 63;
            if (t == 12) memset(buf + 44, 0x20, 4);
            break;
        }
        rewind(fp);
        assert(fwrite(buf, 1, sizeof buf, fp) == sizeof buf && !fflush(fp));
        if (t >= 6) assert(!skin_thumbnail(other, NULL));
        assert(!skin_load(other, NULL));
        assert(skin_current() == skin_find("matte") && skin_get("cover_folder")->px == pixels);
    }
    rewind(fp);
    assert(fwrite(saved, 1, sizeof saved, fp) == sizeof saved && !fclose(fp));
    const char *font12 = "_dsimusic/themes/pulse/font12.bin";
    const char *font16 = "_dsimusic/themes/pulse/font16.bin";
    uint8_t font[36] = {'U','F','A','2',1,0,0,0,1,0,0,0,28,0,0,0,30,0,0,0,32,0,0,0,0,0,0,0,'?',0,6};
    assert(store_create(font12, font, 4));
    assert(store_create(font16, font, sizeof font));
    assert(skin_load(other, NULL) && !skin_font(0) && skin_font(1));
    assert(skin_colors()->bg && skin_colors()->panel && skin_colors()->button);
    assert(skin_load(skin_find("tape"), NULL));
    assert(!unlink(font12) && !unlink(font16));
    font[20] = 254;
    assert(store_create(font16, font, sizeof font));
    assert(skin_load(other, NULL) && !skin_font(1));
    for (int i = 0; i < skin_count(); i++)
    {
        assert(skin_load(i, NULL) && skin_preview(i) && skin_preview(i)->text == skin_colors()->text);
        const uint16_t *tile = skin_thumbnail(i, NULL);
        assert(tile && skin_current() == i);
        const uint16_t *px = skin_get("cover_note")->px;
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++)
            {
                int at = 128*y + x*2;
                uint16_t value = 0x8000;
                for (int b = 0; b <= 10; b += 5)
                {
                    unsigned sum = 2;
                    for (int k = 0; k < 4; k++)
                        sum += (px[at + k%2 + k/2*64] >> b) & 31;
                    value |= (sum / 4) << b;
                }
                assert(tile[y*32+x] == value);
            }
    }
    printf("%d themes, exact thumbnails, 13 malformed indexes, font bounds and rollback OK\n",skin_count());
}

// More packs than the chooser lists: the first by folder name stay, in any
// directory order, and the list is sorted.
static void many_themes(void)
{
    char path[96];
    assert(!mkdir("many", 0777) && !mkdir("many/_dsimusic", 0777) && !mkdir("many/_dsimusic/themes", 0777));
    for (int i = 39; i >= 0; i--)
    {
        int n = (i * 7) % 40;
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d", n);
        assert(!mkdir(path, 0777));
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d/theme.ini", n);
        assert(!symlink("../../../../_dsimusic/themes/crystal/theme.ini", path));
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d/theme.pak", n);
        assert(!symlink("../../../../_dsimusic/themes/crystal/theme.pak", path));
    }
    assert(skin_scan("many/") == 32);
    for (int i = 0; i < 32; i++)
    {
        snprintf(path, sizeof(path), "p%02d", i);
        assert(!strcmp(skin_id(i), path) && skin_find(path) == i);
    }
    assert(skin_find("p32") == -1 && skin_find("p39") == -1 && skin_load(31, NULL));
    for (int i = 0; i < 40; i++)
    {
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d/theme.ini", i);
        assert(!unlink(path));
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d/theme.pak", i);
        assert(!unlink(path));
        snprintf(path, sizeof(path), "many/_dsimusic/themes/p%02d", i);
        assert(!rmdir(path));
    }
    assert(!rmdir("many/_dsimusic/themes") && !rmdir("many/_dsimusic") && !rmdir("many"));
    puts("40 installed packs: the first 32 by name are listed in order");
}

// Optional argument: the number of standard themes (tools/themes.txt).
int main(int argc, char **argv)
{
    config_t settings;
    config_set_root("./");
    assert(!config_load(&settings));
    many_themes();
    int themes = skin_scan("./");
    assert(themes > 0 && themes <= 32 && (argc < 2 || themes == atoi(argv[1])));
    assert(skin_find("legacy") == -1);
    assert(strcmp(skin_selected("./"), "crystal") == 0);
    assert(skin_load(skin_find("crystal"), NULL));
    assert(skin_get("cover_folder") != NULL);
    assert(skin_load(skin_find("matte"), NULL));
    assert(skin_get("cover_folder") != NULL);

    theme_tests();
    sector_tests();
    file_tests();
    settings.block = 4;
    settings.economy = 1;
    settings.idle = 2;
    settings.pos_ms = 43210;
    settings.point = (mp3_point_t){.sample=0x123451234ULL, .guard=0xffffffff, .ordinal=123,
                                  .offset=4234128, .estimated=1};
    assert(settings.prefs.effects == FX_IDLE && !settings.prefs.english && settings.prefs.start_sound);
    settings.prefs = (preferences_t){.english=1, .effects=FX_NORMAL, .saver=SAVER_CLOCK,
                                       .still=1, .lid_lock=1, .usb=USB_PREF_PLAIN, .usb_sound=0x31, .binding={[BIND_HOLD_R]=FN_OFF}};
    settings.eq_on = 1;
    settings.replaygain = 2;
    settings.eq_custom[4] = -3;
    strcpy(settings.path, "fat:/Music/음악.mp3");
    assert(config_save(&settings));
    memset(&settings, 0, sizeof(settings));
    assert(config_load(&settings));
    assert(settings.replaygain == 2);
    assert(settings.prefs.english && settings.prefs.still && settings.prefs.lid_lock &&
           settings.prefs.effects == FX_NORMAL && settings.prefs.saver == SAVER_CLOCK);
    assert(settings.prefs.usb == USB_PREF_PLAIN && settings.prefs.usb_sound == 0x31 && !settings.prefs.start_sound);
    assert(binding_action(&settings.prefs, BIND_HOLD_R) == FN_OFF);
    for (int i = SAVER_OFF; i < SAVER_COUNT; ++i) {
        settings.prefs.saver = i;
        assert(config_save(&settings));
        settings.prefs.saver = 255;
        assert(config_load(&settings) && settings.prefs.saver == i);
    }
    settings.prefs.saver = SAVER_COUNT;
    assert(!config_save(&settings));
    settings.prefs.saver = SAVER_CLOCK;
    settings.prefs.start_sound = 2;
    assert(!config_save(&settings));
    settings.prefs.start_sound = 1;
    settings.prefs.binding[BIND_A] = FN_COUNT;
    assert(!config_save(&settings));
    settings.prefs.binding[BIND_A] = FN_DEFAULT;
    assert(settings.point.sample==0x123451234ULL && settings.point.guard==0xffffffff &&
           settings.point.ordinal==123 && settings.point.offset==4234128 && settings.point.estimated==1);
    assert(settings.pos_ms == 43210 && settings.eq_on && settings.eq_custom[4] == -3);
    assert(strcmp(settings.path, "fat:/Music/음악.mp3") == 0);
    char longest[512];
    memset(longest, 'x', sizeof(longest));
    memcpy(longest, "fat:/", 5);
    longest[254] = '/';
    memcpy(longest + 507, ".mp3", 5);
    strcpy(settings.path, longest);
    assert(config_save(&settings));
    memset(&settings, 0, sizeof(settings));
    assert(config_load(&settings) && !strcmp(settings.path, longest));
    assert(settings.block == 4 && settings.idle == 2 && settings.economy == 1);
    assert(!truncate("_dsimusic.cfg", 34));
    assert(config_load(&settings) && !strcmp(settings.path, "fat:/Music/음악.mp3"));
    settings.pos_ms = 123;
    assert(config_save(&settings));
    assert(!rename("_dsimusic.cfg", "_dsimusic.cfg.tmp"));
    assert(config_load(&settings) && settings.pos_ms == 123);
    settings.pos_ms = 456;
    assert(config_save(&settings));
    FILE *bad = fopen("_dsimusic.cfg", "r+b");
    assert(bad && !fseek(bad, 51, SEEK_SET) && fputc(0, bad) == 0 && !fclose(bad));
    assert(config_load(&settings) && settings.pos_ms == 123);
    assert(!unlink("_dsimusic.cfg") && !unlink("_dsimusic.cfg.bak"));
    const char *old = "volume=-17\nheadroom=9\nlist_big=2\npath=sd:/음악/노래.flac\npos_ms=1009\n";
    assert(store_create("_dsimusic.cfg", old, strlen(old)));
    assert(config_load(&settings) && settings.vol_db == -17 && settings.headroom_step == 1 &&
           settings.list_big == 0 && settings.pos_ms == 1009 && !strcmp(settings.path, "sd:/음악/노래.flac"));
    assert(!settings.prefs.english && settings.prefs.effects == FX_IDLE &&
           settings.prefs.saver == SAVER_OFF && !settings.prefs.lid_lock && !settings.prefs.still &&
           settings.prefs.start_sound);
    strcpy(settings.path, "sd:/\nvolume=0");
    assert(!config_save(&settings));
    puts("Standalone themes, aligned readcheck and settings recovery PASS");
    return 0;
}
