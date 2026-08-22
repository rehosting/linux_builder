#ifndef _SHIM_IGLOOBASEHYPERCALLS_H
#define _SHIM_IGLOOBASEHYPERCALLS_H
/* Mirrors drivers/igloobase/igloobasehypercalls.h. run.sh asserts the value
 * here still matches the one the patch series installs. */
enum igloo_base_hypercalls {
	IGLOO_HYP_SETUP_SYSCALL = 0x1337,
	IGLOO_HYP_GET_SETTING   = 0x5337,
};
#endif
