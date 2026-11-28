# Changelog

Newest first. Each entry states what was verified and, where relevant, what was
not.

## v1.5 (6.6.163)

- **Upstream merge to 6.6.163.** The tree is merged to AOSP
  `android15-6.6-lts` (6.6.144 -> 6.6.163), preserving the APEX SM8750
  patchset: UFS `dev_cmd` reinit, EROFS LZ4 margin, F2FS VIP/HYBRID_UFS, BORE,
  ADIOS, NTsync, the `__counted_by` genksyms guard, SYSVIPC KABI padding and
  the ghost-task work. The merge itself comes from the `ampereforest` fork
  (`63e4023`); the GKI KMI struct-layout padding is kept.
- **KernelSU main 32736 and SUSFS v2.4.0.** KernelSU moves from the pinned
  v3.3.1-era snapshot to upstream main `cfc60f8d` (`KSU_VERSION=32736`), and
  SUSFS moves to v2.4.0 (`f98f082`, including the priority UID filter). The
  missing KernelSU UAPI headers are vendored under `drivers/kernelsu/`.
- **NoMount is in-tree but disabled.** The `fs/nomount/` subsystem is
  integrated (it is self-contained and compiles out cleanly), but
  `CONFIG_NOMOUNT` is off: SUSFS already hides mounts, and the extra VFS/namei
  redirection is not worth the risk for this release.
- **EEVDF is the default; BORE is opt-in.** The main build turns BORE off and
  runs the stock EEVDF scheduler. BORE stays in the tree with the
  `sysctl_sched_base_slice` genksyms CRC fix (`17fa762`) and the
  `bore_stats`/`reweight_entity` guards (`4d2b333`), so a BORE-off build still
  compiles; a separate `v1.5-bore` zip is built from the same tree. The choice
  is stability and throughput: EEVDF keeps the stock scheduler path, while
  BORE measured neutral against its own on/off control. BORE's minimum base
  slice is 4 ms versus the stock 2.8 ms on an 8-CPU HZ-250 system, so the BORE
  build keeps its own timing.
- **Adaptive Slice + Profile Engine (A+C).** `kernel/sched/apex_tuner.c` adds
  `/sys/kernel/apex/` with `profile`, `adaptive`, `slice_min_ns`,
  `slice_max_ns`, `base_slice_ns`, `migration_cost_ns`, `nr_migrate`, `stats`,
  `features` and `version`. The adaptive governor picks a slice between the
  min and max from runqueue load and thermal pressure; the profile engine
  applies the presets `stock|balanced|performance|battery|game` atomically.
  `CONFIG_APEX_TUNER=y` is in `gki_defconfig`. A `late_initcall` captures the
  stock base slice after `sched_init_smp()` has scaled it; migration cost and
  `nr_migrate` are exported because `CONFIG_SCHED_DEBUG` otherwise keeps them
  in debugfs only.
- **APEX-Tuner module.** A shell + `webroot` KernelSU/Magisk module (no APK):
  Material 3 Expressive WebUI, full kernel controls, profiles, adaptive slice,
  EEVDF, ADIOS, VM, TCP, ZRAM. The whole palette follows the active profile,
  including sliders, switches, cards and the BBR/CUBIC segment. `apply.sh`
  applies the kernel profile plus uclamp/VM/TCP/ADIOS; `service.sh` re-applies
  the saved profile on boot; `watchdog.sh` keeps ADIOS selected every 30 s.
  Live controls are not saved; only the profile tile is persisted.
- **Three low-risk tunables.** `WQ_POWER_EFFICIENT_DEFAULT` (unbound workqueues
  prefer power-efficient placement), `ARM64_AMU_EXTN` (AMU-based frequency
  invariance) and `KPROBE_EVENTS` (tracing). The rest of the fork's
  config churn (RCU lazy on by default, the full DroidSpaces container suite,
  DCE off) is deliberately not taken. The kernel's built-in
  `CONFIG_DEFAULT_TCP_CONG` stays `cubic`; APEX-Tuner applies BBR at boot.
