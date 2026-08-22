#ifndef _SHIM_HYPERCALL_H
#define _SHIM_HYPERCALL_H
/* The seam. In the guest this is per-arch inline asm that traps to Penguin;
 * here it is a plain function the test implements, so the test *is* the host. */
void igloo_hypercall4(unsigned long nr, unsigned long a1, unsigned long a2,
		      unsigned long a3, unsigned long a4);
#endif
