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

The 23.2 series contains 51 patches across 19 projects. Apply it once to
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