- **Single installer for 6.6.118 only.** v1.5 drops the oldbase (6.6.77) build.
  The installer reads the kernel currently in the boot image and refuses
  anything that is not the 6.6.118 firmware line (it accepts the stock 6.6.118
  kernel or an APEX build tagged `-v1.x-newbase` / `-v1.5`).
- **Build fix for OpenSSL 4.1.** `certs/extract-cert.c` no longer uses the
  removed ENGINE API; the PKCS#11 path fails cleanly instead of breaking the
  host build.
- **Verification.** Image built with clang r614150 (23.0.1), ThinLTO, KASAN
  compiled in and off via `kasan=off`. The EEVDF + APEX image is
  `38 390 272 B` (`c1506475...`); the BORE image is the same size
  (`ad714b28...`). The main zip is `19 067 359 B` (`78c6046b...`), the BORE
  zip `19 067 731 B` (`b4744a0c...`), and the tuner zip `31 402 B`
  (`8dd525f2...`). Device flash is pending; the v1.4 device results above
  still stand for the previous branch.

## v1.4 (6.6.144)

- **Two builds, one installer.** The UFS driver has to match the firmware that
  is installed, so v1.4 ships `newbase` (for newer firmware on kernel 6.6.118)
  and `oldbase` (for older firmware on kernel 6.6.77) in a single zip. The
  build is chosen with the volume keys at flash time; with no key within 15 s
  the installer reads the kernel version out of the boot image it is about to
  patch. Keys are read straight from `/dev/input/event*`, so it works in TWRP
  without `getevent`/`evtest`. `CONFIG_LOCALVERSION` carries the choice into
  `uname -r`: `6.6.144-4k-APEX-Foundry-v1.4-newbase` / `...-v1.4-oldbase`.
- **Why two builds.** On 6.6.77 firmware the UFS stack comes from the stock
  `vendor_boot`: `ufs_qcom.ko` built for 6.6.30, with its own UFS core inside.
  Our `ufshcd_init()` never runs there, so the `dev_cmd` completion that
  `f77653a6` moved into `ufs_hba_priv` is uninitialized memory inside a
  structure the vendor module lays out itself; any trip through the
  device-command path ends in a silent PS_HOLD hard reset (cold boot, no panic,
  no last line in the log). `oldbase` reverts `f77653a6` back to the stock
  completion-on-the-stack plus `if (hba->dev_cmd.complete)`. On 6.6.118 that
  revert brings back the use-after-free the commit fixed, so `newbase` keeps
  the commit and the two branches differ by that one revert.
- **Stale `dev_cmd` completions no longer pair commands with wrong responses.**
  The shared completion can stay armed when a waiter times out before the IRQ
  handler calls `complete()`; the next command then consumes the stale signal
  instantly and reads a response that belongs to the previous command. Under
  bursts of device commands (USB/MTP connect, adb, RPMB on every FBE unlock)
  this wedged the dev-command queue until the error handler reset the host.
  `reinit_completion()` now runs right before each of the three submission
  sites (query/NOP, raw UPIU for bsg/FFU, advanced RPMB). No struct layouts
  change, so the vendor modules of both firmware generations still load.
- **The DRM valid-clones check disables itself instead of flickering.** The
  6.6.77-era vendor display stack submits encoder configurations that the
  upstream check rejects, and the failed commits showed up as a screen-flicker
  storm; removing the check outright fixes those stacks but wedges the
  6.6.118-era stack at panel-off. v1.4 keeps the upstream check and lets it
  disable itself for the rest of the boot the first time it rejects a commit.
  The rejection is logged with `DRM_WARN`.
- **clang 23.0.1 without breaking vendor module loading.** clang >= 18 emits
  `__counted_by()` on flexible array members and genksyms hashes attributes as
  part of the symbol type; with 23.0.1 that changed the CRC of 14 GPL symbols
  imported by the prebuilt vendor modules (`icc_*`, `of_icc_get*`,
  `io_uring_cmd_*`). The attribute has no ABI effect, so it is hidden from the
  genksyms pass only - the real compile still gets it.
