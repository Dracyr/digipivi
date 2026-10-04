/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: a full-screen mod page, independent of how it is opened. */
#ifndef SEQPAGE_H
#define SEQPAGE_H
void seqpage_open(int section);   /* section 0..5 (EUCLID..VIEW) */
void seqpage_close(void);
int seqpage_is_open(void);
#endif
