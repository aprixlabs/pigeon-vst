#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ndi_vst {

struct NdiSourceEntry {
    std::string name;
    std::string urlAddress;
};

// Shared background NDI source discovery service (mDNS + Access Manager).
// Keeps a ref-counted NDIlib_find_instance_t alive while UIs or processors need it.
class NdiFinderService {
public:
    static NdiFinderService& instance();

    void acquire();
    void release();

    // Thread-safe snapshot of currently discovered NDI sources (sorted by name).
    std::vector<NdiSourceEntry> getSources() const;

    // Monotonically increasing counter bumped whenever the discovered list changes.
    uint64_t getGeneration() const;

    // Looks up URL address for an exact NDI source name if currently known.
    bool findSourceUrl(const std::string& name, std::string& outUrl) const;

private:
    NdiFinderService() = default;
    ~NdiFinderService();

    NdiFinderService(const NdiFinderService&) = delete;
    NdiFinderService& operator=(const NdiFinderService&) = delete;

    void workerLoop();

    mutable std::mutex lifecycleMutex_;
    int32_t refCount_ = 0;
    std::atomic<bool> stopRequested_{false};
    std::thread worker_;

    mutable std::mutex sourcesMutex_;
    std::vector<NdiSourceEntry> sources_;
    std::atomic<uint64_t> generation_{0};
};

} // namespace ndi_vst