- **NTFS3, UDF, ISO9660+Joliet, and the missing USB-serial bridges.** The stock
  OTG config only covered exFAT/VFAT. NTFS3 (with LZX/XPRESS), UDF and
  ISO9660+Joliet make USB-C sticks, external SSDs, optical images and
  dock/car head-unit media mount read-only out of the box; CH341, CP210x and
  PL2303 are enabled as modules next to the already-built-in `USB_SERIAL`.
- Still 6.6.144, still KASAN compiled in and off via `kasan=off`, still
  ThinLTO, still BORE, still the full optimization patch set.

Both builds were flashed from TWRP through the dual installer and boot on
device; checksums are in `RELEASE_v1.4.md`.

## v1.3 (6.6.144)

- **f2fs VIP search rewritten - it could hang the kernel.** `f2fs_vip_bsearch()`
  spun forever when asked for an inode below `sorted[0]`: `hi = count - 1`
  combined with `hi = mid - 1` on unsigned ints underflows to `UINT_MAX`, so
  `(int)(hi - lo)` is -1, the `diff++` correction turns that back into 0, and
  `mid` and `lo` stay 0 forever. All of it ran with `vip->lock` held under
  `spin_lock_irqsave()`, i.e. with IRQs off, so the CPU wedged and every other
  `f2fs_iget()` blocked on the same lock. It took 16 pins to trigger: the first
  15 only land in the unsorted ring, the 16th flushes the ring into `sorted[]`,
  and from then on a lookup of an older inode hangs - which is the "panic after
  installing several DSU partitions" report. Fix by 3aTup0k (pull request #2):
  a plain `lower_bound` over `[0, count)`, the unsorted ring dropped (its
  entries were invisible to the search anyway, so the first 15 pinned nids were
  never reported as VIP), `sorted[]` grown before the lock is taken instead of
  `kvmalloc(GFP_KERNEL)` inside it, and `vip.enabled` honoured in insert and
  lookup.
- **SUSFS integration refreshed** to `susfs4ksu` `gki-android15-6.6` @
  `2d11d711` (2026-10-14), and the build instructions rewritten for the plain
  `make` + clang method. Both landed after the v1.2 tag; the SUSFS detail is in
  the v1.2 section below.
- **`CONFIG_TRIM_UNUSED_KSYMS` is now explicitly off.** No behaviour change -
  the Kconfig default is already off - but the intent is in the file now, and
  it matters because the stock vendor modules link against the full ksymtab.
- **ThinLTO is on.** v1.1 removed it on the statement that it "slowed the read
  path"; that statement was never backed by a number. v1.3 measures it instead
  of repeating it, by building one source twice - `CONFIG_LTO_CLANG_THIN=y`
  against `CONFIG_LTO_NONE=y`:

  | same source, clang r510928, 16 cores | LTO_NONE | ThinLTO | delta |
  |---|---|---|---|
  | `.text` | 17 608 704 | 17 924 096 | +315 392 (+1.79%) |
  | `.rodata` | 6 077 078 | 6 219 438 | +142 360 |
  | `.init.text` | 411 104 | 435 128 | +24 024 |
  | `Image` | 37 075 456 | 38 189 568 | +1 114 112 (+3.01%) |
  | build wall time | 4m13s | 4m56s | +43s |
  | per-file objects | ELF relocatable | LLVM IR bitcode | |

  ThinLTO makes this kernel larger, not smaller, so **no performance gain is
  claimed for it** - it is carried on the same footing as BORE. Both variants
  report which one they are: `zcat /proc/config.gz | grep LTO`.
- **BBRv3 was tried and rejected on device evidence.** The backport from
  `palazik/kernel_patches` (`common/bbrv3/0001-net-tcp-backport-BBRv3-to-android15-6.6.patch`,
  fatalcoder524, upstream commit `3bf381592fa3`) was applied and made the
  default congestion control (`CONFIG_TCP_CONG_BBR3=y`, `CONFIG_DEFAULT_BBR3=y`).
  The kernel boots, `bbr3` registers and is used. Mobile data then became
  several times worse, so the patch is reverted in full - including the ECN
  changes it makes in `net/ipv4/tcp_output.c`, which apply to every socket, not
  only to bbr3. `cubic` is the default again, as in v1.1 and v1.2; plain `bbr`
  stays available. The experiment and the two defects found in that upstream
  patch are recorded in `apex-patches/README.md`.
