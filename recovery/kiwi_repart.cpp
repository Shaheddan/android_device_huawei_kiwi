/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "kiwi_repart.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <linux/blkpg.h>

namespace kiwi_repart {

namespace {

constexpr uint64_t kSector = 512;

struct OldPart {
    int num;
    const char* name;
    uint64_t start;
    uint64_t size;    // 0 = up to the last usable sector
};

// kiwi (Honor 5X) as it ships, read from the phone (gpt_primary.bin, 2026-12-08).
constexpr OldPart kOld[] = {
    {22, "cache", 1269760, 524288},
    {23, "cust", 1794048, 1048576},
    {24, "system", 2842624, 5242880},
    {25, "config", 8085504, 1024},
    {26, "userdata", 8093696, 0},
};

constexpr OldPart kNew[] = {
    {22, "cache", 1269760, 262144},       // 128 MiB
    {23, "cust", 1531904, 2048},          // 1 MiB, unused on kiwi
    {24, "system", 1533952, 10485760},    // 5 GiB
    {25, "config", 12019712, 1024},       // same size, FRP data copied over
    {26, "userdata", 12021760, 0},        // 1 MiB aligned, to the end of the disk
};

// Wiped at the start so fs_mgr sees an empty partition and formats it at boot.
constexpr uint64_t kWipeBytes = 1024 * 1024;

uint32_t Crc32(const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

uint32_t Le32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t Le64(const uint8_t* p) {
    return Le32(p) | ((uint64_t)Le32(p + 4) << 32);
}

void Put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = (v >> (8 * i)) & 0xFF;
}

void Put64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (v >> (8 * i)) & 0xFF;
}

bool ReadAt(int fd, uint64_t off, void* buf, size_t len, std::string* err) {
    uint8_t* b = static_cast<uint8_t*>(buf);
    while (len > 0) {
        ssize_t n = pread64(fd, b, len, (off64_t)off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            *err = "read at " + std::to_string(off) + " failed: " + strerror(n < 0 ? errno : EIO);
            return false;
        }
        b += n;
        off += n;
        len -= n;
    }
    return true;
}

bool WriteAt(int fd, uint64_t off, const void* buf, size_t len, std::string* err) {
    const uint8_t* b = static_cast<const uint8_t*>(buf);
    while (len > 0) {
        ssize_t n = pwrite64(fd, b, len, (off64_t)off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            *err = "write at " + std::to_string(off) + " failed: " + strerror(n < 0 ? errno : EIO);
            return false;
        }
        b += n;
        off += n;
        len -= n;
    }
    return true;
}

// A header's CRC is over its own size with the CRC field zeroed.
bool HeaderCrcOk(const uint8_t* h) {
    const uint32_t size = Le32(h + 12);
    if (size < 92 || size > 512) return false;
    uint8_t copy[512];
    memcpy(copy, h, size);
    Put32(copy + 16, 0);
    return Crc32(copy, size) == Le32(h + 16);
}

void FixHeaderCrc(uint8_t* h) {
    const uint32_t size = Le32(h + 12);
    Put32(h + 16, 0);
    Put32(h + 16, Crc32(h, size));
}

uint8_t* Entry(Gpt* g, int num) {
    return g->entries.data() + (size_t)(num - 1) * g->entry_size;
}

const uint8_t* Entry(const Gpt& g, int num) {
    return g.entries.data() + (size_t)(num - 1) * g.entry_size;
}

std::string EntryName(const uint8_t* e) {
    std::string name;
    for (int i = 0; i < 36; i++) {
        const uint16_t c = e[56 + 2 * i] | (e[57 + 2 * i] << 8);
        if (c == 0) break;
        name += c < 128 ? (char)c : '?';
    }
    return name;
}

bool Matches(const Gpt& g, const OldPart* layout, std::string* detail) {
    for (int i = 0; i < 5; i++) {
        const OldPart& p = layout[i];
        if ((uint32_t)p.num > g.num_entries) {
            *detail = "partition " + std::to_string(p.num) + " missing";
            return false;
        }
        const uint8_t* e = Entry(g, p.num);
        const uint64_t start = Le64(e + 32), end = Le64(e + 40);
        const uint64_t want_end = p.size ? p.start + p.size - 1 : g.last_usable;
        const std::string name = EntryName(e);
        if (name != p.name || start != p.start || end != want_end) {
            *detail = "p" + std::to_string(p.num) + " is " + name + " " + std::to_string(start) +
                      "-" + std::to_string(end);
            return false;
        }
    }
    return true;
}

}  // namespace

