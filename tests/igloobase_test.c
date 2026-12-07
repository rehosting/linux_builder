/*
 * Host-side unit tests for the igloobase settings/random logic.
 *
 * The sources under test are extracted from the committed patch series (see
 * run.sh) and compiled against the shims in shim/, with igloo_hypercall4()
 * replaced by a function this file implements. So the test plays the part of
 * Penguin, and what it exercises is the *committed patch*, not some tree.
 *
 * This covers what neither a kernel build nor a boot test can see:
 *
 *  - The caching rule. A resolved answer is memoisable because settings are
 *    immutable for a run. -ENODEV ("nothing on the host answered") is
 *    retried a bounded number of times and then memoised as the default:
 *    retrying forever would put a hypercall on every random read for the
 *    life of the guest, and memoising at once would ignore a late host.
 *    Neither mistake is visible in a booted guest.
 *  - The ABSENT sentinel. An unhandled hypercall leaves guest memory
 *    untouched; that, and not the hypercall's return register (whose value on
 *    an unhandled call is architecture-specific), is how the kernel detects an
 *    older host.
 *  - The deterministic stream's shape: successive reads must differ, and a
 *    replayed sequence must reproduce byte for byte.
 */
#include <stdio.h>
#include <string.h>

#include <linux/errno.h>

#include "igloo.h"
#include "igloobasehypercalls.h"

/* --- test harness --------------------------------------------------------- */

static int failures, checks;

#define CHECK(cond, ...)                                                      \
	do {                                                                  \
		checks++;                                                     \
		if (!(cond)) {                                                \
			failures++;                                           \
			printf("  FAIL %s:%d: ", __func__, __LINE__);         \
			printf(__VA_ARGS__);                                  \
			printf("\n");                                         \
		}                                                             \
	} while (0)

/* --- the fake host ------------------------------------------------------- */

/* What the next hypercall should do. */
static enum { HOST_ABSENT, HOST_REPLY } host_mode;
static u32 host_status;
static u64 host_value;
static int host_calls;
static char host_last_key[128];
static unsigned long host_last_nr;

static void host_absent(void)
{
	host_mode = HOST_ABSENT;
}

static void host_replies(u32 status, u64 value)
{
	host_mode = HOST_REPLY;
	host_status = status;
	host_value = value;
}

void igloo_hypercall4(unsigned long nr, unsigned long a1, unsigned long a2,
		      unsigned long a3, unsigned long a4)
{
	host_calls++;
	host_last_nr = nr;
	(void)a3;
	snprintf(host_last_key, sizeof(host_last_key), "%s", (const char *)a1);

	/* An unhandled hypercall writes nothing at all -- that is the whole
	 * basis of the ABSENT detection, so model it exactly. */
	if (host_mode == HOST_ABSENT)
		return;

	*(u64 *)a2 = host_value;
	*(u32 *)a4 = host_status;
}

#define OK		0u
#define UNSET		1u
#define UNKNOWN		2u
#define CACHEABLE	0x100u

static void reset(void)
{
	host_calls = 0;
	host_last_key[0] = '\0';
	host_absent();
}

/* --- igloo_setting_u64 --------------------------------------------------- */

static void test_query_passes_the_key_and_number(void)
{
	u64 v = 0;

	reset();
	host_replies(OK | CACHEABLE, 7);
	igloo_setting_u64("random.mode", &v, NULL);
	CHECK(host_calls == 1, "expected 1 hypercall, got %d", host_calls);
	CHECK(strcmp(host_last_key, "random.mode") == 0,
	      "host saw key %s", host_last_key);
	CHECK(host_last_nr == IGLOO_HYP_GET_SETTING,
	      "host saw nr %#lx", host_last_nr);
}

static void test_ok_returns_the_value(void)
{
	u64 v = 0;
	int rc;

	reset();
	host_replies(OK | CACHEABLE, 2);
	rc = igloo_setting_u64("random.mode", &v, NULL);
	CHECK(rc == 0, "rc=%d", rc);
	CHECK(v == 2, "value=%llu", (unsigned long long)v);
}

static void test_unset_is_enodata_and_leaves_out_alone(void)
{
	u64 v = 0xdeadbeef;
	int rc;

	reset();
	host_replies(UNSET | CACHEABLE, 0);
	rc = igloo_setting_u64("random.mode", &v, NULL);
	CHECK(rc == -ENODATA, "rc=%d", rc);
	CHECK(v == 0xdeadbeef, "out was clobbered: %llu",
	      (unsigned long long)v);
}

