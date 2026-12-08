/*
 * Copyright (C) 2015-2016, The CyanogenMod Project
 * Copyright (C) 2017 The LineageOS Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <set>
#include <string>
#include <vector>

#include "edify/expr.h"
#include "otautil/error_code.h"
#include "updater/install.h"

#include "kiwi_repart.h"

#define MAX(a, b) (((a) > (b)) ? (a) : (b))

#define ALPHABET_LEN 256
#define KB 1024

#define TZ_PART_PATH "/dev/block/bootdevice/by-name/tz"
#define TZ_VER_STR "QC_IMAGE_VERSION_STRING="
#define TZ_VER_STR_LEN 24
#define TZ_VER_BUF_LEN 255
#define TZ_SZ 500 * KB    /* MMAP 500K of TZ, TZ partition is 500K */

/* Boyer-Moore string search implementation from Wikipedia */

/* Return longest suffix length of suffix ending at str[p] */
static int max_suffix_len(const char *str, size_t str_len, size_t p) {
    uint32_t i;

    for (i = 0; (str[p - i] == str[str_len - 1 - i]) && (i < p); ) {
        i++;
    }

    return i;
}

/* Generate table of distance between last character of pat and rightmost
 * occurrence of character c in pat
 */
static void bm_make_delta1(int *delta1, const char *pat, size_t pat_len) {
    uint32_t i;
    for (i = 0; i < ALPHABET_LEN; i++) {
        delta1[i] = pat_len;
    }
    for (i = 0; i < pat_len - 1; i++) {
        uint8_t idx = (uint8_t) pat[i];
        delta1[idx] = pat_len - 1 - i;
    }
}

/* Generate table of next possible full match from mismatch at pat[p] */
static void bm_make_delta2(int *delta2, const char *pat, size_t pat_len) {
    int p;
    uint32_t last_prefix = pat_len - 1;

    for (p = pat_len - 1; p >= 0; p--) {
        /* Compare whether pat[p-pat_len] is suffix of pat */
        if (strncmp(pat + p, pat, pat_len - p) == 0) {
            last_prefix = p + 1;
        }
        delta2[p] = last_prefix + (pat_len - 1 - p);
    }

    for (p = 0; p < (int) pat_len - 1; p++) {
        /* Get longest suffix of pattern ending on character pat[p] */
        int suf_len = max_suffix_len(pat, pat_len, p);
        if (pat[p - suf_len] != pat[pat_len - 1 - suf_len]) {
            delta2[pat_len - 1 - suf_len] = pat_len - 1 - p + suf_len;
        }
    }
}

static char * bm_search(const char *str, size_t str_len, const char *pat,
        size_t pat_len) {
    int delta1[ALPHABET_LEN];
    int delta2[pat_len];
    int i;

    bm_make_delta1(delta1, pat, pat_len);
    bm_make_delta2(delta2, pat, pat_len);

    if (pat_len == 0) {
        return (char *) str;
    }

    i = pat_len - 1;
    while (i < (int) str_len) {
        int j = pat_len - 1;
        while (j >= 0 && (str[i] == pat[j])) {
            i--;
            j--;
        }
        if (j < 0) {
            return (char *) (str + i + 1);
        }
        i += MAX(delta1[(uint8_t) str[i]], delta2[j]);
    }

    return NULL;
}

static int get_tz_version(char *ver_str, size_t len) {
    int ret = 0;
    int fd;
    char *tz_data = NULL;
    char *offset = NULL;

    fd = open(TZ_PART_PATH, O_RDONLY);
    if (fd < 0) {
        ret = errno;
        goto err_ret;
    }

    tz_data = (char *) mmap(NULL, TZ_SZ, PROT_READ, MAP_PRIVATE, fd, 0);
    if (tz_data == (char *)-1) {
        ret = errno;
        goto err_fd_close;
    }

    /* Do Boyer-Moore search across TZ data */
    offset = bm_search(tz_data, TZ_SZ, TZ_VER_STR, TZ_VER_STR_LEN);
    if (offset != NULL) {
        strncpy(ver_str, offset + TZ_VER_STR_LEN, len);
    } else {
        ret = -ENOENT;
    }

    munmap(tz_data, TZ_SZ);
err_fd_close:
    close(fd);
err_ret:
    return ret;
}

