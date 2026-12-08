# Device tree for Huawei Honor 5X (kiwi) — LineageOS 22.2

Unofficial LineageOS 22.2 (Android 15) for the Huawei Honor 5X, still running
on the phone's original 3.10 kernel. eBPF, PSI and cgroup v2 are backported
into that kernel, along with the few extra system calls and fixes newer
Android needs. The ROM is a userdebug build and runs with SELinux enforcing.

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

**Working**

- Calls, SMS send and receive, mobile data
- Wi-Fi
- Bluetooth
- Camera (front and back) and flashlight
- Fingerprint (enrol and unlock)
- Sensors, including auto-rotation
- Battery level, charging, bypass charging and battery health
- MTP, ADB and `adb root`
- SELinux enforcing
- eBPF (traffic accounting), PSI-based low-memory killer

**Not tested yet:** video recording, GPS, FM radio, Wi-Fi hotspot / USB
tethering, Bluetooth call audio.

**Known limitations**

- Wi-Fi is 2.4 GHz only.
- On 21 the phone couldn't join a Google Pixel 7's hotspot (not retested on
  22.2). Other phones' hotspots work.
- The cgroup v2 freezer doesn't exist on 3.10, so Android's cached-app
  freezer is off.

## Extras

- **Battery health** (KiwiParts): Settings → Battery → Battery health. A
  Pixel-style page with a Normal / Reduced status, a Battery capacity card
  and battery tips. The phone's fuel gauge can't measure real capacity, so
  the capacity is an estimate from the battery's age and the charge cycles
  the kernel now counts, and the page says so.
- **Charging optimization** (inside Battery health): the bypass charging from
  earlier versions, redesigned for Android 15. "Limit to N%" charges up to a
  level and holds it there, "Hold current level" stops charging where it is.
  It uses the BQ24296 charger's charge-disable path (`factory_diag` sysfs
  node), and normal charging always comes back when you unplug.
- **Smoothness**: all cores stay online while the screen is on and get parked
  when it turns off (power HAL), and the eMMC uses the CFQ I/O scheduler.

## What changed from 21 (device tree)

- Shims: the 22.2 linker no longer supports `TARGET_LD_SHIM_LIBS`, so the
  shims are now patched into the blobs themselves as `DT_NEEDED` entries (in
  the vendor repo). Without that, fingerprint, camera, sensors and Bluetooth
  don't work.
- Camera: the legacy HIDL camera device and provider now live in this tree,
  and the HALv1 framework patches are ported to Android 15 QPR2.
  cameraserver still comes from the 32-bit side.
- Bluetooth: libbt-vendor gets its own Soong namespace.
- OTA: non-A/B is set explicitly (`AB_OTA_UPDATER := false`).
- SELinux: the vendor init triggers on platform service states are gone
  (Android 15 hides those from vendor init), and the compass calibration file
  can be created after a clean flash.
- Battery: the kernel counts charge cycles in the vm-bms and reports them
  through the charger's `cycle_count`, which Battery health uses.

## Platform patches

Android 15 needs changes outside the device tree for this phone. They're in
`patches/lineage-22.2/` (one folder per repository) and get applied with
`patches/apply-patches.sh lineage-22.2`:

- **frameworks/av, frameworks/base**: camera HALv1 support (Camera1 API, the
  legacy Camera2 shim and flash control), ported to Android 15 QPR2
- **frameworks/opt/telephony**: SIM activation for the legacy Qualcomm RIL
  (`ro.telephony.ril.config=simactivation`); without it incoming calls,
  incoming SMS and call state never show up
- **packages/modules/Wifi**: ignore WPA3 "transition disable" when the driver
  has no SAE support
- **build/make, build/soong**: the release ART runtime option, 32-bit
  cameraserver, and keeping library folders out of Soong's generated
  filesystems
- **hardware/qcom-caf (common, msm8916 audio/display/media, wlan),
  hardware/interfaces**: build fixes for the msm8916 HALs on Android 15
- **vendor/qcom/opensource/power**: msm8916 support and core parking on
  screen off
- **system/core, external/icu, vendor/lineage, device/lineage/sepolicy**:
  adaptations for the 3.10 kernel and this hardware

## Building

```
repo init -u https://github.com/LineageOS/android.git -b lineage-22.2 --git-lfs -g default,-pixel-extra
# copy manifests/*.xml from this repository into .repo/local_manifests/
repo sync
bash device/huawei/kiwi/patches/apply-patches.sh lineage-22.2
source build/envsetup.sh
lunch lineage_kiwi-bp1a-userdebug
mka bacon
```

## Installing

Flash the zip from TWRP. Coming from another ROM or another Android version,
wipe data first. If you use Magisk, flash it again after every ROM update,
since the update replaces the patched boot image.

### First Android 16 install: repartition

Android 16 (lineage-23.2) needs a 5 GB /system; kiwi ships with 2.5 GB, which
also leaves no room for GApps. The ROM zip checks the partition table first:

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
  (branch `lineage-22.2`): 3.10.108 with eBPF, PSI, cgroup v2/kernfs,
  FunctionFS AIO (adbd) and `IFA_FLAGS` netlink support backported,
  `renameat2` with `RENAME_NOREPLACE`, per-file SELinux labels on bpffs, the
  FunctionFS AIO cancel fix that makes `adb root` reconnect, and for 22.2
  charge cycle counting in the vm-bms.
- Vendor: [proprietary_vendor_huawei_kiwi](https://github.com/Shaheddan/proprietary_vendor_huawei_kiwi)
  (branch `lineage-22.2`), with the shims patched into the blobs.
- SELinux: [android_device_qcom_sepolicy-legacy](https://github.com/Shaheddan/android_device_qcom_sepolicy-legacy)
  (branch `lineage-22.2`).

## Credits

- LineageOS team (kiwi and msm8916 platform work)
- acroreiser, whose LeEco Le 2 (s2) 3.10 kernel and device trees were the
  main reference for this kernel's backports and for Android 14 and 15
- The HTC One A9 (hiae) tree, used as a boot reference
- TipzTeam, for the msm8916 sepolicy-legacy tree this port's SELinux policy
  is built on
- niclimcy's wt88047x trees and the cyanogen/Motorola msm8916-common trees,
  used as references in earlier versions of this port
