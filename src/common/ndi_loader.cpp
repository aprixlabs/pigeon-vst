#include "common/ndi_loader.h"

#include <dlfcn.h>

namespace ndi_vst {

namespace {

constexpr const char* kNdiLibraryCandidates[] = {
    "libndi.so.6",
    "/usr/local/lib/libndi.so.6",
    "libndi.so",
};

using NdiLoadFn = const NDIlib_v6* (*)();

} // namespace

NdiRuntime& NdiRuntime::instance() {
    static NdiRuntime sInstance;
    return sInstance;
}

NdiRuntime::~NdiRuntime() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_ && ndi_ && ndi_->destroy) {
        ndi_->destroy();
        initialized_ = false;
    }
    // Intentionally do not dlclose() at static teardown in case host threads or
    // other plugin instances outlive static initialization order.
}

bool NdiRuntime::loadLibraryLocked() {
    if (ndi_) {
        return true;
    }

    for (const char* path : kNdiLibraryCandidates) {
        void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            continue;
        }
        auto loadFn = reinterpret_cast<NdiLoadFn>(dlsym(handle, "NDIlib_v6_load"));
        if (!loadFn) {
            loadFn = reinterpret_cast<NdiLoadFn>(dlsym(handle, "NDIlib_v6_3_load"));
        }
        if (loadFn) {
            const NDIlib_v6* vtable = loadFn();
            if (vtable && vtable->initialize && vtable->destroy) {
                dlHandle_ = handle;
                ndi_ = vtable;
                return true;
            }
        }
        dlclose(handle);
    }
    return false;
}

const NDIlib_v6* NdiRuntime::acquire() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!loadLibraryLocked()) {
        return nullptr;
    }
    if (refCount_ == 0) {
        if (!ndi_->initialize()) {
            return nullptr;
        }
        initialized_ = true;
    }
    ++refCount_;
    return ndi_;
}

void NdiRuntime::release() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (refCount_ <= 0) {
        return;
    }
    --refCount_;
    if (refCount_ == 0 && initialized_ && ndi_ && ndi_->destroy) {
        ndi_->destroy();
        initialized_ = false;
    }
}

const NDIlib_v6* NdiRuntime::get() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return initialized_ ? ndi_ : nullptr;
}

} // namespace ndi_vst