/* verify_trustzone("TZ_VERSION", "TZ_VERSION", ...) */
Value* VerifyTrustZoneFn(const char* name, State* state,
                     const std::vector<std::unique_ptr<Expr>>& argv) {
    char current_tz_version[TZ_VER_BUF_LEN];
    char *tz_version;
    int ret;

    ret = get_tz_version(current_tz_version, TZ_VER_BUF_LEN);
    if (ret) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() failed to read current TZ version: %d",
                name, ret);
    }

    std::vector<std::string> args;
    if (!ReadArgs(state, argv, &args)) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() error parsing arguments", name);
    }

    for (auto& tz_version : args) {
        if (tz_version == current_tz_version) {
            ret = 1;
            break;
        }
    }

    return StringValue(strdup(ret ? "1" : "0"));
}

/* ---- Repartitioner (see kiwi_repart.h) ---------------------------------------------- */

#define USERDATA_PATH "/dev/block/bootdevice/by-name/userdata"

/* The whole eMMC behind userdata: "/dev/block/mmcblk0p26" -> "/dev/block/mmcblk0". */
static bool disk_path(std::string* disk, std::string* err) {
    char real[PATH_MAX];
    if (!realpath(USERDATA_PATH, real)) {
        *err = std::string("cannot resolve " USERDATA_PATH ": ") + strerror(errno);
        return false;
    }
    std::string p(real);
    const size_t at = p.rfind("p26");
    if (at == std::string::npos || at + 3 != p.size()) {
        *err = "userdata is " + p + ", not partition 26";
        return false;
    }
    *disk = p.substr(0, at);
    return true;
}

/* Device numbers of partitions 22-26, the ones that move. */
static std::set<dev_t> moving_devs(const std::string& disk) {
    std::set<dev_t> devs;
    for (int n = 22; n <= 26; n++) {
        struct stat st;
        if (stat((disk + "p" + std::to_string(n)).c_str(), &st) == 0 && S_ISBLK(st.st_mode)) {
            devs.insert(st.st_rdev);
        }
    }
    return devs;
}

/* kiwi.partition_layout(): "old", "new" or "unknown". */
Value* PartitionLayoutFn(const char* name, State* state,
                         const std::vector<std::unique_ptr<Expr>>& argv) {
    if (!argv.empty()) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() takes no arguments", name);
    }
    std::string disk, err, detail;
    if (!disk_path(&disk, &err)) {
        fprintf(stderr, "%s: %s\n", name, err.c_str());
        return StringValue("unknown");
    }
    const int fd = open(disk.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "%s: cannot open %s: %s\n", name, disk.c_str(), strerror(errno));
        return StringValue("unknown");
    }
    kiwi_repart::Gpt gpt;
    const bool ok = kiwi_repart::ReadGpt(fd, &gpt, &err);
    close(fd);
    if (!ok) {
        fprintf(stderr, "%s: %s\n", name, err.c_str());
        return StringValue("unknown");
    }
    switch (kiwi_repart::Classify(gpt, &detail)) {
        case kiwi_repart::LAYOUT_OLD: return StringValue("old");
        case kiwi_repart::LAYOUT_NEW: return StringValue("new");
        default:
            fprintf(stderr, "%s: unexpected layout: %s\n", name, detail.c_str());
            return StringValue("unknown");
    }
}

