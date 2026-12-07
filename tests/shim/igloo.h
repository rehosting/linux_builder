#ifndef _SHIM_IGLOO_H
#define _SHIM_IGLOO_H
/* Mirrors the igloo.h additions the series makes. run.sh asserts the struct
 * layout here still matches the patch, so this cannot drift silently. */
#include <linux/types.h>
struct igloo_setting_cache {
	u64 value;
	bool resolved;
	unsigned int nodev_misses;
};
int igloo_setting_u64(const char *key, u64 *out, bool *cacheable);
u64 igloo_setting_u64_cached(struct igloo_setting_cache *cache,
			     const char *key, u64 def);
bool igloo_random_unblocked(void);
bool igloo_random_deterministic(void);
void igloo_random_fill(void *buf, size_t len);
#endif
