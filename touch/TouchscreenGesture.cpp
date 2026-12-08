/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.touch-service.kiwi"

#include <unistd.h>

#include <fstream>
#include <sstream>

#include <android-base/logging.h>

#include "TouchscreenGesture.h"

namespace aidl {
namespace vendor {
namespace lineage {
namespace touch {

// Reads back as "0x<hex mask>"; a write takes the new mask as a decimal number.
constexpr const char kGesturePath[] = "/sys/touch_screen/easy_wakeup_gesture";

const std::map<int32_t, TouchscreenGesture::GestureInfo> TouchscreenGesture::kGestureInfoMap = {
    // clang-format off
    {0, {66, "Letter C", 0x080}},
    {1, {67, "Letter e", 0x100}},
    {2, {68, "Letter M", 0x200}},
    {3, {87, "Letter W", 0x400}},
    // clang-format on
};

bool TouchscreenGesture::isSupported() {
    return !access(kGesturePath, F_OK);
}

ndk::ScopedAStatus TouchscreenGesture::getSupportedGestures(std::vector<Gesture>* _aidl_return) {
    std::vector<Gesture> gestures;

    for (const auto& entry : kGestureInfoMap) {
        gestures.push_back({entry.first, entry.second.name, entry.second.keycode});
    }

    *_aidl_return = gestures;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TouchscreenGesture::setGestureEnabled(const Gesture& gesture, bool enabled) {
    const auto entry = kGestureInfoMap.find(gesture.id);
    if (entry == kGestureInfoMap.end()) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    std::string line;
    std::ifstream in(kGesturePath);
    in >> line;
    if (in.fail() || line.size() < 3) {
        LOG(ERROR) << "Failed to read " << kGesturePath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
    }

    uint16_t gestureMode = 0;
    std::stringstream ss;
    ss << std::hex << line.substr(2);
    ss >> gestureMode;

    if (enabled) {
        gestureMode |= entry->second.mask;
    } else {
        gestureMode &= ~entry->second.mask;
    }

    std::ofstream out(kGesturePath);
    out << gestureMode;
    if (out.fail()) {
        LOG(ERROR) << "Failed to write " << kGesturePath;
        return ndk::ScopedAStatus::fromExceptionCode(EX_SERVICE_SPECIFIC);
    }

    return ndk::ScopedAStatus::ok();
}

}  // namespace touch
}  // namespace lineage
}  // namespace vendor
}  // namespace aidl
