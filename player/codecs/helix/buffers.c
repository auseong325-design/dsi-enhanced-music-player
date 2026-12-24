// DSi Music port, modified 2026-12-20 through 2026-12-21. Public source notice added 2026-12-21.
// Copyright &copy; 1995-2002
// RealNetworks, Inc. and/or its licensors. All Rights Reserved.
//
// The contents of this file, and the files included with this file, are subject to
// the current version of the RealNetworks Public Source License Version 1.0 (the
// "RPSL") available at https://www.helixcommunity.org/content/rpsl unless you have
// licensed the file under the RealNetworks Community Source License Version 1.0
// (the "RCSL") available at https://www.helixcommunity.org/content/rcsl, in which
// case the RCSL will apply. You may also obtain the license terms directly from
// RealNetworks. You may not use this file except in compliance with the RPSL or,
// if you have a valid RCSL with RealNetworks applicable to this file, the RCSL.
// Please see the applicable RPSL or RCSL for the rights, obligations and
// limitations governing use of the contents of the file.
//
// This file is part of the Helix DNA Technology. RealNetworks is the developer of
// the Original code and owns the copyrights in the portions it created.
//
// This file, and the files included with this file, is distributed and made
// available on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER EXPRESS OR
// IMPLIED, AND REALNETWORKS HEREBY DISCLAIMS ALL SUCH WARRANTIES, INCLUDING
// WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
// PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
//
// Contributor(s): ____________________________________
//
// Technology Compatibility Kit Test
// Suite(s) Location (if licensed under the RCSL): ______________________________
/* ***** BEGIN LICENSE BLOCK ***** 
 * Version: RCSL 1.0/RPSL 1.0 
 *  
 * Portions Copyright (c) 1995-2002 RealNetworks, Inc. All Rights Reserved. 
 *      
 * The contents of this file, and the files included with this file, are 
 * subject to the current version of the RealNetworks Public Source License 
 * Version 1.0 (the "RPSL") available at 
 * http://www.helixcommunity.org/content/rpsl unless you have licensed 
 * the file under the RealNetworks Community Source License Version 1.0 
 * (the "RCSL") available at http://www.helixcommunity.org/content/rcsl, 
 * in which case the RCSL will apply. You may also obtain the license terms 
 * directly from RealNetworks.  You may not use this file except in 
 * compliance with the RPSL or, if you have a valid RCSL with RealNetworks 
 * applicable to this file, the RCSL.  Please see the applicable RPSL or 
 * RCSL for the rights, obligations and limitations governing use of the 
 * contents of the file.  
 *  
 * This file is part of the Helix DNA Technology. RealNetworks is the 
 * developer of the Original Code and owns the copyrights in the portions 
 * it created. 
 *  
 * This file, and the files included with this file, is distributed and made 
 * available on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER 
 * EXPRESS OR IMPLIED, AND REALNETWORKS HEREBY DISCLAIMS ALL SUCH WARRANTIES, 
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY, FITNESS 
 * FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT. 
 * 
 * Technology Compatibility Kit Test Suite(s) Location: 
 *    http://www.helixcommunity.org/content/tck 
 * 
 * Contributor(s): 
 *  
 * ***** END LICENSE BLOCK ***** */ 

/**************************************************************************************
 * Fixed-point MP3 decoder
 * Jon Recker (jrecker@real.com), Ken Cooke (kenc@real.com)
 * June 2003
 *
 * buffers.c - allocation and freeing of internal MP3 decoder buffers
 *
 * All memory allocation for the codec is done in this file, so if you don't want 
 *  to use other the default system malloc() and free() for heap management this is 
 *  the only file you'll need to change.
 **************************************************************************************/

//#include "hlxclib/stdlib.h"		/* for malloc, free */ 
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "coder.h"
#include "player_buffers.h"

/* DSi player: the synthesis FIFO (vbuf, 8.7 KB) is walked 36 times per frame
 * and does not fit the ARM9's 4 KB data cache, so the first decoder keeps it
 * in DTCM (no cache misses). Further decoders fall back to the heap. The rest
 * of DTCM is the main stack. */
#if defined(__NDS__) && defined(ARM)
#include <nds/ndstypes.h>
#define HELIX_FAST_SBI
#elif defined(TEST_FAST_SBI)
// Host integration test exercises DTCM ownership using ordinary static storage.
#define DTCM_BSS
#define HELIX_FAST_SBI
#endif
#ifdef HELIX_FAST_SBI
static SubbandInfo fast_sbi DTCM_BSS;
static int fast_sbi_used;
#endif

/* DSi player: the other transform codecs borrow the same memory while no MP3
 * decoder owns it. Contents stay until fast_give(). */
void *fast_take(unsigned bytes)
{
#ifdef HELIX_FAST_SBI
	if (!fast_sbi_used && bytes <= sizeof(fast_sbi)) {
		fast_sbi_used = 1;
		return &fast_sbi;
	}
#endif
	(void)bytes;
	return 0;
}

void fast_give(void *p)
{
#ifdef HELIX_FAST_SBI
	if (p == &fast_sbi)
		fast_sbi_used = 0;
#endif
	(void)p;
}

/**************************************************************************************
 * Function:    ClearBuffer
 *
 * Description: fill buffer with 0's
 *
 * Inputs:      pointer to buffer
 *              number of bytes to fill with 0
 *
 * Outputs:     cleared buffer
 *
 * Return:      none
 *
 * Notes:       slow, platform-independent equivalent to memset(buf, 0, nBytes)
 **************************************************************************************/
static void ClearBuffer(void *buf, int nBytes)
{
	int i;
	unsigned char *cbuf = (unsigned char *)buf;

	for (i = 0; i < nBytes; i++)
		cbuf[i] = 0;

	return;
}

