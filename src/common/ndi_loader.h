#pragma once

#include <Processing.NDI.Lib.h>

#include <cstdint>
#include <mutex>

namespace ndi_vst {

// Thread-safe dynamic loader and ref-counted lifecycle manager for libndi.so.6.
class NdiRuntime {
public:
    static NdiRuntime& instance();

    // Increments refcount and ensures libndi.so.6 + NDIlib_initialize() are active.
    // Returns nullptr if libndi could not be loaded or initialized.
    const NDIlib_v6* acquire();

    // Decrements refcount; calls NDIlib_destroy() when refcount reaches 0.
    // Keeps dlopen handle open until process exit to avoid unloading issues in DAWs.
    void release();

    // Returns currently loaded function table without changing refcount (or nullptr).
    const NDIlib_v6* get() const;

private:
    NdiRuntime() = default;
    ~NdiRuntime();

    NdiRuntime(const NdiRuntime&) = delete;
    NdiRuntime& operator=(const NdiRuntime&) = delete;

    bool loadLibraryLocked();

    mutable std::mutex mutex_;
    void* dlHandle_ = nullptr;
    const NDIlib_v6* ndi_ = nullptr;
    int32_t refCount_ = 0;
    bool initialized_ = false;
};

} // namespace ndi_vst