static void test_unknown_is_enoent(void)
{
	u64 v = 0;
	int rc;

	reset();
	host_replies(UNKNOWN | CACHEABLE, 0);
	rc = igloo_setting_u64("future.knob", &v, NULL);
	CHECK(rc == -ENOENT, "rc=%d", rc);
}

static void test_untouched_status_is_enodev(void)
{
	u64 v = 0;
	int rc;

	reset();
	host_absent();
	rc = igloo_setting_u64("random.mode", &v, NULL);
	CHECK(rc == -ENODEV, "rc=%d", rc);
}

static void test_absent_is_redetected_every_call(void)
{
	/* The status slot is static and shared. If it were not re-seeded before
	 * each call, one successful reply would make every later call against an
	 * older host look successful too. */
	u64 v = 0;
	int rc;

	reset();
	host_replies(OK | CACHEABLE, 5);
	CHECK(igloo_setting_u64("random.mode", &v, NULL) == 0, "setup");
	host_absent();
	rc = igloo_setting_u64("random.mode", &v, NULL);
	CHECK(rc == -ENODEV, "stale status leaked: rc=%d", rc);
}

static void test_cacheable_flag_is_reported(void)
{
	u64 v = 0;
	bool cacheable = true;

	reset();
	host_replies(OK, 1);                 /* no CACHEABLE bit */
	igloo_setting_u64("random.mode", &v, &cacheable);
	CHECK(!cacheable, "expected not cacheable");

	host_replies(OK | CACHEABLE, 1);
	igloo_setting_u64("random.mode", &v, &cacheable);
	CHECK(cacheable, "expected cacheable");
}

static void test_null_arguments_are_rejected(void)
{
	u64 v = 0;

	reset();
	host_replies(OK | CACHEABLE, 1);
	CHECK(igloo_setting_u64(NULL, &v, NULL) == -EINVAL, "null key");
	CHECK(igloo_setting_u64("random.mode", NULL, NULL) == -EINVAL,
	      "null out");
	CHECK(host_calls == 0, "a malformed call still hit the host");
}

/* --- igloo_setting_u64_cached -------------------------------------------- */

static void test_cached_resolves_once(void)
{
	struct igloo_setting_cache cache = { 0 };

	reset();
	host_replies(OK | CACHEABLE, 2);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 0) == 2, "first");
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 0) == 2, "second");
	CHECK(host_calls == 1, "queried %d times, expected 1", host_calls);
}

static void test_cached_memoises_the_default_for_unset(void)
{
	/* "You configured nothing" is a resolved answer, so it is cacheable:
	 * asking again every call would put a hypercall on a hot path. */
	struct igloo_setting_cache cache = { 0 };

	reset();
	host_replies(UNSET | CACHEABLE, 0);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 9) == 9, "first");
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 9) == 9, "second");
	CHECK(host_calls == 1, "queried %d times, expected 1", host_calls);
}

/* Must match IGLOO_SETTING_NODEV_RETRIES in igloo_settings.c; run.sh checks. */
#define NODEV_RETRIES 8

static void test_cached_retries_enodev_before_memoising(void)
{
	/* A host that is merely late still gets picked up. */
	struct igloo_setting_cache cache = { 0 };
	int i, wrong = 0;

	reset();
	host_absent();
	for (i = 0; i < NODEV_RETRIES - 1; i++)
		if (igloo_setting_u64_cached(&cache, "random.mode", 0) != 0)
			wrong++;
	CHECK(wrong == 0, "a retry did not return the default");
	CHECK(!cache.resolved, "ENODEV was cached before the retry limit");

	host_replies(OK | CACHEABLE, 2);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 0) == 2,
	      "did not pick up the real value after the host appeared");
	CHECK(host_calls == NODEV_RETRIES, "queried %d times, expected %d",
	      host_calls, NODEV_RETRIES);
}

static void test_cached_memoises_enodev_after_the_retry_limit(void)
{
	/* No settings plugin on the host: after the retries the default sticks
	 * and the hot path stops issuing hypercalls. */
	struct igloo_setting_cache cache = { 0 };
	int i, wrong = 0;


	reset();
	host_absent();
	for (i = 0; i < 1000; i++)
		if (igloo_setting_u64_cached(&cache, "random.mode", 5) != 5)
			wrong++;
	CHECK(wrong == 0, "%d of 1000 calls did not return the default", wrong);
	CHECK(cache.resolved, "ENODEV was never memoised");
	CHECK(host_calls == NODEV_RETRIES,
	      "%d hypercalls for 1000 calls, expected %d", host_calls,
	      NODEV_RETRIES);

	/* Memoised means memoised: a host appearing later is not consulted. */
	host_replies(OK | CACHEABLE, 2);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 5) == 5,
	      "a memoised default changed");
}

