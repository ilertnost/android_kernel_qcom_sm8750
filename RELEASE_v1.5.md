# APEX-Foundry v1.5

- Kernel: **6.6.163** — AOSP `android15-6.6-lts` merge (6.6.144 -> 6.6.163),
  taken from `ampereforest/android_kernel_qcom_sm8750` commit `63e4023`
  (thanks to **@tarosaiya**).
- Device: Xiaomi 15 (`dada`, SM8750).
- Firmware line: **6.6.118 only** (`newbase`). The 6.6.77 (`oldbase`) and
  unknown boot images are refused.
- Root: KernelSU main `cfc60f8d` (`KSU_VERSION=32736`), SUSFS **v2.4.0**
  (`f98f082`, with the priority UID filter). NoMount is in-tree but disabled.
- Manager: KernelSU nightly **`32741`** or newer. The kernel stays at `32736`;
  the nightly manager reports kernel `32736` / manager `32741` and works. No
  kernel rebuild or manager downgrade was needed. The stable 3.3.1 manager can
  be older than the kernel and show a version mismatch.
- Scheduler: **EEVDF by default**, BORE off. BORE stays in the tree with the
  `sysctl_sched_base_slice` GKI CRC parity fix (`17fa762`) and the
  `bore_stats`/`reweight_entity` guards (`4d2b333`); a separate `v1.5-bore`
  zip is built from the same tree with `CONFIG_SCHED_BORE=y`.
- WALT: **vendor module, not a kernel build option.** Stock `vendor_boot`
  ships and loads `sched-walt.ko`; `CONFIG_SCHED_WALT` stays off in both
  builds. Enabling WALT in the kernel duplicates the vendor module and hangs
  at boot, so that build is not released.
- Tuning: **Franco Kernel Manager**. The APEX-Tuner module and its
  `kernel/sched/apex_tuner.c` / `CONFIG_APEX_TUNER` hooks are removed.
- Toolchain: clang r614150 (23.0.1), ThinLTO, plain `gki_defconfig`.
- Build: 2026-11-28 (EEVDF) and 2026-11-30 (BORE), `make Image` (no modules
  built).

## Artifacts

| File | Size | SHA-256 |
|---|---|---|
| `APEX-Foundry_v1.5.zip` (EEVDF) | 19 065 651 B | `781f8b0d9816d25d83de17bbfffb61ff0a6bd73967750746bd7f6830001383af` |
| `APEX-Foundry_v1.5-bore.zip` (BORE) | 19 068 128 B | `b784d76f8b1365919ed7e6756dba046304b56879148848cd0b23722ef63d308b` |
| `Image` (EEVDF) | 38 390 272 B | `368d4523ae538c96b803e51190ed7e51acf607893546ed2b69a76c969c13bd10` |
| `Image` (BORE) | 38 390 272 B | `03b353f3ae990080a839d5cc7780f7b6260096b205dbe76265ae3a5a950ed4b2` |

The earlier `APEX-Foundry_v1.5-with-apex-tuner.zip` is archived locally and is
not part of this release. `APEX-Tuner_v1.0.zip` is no longer shipped. The
built-in WALT experiment is also not part of this release; use the stock
vendor `sched-walt.ko` instead.

## Install

1. Boot TWRP and flash `APEX-Foundry_v1.5.zip` (or `-bore` if you
   specifically want BORE).
2. The installer reads the kernel currently in the boot image:
   - stock `6.6.118`, or an APEX build tagged `-v1.x-newbase` / `-v1.5` -> flash;
   - `6.6.77` / `oldbase` -> abort;
   - anything else (including the 6.6.144 OSS-module ROM) -> abort.
3. No modules are flashed; the stock vendor modules are kept.
4. Boot once, then install **Franco Kernel Manager** separately. Use it for
   CPU/GPU frequency limits, governors, I/O scheduler, VM, TCP congestion
   control and ZRAM.

## Test checklist

1. `uname -r` -> `6.6.163-4k-APEX-Foundry-v1.5+` for EEVDF, or
   `6.6.163-4k-APEX-Foundry-v1.5-bore+` for BORE (the trailing `+` is the
   dirty-tree marker; harmless).
2. `ls /sys/kernel/apex` -> `No such file or directory`; the custom APEX
   interface is gone.
3. KernelSU manager reports kernel `32736` and the manager is `32741` or
   newer.
4. SUSFS: the manager reports v2.4.0; the SUSFS logs appear.
5. ADIOS: `cat /sys/block/*/queue/scheduler` shows `[adios]`. FKM can change
   it; the old 30 s watchdog no longer exists, so re-check after a vendor
   init or reboot.
6. BBR: set it in FKM if wanted, then
   `cat /proc/sys/net/ipv4/tcp_congestion_control` -> `bbr`. The kernel default
   remains `cubic`.
7. FKM: CPU/GPU min/max frequency, governor, I/O, VM, TCP and ZRAM controls
   open and apply. Raw voltage controls are expected to be absent.
8. Hardware: display/touch, audio (speaker/mic), Wi-Fi, Bluetooth, cellular
   data/calls, camera, wired/wireless charging, USB/MTP, fingerprint.
9. Reboot twice (cold boot) to catch early crashes.

## Known caveats

- The EEVDF build is verified on device. The BORE build is compiled from the
  same tree and branch but was not separately device-tested for this release.
- The version string has a trailing `+` because the tree was dirty while the
  build ran. Cosmetic.
- CRC parity is based on the fork's 9593-symbol check and the `17fa762` fix;
  no stock `Module.symvers` was available here to re-run the comparison.
- Only the 6.6.118 firmware line. The installer refuses 6.6.77 and unknown
  boot images on purpose.
- On SM8750 the CPU/GPU rails are managed by CPR/RPMh and are not exposed as
  writable sysfs nodes. Neither FKM nor the removed module can set raw
  voltages; frequency and power-level limits are the supported controls.

## Rollback

Reflash the v1.4 zip (choose `newbase`) or the stock boot image. There is no
APEX-Tuner module to remove in this build.

## Sources

| Build | Tag | Branch |
|---|---|---|
| EEVDF (default) | `v1.5` | `lineage-24.0` |
| BORE (opt-in) | `v1.5-bore` | `lineage-24.0-bore` |
