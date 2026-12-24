// Places kept for pages that are being written. The page's own file replaces the weak one here.
#include "shell.h"

static void draw(bool all)
{
    if (all) label(BOT, 8, 96, 240, TX("아직 만드는 중이에요", "Not ready yet"), T->sub, CENTER);
}

__attribute__((weak)) const page_t page_toys = {.ko = "장난감", .en = "Toys", .draw = draw};
__attribute__((weak)) const page_t page_scan = {.ko = "QR 읽기", .en = "Read a QR code", .draw = draw};