static void test_cached_honours_a_non_cacheable_answer(void)
{
	struct igloo_setting_cache cache = { 0 };

	reset();
	host_replies(OK, 3);                 /* resolved, but not cacheable */
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 0) == 3, "first");
	CHECK(!cache.resolved, "a non-cacheable answer was memoised");
	host_replies(OK, 4);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 0) == 4,
	      "did not re-query");
	CHECK(host_calls == 2, "queried %d times, expected 2", host_calls);
}

static void test_cached_falls_back_on_unknown(void)
{
	struct igloo_setting_cache cache = { 0 };

	reset();
	host_replies(UNKNOWN | CACHEABLE, 0);
	CHECK(igloo_setting_u64_cached(&cache, "future.knob", 42) == 42,
	      "expected the default");
}

static void test_cached_can_memoise_zero(void)
{
	/* `resolved` is a separate flag rather than "value != 0" on purpose:
	 * 0 is the most common setting value there is (random.mode: off). */
	struct igloo_setting_cache cache = { 0 };

	reset();
	host_replies(OK | CACHEABLE, 0);
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 7) == 0,
	      "a configured 0 was mistaken for unresolved");
	CHECK(cache.resolved, "0 was not memoised");
	CHECK(igloo_setting_u64_cached(&cache, "random.mode", 7) == 0, "second");
	CHECK(host_calls == 1, "queried %d times, expected 1", host_calls);
}

/* --- random.mode --------------------------------------------------------- */

/* The mode is memoised in a file-static cache, so each mode test needs a fresh
 * process. run.sh runs the binary once per mode via argv. */

static void test_mode_off(void)
{
	reset();
	host_replies(OK | CACHEABLE, 0);
	CHECK(!igloo_random_unblocked(), "off must not unblock");
	CHECK(!igloo_random_deterministic(), "off must not substitute");
}

static void test_mode_unblock(void)
{
	reset();
	host_replies(OK | CACHEABLE, 1);
	CHECK(igloo_random_unblocked(), "unblock must unblock");
	CHECK(!igloo_random_deterministic(),
	      "unblock must NOT substitute output");
}

static void test_mode_deterministic(void)
{
	reset();
	host_replies(OK | CACHEABLE, 2);
	CHECK(igloo_random_deterministic(), "deterministic must substitute");
	CHECK(igloo_random_unblocked(),
	      "deterministic implies unblocking, or the substituted read still "
	      "waits behind a cold CRNG");
}

static void test_mode_defaults_to_off_against_an_old_host(void)
{
	reset();
	host_absent();
	CHECK(!igloo_random_unblocked(),
	      "an unanswered query must leave stock behaviour");
}

static void test_mode_out_of_range_is_off(void)
{
	/* A mode this kernel does not know must not mean "deterministic" just
	 * because it compares >= 2. */
	reset();
	host_replies(OK | CACHEABLE, 7);
	CHECK(!igloo_random_unblocked(), "mode 7 must not unblock");
	CHECK(!igloo_random_deterministic(), "mode 7 must not substitute");
}

static void test_mode_absent_stops_asking(void)
{
	int i;

	reset();
	host_absent();
	for (i = 0; i < 100; i++)
		igloo_random_unblocked();
	CHECK(host_calls == NODEV_RETRIES,
	      "%d hypercalls for 100 checks against an absent host, expected %d",
	      host_calls, NODEV_RETRIES);
}

static void test_mode_unset_defaults_to_off(void)
{
	reset();
	host_replies(UNSET | CACHEABLE, 0);
	CHECK(!igloo_random_unblocked(), "unset must leave stock behaviour");
}

/* --- the deterministic stream -------------------------------------------- */

static void test_fill_varies_between_calls(void)
{
	u8 a[32], b[32];

	memset(a, 0, sizeof(a));
	memset(b, 0, sizeof(b));
	igloo_random_fill(a, sizeof(a));
	igloo_random_fill(b, sizeof(b));
	CHECK(memcmp(a, b, sizeof(a)) != 0,
	      "two reads returned identical bytes; a guest deriving two nonces "
	      "could spin on a uniqueness retry loop");
}

