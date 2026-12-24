// Positive numbers with 32 significant bits, and a few functions of them.
#include "num.h"

static const num_t twentieth[20] = {     // 10^(i/20)
    {2147483648u, 1}, {2409516283u, 1}, {2703521736u, 1}, {3033401279u, 1}, {3403532215u, 1},
    {3818825955u, 1}, {4284793195u, 1}, {2403808519u, 2}, {2697117519u, 2}, {3026215629u, 2},
    {3395469783u, 2}, {3809779757u, 2}, {4274643195u, 2}, {2398114275u, 3}, {2690728472u, 3},
    {3019047001u, 3}, {3387426450u, 3}, {3800754989u, 3}, {4264517238u, 3}, {2392433520u, 4},
};
static const num_t decade[19] = {        // 10^(i-8)
    {2882303762u, -26}, {3602879702u, -23}, {2251799814u, -19}, {2814749767u, -16}, {3518437209u, -13},
    {2199023256u, -9}, {2748779069u, -6}, {3435973837u, -3}, {2147483648u, 1}, {2684354560u, 4},
    {3355443200u, 7}, {4194304000u, 10}, {2621440000u, 14}, {3276800000u, 17}, {4096000000u, 20},
    {2560000000u, 24}, {3200000000u, 27}, {4000000000u, 30}, {2500000000u, 34},
};

num_t num_of(uint64_t v)
{
    if (!v) return (num_t){0, -1000};
    int up = __builtin_clzll(v);
    return (num_t){v << up >> 32, 64 - up};
}

num_t num_mul(num_t a, num_t b)
{
    uint64_t p = (uint64_t)a.m * b.m;
    int up = p && !(p >> 63);
    return (num_t){p << up >> 32, a.x + b.x - up};
}

num_t num_div(num_t a, num_t b)
{
    if (!a.m || !b.m) return (num_t){0, -1000};
    uint64_t q = ((uint64_t)a.m << 31) / b.m;       // 2^30 to 2^32
    int up = __builtin_clz((uint32_t)q);
    return (num_t){(uint32_t)q << up, a.x - b.x + 1 - up};
}

num_t num_sqrt(num_t a)
{
    if (!a.m) return a;
    // Even exponent, then 32 bits of the root of a 64-bit number.
    uint64_t v = (uint64_t)a.m << 32, rest = 0;
    int x = a.x;
    if (x & 1) v >>= 1, x++;
    uint32_t root = 0;
    for (int i = 0; i < 32; i++)
    {
        rest = rest << 2 | v >> 62;
        v <<= 2;
        uint64_t t = (uint64_t)root << 2 | 1;
        root <<= 1;
        if (rest >= t)
        {
            rest -= t;
            root |= 1;
        }
    }
    return (num_t){root, x / 2};
}

num_t num_db(int db)
{
    if (db < -160) return (num_t){0, -1000};
    if (db > 219) db = 219;
    unsigned i = db + 160;
    return num_mul(decade[i / 20], twentieth[i % 20]);
}

uint32_t num_fixed(num_t a, int bits)
{
    int down = 32 - bits - a.x;
    return down <= 0 ? ~0u : down > 31 ? 0 : a.m >> down;
}
