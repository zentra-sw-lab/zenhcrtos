/*------------------------------------------------------------------------------
--                                                                            --
--       This software is confidential and proprietary and may be used        --
--        only as expressly authorized by a licensing agreement from          --
--                                                                            --
--                            Hantro Products Oy.                             --
--                                                                            --
--                   (C) COPYRIGHT 2006 HANTRO PRODUCTS OY                    --
--                            ALL RIGHTS RESERVED                             --
--                                                                            --
--                 The entire notice above must be reproduced                 --
--                  on all copies and should not be removed.                  --
--                                                                            --
--------------------------------------------------------------------------------
--
--  Abstract : H264 Encoder testbench for linux
--
------------------------------------------------------------------------------*/
#ifndef _H264TESTBENCH_H_
#define _H264TESTBENCH_H_

#include "stdint.h"


/*--------------------------------------------------------------------------------
    3. Module defines
------------------------------------------------------------------------------*/

#define DEFAULT -1
#define MAX_BPS_ADJUST 20

/* Structure for command line options */
typedef struct {
    int width;
    int height;
    int lumWidthSrc;
    int lumHeightSrc;
    int horOffsetSrc;
    int verOffsetSrc;
    int outputRateNumer;
    int outputRateDenom;
    int inputRateNumer;
    int inputRateDenom;
    int level;
    int hrdConformance;
    int cpbSize;
    int intraPicRate;
    int constIntraPred;
    int disableDeblocking;
    int mbRowPerSlice;
    int qpHdr;
    int qpMin;
    int qpMax;
    int bitPerSecond;
    int picRc;
    int mbRc;
    int picSkip;
    int rotation;
    int inputFormat;
    int colorConversion;
    int videoBufferSize;
    int videoRange;
    int chromaQpOffset;
    int filterOffsetA;
    int filterOffsetB;
    int trans8x8;
    int enableCabac;
    int cabacInitIdc;
    int burst;
    int bursttype;
    int quarterPixelMv;
    int sei;
    int byteStream;
    int videoStab;
    int gopLength;
    int intraQpDelta;
    int fixedIntraQp;
    int mbQpAdjustment;
    int mvOutput;
    int mvPredictor;
    int cirStart;
    int cirInterval;
    int intraSliceMap1;
    int intraSliceMap2;
    int intraSliceMap3;
    int intraAreaEnable;
    int intraAreaTop;
    int intraAreaLeft;
    int intraAreaBottom;
    int intraAreaRight;
    int roi1AreaEnable;
    int roi2AreaEnable;
    int roi1AreaTop;
    int roi1AreaLeft;
    int roi1AreaBottom;
    int roi1AreaRight;
    int roi2AreaTop;
    int roi2AreaLeft;
    int roi2AreaBottom;
    int roi2AreaRight;
    int roi1DeltaQp;
    int roi2DeltaQp;
    int viewMode;
    int psnr;
    int bpsAdjustFrame[MAX_BPS_ADJUST];
    int bpsAdjustBitrate[MAX_BPS_ADJUST];
} commandLine_s;

void TestNaluSizes(int *pNaluSizes, uint8_t *stream, uint32_t strmSize, uint32_t picBytes);

#endif
