# APEX-Foundry v1.5

- Kernel: **6.6.163** — AOSP `android15-6.6-lts` merge (6.6.144 -> 6.6.163),
  taken from `ampereforest/android_kernel_qcom_sm8750` commit `63e4023`.
- Device: Xiaomi 15 (`dada`, SM8750).
- Firmware line: **6.6.118 only** (`newbase`). The 6.6.77 (`oldbase`) and
  unknown boot images are refused.
- Root: KernelSU main `cfc60f8d` (`KSU_VERSION=32736`), SUSFS **v2.4.0**
  (`f98f082`, with the priority UID filter). NoMount is in-tree but disabled.
- Scheduler: **EEVDF by default**, BORE off. BORE stays in the tree with the
  `sysctl_sched_base_slice` GKI CRC parity fix (`17fa762`) and the
  `bore_stats`/`reweight_entity` guards (`4d2b333`); a separate `v1.5-bore`
  zip is built from the same tree.
- APEX A+C: `kernel/sched/apex_tuner.c` exposes
  `/sys/kernel/apex/{profile,adaptive,slice_min_ns,slice_max_ns,base_slice_ns,migration_cost_ns,nr_migrate,stats,features,version}`
  and the profiles `stock|balanced|performance|battery|game`.
- Toolchain: clang r614150 (23.0.1), ThinLTO, plain `gki_defconfig`.
- Build: 2026-11-28, `make Image` (no modules built).

## Artifacts

| File | Size | SHA-256 |
|---|---|---|
| `APEX-Foundry_v1.5.zip` (EEVDF + APEX) | 19 067 359 B | `78c6046bef099adff0495a526e4cdc8aa3fd82048177db7fb567f81f6e4d3c8a` |
| `APEX-Foundry_v1.5-bore.zip` | 19 067 731 B | `b4744a0c1a1b493e083434180ea22a3df356d0425aa5fb795079a67fb8e325a8` |
| `APEX-Tuner_v1.0.zip` | 31 402 B | `8dd525f2bf707cdee777a6ea035e4844251ea1c0aa36ddf89446df4b33be48b6` |
| `Image` (EEVDF + APEX) | 38 390 272 B | `c1506475ef382d462881058a5ced674221719dd5b3e356628528b1e9b3cab04d` |
| `Image` (BORE) | 38 390 272 B | `ad714b289a5c4ac88072c6b61d1e142119ab7fd09d368d0d4d3013f4fce141ad` |

## Install

1. Boot TWRP and flash `APEX-Foundry_v1.5.zip` (or `-bore` if you
   specifically want BORE).
2. The installer reads the kernel currently in the boot image:
   - stock `6.6.118`, or an APEX build tagged `-v1.x-newbase` / `-v1.5` -> flash;
   - `6.6.77` / `oldbase` -> abort;
   - anything else (including the 6.6.144 OSS-module ROM) -> abort.
3. No modules are flashed; the stock vendor modules are kept.
4. Boot once, then flash `APEX-Tuner_v1.0.zip` in the manager (KernelSU or
   Magisk). Open the module WebUI and pick a profile. `service.sh` re-applies
   the saved profile on boot; the ADIOS watchdog runs every 30 s.

## Test checklist

1. `uname -r` -> `6.6.163-4k-APEX-Foundry-v1.5+` (the trailing `+` is the
   dirty-tree marker; harmless).
2. `cat /sys/kernel/apex/features` -> `adaptive_slice=1`, `profiles=...`,
   `bore=0`, `adios=1`.
3. `cat /sys/kernel/apex/profile` -> the profile the tuner applied;
   `cat /proc/sys/kernel/sched_base_slice` moves when the profile changes.
4. EEVDF: `cat /proc/sys/kernel/sched_bore` -> `0` on the main build, `1` on
   `-bore`.
5. BBR: with APEX-Tuner installed, `cat /proc/sys/net/ipv4/tcp_congestion_control`
   -> `bbr`; the WebUI segment flips to `cubic` and back.
6. ADIOS: `cat /sys/block/*/queue/scheduler` shows `[adios]`; re-check after
   30 s so the watchdog has run once.
7. APEX-Tuner: the profile tiles recolour the whole UI, including sliders,
   switches, cards and the BBR/CUBIC segment. `Restore defaults` returns to
   stock.
8. SUSFS: the manager reports v2.4.0; the SUSFS logs appear.
9. Hardware: display/touch, audio (speaker/mic), Wi-Fi, Bluetooth, cellular
   data/calls, camera, wired/wireless charging, USB/MTP, fingerprint.
10. Reboot twice (cold boot) to catch early crashes.

## Known caveats

- Not yet flashed on device at the time of writing; the v1.4 device results
  still stand for the previous branch.
- The version string has a trailing `+` because the tree was dirty while the
  build ran. Cosmetic.
- CRC parity is based on the fork's 9593-symbol check and the `17fa762` fix;
  no stock `Module.symvers` was available here to re-run the comparison.
- Only the 6.6.118 firmware line. The installer refuses 6.6.77 and unknown
  boot images on purpose.
- The WebUI's live sliders and the BBR/CUBIC segment are not persisted; only
  the profile tiles are saved for boot. That is deliberate.
- APEX-Tuner needs a manager with the WebUI exec API (Magisk 27+, KernelSU,
  or NM).

## Rollback

Reflash the v1.4 zip (choose `newbase`) or the stock boot image. Remove the
APEX-Tuner module in the manager if you want the kernel defaults back.
