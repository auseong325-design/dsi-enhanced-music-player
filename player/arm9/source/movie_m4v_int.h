// Shared by movie_m4v.twl.c, movie_m4v_dsp.twl.c and movie_div3.twl.c.
#ifndef MUSIC_MOVIE_M4V_INT_H
#define MUSIC_MOVIE_M4V_INT_H
#include "movie_m4v.h"

#define INLINE static inline __attribute__((always_inline))
#define NOINLINE static __attribute__((noinline))
// The code cache holds 8 KiB, four lines of the same set at most. What works
// together has to stand together, and rare functions apart from it.
#define READ __attribute__((section(".text.m4v_read")))
#define APART __attribute__((noinline,cold,section(".text.m4v_apart")))

// 16 to 32 bits are ready at the top of hold after bits_fill. Past the end
// come zeros, which none of the code tables accepts for long.
typedef struct { const uint8_t *p, *start, *end; uint32_t hold; int need; } bits_t;

static inline void bits_fill(bits_t *b)
{
    if (b->need>0)
    {
        const uint8_t *p=b->p;
        b->hold|=(uint32_t)(p[0]<<8|p[1])<<b->need;
        b->need-=16;
        b->p=p+2;
    }
}
static inline void bits_skip(bits_t *b, unsigned n) { b->hold<<=n; b->need+=n; }
static inline unsigned bits_get(bits_t *b, unsigned n) // 1 to 16
{
    bits_fill(b);
    unsigned v=b->hold>>(32-n);
    bits_skip(b,n);
    return v;
}
static inline unsigned bits_one(bits_t *b) { return bits_get(b,1); }
static inline uint32_t bits_at(const bits_t *b) { return (uint32_t)(b->p-b->start)*8+b->need-16; }
static inline bool bits_over(const bits_t *b) { return bits_at(b)>(uint32_t)(b->end-b->start)*8; }
void bits_open(bits_t *b, const uint8_t *data, const uint8_t *start, const uint8_t *end);

// Run/level codes of 2 to 12 bits (3 to 15 in reversible tables):
// len 4, last 1, run 6, level 5. Level 0 is the escape, 0 no code.
typedef struct
{
    uint16_t small[128], large[512];
    uint8_t level[2][64], run[2][64]; // the largest level of a run, and run of a level
} coef_table_t;

enum { MB_INTRA, MB_INTER, MB_FOUR, MB_FIELD, MB_SKIP, MB_WARP };
typedef struct __attribute__((aligned(4))) { int16_t x, y; } mv_t;
typedef struct { mv_t mv[4]; uint8_t select[2]; } motion_t;
enum { M4V_QUEUE=3072 }; // words
typedef uint32_t __attribute__((may_alias)) word_t;

// DC and the first row or column of the last intra blocks above and to the
// left: luma left/right (above) or upper/lower (left), Cb, Cr. any: one bit
// for each ac that is not all zero.
typedef struct { int16_t dc[4], ac[4][8]; uint16_t mb; uint8_t qp, any; } edge_t;

typedef struct
{
    edge_t *above;
    int16_t corner[4], dc0, left0, above0; // values the next blocks still need
    bool left_ok, above_ok;
} intra_t;

// Places of block n at the left and above
#define LEFT(n) ((n)<4 ? (n)>>1 : (n)-2)
#define ABOVE(n) ((n)<4 ? (n)&1 : (n)-2)

struct m4v
{
    bits_t b;
    m4v_kind_t kind;
    uint32_t fourcc;
    uint8_t *data;
    unsigned at, len;
    // Sequence
    unsigned w, h, want_w, want_h;
    uint16_t mbw, mbh, mbs, stride, rows, edge_w, edge_h;
    uint32_t resolution;
    uint8_t time_bits, quant_bits, mb_bits, points, accuracy;
    uint16_t cost_i, cost_p, cost_b;
    uint8_t plus_format; // H.263 version 2 repeats its options only now and then
    bool plus_clock, plus_bad, plus_slices, slices;
    bool ready, interlaced, qpel, mpeg_quant, markers, parts, back, gmc, new_pred;
    bool control; // the header says whether there are B pictures
    uint8_t intra_q[64], inter_q[64];
    int divx, build, xvid, lavc;
    bool packed, edge_bug, dc_bug, qpel_bug, qpel_bug2, direct_bug, field_bug, ilace_bug, ilace_tried, unnamed_xvid;
    // Picture
    uint8_t type, qp, fcode, bcode, threshold, rounding;
    bool alternate, top_first, short_header, long_vectors, reversible;
    const uint8_t *scan;
    // Times in ticks: the last two references, distances for direct vectors
    uint32_t time_base, last_base;
    int64_t time;
    int trd, trb, field_trd, field_trb, field_unit;
    int warp_at[2][2], warp_dx[2], warp_dy[2], warp_shift, warp_points;
    unsigned mb, slice, x, y, packet_at, lost;
    uint32_t luma_at, chroma_at; // the current macroblock in a picture
    // References: pic[newest] and the one before. pic[2] takes B pictures.
    uint8_t *memory[3], *pic[3];
    uint8_t *cur;
    uint8_t newest, refs, in_chunk, spare;
    bool fresh, waiting, blank; // a packet not looked at yet;
                                // a reference still to be shown, but it was lost
    // For each macroblock of the last reference
    uint8_t *mbtype;
    mv_t (*mvs)[4], (*field_mvs)[2];
    uint8_t *field_select;
    // Prediction
    edge_t *above, left;
    uint32_t *queue, *tail, *job;
    struct { int16_t dc[4]; uint16_t mb; } corner;
    mv_t last_mv[2][2];
    int16_t scale_f[128], scale_b[128];
    struct part *part;
    uint16_t *reverse[2];
    struct div3 *div3;
    coef_table_t coef[2]; // inter, intra
    uint16_t mcbpc_i[256], mcbpc_p[256];
    uint16_t cbpy[64], mvd[128];
    uint16_t mvd_long[96];
};

