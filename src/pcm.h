// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// pcm.h -- samples a game plays through its sound chips' volumes: tones (or
// the AY's mixer) parked on a steady level and the volumes written
// thousands of times a second, as the 4 MB Bad Apple video does. A frame's
// list can only give the console's chip the volumes as they are at the end
// of the frame (lib/ay2sn), which loses them: while the volumes change that
// fast (pcm_busy()), their sum is made into samples, and the lists run back
// to back with them (lists.c). The ADAM plugin's pcm.c, for the ColecoVision.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "ay2sn/ay2sn.h"

void pcm_reset(void);
// After a write to the SN76489, or to the AY's mixer or a volume, at the
// machine's cycle t: the chips as they are now
void pcm_sn(uint64_t t, const ay2sn_sn_t *sn);
void pcm_ay(uint64_t t, const uint8_t ay[16]);
// The end of a frame (the machine's cycle end): its samples made, ARC_PCM_N of them
void pcm_frame(uint64_t end);
// True while the volumes have been written fast, a few frames since
bool pcm_busy(void);
// n samples (ARC_PCM_N a list), added to s
void pcm_take(int16_t *s, int n);