static void test_fill_is_not_all_zero(void)
{
	u8 buf[64];
	size_t i;
	int nonzero = 0;

	memset(buf, 0, sizeof(buf));
	igloo_random_fill(buf, sizeof(buf));
	for (i = 0; i < sizeof(buf); i++)
		if (buf[i])
			nonzero++;
	CHECK(nonzero > 0, "the stream produced only zeroes");
}

static void test_fill_does_not_repeat_within_one_call(void)
{
	/* A 64-byte fill is 8 counter draws; if the counter were not advancing
	 * per draw, the 8 words would be identical. */
	u64 words[8];
	int i, same = 0;

	igloo_random_fill(words, sizeof(words));
	for (i = 1; i < 8; i++)
		if (words[i] == words[0])
			same++;
	CHECK(same == 0, "%d of 8 words in one fill were identical", same);
}

static void test_fill_respects_short_lengths(void)
{
	u8 buf[16];
	size_t n;

	for (n = 1; n <= 9; n++) {
		memset(buf, 0xa5, sizeof(buf));
		igloo_random_fill(buf, n);
		/* Nothing past n may be touched: the guest's buffer might be
		 * exactly n bytes. */
		CHECK(buf[n] == 0xa5, "fill(%zu) wrote past the end", n);
	}
}

static void test_fill_of_zero_is_a_noop(void)
{
	u8 buf[4] = { 1, 2, 3, 4 };

	igloo_random_fill(buf, 0);
	CHECK(buf[0] == 1 && buf[3] == 4, "fill(0) touched the buffer");
}

static void dump_stream(void)
{
	/* The cross-boot half of `deterministic`: the same sequence of reads
	 * from a fresh boot must yield the same bytes. Within one process the
	 * counter only advances, so this cannot be asserted in-process -- run.sh
	 * diffs this output across two independent invocations instead, which is
	 * exactly the "two runs of the same rehost" property. */
	u8 buf[48];
	size_t i;

	igloo_random_fill(buf, sizeof(buf));
	printf("stream:");
	for (i = 0; i < sizeof(buf); i++)
		printf("%02x", buf[i]);
	printf("\n");
}

/* --- main ---------------------------------------------------------------- */

int main(int argc, char **argv)
{
	const char *mode = argc > 1 ? argv[1] : "settings";

	if (!strcmp(mode, "stream-dump")) {
		/* Fresh process, host says deterministic, dump the stream. */
		host_replies(OK | CACHEABLE, 2);
		dump_stream();
		return 0;
	}

	if (!strcmp(mode, "settings")) {
		test_query_passes_the_key_and_number();
		test_ok_returns_the_value();
		test_unset_is_enodata_and_leaves_out_alone();
		test_unknown_is_enoent();
		test_untouched_status_is_enodev();
		test_absent_is_redetected_every_call();
		test_cacheable_flag_is_reported();
		test_null_arguments_are_rejected();
		test_cached_resolves_once();
		test_cached_memoises_the_default_for_unset();
		test_cached_retries_enodev_before_memoising();
		test_cached_memoises_enodev_after_the_retry_limit();
		test_cached_honours_a_non_cacheable_answer();
		test_cached_falls_back_on_unknown();
		test_cached_can_memoise_zero();
		test_fill_varies_between_calls();
		test_fill_is_not_all_zero();
		test_fill_does_not_repeat_within_one_call();
		test_fill_respects_short_lengths();
		test_fill_of_zero_is_a_noop();
	} else if (!strcmp(mode, "mode-off")) {
		test_mode_off();
	} else if (!strcmp(mode, "mode-unblock")) {
		test_mode_unblock();
	} else if (!strcmp(mode, "mode-deterministic")) {
		test_mode_deterministic();
	} else if (!strcmp(mode, "mode-absent")) {
		test_mode_defaults_to_off_against_an_old_host();
	} else if (!strcmp(mode, "mode-absent-bounded")) {
		test_mode_absent_stops_asking();
	} else if (!strcmp(mode, "mode-out-of-range")) {
		test_mode_out_of_range_is_off();
	} else if (!strcmp(mode, "mode-unset")) {
		test_mode_unset_defaults_to_off();
	} else {
		printf("unknown mode %s\n", mode);
		return 2;
	}

	printf("%-20s %2d checks, %d failure%s\n", mode, checks, failures,
	       failures == 1 ? "" : "s");
	return failures ? 1 : 0;
}
