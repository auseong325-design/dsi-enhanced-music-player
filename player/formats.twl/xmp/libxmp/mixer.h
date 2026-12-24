/* Software mixer of this port, see mixer.c. The interface to the player follows
 * libxmp's mixer.h, positions and pitches are fixed point. */
#ifndef LIBXMP_MIXER_H
#define LIBXMP_MIXER_H

#include "common.h"

#ifdef MUSIC_NTR
#define SMIX_NUMVOC	48	/* default number of softmixer voices */
#else
#define SMIX_NUMVOC	96
#endif

struct mixer_voice {
	int chn;		/* channel number */
	int root;		/* */
	int note;		/* */
#define PAN_SURROUND 0x8000
	int pan;		/* */
	int vol;		/* */
	int pitch;		/* 1/12800 semitones above note 0 */
	int64 pos;		/* position in sample, 32.32 */
	int64 step;		/* sample frames per output frame, 0: not playing */
	int step_pitch;		/* pitch and sample of the last step, smp + 1 */
	int step_smp;
	int ins;		/* instrument number */
	int smp;		/* sample number */
	int start;		/* loop start */
	int end;		/* loop end */
	int act;		/* nna info & status of voice */
	int key;		/* key for DCA note check */
	int active;		/* the sample has not ended */
	int quality;		/* interpolation, MIX_LINEAR and so on */
	int32 vol_l, vol_r;	/* volume now, 16.16 */
	int32 to_l, to_r;	/* volume at the end of the ramp */
	int32 inc_l, inc_r;	/* change per frame */
	int ramp;		/* frames left in the ramp */
	int32 last;		/* last sample before the volume, stereo: left */
	int32 last_r;
#define VOICE_RELEASE	(1 << 0)
#define ANTICLICK	(1 << 1)
#define SAMPLE_LOOP	(1 << 2)
#define VOICE_REVERSE	(1 << 3)
#define VOICE_BIDIR	(1 << 4)
#define SAMPLE_QUEUED	(1 << 5)
#define SAMPLE_PAUSED	(1 << 6)
	int flags;		/* flags */

	struct {		/* Protracker queued instrument change */
		int smp;
	} queued;

	struct {
		int32 y[2][2];	/* last two outputs, left and right */
		int32 a0, b1;
		int cutoff;
		int resonance;
		int on;		/* 1: used, 2: y is valid */
	} filter;
};

LIBXMP_BEGIN_DECLS

int	libxmp_mixer_on		(struct context_data *);
void    libxmp_mixer_setvol	(struct context_data *, int, int);
void    libxmp_mixer_setfilter	(struct context_data *, int, int, int);
void    libxmp_mixer_setpan	(struct context_data *, int, int);
int	libxmp_mixer_numvoices	(struct context_data *, int);
void	libxmp_mixer_prepare	(struct context_data *);
void	libxmp_mixer_render	(struct context_data *, int32 *, int);
void	libxmp_mixer_skip	(struct context_data *, int);
void	libxmp_mixer_setpatch	(struct context_data *, int, int, int);
void	libxmp_mixer_queuepatch	(struct context_data *, int, int);
void	libxmp_mixer_voicepos	(struct context_data *, int, int64, int);
int64	libxmp_mixer_getvoicepos(struct context_data *, int);
void	libxmp_mixer_setpitch	(struct context_data *, int, int);
void	libxmp_mixer_release	(struct context_data *, int, int);
void	libxmp_mixer_reverse	(struct context_data *, int, int);
void	libxmp_mixer_cut	(struct context_data *, struct mixer_voice *);
uint32	libxmp_mixer_ticksize	(struct context_data *, int);

LIBXMP_END_DECLS

#endif /* LIBXMP_MIXER_H */
