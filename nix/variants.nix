# Variant targets: an extra kernel for an arch, built from that arch's config
# plus a fragment (configs/<version>/<variant> #includes the base target's).
#
# variant -> the target it extends. The variant takes its base's ARCH,
# toolchain, boot image, ELF shape, qemu machine and perf; only the kernel
# config differs. Its artifacts are named for the variant (vmlinux.mipsel_smp,
# osi.mipsel_smp.config, cosi.mipsel_smp.json.xz, mipsel_smp.<version> in
# kernel-devel-all), and it ships no perf of its own: perf.<base> is the same
# binary.
#
# Variant names carry no `.`, since every artifact is `<image>.<target>` and
# consumers take the target from the last dot.
{
  # MIPS32 release 2 with MT SMP and 8 CPUs, for QEMU's malta with
  # -cpu 34Kf -smp N (configs/6.13/mips32-smp.inc). mipsel/mipseb stay
  # release 1, so they keep running on release 1 CPUs.
  mipsel_smp = "mipsel";
  mipseb_smp = "mipseb";
}
