# Platform patches for kiwi (Honor 5X)

One set per LineageOS branch (`lineage-23.2`, `lineage-22.2`, `lineage-21`,
`lineage-20`); `apply-patches.sh` uses `lineage-23.2` unless told otherwise.

Changes kiwi needs outside the device tree: camera HALv1 support (frameworks/av,
frameworks/base), legacy RIL SIM activation (frameworks/opt/telephony), Wi-Fi
WPA3 transition handling (packages/modules/Wifi), the HWUI surface-stats freeze
fix, and the 3.10-kernel eBPF/network adaptations.

1. Put the files from `manifests/` into `.repo/local_manifests/` and `repo sync`.
2. From the top of the tree: `bash device/huawei/kiwi/patches/apply-patches.sh`
3. `source build/envsetup.sh && lunch lineage_kiwi-bp4a-userdebug && mka bacon`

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

The 23.2 series contains 71 patches across 25 projects. Apply it once to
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
The denials logged on the phone until 1 January 2027 have been worked through,
the main README lists what came out of it.

### Blur

Settings > Display > Blur effects turns blur on (packages/apps/Settings 0004,
the switch from the Galaxy A builds). It is off on a new install:
`ro.sf.blurs_off_by_default` in system.prop makes WindowManager store "off"
on the first boot (frameworks/base 0010). Not tested on the phone yet.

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

WF6 added the third `system/core` patch to get past the missing blkio
controller. It had no effect on the phone: the kernel reports a 4.9
release to init, the patch only accepted 3.10 and 5.4, and netd kept
aborting because cgroup2 was never mounted. The fourth patch replaces it.

The next tests ran small changes on top of the installed WF6 build:

- With the cgroup setup fixed, cgroup2 is mounted and netd starts.
  system_server then stopped because Gatekeeper was missing. Android 16
  writes a Treble linker config for every device, so the vendor blobs
  couldn't find the libraries in /system/lib.
- With the non-Treble linker config back, Gatekeeper, the RIL, qseecomd,
  netmgrd and the camera daemon run and system_server starts all of its
  services. It stops in systemReady because the RANGING permission isn't
  defined. That permission sits behind a feature flag, and kiwi had no
  /metadata folder to keep the flags in.
- With a tmpfs on /metadata, Android 16 finished booting for the first time
  (sys.boot_completed after 73 seconds). The screen stayed black: the odm
  policy files under /system/vendor/odm had the label vendor_file,
  PackageManager couldn't read odm_mac_permissions.xml and dropped all
  signature rules, so System UI, Settings, Phone and Bluetooth crashed.
- With those labels corrected the phone boots to a working screen.

Still broken in that build, and what was found:

- Battery at 0%: init starts vm_bms in the bootstrap mount namespace and
  keeps it there, and the test only replaced the linker config of the default
  one. Started by hand in the default namespace, vm_bms brought the level
  back from 0% to 42%. system/linkerconfig 0001 covers both namespaces.
- Wi-Fi: hardware/interfaces 0002 (the HAL lost the chip mode it had just
  configured, so wlan0 was never handed to the framework).
- Bluetooth: Android 16 takes the certificate for the Bluetooth domain from
  the public test keys, but a ROM signed with private keys signs
  Bluetooth.apk with the private one. device.mk points both to the same
  folder when vendor/lineage-priv/keys has a Bluetooth key.
- Settings > Battery: packages/apps/Settings 0003 (null health interface).
- Android restarted while showing a "keeps stopping" dialog: frameworks/base
  0009 (hwui drew to a GL surface that wasn't there).
- No mobile network after such a restart: the radio wrapper needs a fresh
  rild. init.target.rc restarts it together with the wrapper.
- qsee, ipa, display, location, camera and perfd had no folders on /data.
  They are made by init.kiwi.data.rc in /system/etc/init now.

- CaveArt did nothing: NeoZygisk.zip and Vector.zip were installed under other
  names and init killed the setup before it got to them. caveart/setup.sh does
  the whole setup now. Tried on the phone: both modules run on the 3.10 kernel
  and CaveArt loads into System UI.
- The CaveArt app stayed empty: this APK has no wallpapers in it, so it only
  lists a copy of the one that is set, and the default wallpaper has no file to
  copy. KiwiParts sets the default as a normal wallpaper when CaveArt is on.
- Internal storage "Can't load content" in the file manager, seen once in the
  session after such a restart of Android. The storage service couldn't end its
  old FUSE session. After a normal restart it worked. Most likely gone together
  with the restarts (frameworks/base 0009).

The first full build with the whole set (31 December 2026) installs over WF6
without a wipe and boots. Four things didn't work in it. All of them are fixed
now, the next build has to confirm it:

- Calls and SMS didn't come in. The RIL needs the SIM activation from
  frameworks/opt/telephony 0001, but Android 16 emptied the method that sends
  it (RadioSimProxy.setUiccSubscription), so the request sat in the queue
  without ever leaving the phone app. 0002 puts it back. Sending the same
  request by hand on that build made the phone ring and brought the SMS in.
- No sound in a call in either direction, and answering or hanging up took
  seconds to show. Not related to the SIM activation: the audio HAL aborted
  every time rild asked it for the call states, because of a wrong buffer size
  that only _FORTIFY_SOURCE=3 (new in Android 16) complains about. See
  hardware/qcom-caf/msm8916/audio 0005. The HAL never lived long enough to
  open the voice path, so that part is still untested on 23.2.
- The hotspot worked once per boot. The Wi-Fi driver kept its SoftAP mode over
  a reload and made softap.0 instead of wlan0. Fixed in the kernel ("prima: do
  not carry SoftAP mode over to the next driver start").
- "Settings isn't responding" after opening Network & internet. kiwi has no
  IRadioConfig HAL, and each question about the radio's capabilities waited 2
  seconds for it, three times per visit. See frameworks/opt/telephony 0003.

If something else built from source starts to abort with "FORTIFY: ... prevented
N-byte write into M-byte buffer", look for a size that is larger than the space
left, even if the text itself is short enough.

### Legacy boot images

kiwi's bootloader takes the device trees from a Qualcomm dt.img (QCDT) inside
boot.img. LineageOS 23.0 dropped the code that puts it there, so the first
23.2 builds had a boot.img that couldn't boot. Two patches bring it back:
build/make 0003 (boot.img, recovery.img and the OTA) and system/tools/mkbootimg
0001 (`--dt`). `mka bacon` makes a zip that can be flashed as it is, and
releasetools.py stops the build when boot.img has no device tree.

Checked against the image that was put together by hand for the first boots:
dt.img from the 23.2 kernel is the same file (276 entries, 46 device trees)
and boot.img is packed the same way. The build of 31 December boots with it.

`tools/kiwi_legacy_boot.py` is only needed for images that were made without
these patches, and to put another kernel into the TWRP image:

```sh
python3 device/huawei/kiwi/tools/kiwi_legacy_boot.py twrp kiwi_twrp_original.img "$WF1_OBJ" twrp-kiwi.img
```
