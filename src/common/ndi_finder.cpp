#include "common/ndi_finder.h"
#include "common/ndi_loader.h"

#include <algorithm>
#include <chrono>

namespace ndi_vst {

NdiFinderService& NdiFinderService::instance() {
    static NdiFinderService sInstance;
    return sInstance;
}

NdiFinderService::~NdiFinderService() {
    std::lock_guard<std::mutex> lock(lifecycleMutex_);
    stopRequested_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
}

void NdiFinderService::acquire() {
    std::lock_guard<std::mutex> lock(lifecycleMutex_);
    if (refCount_ == 0) {
        if (NdiRuntime::instance().acquire()) {
            stopRequested_.store(false, std::memory_order_release);
            worker_ = std::thread(&NdiFinderService::workerLoop, this);
        }
    }
    ++refCount_;
}

void NdiFinderService::release() {
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lock(lifecycleMutex_);
        if (refCount_ <= 0) {
            return;
        }
        --refCount_;
        if (refCount_ == 0) {
            stopRequested_.store(true, std::memory_order_release);
            if (worker_.joinable()) {
                toJoin = std::move(worker_);
            }
        }
    }
    if (toJoin.joinable()) {
        toJoin.join();
        NdiRuntime::instance().release();
    }
}

void NdiFinderService::workerLoop() {
    const NDIlib_v6* ndi = NdiRuntime::instance().get();
    if (!ndi || !ndi->find_create_v2 || !ndi->find_destroy ||
        !ndi->find_get_current_sources || !ndi->find_wait_for_sources) {
        return;
    }

    NDIlib_find_create_t createSettings{};
    createSettings.show_local_sources = true;
    createSettings.p_groups = nullptr;
    createSettings.p_extra_ips = nullptr;

    NDIlib_find_instance_t finder = ndi->find_create_v2(&createSettings);
    if (!finder) {
        return;
    }

    auto refreshSnapshot = [&]() {
        uint32_t count = 0;
        const NDIlib_source_t* raw = ndi->find_get_current_sources(finder, &count);

        std::vector<NdiSourceEntry> next;
        next.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            if (raw[i].p_ndi_name && raw[i].p_ndi_name[0] != '\0') {
                NdiSourceEntry entry;
                entry.name = raw[i].p_ndi_name;
                entry.urlAddress = raw[i].p_url_address ? raw[i].p_url_address : "";
                next.push_back(std::move(entry));
            }
        }

        std::sort(next.begin(), next.end(),
                  [](const NdiSourceEntry& a, const NdiSourceEntry& b) {
                      return a.name < b.name;
                  });

        std::lock_guard<std::mutex> sLock(sourcesMutex_);
        const bool changed = (next.size() != sources_.size()) ||
            !std::equal(next.begin(), next.end(), sources_.begin(),
                        [](const NdiSourceEntry& a, const NdiSourceEntry& b) {
                            return a.name == b.name && a.urlAddress == b.urlAddress;
                        });
        if (changed) {
            sources_ = std::move(next);
            generation_.fetch_add(1, std::memory_order_release);
        }
    };

    refreshSnapshot();

    while (!stopRequested_.load(std::memory_order_acquire)) {
        // Short wait keeps thread shutdown responsive (<250ms) when plugin terminates.
        ndi->find_wait_for_sources(finder, 250);
        if (stopRequested_.load(std::memory_order_acquire)) {
            break;
        }
        refreshSnapshot();
    }

    ndi->find_destroy(finder);
}

std::vector<NdiSourceEntry> NdiFinderService::getSources() const {
    std::lock_guard<std::mutex> lock(sourcesMutex_);
    return sources_;
}

uint64_t NdiFinderService::getGeneration() const {
    return generation_.load(std::memory_order_acquire);
}

bool NdiFinderService::findSourceUrl(const std::string& name, std::string& outUrl) const {
    std::lock_guard<std::mutex> lock(sourcesMutex_);
    for (const auto& entry : sources_) {
        if (entry.name == name) {
            outUrl = entry.urlAddress;
            return true;
        }
    }
    return false;
}

} // namespace ndi_vst
