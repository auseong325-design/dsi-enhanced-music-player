// The toys: twelve places, and in one of them either of two telephones. A toy whose file is not in this build is simply not there.
#include "toy.h"

extern const toy_t toy_tape __attribute__((weak)), toy_phone __attribute__((weak)), toy_globe __attribute__((weak)),
    toy_keys __attribute__((weak)), toy_floppy __attribute__((weak)), toy_cd __attribute__((weak)), toy_capsule __attribute__((weak)),
    toy_camera __attribute__((weak)), toy_rings __attribute__((weak)), toy_spring __attribute__((weak)),
    toy_pinwheel __attribute__((weak)), toy_musicbox __attribute__((weak)), toy_lie __attribute__((weak));

const toy_t *const toys[TOYS] = {
    [TOY_TAPE] = &toy_tape, [TOY_PHONE] = &toy_phone, [TOY_GLOBE] = &toy_globe, [TOY_KEYS] = &toy_keys,
    [TOY_FLOPPY] = &toy_floppy, [TOY_CD] = &toy_cd, [TOY_CAPSULE] = &toy_capsule, [TOY_CAMERA] = &toy_camera,
    [TOY_RINGS] = &toy_rings, [TOY_SPRING] = &toy_spring, [TOY_PINWHEEL] = &toy_pinwheel, [TOY_MUSICBOX] = &toy_musicbox
};
const toy_t *const toy_phone_2 = &toy_lie;
