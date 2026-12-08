/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "vendor.lineage.touch-service.kiwi"

#include "GloveMode.h"
#include "TouchscreenGesture.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using aidl::vendor::lineage::touch::GloveMode;
using aidl::vendor::lineage::touch::TouchscreenGesture;

int main() {
    binder_status_t status = STATUS_OK;

    ABinderProcess_setThreadPoolMaxThreadCount(0);

    // Both are declared in the VINTF fragment, so both are always registered: a declared
    // service that never shows up would leave its clients waiting for it. The calls report
    // an error if the touch driver lacks the node, as the HIDL service did.
    std::shared_ptr<GloveMode> gm = ndk::SharedRefBase::make<GloveMode>();
    if (!gm->isSupported()) LOG(WARNING) << "No glove mode node";
    const std::string gm_instance = std::string(GloveMode::descriptor) + "/default";
    status = AServiceManager_addService(gm->asBinder().get(), gm_instance.c_str());
    CHECK_EQ(status, STATUS_OK) << "Failed to add service " << gm_instance << " " << status;

    std::shared_ptr<TouchscreenGesture> tg = ndk::SharedRefBase::make<TouchscreenGesture>();
    if (!tg->isSupported()) LOG(WARNING) << "No gesture node";
    const std::string tg_instance = std::string(TouchscreenGesture::descriptor) + "/default";
    status = AServiceManager_addService(tg->asBinder().get(), tg_instance.c_str());
    CHECK_EQ(status, STATUS_OK) << "Failed to add service " << tg_instance << " " << status;

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not reach
}