/* Whether a process (this updater, or the recovery that started it) holds a file on devs. */
static bool uses_devs(pid_t pid, const std::set<dev_t>& devs) {
    const std::string proc = "/proc/" + std::to_string(pid);
    // Open files.
    DIR* d = opendir((proc + "/fd").c_str());
    if (d) {
        struct dirent* de;
        while ((de = readdir(d)) != nullptr) {
            if (de->d_name[0] == '.') continue;
            struct stat st;
            if (stat((proc + "/fd/" + de->d_name).c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
                devs.count(st.st_dev)) {
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }
    // Mapped files: the updater maps the ROM zip rather than keeping it open.
    FILE* f = fopen((proc + "/maps").c_str(), "re");
    if (f) {
        char line[PATH_MAX + 256];
        while (fgets(line, sizeof(line), f)) {
            const char* path = strchr(line, '/');
            if (!path) continue;
            std::string p(path);
            while (!p.empty() && (p.back() == '\n' || p.back() == ' ')) p.pop_back();
            struct stat st;
            if (stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && devs.count(st.st_dev)) {
                fclose(f);
                return true;
            }
        }
        fclose(f);
    }
    return false;
}

/*
 * kiwi.repartition_blocker(): "" when the repartition can go ahead, otherwise why not.
 * The ROM zip itself must not live on a partition that moves: /data is given up, and the
 * new /system is written over the old /data while the zip is still being read.
 */
Value* RepartitionBlockerFn(const char* name, State* state,
                            const std::vector<std::unique_ptr<Expr>>& argv) {
    if (!argv.empty()) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() takes no arguments", name);
    }
    std::string disk, err;
    if (!disk_path(&disk, &err)) return StringValue(err);
    const std::set<dev_t> devs = moving_devs(disk);
    if (uses_devs(getpid(), devs) || uses_devs(getppid(), devs)) {
        return StringValue("zip_on_data");
    }
    return StringValue("");
}

/* kiwi.volume_key("seconds"): "up", "down" or "timeout". */
Value* VolumeKeyFn(const char* name, State* state,
                   const std::vector<std::unique_ptr<Expr>>& argv) {
    std::vector<std::string> args;
    if (!ReadArgs(state, argv, &args) || args.size() != 1) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() expects the timeout in seconds", name);
    }
    const int timeout_ms = atoi(args[0].c_str()) * 1000;

    std::vector<struct pollfd> fds;
    DIR* d = opendir("/dev/input");
    if (d) {
        struct dirent* de;
        while ((de = readdir(d)) != nullptr) {
            if (strncmp(de->d_name, "event", 5) != 0) continue;
            const std::string path = std::string("/dev/input/") + de->d_name;
            const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd >= 0) fds.push_back({fd, POLLIN, 0});
        }
        closedir(d);
    }
    if (fds.empty()) {
        return ErrorAbort(state, kVendorFailure, "%s(): no input devices to read keys from", name);
    }

    struct timespec start;
    clock_gettime(CLOCK_MONOTONIC, &start);
    std::string result = "timeout";
    for (;;) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const long elapsed = (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000;
        if (elapsed >= timeout_ms) break;
        if (poll(fds.data(), fds.size(), timeout_ms - elapsed) <= 0) continue;
        for (auto& p : fds) {
            if (!(p.revents & POLLIN)) continue;
            struct input_event ev;
            while (read(p.fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
                // A press (value 1) of Volume Up or Down; releases and repeats don't count.
                if (ev.type == EV_KEY && ev.value == 1) {
                    if (ev.code == KEY_VOLUMEUP) result = "up";
                    if (ev.code == KEY_VOLUMEDOWN) result = "down";
                }
            }
        }
        if (result != "timeout") break;
    }
    for (auto& p : fds) close(p.fd);
    return StringValue(result);
}

/* Unmounts everything that sits on partitions 22-26 (TWRP has /data, /sdcard, /cache). */
static bool unmount_moving(const std::set<dev_t>& devs, std::string* err) {
    FILE* f = fopen("/proc/mounts", "re");
    if (!f) {
        *err = std::string("cannot read /proc/mounts: ") + strerror(errno);
        return false;
    }
    std::vector<std::string> targets;
    char src[PATH_MAX], dst[PATH_MAX];
    char line[PATH_MAX * 2 + 256];
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%4095s %4095s", src, dst) != 2) continue;
        struct stat st;
        if (stat(src, &st) == 0 && S_ISBLK(st.st_mode) && devs.count(st.st_rdev)) {
            targets.push_back(dst);
        }
    }
    fclose(f);
    sync();
    // Last mounted first (bind mounts like /sdcard sit on top of /data).
    for (auto it = targets.rbegin(); it != targets.rend(); ++it) {
        if (umount2(it->c_str(), 0) != 0 && errno != EINVAL) {
            *err = "cannot unmount " + *it + ": " + strerror(errno);
            return false;
        }
    }
    return true;
}