- **The kernel is now built for the Oryon ISA.** It carried no `-march` at all,
  so clang defaulted every translation unit to `armv8-a`. The flag is
  `-march=armv9.2-a+crypto+dotprod`, and it sits in the source
  (`arch/arm64/Makefile`), not in the build command, so a plain `make` build
  gets it. `armv9.2-a` turns on LSE atomics, CRC32, AES, SHA2, dotprod and
  i8mm, all of which the SM8750's Oryon cores have. It also defines
  `__ARM_FEATURE_SVE` and `__ARM_FEATURE_SVE2`; kernel C code is compiled with
  `-mgeneral-regs-only`, which keeps the vectoriser off, so no `z` register is
  written. The separate `-Wa,-march=armv8.5-a` was dropped - with the
  integrated assembler the architecture comes from the compiler, so it was a
  second, redundant ISA flag. `Image`: 38 189 568 -> 37 861 888 B. No
  performance claim is made; the on-device comparison is open.
- Still 6.6.144, still KASAN compiled in and off via `kasan=off`, still all 24
  optimization patches, still BORE.

Root: upstream KernelSU `main` + SUSFS, built in. No `init_boot.img` patching.

## v1.2 (6.6.144)

- **EROFS LZ4 inplace margin narrowed from `(srcsize >> 2) + 32` to
  `(srcsize >> 6) + 32`** (`fs/erofs/decompressor.c`, commit 95279db1c1aa).
  v1.1's value booted but was wider than needed, forcing more clusters down the
  `docopy` path than necessary. The safe band is now bounded on both sides by
  measurement: `>> 8` corrupts `/system/lib64/libminikin.so`, `>> 6` boots it.
  Same oracle as before: `md5sum /system/lib64/libminikin.so` reads
  `3b3f0ed661cc9a5ffcfdcd4dc866ea86` on the stock vendor_boot. Confirmed booting
  on device by the maintainer.
