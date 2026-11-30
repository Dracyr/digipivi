/* SPDX-License-Identifier: GPL-2.0-or-later */
/* reg: the read-only shift-register contract between pvturing (producer) and
 * pveuclid (consumer), passed through pvbase's pv_register table. */
#ifndef PV_BASE_REG_H
#define PV_BASE_REG_H

struct euc_reg {
    const unsigned *(*buf)(int t, unsigned b);      /* buffer b: the register as each step plays */
    int (*len)(int t);                              /* its length */
    unsigned (*builds)(int t);                      /* bumped on every rebuild */
    void (*use)(int t);                             /* the track switched on (a seed) */
    int (*pending)(int t);                          /* a rebuild is due (its buffers are stale) */
};

#endif /* PV_BASE_REG_H */
