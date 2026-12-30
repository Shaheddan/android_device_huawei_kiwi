# Platform patches for kiwi (Honor 5X)

One set per LineageOS branch (`lineage-23.2`, `lineage-22.2`, `lineage-21`,
`lineage-20`); `apply-patches.sh` uses `lineage-23.2` unless told otherwise.

Changes kiwi needs outside the device tree: camera HALv1 support (frameworks/av,
frameworks/base), legacy RIL SIM activation (frameworks/opt/telephony), Wi-Fi
WPA3 transition handling (packages/modules/Wifi), the HWUI surface-stats freeze
fix, and the 3.10-kernel eBPF/network adaptations.

1. Put the files from `manifests/` into `.repo/local_manifests/` and `repo sync`.
2. From the top of the tree: `bash device/huawei/kiwi/patches/apply-patches.sh`
3. `source build/envsetup.sh && lunch lineage_kiwi-userdebug && mka bacon`

Kernel: https://github.com/Shaheddan/android_kernel_huawei_kiwi (lineage-23.2)
Vendor: https://github.com/Shaheddan/proprietary_vendor_huawei_kiwi (lineage-23.2)

## lineage-23.2 (Android 16 QPR2)

The 22.2 set carried over. What had to change for 23.2:

- frameworks/av: Android 16 QPR2 swapped the camera clients' rotation
  override for a CameraCompatibilityInfo and dropped supportsCameraApi(),
  which CameraManager needs to send HALv1 devices through the legacy shim
  (0007 ports the HALv1 client and brings it back).
- frameworks/base: the legacy shim follows the same change and stubs the
  new ICameraDeviceUser.startStreaming() (0004).
- vendor/qcom/opensource/power: the power HAL is built from Android.bp now,
  so power-8916.c is picked through the board platform select.
- hardware/qcom-caf/wlan: wcnss_service moved to Android.bp; the WCNSS_QMI
  fix moved with it.
- build/soong: fsgen keeps the partition prefix in destDir, so the library
  check strips it first.
- frameworks/base 0006-0007 and packages/apps/Settings: the Galaxy phones'
  Android 16 Battery page (Battery and Charging groups, Battery health,
  Charging optimization and Extreme Charging Mode entries that open
  KiwiParts' pages) and Extreme Charging Mode (lock screen text, jobs that
  can wait held while kiwi_extreme_charging is 1), renamed for kiwi.

### Kiwi Android 16 build fixes

The 23.2 series contains 55 patches across 20 projects. Apply it once to
a clean, synced 23.2 tree using the helper above. The target used for the
December 29 build was `lineage_kiwi-bp4a-userdebug`.

- The last two camera patches update the HAL1 torch preview in frameworks/av
  and Surface construction in frameworks/base.
- The display patch provides the legacy CAF header to msm8916 consumers.
- The Kiwi SELinux patch applies to device/qcom/sepolicy-legacy. It splits
  labels for paths on different partitions and updates the related transitions.
  The shared repository stays unchanged for other devices.

The device tree includes the QCamera changes, the CaveArt prebuilt check
and the two HIDL defaults in the device framework matrix. Run
`m sepolicy_test check-vintf-all` to check the resulting userdebug build.
Boot, hardware behavior and runtime SELinux denials still need device tests.

### Android 16 boot work in progress

The kernel branch includes WIPEONFORK and KEEPONFORK for Bionic. The
fork probe passed in TWRP. The SELinux reader recognizes NLMSG records
in version 30 policy. It keeps the legacy netlink checks and does not
implement new per-message extended permission enforcement.

WF3 labels vendor libui for the in-process graphics HAL and limits the
cache formatting rule to e2fs and the cache block device. The Connectivity
patch selects the legacy BPF path only on kiwi when the reported kernel
release starts with 5.4.300-3.10.108-eureka-next. The targeted checks for
sepolicy_test and com.android.tethering passed. A full boot remains unverified.

WF4 labels vendor libbinder and selects the 4.19 program variants for
`offload.o` on the same Kiwi kernel. The phone still rebooted at the Honor
logo before the boot animation.

WF5 labels the vendor graphics allocator 2.0, 3.0 and 4.0 libraries for
both ABIs. BoardConfig enables `kiwi_netd.legacy_skb_stats` for `netd.o`.
The stats code uses the older packet accounting path without reading
unsupported socket and GSO fields. The 25Q2 network checks stay in place.

Apply all three Connectivity patches in order on a fresh checkout. The
WF5 SELinux and Tethering targets passed. The packaged ingress and egress
stats programs passed the instruction checks. WF5 reached the boot
animation on the phone but did not complete boot before a manual restart.

WF6 adds the third `system/core` patch. On Kiwi's 3.10.108 eureka-next
kernel it tolerates ENOENT for the missing blkio controller and retries
a rejected cpuset mount with `noprefix`. A failed retry still follows
normal error handling. These changes aim to let init reach cgroup2 setup.

The init and libprocessgroup_setup targets built. The first binary check
could not find the full cpuset option string. The mount behavior and boot
still need testing on the phone.

### Legacy boot images

The December 29 build omitted the legacy Qualcomm DT table. Do not flash
the unmodified output. The manual helper creates a new image and leaves
the input and OTA untouched. It does not automate build integration or
produce a signed update. Use the boot.img extracted from the intended OTA
and the kernel output directory containing Image, dtc and all 46 Kiwi DTBs.
Run from the Android source root with Python 3 and host GCC.

```sh
python3 device/huawei/kiwi/tools/kiwi_legacy_boot.py boot boot.img "$KOBJ" boot-kiwi.img
```

The boot path checks the packed QCDT v2 table against the known 276-entry
table. A different table needs review. The separate twrp mode accepts only
the original 64 MiB recovery dump used for this port. It retains the recovery
DT and ramdisk and omits the unused partition tail. Use the WF1 kernel output
to reproduce the tested recovery. The WF2 kernel was tested for Android boot.

```sh
python3 device/huawei/kiwi/tools/kiwi_legacy_boot.py twrp kiwi_twrp_original.img "$WF1_OBJ" twrp-kiwi.img
```