- **Root solution replaced: SukiSU Ultra is gone.** The driver is now upstream
  [`tiann/KernelSU`](https://github.com/tiann/KernelSU) `main` (2680 commits,
  KSU_VERSION 32680), with SUSFS grafted in by the
  [`susfs4ksu`](https://gitlab.com/simonpunk/susfs4ksu) patches for
  `gki-android15-6.6`. The reason is that SUSFS is a patch set and is only kept
  against one root implementation at a time, and by v1.2 `susfs4ksu` targets
  upstream KernelSU, not SukiSU Ultra. Upstream is also the base those patches
  record as their pre-image (`kernel/Kbuild` blob `6c92a013`), so
  `10_enable_susfs_for_ksu.patch` applies with 0 of 97 hunks failing.
- **SUSFS integration refreshed to the current `susfs4ksu` revision**
  (`gki-android15-6.6` @ `2d11d711`, 2026-10-14). The SUSFS code itself
  (`fs/susfs.c` and the two headers) is unchanged between revisions; what moved
  is where the hiding lives. The 605 lines of duplicated SELinux internals that
  the earlier revision carried in the driver's `feature/selinux_hide.c` are now
  in `security/selinux/ss/services.c` as `my_security_*`, called from
  `security/selinux/hooks.c` and `selinuxfs.c`, and the driver is back to the
  feature switch plus the `backup_sepolicy` lifecycle. Both patches are
  byte-for-byte what that branch ships. KernelSU needed no update: its driver
  tree is byte-identical between tag `v3.3.1` (the release, our vendored
  `0c0fdb96`, 2680 commits) and the current `main` tip (`200818ca`, 2683
  commits); only `manager/` and `userspace/ksud` moved on.
- **KernelSU-Next `dev` was the original plan and was rejected on evidence,**
  not on the earlier bad experience: it has no in-tree SUSFS. It vendors SUSFS
  as its own loadable module and wires the KSU core to call into it, so
  "KernelSU-Next with built-in SUSFS" is not a combination that branch
  supports.
- **KSU_VERSION pinned to 32680.** kleaf builds from a sandboxed copy of the
  tree with no `.git`, so the git-derived version never ran and the manager read
  the fallback sentinel `16`, i.e. "ancient kernel".
- **SUSFS stays in-tree.** No LKM to load, no Magisk module, no `init_boot.img`
  patch. The ten `CONFIG_KSU_SUSFS*` options are enabled in `gki_defconfig`.
- Still 6.6.144, still KASAN compiled in and off via `kasan=off`, still all 24
  optimization patches.
- **Battery and heat audited, nothing changed.** The power/thermal/scheduler
  config was diffed against stock's `/proc/config.gz` over the whole
  `power`/`thermal`/`sched`/`rcu`/`idle` space: exactly three keys differ, all
  additions here (ADIOS as the default I/O scheduler, and BORE). No kernel-side
  battery or heat win is claimed, because none was measured. The audit is in
  `findings/POWER_THERMAL_AUDIT.md`.
- **`min_base_slice_ns` and `base_slice_ns` are now sysctls.** BORE exposed every
  knob under `/proc/sys/kernel/` via `register_sysctl_init` except the minimum
  preemption slice, which only ever existed in debugfs - and stock Android does
  not mount debugfs, so nothing in userspace could reach it. Both are now in
  `sched_bore_sysctls[]` (`apex-patches/bore/sysctl_min_base_slice.patch`).
  `min_base_slice_ns` (0644) calls `sched_update_min_base_slice()` on write,
  exactly as the debugfs file did. `base_slice_ns` (0444) is what makes the knob
  honest: BORE rounds the request up to a whole tick, and at `CONFIG_HZ=250` a
  tick is 4 ms, so 2 ms and 4 ms both give a 4 ms base slice and only a request
  above 4 ms changes anything.

Root: upstream KernelSU `main` + SUSFS, built in. No `init_boot.img` patching.

## v1.1 (6.6.144)

- **Rebased onto LineageOS `android_kernel_qcom_sm8750`** (6.6.144,
  ASB-2026-10-05) instead of a vanilla GKI 6.6.139. The base already carries the
  QCOM/sm8750 tree this device uses, so vendor code is not guessed at.
- **Fixed the HyperOS 4 boot crash.** `/system/lib64/libminikin.so` was read
  2409 bytes short (offsets `0x754fd..0x75fcd`, inside `.eh_frame_hdr`), which
  crashed `minikin::FontFamily::FontFamily` and put `system_server` into a
  crashloop. Cause: the LZ4 inplace decompression margin in EROFS -
  upstream's `((srcsize) >> 8) + 32` lets LZ4 overwrite source bytes it has not
  read yet. Changed to `((srcsize) >> 2) + 32`, found by measurement, not by
  reading the stock code.
- **LTO disabled again.** 1.0 enabled ThinLTO to match stock's `+lto`, but that
  slowed the read path for no correctness gain, so v1.1 matches the stock
  choice.
- **f2fs MAIN/EXT hybrid UFS support ported** - the one F2FS config option stock
  had that was still missing.
- **DTS sources for dada vendored into the tree,** so DTB/DTBO no longer has to
  come from the firmware partition.
- **memfd ashmem shim:** fixed a NULL dereference when a dentry has no name.
- `apex-patches/` carried in the kernel tree, with a checker that proves the
  patches are applied by looking for the lines they add.
- 24 optimization patches, all of them.

Root: SukiSU Ultra built in, SUSFS built in - no `init_boot.img` patching.

## v1.0 (6.6.139)

First release built to be a daily driver, on a vanilla AOSP `android15-6.6`
6.6.139 base. It enabled ThinLTO to match stock, took DTB/DTBO from the
firmware partition, and used SukiSU Ultra's `builtin` branch (SUSFS built in).
It shipped with the upstream EROFS margin, which is what v1.1 fixed.
