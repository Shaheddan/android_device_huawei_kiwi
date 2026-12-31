# Copyright (C) 2016 The CyanogenMod Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import re
import struct

def FullOTA_Assertions(info):
  CheckBootImage(info)
  AddTrustZoneAssertion(info, info.input_zip)

def FullOTA_InstallBegin(info):
  AddRepartition(info)

def IncrementalOTA_Assertions(info):
  AddTrustZoneAssertion(info, info.input_zip)

# kiwi's bootloader reads the device tree from the old Qualcomm field of boot.img and can't
# start a kernel without it. The build only fills that field with the build/make and mkbootimg
# patches from patches/lineage-23.2, so stop here instead of making a zip that doesn't boot.
def CheckBootImage(info):
  # Not at the top: the release tools ignore this whole file when an import fails.
  import common
  boot = common.GetBootableImage("boot.img", "boot.img", info.input_tmp, "BOOT").data
  kernel, _, ramdisk, _, second, _, _, page, dt = struct.unpack_from("<9I", boot, 8)
  pages = 1 + sum((size + page - 1) // page for size in (kernel, ramdisk, second))
  if dt < 12 or boot[pages * page:pages * page + 4] != b"QCDT":
    raise common.ExternalError(
        "boot.img has no device tree, kiwi can't boot it. Are the patches in "
        "device/huawei/kiwi/patches applied?")
  print("boot.img: device tree with %d entries, %d bytes" %
        (struct.unpack_from("<I", boot, pages * page + 8)[0], dt))

def AddTrustZoneAssertion(info, input_zip):
  android_info = info.input_zip.read("OTA/android-info.txt").decode("utf-8")
  m = re.search(r'require\s+version-trustzone\s*=\s*(\S+)', android_info)
  if m:
    versions = m.group(1).split('|')
    if len(versions) and '*' not in versions:
      cmd = 'assert(kiwi.verify_trustzone(' + ','.join(['"%s"' % tz for tz in versions]) + ') == "1");'
      info.script.AppendExtra(cmd)

# Android 16 needs a 5 GB /system; kiwi ships with 2.5 GB. A phone still on the stock
# layout is repartitioned (after asking with the volume keys) before anything is written;
# one already on the new layout goes straight on. See recovery/kiwi_repart.h.
REPARTITION = """ui_print(" ");
ui_print("Checking the partition layout...");
ifelse(kiwi.partition_layout() == "new",
  ui_print("Partitions are already set up for Android 16 (5 GB /system)."),
  (
    kiwi.partition_layout() == "old" || abort("E3001: This phone's partition table is not the one kiwi ships with. Nothing was changed.");
    kiwi.repartition_blocker() == "" || abort("E3002: For the first Android 16 install the ROM zip can't be on internal storage, because the repartition erases it. Copy the zip to the SD card (or use ADB sideload) and flash it from there. Nothing was changed.");
    ui_print(" ");
    ui_print("Android 16 needs a bigger /system:");
    ui_print("5 GB instead of 2.5 GB.");
    ui_print(" ");
    ui_print("Repartitioning ERASES ALL DATA on the phone,");
    ui_print("including internal storage (photos, downloads).");
    ui_print("The SD card is not touched. Back up first!");
    ui_print(" ");
    ui_print("Volume UP   = repartition and erase");
    ui_print("Volume DOWN = cancel, nothing changes");
    ui_print("(cancels by itself after 60 seconds)");
    kiwi.volume_key("60") == "up" || abort("Cancelled: nothing was changed.");
    ui_print("Repartitioning...");
    kiwi.repartition();
    ui_print("Done: /system 5 GB, /cache 128 MB.");
    ui_print("/data is empty; it is set up at the first boot.");
    ui_print(" ")
  ));
"""

def AddRepartition(info):
  info.script.AppendExtra(REPARTITION)