extern const uint8_t m4v_zigzag[64], m4v_across[64], m4v_down[64];
extern const uint32_t m4v_inverse[64]; // 2^32/n rounded up

// n/d rounded down for n < 2^16, d < 64.
static inline unsigned m4v_divide(unsigned n, unsigned d)
{
    return d<2 ? n : ((uint64_t)n*m4v_inverse[d])>>32;
}

// The queue. Reading the stream and building the picture take turns, a row or
// so of macroblocks at a time: the code of only one of them fits in the small
// cache. A macroblock is one word, its vectors, and the entries of its blocks.
// Bits of the word: x, y, coded blocks, then these
enum { JOB_MODE=24, JOB_FIELDS=1<<27, JOB_FORWARD=1<<28, JOB_BACKWARD=1<<29, JOB_ROOM=11+6*65 };

// One coefficient in the queue: its place, whether it is the last one of its
// block, and the value
#define ENTRY(at,value) ((uint32_t)(value)<<16|(at))
enum { LAST_ENTRY=128 };

INLINE void m4v_clear(int16_t *block)
{
    for (word_t *w=(word_t *)block, *end=w+32;w<end;w+=4) w[0]=w[1]=w[2]=w[3]=0;
}
INLINE int m4v_floor2(int a) { return (a>>1)|(a&1); } // keeps a quarter as a half
INLINE unsigned m4v_second_chroma(const m4v_t *v) { return v->stride/2*(v->rows/2); }
INLINE void m4v_find_place(m4v_t *v)
{
    v->luma_at=v->y*16*v->stride+v->x*16;
    v->chroma_at=v->stride*v->rows+v->y*4*v->stride+v->x*8;
}
INLINE const uint8_t *m4v_reference(const m4v_t *v, bool backward)
{
    // While a P picture is decoded, newest is the one before it.
    return v->pic[v->type==2 && !backward ? v->newest^1 : v->newest];
}

bool m4v_allocate(m4v_t *v, unsigned w, unsigned h);
void m4v_make_table(coef_table_t *t, const uint16_t *codes, const uint8_t *levels);
bool m4v_begin(m4v_t *v, bool b); // choose the memory of the next picture
void m4v_move_to(m4v_t *v, unsigned mb);
mv_t m4v_predict_mv(const m4v_t *v, unsigned block);
void m4v_copy(m4v_t *v, const uint8_t *ref, const motion_t *m);
void m4v_put(m4v_t *v, const uint8_t *from);
void m4v_next(m4v_t *v);
void m4v_conceal(m4v_t *v, unsigned to);
void m4v_set_vectors(m4v_t *v, mv_t mv);
void m4v_intra_begin(m4v_t *v, intra_t *s);
void m4v_intra_end(m4v_t *v, intra_t *s);
unsigned m4v_predict_ac(m4v_t *v, intra_t *s, unsigned n, int16_t *block, uint8_t *list, unsigned count,
                        bool use, bool from_above);
void m4v_job(m4v_t *v, unsigned mode, unsigned cbp, unsigned flags, const motion_t *f, const motion_t *b);
void m4v_push(m4v_t *v, int16_t *block, const uint8_t *list, unsigned count, bool intra);
void m4v_flush(m4v_t *v);
bool div3_open(m4v_t *v);
void div3_close(m4v_t *v);
bool div3_header(m4v_t *v);
void div3_data(m4v_t *v);

#endif
