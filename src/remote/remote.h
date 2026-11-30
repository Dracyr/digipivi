/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The remote (pvremote): the panel's raw messages out of MIDI OUT as SysEx,
 * for an emulator to feed its own panel link (docs/findings/remote.md).
 *
 * The panel link (UART8) delivers a byte at a time to a callback, at
 * interrupt level: a header (tag << 4 | channel), then the tag's payload
 * (1 byte; 2 for tags 5-6, 9 for tag 7). rm_rx is that callback: it passes
 * every byte on to the stock parser, except an input message's (tags 2-4:
 * a button group's mask, an encoder's delta) in REMOTE, and queues the
 * input messages while MIRROR or REMOTE. rm_drain (the UI task) packs the
 * queue into one SysEx, encoder deltas summed:
 *   F0 7D 50 <the raw messages, 8-in-7> F7
 * 8-in-7 as Elektron's SysEx: each 7 bytes after a byte of their high bits,
 * the first byte's in bit 6. */
#ifndef REMOTE_H
#define REMOTE_H

enum { RM_OFF, RM_MIRROR, RM_REMOTE, RM_MODES };

#define RM_TAG_BUTTONS 2
#define RM_TAG_ENC 3
#define RM_TAG_ENC2 4                   /* the parser's encoders 16-31 */
#define RM_GROUPS 16                    /* button groups: a header's channel */
#define RM_MSG_MAX 10                   /* tag 7: a header and 9 bytes */
#define RM_RING 256                     /* queued input messages' bytes, a power of 2 */
#define RM_ENCS 32                      /* tags 3 and 4, 16 channels each */
#define RM_RAW_MAX RM_RING              /* a drain's raw bytes: never more than were queued */
#define RM_SYSEX_MAX (4 + RM_RAW_MAX + (RM_RAW_MAX + 6) / 7)

/* The exit chord, as the Digitone's panel reports it ([group, bit]:
 * digiemu's devices/digitone.toml): MIDI and BANK down together. The key
 * that completes it is not sent: the emulator sees only the first, which
 * alone opens a menu (docs/findings/remote.md). */
#define RM_MIDI_GROUP 0
#define RM_MIDI_BIT 1
#define RM_BANK_GROUP 5
#define RM_BANK_BIT 0

typedef void (*rm_stock_fn)(int byte);

void rm_init(rm_stock_fn stock);        /* the stock parser; OFF, nothing queued */
void rm_sync(int remaining);            /* installed mid-message: bytes still to come (the stock
                                         * parser's own count), before the first rm_rx */
void rm_want(int mode);                /* UI task: applied at the next message */
int rm_mode(void);
void rm_rx(int byte);                   /* interrupt level: the panel link's callback */
int rm_drain(unsigned char *sysex);     /* UI task: bytes written (RM_SYSEX_MAX at most), 0 none */

extern unsigned rm_lost;                /* input messages the queue had no room for (evidence) */
extern unsigned rm_sent;                /* SysEx drained (evidence) */

#endif /* REMOTE_H */