bool ReadGpt(int fd, Gpt* g, std::string* err) {
    uint8_t* h = g->header;
    if (!ReadAt(fd, kSector, h, kSector, err)) return false;
    if (memcmp(h, "EFI PART", 8) != 0 || !HeaderCrcOk(h)) {
        *err = "no valid primary GPT header";
        return false;
    }
    if (Le64(h + 24) != 1) {
        *err = "primary header not at LBA 1";
        return false;
    }
    g->backup_lba = Le64(h + 32);
    g->last_usable = Le64(h + 48);
    const uint64_t entries_lba = Le64(h + 72);
    g->num_entries = Le32(h + 80);
    g->entry_size = Le32(h + 84);
    if (entries_lba != 2 || g->entry_size != 128 || g->num_entries < 26 || g->num_entries > 128) {
        *err = "unexpected GPT geometry";
        return false;
    }
    g->entries.resize((size_t)g->num_entries * g->entry_size);
    if (!ReadAt(fd, entries_lba * kSector, g->entries.data(), g->entries.size(), err)) return false;
    if (Crc32(g->entries.data(), g->entries.size()) != Le32(h + 88)) {
        *err = "primary GPT entries CRC mismatch";
        return false;
    }

    // The backup must be the same table, or something else has been editing it.
    uint8_t bh[512];
    if (!ReadAt(fd, g->backup_lba * kSector, bh, kSector, err)) return false;
    if (memcmp(bh, "EFI PART", 8) != 0 || !HeaderCrcOk(bh) || Le64(bh + 24) != g->backup_lba ||
        Le32(bh + 80) != g->num_entries || Le32(bh + 84) != g->entry_size ||
        Le32(bh + 88) != Le32(h + 88)) {
        *err = "backup GPT does not match the primary";
        return false;
    }
    g->backup_entries_lba = Le64(bh + 72);
    std::vector<uint8_t> be(g->entries.size());
    if (!ReadAt(fd, g->backup_entries_lba * kSector, be.data(), be.size(), err)) return false;
    if (be != g->entries) {
        *err = "backup GPT entries differ from the primary";
        return false;
    }
    return true;
}

Layout Classify(const Gpt& g, std::string* detail) {
    std::string why_old, why_new;
    if (Matches(g, kNew, &why_new)) return LAYOUT_NEW;
    if (Matches(g, kOld, &why_old)) return LAYOUT_OLD;
    *detail = why_old;
    return LAYOUT_UNKNOWN;
}

std::vector<Part> NewLayout(const Gpt& g) {
    std::vector<Part> parts;
    for (const OldPart& p : kNew) {
        parts.push_back({p.num, p.name, p.start, p.size ? p.size : g.last_usable - p.start + 1});
    }
    return parts;
}

