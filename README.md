# Device tree for Huawei Honor 5X (kiwi) — LineageOS 23.2

Unofficial LineageOS 23.2 (Android 16 QPR2) for the Huawei Honor 5X, still
running on the phone's original 3.10 kernel. eBPF, PSI and cgroup v2 are
backported into that kernel, along with the extra system calls and fixes newer
Android needs, and it comes with KernelSU-Next. The ROM is a userdebug build
and runs with SELinux enforcing.

This branch is a work in progress, there is no public release of it yet. The
finished Android 15 port is on the
[`lineage-22.2`](https://github.com/Shaheddan/android_device_huawei_kiwi/tree/lineage-22.2)
branch.

## Device specifications

| Feature | Specification                    |
| ------- | -------------------------------- |
| SoC     | Qualcomm MSM8939 Snapdragon 616  |
| CPU     | 4x1.5 GHz + 4x1.2 GHz Cortex-A53 |
| GPU     | Adreno 405                       |
| Memory  | 2/3 GB RAM                       |
| Display | 5.5" 1080x1920 IPS               |
| Storage | 16 GB (microSD support)          |
| Battery | 3000 mAh                         |
| Kernel  | 3.10 (arm64, non-Treble)         |

## Status

As of 1 January 2027. The first full build (31 December 2026) boots and is in
use on the phone.

**Working**

- Display, touch and hardware rendering
- Wi-Fi and Bluetooth
- Camera (front and back) and flashlight
- Fingerprint
- Sensors, including auto-rotation
- Sending SMS
- Battery level, charging and the charging features below
- MTP, ADB and `adb root`
- SELinux enforcing
- eBPF (traffic accounting), PSI-based low-memory killer

**Broken in that build, fixed here since.** The next build has to confirm
these:

| What didn't work                                       | Fixed in                              |
| ------------------------------------------------------ | ------------------------------------- |
| Incoming calls and SMS                                 | frameworks/opt/telephony 0002         |
| Sound in calls, slow answering and hanging up          | hardware/qcom-caf/msm8916/audio 0005  |
| Wi-Fi hotspot after its first start                    | kernel (prima)                        |
| "Settings isn't responding" in Network & internet      | frameworks/opt/telephony 0003         |
| GPS assistance data (the HAL couldn't make its queues) | sepolicy                              |

**Not tested on 23.2 yet:** GPS, video recording, FM radio, USB tethering,
Bluetooth call audio.

**Known limitations**

- Wi-Fi is 2.4 GHz only.
- The camera service crashed once while closing the camera. It restarts by
  itself.
- The cgroup v2 freezer doesn't exist on 3.10, so Android's cached-app freezer
  is off.

## Extras

- **Battery & charging**: the Android 16 style Battery page with Battery
  health, Charging optimization and Extreme Charging Mode.
  - *Battery health*: a Normal / Reduced status, the capacity and battery
    tips. The phone's fuel gauge can't measure real capacity, so it is an
    estimate from the battery's age and the charge cycles the kernel counts,
    and the page says so.
  - *Charging optimization*: "Limit to N%" charges up to a level and holds it
    there, "Hold current level" stops charging where it is. Both run the phone
    from the charger. Normal charging always comes back when you unplug.
  - *Extreme Charging Mode*: pauses background work that can wait, for a
    faster charge below 50%. Also a quick settings tile.
- **Performance**: speed profiles from Stock to two overclock levels (at your
  own risk; it goes back by itself if the phone restarts within 3 minutes),
  Game Mode with a clock floor while a game is open, zram size and swap to
  storage.
- **Screen colours**: colour and picture adjustment.
- **Dolby Atmos**: profiles, equalizer, headphone correction, sound effects
  and per-app profiles.
- **Lock screen styles**: CaveArt's lock screen clocks and depth effects.
  Settings > Display > Lock screen styles installs what it needs (NeoZygisk
  and Vector) and shows the CaveArt app, which is hidden while it is off. It
  needs the KernelSU-Next manager app, version 3.5.0, opened once.
- **Blur effects**: a switch in Settings > Display, off on a new install.
- **Touch**: glove mode, tap to wake and screen-off gestures.

## What changed from 22.2

- **Boot image**: LineageOS dropped the code that puts a Qualcomm dt.img into
  boot.img. Two patches bring it back, so `mka bacon` makes a zip that can be
  flashed as it is. The build stops if boot.img has no device tree.
- **System partition**: it grows to 5 GB, see
  [Installing](#installing).
- **/metadata** is a tmpfs, since kiwi has no such partition and Android 16
  keeps its feature flags there.
- **Linker**: Android 16 writes a Treble linker config for every device. A
  patch brings back the one for devices without Treble.
- **cgroups**: mounted the way Android 15 did it, as the 3.10 kernel has no
  cgroup v2 cpuset.
- **Touch HAL** moved from HIDL to AIDL.
- **Data folders** of the vendor daemons are made from /system
  (`init.kiwi.data.rc`); vendor init may not do it anymore.
- **Stricter buffer checks**: Android 16 builds native code with
  `_FORTIFY_SOURCE=3`. Old HAL code that passes a wrong size now aborts, which
  is what took the sound out of calls.

### SELinux

The policy was gone through once more for 23.2. It was compiled together with
the platform's and compared with the 22.2 policy, rule by rule, for every
service that runs on kiwi, and each denial logged on the 23.2 builds was
checked against the result:

- The GNSS HAL may create its queues again. /data/misc/location got a label of
  its own on 23.2 and that rule had been left out.
- Files on tracefs have their own labels (kernel). Until then every process
  that started was denied `trace_marker`.
- hostapd may read /dev/rfkill, the video encoder the display properties, and
  SurfaceFlinger the boot animation switch.
- Probes that are harmless are silenced with the reason next to each rule:
  `sepolicy/kiwi_dontaudit.te`, and `sepolicy/private/` for services whose
  types only the platform's own policy can name.

Two denials can still show up. Both come from Android's own rules, and Android
logs them with a bug number: crash_dump may not trace keystore, and
system_server may not signal zygote when an app hangs.

## Platform patches

Android 16 needs changes outside the device tree for this phone: 71 patches in
25 projects, in `patches/lineage-23.2/` (one folder per repository).
`patches/apply-patches.sh` applies them.
[patches/README.md](patches/README.md) has the details and the history of the
port. The main groups:

- **frameworks/av, frameworks/base**: camera HALv1 support (Camera1 API, the
  legacy Camera2 shim and flash control), ported to Android 16 QPR2
- **frameworks/opt/telephony**: SIM activation for the legacy Qualcomm RIL;
  without it incoming calls and SMS never show up
- **hardware/interfaces, packages/modules/Wifi**: Wi-Fi with the old prima
  driver
- **packages/modules/Connectivity**: eBPF programs and map formats this kernel
  can load
- **bionic, frameworks/native, system/core, system/linkerconfig,
  system/memory/libmeminfo**: fallbacks for what the 3.10 kernel doesn't have
- **hardware/qcom-caf (common, msm8916 audio/display/media, wlan)**: the
  msm8916 HALs on Android 16
- **build/make, build/soong, system/tools/mkbootimg**: device tree in
  boot.img, 32-bit cameraserver
- **vendor/qcom/opensource/power**: msm8916 support, performance profiles,
  Game Mode
- **packages/apps/Settings, frameworks/base**: the Battery page, Extreme
  Charging Mode, the blur switch
- **device/qcom/sepolicy-legacy, device/lineage/sepolicy, external/icu,
  vendor/lineage**: adaptations for this hardware

## Building

```
repo init -u https://github.com/LineageOS/android.git -b lineage-23.2 --git-lfs -g default,-pixel-extra
# copy manifests/*.xml from this repository into .repo/local_manifests/
repo sync
bash device/huawei/kiwi/patches/apply-patches.sh lineage-23.2
source build/envsetup.sh
lunch lineage_kiwi-bp4a-userdebug
mka bacon
```

Apply the patches once, on a clean tree.

If you sign with your own keys in `vendor/lineage-priv/keys`, have a
`bluetooth` key there too. Android 16 ties the Bluetooth app's SELinux domain
to that certificate, and with the wrong one Bluetooth doesn't start.

## Installing

Flash the zip from TWRP. Coming from another ROM or another Android version,
wipe data first. An update from one 23.2 build to the next needs no wipe.

### First Android 16 install: repartition

Android 16 needs a 5 GB /system; kiwi ships with 2.5 GB, which also leaves no
room for GApps. The ROM zip checks the partition table first:

- Already on the new layout: it goes straight on.
- On the stock layout: it asks with the volume keys (Up = repartition, Down or
  60 seconds = cancel, nothing changed). Repartitioning **erases /data,
  including internal storage**; the SD card is not touched. /cache becomes
  128 MB, the unused cust partition 1 MB, and /data gets the rest (about 8.8
  GB). Only partitions 22-26 move; their names, numbers and GUIDs stay, and the
  FRP (config) partition's data is copied over. /data is set up at the first
  boot.
- Anything else: it stops without changing anything.

For that first install the zip has to be flashed from the SD card or with ADB
sideload, not from internal storage (which is erased). The repartitioner is in
`recovery/kiwi_repart.cpp` (edify functions in `recovery/recovery_updater.cpp`,
the script step in `releasetools/releasetools.py`).

## Kernel / vendor

- Kernel: [android_kernel_huawei_kiwi](https://github.com/Shaheddan/android_kernel_huawei_kiwi)
  (branch `lineage-23.2`): 3.10.108 with eBPF, PSI, cgroup v2/kernfs,
  FunctionFS AIO (adbd), `IFA_FLAGS` netlink support, `renameat2` and charge
  cycle counting from 22.2. New for 23.2: the BPF options and fixes Android 16
  asks for, `MADV_WIPEONFORK`/`MADV_KEEPONFORK`, reading version 30 SELinux
  policies, per-file labels on tracefs, KernelSU-Next (matches manager 3.5.0,
  older managers ask for an older kernel), and the hotspot fix.
- Vendor: [proprietary_vendor_huawei_kiwi](https://github.com/Shaheddan/proprietary_vendor_huawei_kiwi)
  (branch `lineage-23.2`), with the shims patched into the blobs.
- SELinux: [android_device_qcom_sepolicy-legacy](https://github.com/Shaheddan/android_device_qcom_sepolicy-legacy)
  (branch `lineage-23.2`).

## Credits

- LineageOS team (kiwi and msm8916 platform work)
- acroreiser, whose LeEco Le 2 (s2) 3.10 kernel and device trees were the
  main reference for this kernel's backports and for Android 14 to 16
- KernelSU-Next, NeoZygisk, Vector and CaveArt, for the lock screen styles
- The HTC One A9 (hiae) tree, used as a boot reference
- TipzTeam, for the msm8916 sepolicy-legacy tree this port's SELinux policy
  is built on
- niclimcy's wt88047x trees and the cyanogen/Motorola msm8916-common trees,
  used as references in earlier versions of this port
