/* SPDX-License-Identifier: GPL-2.0-or-later */
/* PV_ASSERT: an invariant the code relies on (docs/tiger-style.md). A host
 * build (the tests) stops at a broken one. On the ColdFire it compiles to
 * nothing: a trap would stop the synth, and elekloader's checks reject
 * traps. The condition stays referenced either way (no unused warnings). */
#ifndef PVASSERT_H
#define PVASSERT_H

#ifdef __mcoldfire__
#define PV_ASSERT(c) ((void)sizeof(c))
#else
#define PV_ASSERT(c) ((c) ? (void)0 : __builtin_trap())
#endif

#endif /* PVASSERT_H */
