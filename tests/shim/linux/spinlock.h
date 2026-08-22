#ifndef _SHIM_LINUX_SPINLOCK_H
#define _SHIM_LINUX_SPINLOCK_H
/* Single-threaded test: the lock only has to compile and nest correctly. */
typedef int raw_spinlock_t;
#define DEFINE_RAW_SPINLOCK(name) raw_spinlock_t name
#define raw_spin_lock_irqsave(l, f)	do { (f) = 0; (void)(f); (*(l))++; } while (0)
#define raw_spin_unlock_irqrestore(l, f) do { (void)(f); (*(l))--; } while (0)
#endif