/* After a BLKPG swap ueventd may not recreate nodes or by-name links: put them back. */
static void restore_nodes(const std::string& disk, const std::vector<kiwi_repart::Part>& parts) {
    const std::string base = disk.substr(disk.rfind('/') + 1);
    char byname[PATH_MAX];
    const bool have_byname = realpath("/dev/block/bootdevice/by-name", byname) != nullptr;
    for (const auto& p : parts) {
        const std::string node = disk + "p" + std::to_string(p.num);
        // Wait up to 5 s for ueventd, then make the node from sysfs.
        for (int i = 0; i < 50 && access(node.c_str(), F_OK) != 0; i++) usleep(100000);
        if (access(node.c_str(), F_OK) != 0) {
            const std::string sys = "/sys/class/block/" + base + "p" + std::to_string(p.num) + "/dev";
            FILE* f = fopen(sys.c_str(), "re");
            unsigned maj, min;
            if (f && fscanf(f, "%u:%u", &maj, &min) == 2) {
                (void)mknod(node.c_str(), S_IFBLK | 0600, makedev(maj, min));
            }
            if (f) fclose(f);
        }
        if (have_byname) {
            const std::string link = std::string(byname) + "/" + p.name;
            if (access(link.c_str(), F_OK) != 0) {
                unlink(link.c_str());
                (void)symlink(node.c_str(), link.c_str());
            }
        }
    }
}

/* kiwi.repartition(): moves partitions 22-26 to the new layout; aborts on any problem. */
Value* RepartitionFn(const char* name, State* state,
                     const std::vector<std::unique_ptr<Expr>>& argv) {
    if (!argv.empty()) {
        return ErrorAbort(state, kArgsParsingFailure, "%s() takes no arguments", name);
    }
    std::string disk, err;
    if (!disk_path(&disk, &err)) {
        return ErrorAbort(state, kVendorFailure, "%s(): %s", name, err.c_str());
    }
    const std::set<dev_t> devs = moving_devs(disk);
    if (!unmount_moving(devs, &err)) {
        return ErrorAbort(state, kVendorFailure,
                "%s(): %s. Nothing was changed. Make sure nothing uses internal storage (in "
                "TWRP: Mount > Disable MTP) and flash the zip from the SD card or ADB sideload.",
                name, err.c_str());
    }
    const int fd = open(disk.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        return ErrorAbort(state, kVendorFailure, "%s(): cannot open %s: %s", name, disk.c_str(),
                strerror(errno));
    }
    if (!kiwi_repart::Repartition(fd, &err)) {
        close(fd);
        return ErrorAbort(state, kVendorFailure, "%s(): %s", name, err.c_str());
    }
    kiwi_repart::Gpt gpt;
    std::vector<kiwi_repart::Part> parts;
    if (kiwi_repart::ReadGpt(fd, &gpt, &err)) parts = kiwi_repart::NewLayout(gpt);
    const bool reloaded = kiwi_repart::ReloadPartitions(fd, &err);
    close(fd);
    if (!reloaded) {
        // The table on the disk is right; only the running kernel still has the old one.
        return ErrorAbort(state, kVendorFailure,
                "%s(): the new partition table is written, but the recovery could not load it "
                "(%s). Reboot to recovery and flash this zip again to finish.", name, err.c_str());
    }
    restore_nodes(disk, parts);
    return StringValue("ok");
}

void Register_librecovery_updater_kiwi() {
    RegisterFunction("kiwi.verify_trustzone", VerifyTrustZoneFn);
    RegisterFunction("kiwi.partition_layout", PartitionLayoutFn);
    RegisterFunction("kiwi.repartition_blocker", RepartitionBlockerFn);
    RegisterFunction("kiwi.volume_key", VolumeKeyFn);
    RegisterFunction("kiwi.repartition", RepartitionFn);
}
