/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <stdint.h>

#include <string>
#include <vector>

/*
 * kiwi's repartitioner: grows /system from 2.5 GB to 5 GB for Android 16 and newer, taking
 * the room from /cache (256 -> 128 MB), the unused cust partition (512 -> 1 MB) and /data.
 * Only partitions 22-26 move; their numbers, names, GUIDs and attributes stay, so the
 * bootloader and every by-name path keep working.
 *
 *   #   name      old start  old size    new start  new size
 *   22  cache       1269760    524288      1269760    262144
 *   23  cust        1794048   1048576      1531904      2048
 *   24  system      2842624   5242880      1533952  10485760   (5 GiB)
 *   25  config      8085504      1024     12019712      1024   (FRP data, copied over)
 *   26  userdata    8093696  rest of disk 12021760  rest of disk
 *
 * Sectors are 512 bytes. The core works on any file descriptor of the whole disk, so it is
 * tested on a copy of kiwi's real partition table on a PC before it ever runs on a phone.
 */
namespace kiwi_repart {

enum Layout { LAYOUT_UNKNOWN, LAYOUT_OLD, LAYOUT_NEW };

struct Gpt {
    uint8_t header[512];               // primary header (LBA 1)
    std::vector<uint8_t> entries;      // entry array, num_entries * entry_size bytes
    uint64_t last_usable;
    uint64_t backup_lba;               // backup header
    uint64_t backup_entries_lba;
    uint32_t num_entries;
    uint32_t entry_size;
};

/** Reads and checks the primary GPT and its backup (CRCs, sizes, the two must agree). */
bool ReadGpt(int fd, Gpt* gpt, std::string* err);

/** Old layout, new layout, or anything else (then nothing may be changed). */
Layout Classify(const Gpt& gpt, std::string* detail);

/**
 * Moves partitions 22-26 from the old layout to the new one on the disk behind fd:
 * copies the config (FRP) partition to its new place, writes the backup and then the
 * primary GPT, and wipes the start of the new cache, cust and userdata partitions so
 * Android formats them at the next boot (fstab "formattable"). Refuses anything but the
 * old layout. The kernel's own partition table is not touched here; see ReloadPartitions.
 */
bool Repartition(int fd, std::string* err);

/** Has the kernel take the new table: BLKRRPART, or BLKPG for partitions 22-26 if busy. */
bool ReloadPartitions(int fd, std::string* err);

/** {number, name, start, size} of partitions 22-26 in the new layout for this disk. */
struct Part {
    int num;
    const char* name;
    uint64_t start;
    uint64_t size;
};
std::vector<Part> NewLayout(const Gpt& gpt);

}  // namespace kiwi_repart