/**************************************************************************************
 * Function:    AllocateBuffers
 *
 * Description: allocate all the memory needed for the MP3 decoder
 *
 * Inputs:      none
 *
 * Outputs:     none
 *
 * Return:      pointer to MP3DecInfo structure (initialized with pointers to all 
 *                the internal buffers needed for decoding, all other members of 
 *                MP3DecInfo structure set to 0)
 *
 * Notes:       if one or more mallocs fail, function frees any buffers already
 *                allocated before returning
 **************************************************************************************/
MP3DecInfo *AllocateBuffers(void)
{
	MP3DecInfo *mp3DecInfo;
	FrameHeader *fh;
	SideInfo *si;
	ScaleFactorInfo *sfi;
	HuffmanInfo *hi;
	DequantInfo *di;
	IMDCTInfo *mi;
	SubbandInfo *sbi;

	mp3DecInfo = (MP3DecInfo *)malloc(sizeof(MP3DecInfo));
	if (!mp3DecInfo)
		return 0;
	ClearBuffer(mp3DecInfo, sizeof(MP3DecInfo));
	
	fh =  (FrameHeader *)     malloc(sizeof(FrameHeader));
	si =  (SideInfo *)        malloc(sizeof(SideInfo));
	sfi = (ScaleFactorInfo *) malloc(sizeof(ScaleFactorInfo));
	hi =  (HuffmanInfo *)     malloc(sizeof(HuffmanInfo));
	di =  (DequantInfo *)     malloc(sizeof(DequantInfo));
	mi =  (IMDCTInfo *)       malloc(sizeof(IMDCTInfo));
#ifdef HELIX_FAST_SBI
	if (!fast_sbi_used) {
		fast_sbi_used = 1;
		sbi = &fast_sbi;
	} else
#endif
	sbi = (SubbandInfo *)     malloc(sizeof(SubbandInfo));

	mp3DecInfo->FrameHeaderPS =     (void *)fh;
	mp3DecInfo->SideInfoPS =        (void *)si;
	mp3DecInfo->ScaleFactorInfoPS = (void *)sfi;
	mp3DecInfo->HuffmanInfoPS =     (void *)hi;
	mp3DecInfo->DequantInfoPS =     (void *)di;
	mp3DecInfo->IMDCTInfoPS =       (void *)mi;
	mp3DecInfo->SubbandInfoPS =     (void *)sbi;

	if (!fh || !si || !sfi || !hi || !di || !mi || !sbi) {
		FreeBuffers(mp3DecInfo);	/* safe to call - only frees memory that was successfully allocated */
		return 0;
	}

	MP3ResetDecoder(mp3DecInfo);
	return mp3DecInfo;
}

/* A new track can be opened while the old one still owns DTCM. Move the
 * synthesis state only after that decoder has been released, before playback. */
void MP3UseFastBuffer(HMP3Decoder decoder)
{
#ifdef HELIX_FAST_SBI
	MP3DecInfo *d = decoder;
	if (!fast_sbi_used) {
		fast_sbi_used = 1;
		memcpy(&fast_sbi, d->SubbandInfoPS, sizeof(fast_sbi));
		free(d->SubbandInfoPS);
		d->SubbandInfoPS = &fast_sbi;
	}
#else
	(void)decoder;
#endif
}

/* All owning pointers precede mainBuf. Clear the reservoir and DSP history
 * without a free/reallocate cycle that can fail in the middle of a seek. */
void MP3ResetDecoder(HMP3Decoder decoder)
{
	MP3DecInfo *d = decoder;
	ClearBuffer((unsigned char *)d + offsetof(MP3DecInfo, mainBuf), sizeof(*d) - offsetof(MP3DecInfo, mainBuf));
	ClearBuffer(d->FrameHeaderPS, sizeof(FrameHeader));
	ClearBuffer(d->SideInfoPS, sizeof(SideInfo));
	ClearBuffer(d->ScaleFactorInfoPS, sizeof(ScaleFactorInfo));
	ClearBuffer(d->HuffmanInfoPS, sizeof(HuffmanInfo));
	ClearBuffer(d->DequantInfoPS, sizeof(DequantInfo));
	ClearBuffer(d->IMDCTInfoPS, sizeof(IMDCTInfo));
	ClearBuffer(d->SubbandInfoPS, sizeof(SubbandInfo));
}

#define SAFE_FREE(x)	{if (x)	free(x);	(x) = 0;}	/* helper macro */

/**************************************************************************************
 * Function:    FreeBuffers
 *
 * Description: frees all the memory used by the MP3 decoder
 *
 * Inputs:      pointer to initialized MP3DecInfo structure
 *
 * Outputs:     none
 *
 * Return:      none
 *
 * Notes:       safe to call even if some buffers were not allocated (uses SAFE_FREE)
 **************************************************************************************/
void FreeBuffers(MP3DecInfo *mp3DecInfo)
{
	if (!mp3DecInfo)
		return;

	SAFE_FREE(mp3DecInfo->FrameHeaderPS);
	SAFE_FREE(mp3DecInfo->SideInfoPS);
	SAFE_FREE(mp3DecInfo->ScaleFactorInfoPS);
	SAFE_FREE(mp3DecInfo->HuffmanInfoPS);
	SAFE_FREE(mp3DecInfo->DequantInfoPS);
	SAFE_FREE(mp3DecInfo->IMDCTInfoPS);
#ifdef HELIX_FAST_SBI
	if (mp3DecInfo->SubbandInfoPS == &fast_sbi) {
		fast_sbi_used = 0;
		mp3DecInfo->SubbandInfoPS = 0;
	}
#endif
	SAFE_FREE(mp3DecInfo->SubbandInfoPS);

	SAFE_FREE(mp3DecInfo);
}
