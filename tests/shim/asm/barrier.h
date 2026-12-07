#ifndef _SHIM_ASM_BARRIER_H
#define _SHIM_ASM_BARRIER_H
/* The kernel's acquire/release accessors, as the C11 atomics they model. */
#define smp_load_acquire(p)	__atomic_load_n((p), __ATOMIC_ACQUIRE)
#define smp_store_release(p, v)	__atomic_store_n((p), (v), __ATOMIC_RELEASE)
#endif
