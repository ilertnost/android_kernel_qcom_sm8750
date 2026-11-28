# APEX-Foundry v1.5

- Kernel: **6.6.163** — AOSP `android15-6.6-lts` merge (6.6.144 -> 6.6.163),
  taken from `ampereforest/android_kernel_qcom_sm8750` commit `63e4023`.
- Device: Xiaomi 15 (`dada`, SM8750).
- Firmware line: **6.6.118 only** (`newbase`). The 6.6.77 (`oldbase`) build is
  not shipped.
- Root: KernelSU main `cfc60f8d` (`KSU_VERSION=32736`), SUSFS **v2.4.0**
  (`f98f082`, with the priority UID filter). NoMount is in-tree but disabled.
- Scheduler: BORE on, with the `sysctl_sched_base_slice` GKI CRC parity fix.
- Toolchain: clang r614150 (23.0.1), ThinLTO, plain `gki_defconfig`.
- Build: 2026-11-28, 5m14s on 16 threads, `make Image` (no modules built).

## Artifacts

| File | Size | SHA-256 |
|---|---|---|
| `APEX-Foundry_v1.5.zip` | 19 067 731 B | `b4744a0c1a1b493e083434180ea22a3df356d0425aa5fb795079a67fb8e325a8` |
| `Image` | 38 390 272 B | `ad714b289a5c4ac88072c6b61d1e142119ab7fd09d368d0d4d3013f4fce141ad` |

## Install

1. Boot TWRP and install `APEX-Foundry_v1.5.zip`.
2. The installer reads the kernel currently in the boot image:
   - stock `6.6.118`, or an APEX build tagged `-v1.x-newbase` / `-v1.5` -> flash;
   - `6.6.77` / `oldbase` -> abort;
   - anything else (including the 6.6.144 OSS-module ROM) -> abort.
3. No modules are flashed; the stock vendor modules are kept.

## Test checklist

1. `uname -r` -> `6.6.163-4k-APEX-Foundry-v1.5+` (the trailing `+` is the
   dirty-tree marker; harmless).
2. `dmesg | grep -i "KernelSU version"` -> `32736`.
3. `dmesg | grep -i "susfs is initialized"` -> `v2.4.0`.
4. `dmesg | grep -iE "disagrees about version|version magic"` -> empty; all
   stock modules load (`lsmod` sane, no `-ENOEXEC`).
5. BORE: `cat /proc/sys/kernel/sched_bore` -> `1`,
   `cat /proc/sys/kernel/sched_base_slice` -> `4000000` (4 ms; the BORE
   minimum slice is 2 ms, rounded up to one 250 Hz tick). BORE-Tweaker should
   see the kernel.
6. SUSFS: the manager app reports v2.4.0; the SUSFS logs appear.
7. Hardware: display/touch, audio (speaker/mic), Wi-Fi, Bluetooth, cellular
   data/calls, camera, wired/wireless charging, USB/MTP, fingerprint.
8. I/O: ADIOS is the default I/O scheduler; NTsync and the memfd shim are
   present.
9. Reboot twice (cold boot) to catch early crashes.

## Known caveats

- Not yet flashed on device at the time of writing; the v1.4 device results
  still stand for the previous branch.
- The version string has a trailing `+` because the tree was dirty while the
  build ran (the documentation commit landed during the build). Cosmetic.
- CRC parity is based on the fork's 9593-symbol check and the `17fa762` fix;
  no stock `Module.symvers` was available here to re-run the comparison.
- Only the 6.6.118 firmware line. The installer refuses 6.6.77 and unknown
  boot images on purpose.

## Rollback

Reflash the v1.4 zip (choose `newbase`) or the stock boot image.
