# Host-side unit tests for the IGLOO kernel C

```sh
./tests/run.sh          # plain host gcc, a couple of seconds
```

No nix, no cross toolchain, no kernel build, no guest boot. The sources under
test are **extracted from the committed patch series** at run time, so what this
validates is the patch — not a scratch tree that may have drifted from it.

## Why this exists alongside the nix builds

The two gates catch disjoint failures:

| | catches | misses |
|---|---|---|
| `nix build .#kernels` | does it compile as kernel code, per arch and version | any behaviour |
| `./tests/run.sh` | behaviour of the logic | anything arch- or kernel-header-specific |

The gap that motivated this is `igloo_setting_u64_cached()`. Settings are
immutable for a run, so a resolved answer is memoisable — but `-ENODEV` ("this
Penguin is too old to implement the op") is *not*, because caching it would pin
the caller to its compiled-in default for the rest of the boot. Get that wrong
and nothing looks broken: the kernel builds, the guest boots, and the setting is
simply ignored. No kernel build and no boot test can see it. `tests/run.sh` can.

The same goes for the ABSENT sentinel (an unhandled hypercall leaves guest
memory untouched, and that — not the hypercall's return register, whose value on
an unhandled call is architecture-specific — is how the kernel detects an older
host), and for the deterministic stream having to advance rather than repeat.

## Layout

- `run.sh` — extracts the sources from `patches/core/*.patch`, guards the shims
  against series drift, builds with `-Wall -Wextra -Werror`, runs each mode in
  its own process, and diffs the stream across two processes.
- `igloobase_test.c` — the tests, plus the fake host: it implements
  `igloo_hypercall4()`, so **the test plays Penguin's part**.
- `shim/` — minimal stand-ins for the kernel primitives the code uses
  (`DEFINE_RAW_SPINLOCK`, `READ_ONCE`, `atomic64_inc_return`, …).

## The one thing to be careful about

`shim/` restates a few things the series owns: the hypercall number and the
layout of `struct igloo_setting_cache`. `run.sh` greps the series for each of
them and fails loudly if they move, so the shims cannot silently drift into
testing a contract the kernel no longer has. If you change either, update the
shim — the failure message names the file.

The `random.mode` cache is a file static resolved once per process, which is
itself the behaviour under test, so each mode runs in a fresh process rather
than being reset between assertions.