bool Repartition(int fd, std::string* err) {
    Gpt g;
    if (!ReadGpt(fd, &g, err)) return false;
    std::string detail;
    if (Classify(g, &detail) != LAYOUT_OLD) {
        *err = "not the expected partition layout" + (detail.empty() ? "" : ": " + detail);
        return false;
    }
    const std::vector<Part> parts = NewLayout(g);

    // 1. The config (FRP) partition's data goes to its new place first; that place is in
    //    the old /data, which is being given up anyway.
    const OldPart& oldConfig = kOld[3];
    std::vector<uint8_t> config(oldConfig.size * kSector);
    if (!ReadAt(fd, oldConfig.start * kSector, config.data(), config.size(), err)) return false;
    if (!WriteAt(fd, parts[3].start * kSector, config.data(), config.size(), err)) return false;
    std::vector<uint8_t> check(config.size());
    if (!ReadAt(fd, parts[3].start * kSector, check.data(), check.size(), err)) return false;
    if (check != config) {
        *err = "config copy did not read back the same";
        return false;
    }

    // 2. New entries: only the start and end LBAs change.
    for (const Part& p : parts) {
        uint8_t* e = Entry(&g, p.num);
        Put64(e + 32, p.start);
        Put64(e + 40, p.start + p.size - 1);
    }
    const uint32_t entries_crc = Crc32(g.entries.data(), g.entries.size());

    // 3. Backup first: if anything stops between the two writes, the primary (which the
    //    bootloader reads) still describes the old, consistent layout.
    uint8_t bh[512];
    if (!ReadAt(fd, g.backup_lba * kSector, bh, kSector, err)) return false;
    Put32(bh + 88, entries_crc);
    FixHeaderCrc(bh);
    if (!WriteAt(fd, g.backup_entries_lba * kSector, g.entries.data(), g.entries.size(), err)) return false;
    if (!WriteAt(fd, g.backup_lba * kSector, bh, kSector, err)) return false;
    fsync(fd);

    Put32(g.header + 88, entries_crc);
    FixHeaderCrc(g.header);
    if (!WriteAt(fd, 2 * kSector, g.entries.data(), g.entries.size(), err)) return false;
    if (!WriteAt(fd, kSector, g.header, kSector, err)) return false;
    fsync(fd);

    // 4. Empty starts for cache, cust and userdata (formatted at the next boot), and system
    //    (the ROM writes it right after this).
    std::vector<uint8_t> zeros(kWipeBytes, 0);
    for (const Part& p : parts) {
        if (p.num == 25) continue;
        if (!WriteAt(fd, p.start * kSector, zeros.data(), zeros.size(), err)) return false;
    }
    fsync(fd);

    // 5. Read it back the way the bootloader will.
    Gpt again;
    if (!ReadGpt(fd, &again, err)) {
        *err = "new table does not read back: " + *err;
        return false;
    }
    if (Classify(again, &detail) != LAYOUT_NEW) {
        *err = "new table reads back wrong: " + detail;
        return false;
    }
    return true;
}

bool ReloadPartitions(int fd, std::string* err) {
    sync();
    ioctl(fd, BLKFLSBUF, 0);
    if (ioctl(fd, BLKRRPART, 0) == 0) return true;
    const int rr_errno = errno;

    // Something else on the disk is open (BLKRRPART needs all of it idle): swap just the
    // five partitions that moved. They must not be open themselves.
    Gpt g;
    if (!ReadGpt(fd, &g, err)) return false;
    const std::vector<Part> parts = NewLayout(g);
    for (int i = (int)parts.size() - 1; i >= 0; i--) {
        struct blkpg_partition bp;
        memset(&bp, 0, sizeof(bp));
        bp.pno = parts[i].num;
        struct blkpg_ioctl_arg arg;
        memset(&arg, 0, sizeof(arg));
        arg.op = BLKPG_DEL_PARTITION;
        arg.datalen = sizeof(bp);
        arg.data = &bp;
        if (ioctl(fd, BLKPG, &arg) != 0 && errno != ENXIO) {
            *err = std::string("BLKRRPART: ") + strerror(rr_errno) + ", removing p" +
                   std::to_string(parts[i].num) + ": " + strerror(errno);
            return false;
        }
    }
    for (const Part& p : parts) {
        struct blkpg_partition bp;
        memset(&bp, 0, sizeof(bp));
        bp.pno = p.num;
        bp.start = (long long)(p.start * kSector);
        bp.length = (long long)(p.size * kSector);
        strncpy(bp.volname, p.name, sizeof(bp.volname) - 1);
        struct blkpg_ioctl_arg arg;
        memset(&arg, 0, sizeof(arg));
        arg.op = BLKPG_ADD_PARTITION;
        arg.datalen = sizeof(bp);
        arg.data = &bp;
        if (ioctl(fd, BLKPG, &arg) != 0) {
            *err = "adding p" + std::to_string(p.num) + ": " + strerror(errno);
            return false;
        }
    }
    return true;
}

}  // namespace kiwi_repart
