#include "common/ndi_output_manager.h"
#include "common/ndi_loader.h"

#include <Processing.NDI.Lib.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

namespace ndi_vst {

namespace {
constexpr int32_t kMaxNdiChannels = 16;
constexpr int32_t kMinPreallocSamples = 8192;
} // namespace

struct NdiOutputManager::Group {
    std::string name;
    NDIlib_send_instance_t sender = nullptr;
    std::vector<std::shared_ptr<SlotHandle>> members;

    // Pre-allocated scratch accumulation buffer for combining multiple plugins sharing this name.
    // Protected by impl_->mutex during send.
    std::vector<float> planarScratch;
    std::vector<bool> channelWritten;
    int32_t lastSampleRate = 48000;
    int32_t lastNumSamples = 0;
};

class NdiOutputManager::SlotHandle {
public:
    std::string outputName;
    int32_t channelOffset = 0;
    int32_t channelCount = 2;
    bool active = false;
    std::shared_ptr<Group> group;

    // Pre-allocated staging buffer for this slot's latest audio block (planar: kMaxNdiChannels * capacity).
    std::vector<float> stagedAudio;
    int32_t maxSamplesCapacity = kMinPreallocSamples;
    int32_t stagedSamples = 0;
    int32_t stagedSampleRate = 48000;
    bool hasPendingAudio = false;
};

struct NdiOutputManager::Impl {
    std::mutex mutex;
    std::unordered_map<std::string, std::shared_ptr<Group>> groups;
    bool ndiAcquired = false;

    void ensureNdiAcquired() {
        if (!ndiAcquired) {
            if (NdiRuntime::instance().acquire()) {
                ndiAcquired = true;
            }
        }
    }

    void releaseNdiIfUnused() {
        if (groups.empty() && ndiAcquired) {
            NdiRuntime::instance().release();
            ndiAcquired = false;
        }
    }

    std::shared_ptr<Group> getOrCreateGroupLocked(const std::string& name) {
        auto it = groups.find(name);
        if (it != groups.end()) {
            return it->second;
        }

        ensureNdiAcquired();
        const NDIlib_v6* ndi = NdiRuntime::instance().get();
        if (!ndi || !ndi->send_create) {
            return nullptr;
        }

        auto grp = std::make_shared<Group>();
        grp->name = name;
        grp->channelWritten.assign(kMaxNdiChannels, false);
        grp->planarScratch.resize(static_cast<size_t>(kMaxNdiChannels) * kMinPreallocSamples, 0.0f);

        NDIlib_send_create_t desc{};
        desc.p_ndi_name = name.c_str();
        desc.p_groups = nullptr;
        desc.clock_video = false;
        desc.clock_audio = false;

        grp->sender = ndi->send_create(&desc);
        if (!grp->sender) {
            releaseNdiIfUnused();
            return nullptr;
        }

        groups.emplace(name, grp);
        return grp;
    }

    void removeSlotFromGroupLocked(const std::shared_ptr<SlotHandle>& slot) {
        auto grp = slot->group;
        if (!grp) {
            return;
        }

        auto& members = grp->members;
        members.erase(std::remove(members.begin(), members.end(), slot), members.end());
        slot->group.reset();

        if (members.empty()) {
            const NDIlib_v6* ndi = NdiRuntime::instance().get();
            if (grp->sender && ndi && ndi->send_destroy) {
                ndi->send_destroy(grp->sender);
                grp->sender = nullptr;
            }
            groups.erase(grp->name);
            releaseNdiIfUnused();
        }
    }
};

NdiOutputManager& NdiOutputManager::instance() {
    static NdiOutputManager sInstance;
    return sInstance;
}

NdiOutputManager::NdiOutputManager() : impl_(std::make_unique<Impl>()) {}

NdiOutputManager::~NdiOutputManager() {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    const NDIlib_v6* ndi = NdiRuntime::instance().get();
    for (auto& kv : impl_->groups) {
        if (kv.second->sender && ndi && ndi->send_destroy) {
            ndi->send_destroy(kv.second->sender);
            kv.second->sender = nullptr;
        }
    }
    impl_->groups.clear();
    impl_->releaseNdiIfUnused();
}

NdiOutputManager::SlotPtr NdiOutputManager::registerSlot() {
    auto slot = std::make_shared<SlotHandle>();
    slot->stagedAudio.resize(static_cast<size_t>(kMaxNdiChannels) * kMinPreallocSamples, 0.0f);
    return slot;
}

void NdiOutputManager::prepareSlot(const SlotPtr& slot, int32_t maxSamplesPerBlock) {
    if (!slot) {
        return;
    }
    const int32_t targetSamples = std::max(maxSamplesPerBlock, kMinPreallocSamples);
    const size_t targetSize = static_cast<size_t>(kMaxNdiChannels) * static_cast<size_t>(targetSamples);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    slot->maxSamplesCapacity = targetSamples;
    if (slot->stagedAudio.size() < targetSize) {
        slot->stagedAudio.resize(targetSize, 0.0f);
    }
    if (slot->group && slot->group->planarScratch.size() < targetSize) {
        slot->group->planarScratch.resize(targetSize, 0.0f);
    }
}

void NdiOutputManager::unregisterSlot(const SlotPtr& slot) {
    if (!slot) {
        return;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    slot->active = false;
    impl_->removeSlotFromGroupLocked(slot);
}

void NdiOutputManager::configureSlot(const SlotPtr& slot,
                                     const std::string& outputName,
                                     int32_t channelOffset,
                                     int32_t channelCount,
                                     bool active) {
    if (!slot) {
        return;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);

    const std::string cleanName = outputName.empty() ? "Pigeon Output" : outputName;
    const int32_t clampedOffset = std::clamp(channelOffset, 0, kMaxNdiChannels - 1);
    const int32_t clampedCount = std::clamp(channelCount, 1, kMaxNdiChannels - clampedOffset);

    const bool nameChanged = (slot->outputName != cleanName);
    const bool activeChanged = (slot->active != active);

    slot->channelOffset = clampedOffset;
    slot->channelCount = clampedCount;

    if (!active) {
        slot->active = false;
        slot->outputName = cleanName;
        impl_->removeSlotFromGroupLocked(slot);
        return;
    }

    if (nameChanged || activeChanged || !slot->group) {
        impl_->removeSlotFromGroupLocked(slot);
        slot->outputName = cleanName;
        slot->active = true;
        if (auto grp = impl_->getOrCreateGroupLocked(cleanName)) {
            const size_t slotCap = slot->stagedAudio.size();
            if (grp->planarScratch.size() < slotCap) {
                grp->planarScratch.resize(slotCap, 0.0f);
            }
            slot->group = grp;
            grp->members.push_back(slot);
        }
    }
}

void NdiOutputManager::updateSlotChannelsRT(const SlotPtr& slot,
                                            int32_t channelOffset,
                                            int32_t channelCount) {
    if (!slot) {
        return;
    }
    std::unique_lock<std::mutex> lock(impl_->mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        return;
    }
    const int32_t clampedOffset = std::clamp(channelOffset, 0, kMaxNdiChannels - 1);
    const int32_t clampedCount = std::clamp(channelCount, 1, kMaxNdiChannels - clampedOffset);
    slot->channelOffset = clampedOffset;
    slot->channelCount = clampedCount;
}

void NdiOutputManager::submitAudio(const SlotPtr& slot,
                                   int32_t sampleRate,
                                   int32_t numSamples,
                                   const float* const* channels,
                                   int32_t numInputChannels,
                                   float gain) {
    if (!slot || numSamples <= 0 || sampleRate <= 0) {
        return;
    }

    // Non-blocking on audio thread: skip this block if another thread holds the lock.
    std::unique_lock<std::mutex> lock(impl_->mutex, std::try_to_lock);
    if (!lock.owns_lock() || !slot->active || !slot->group || !slot->group->sender) {
        return;
    }

    const int32_t slotChans = slot->channelCount;
    const size_t needed = static_cast<size_t>(slotChans) * static_cast<size_t>(numSamples);
    if (needed > slot->stagedAudio.size()) {
        return;
    }

    for (int32_t c = 0; c < slotChans; ++c) {
        float* dst = slot->stagedAudio.data() + static_cast<size_t>(c) * numSamples;
        if (channels && c < numInputChannels && channels[c]) {
            const float* src = channels[c];
            if (gain == 1.0f) {
                std::memcpy(dst, src, static_cast<size_t>(numSamples) * sizeof(float));
            } else {
                for (int32_t s = 0; s < numSamples; ++s) {
                    dst[s] = src[s] * gain;
                }
            }
        } else {
            std::memset(dst, 0, static_cast<size_t>(numSamples) * sizeof(float));
        }
    }
    slot->stagedSamples = numSamples;
    slot->stagedSampleRate = sampleRate;
    slot->hasPendingAudio = true;

    auto grp = slot->group;
    // Flush once all active members with the same block cadence have pending audio,
    // or immediately if this is the sole active member (most common case, zero extra latency).
    bool allReady = true;
    int32_t highestChannel = 0;
    for (const auto& member : grp->members) {
        highestChannel = std::max(highestChannel, member->channelOffset + member->channelCount);
        if (!member->hasPendingAudio) {
            allReady = false;
        }
    }

    // If multiple slots share the same name but run on mismatched sample sizes or one is idle,
    // still flush whenever the leader (first member) or all members are ready.
    const bool isLeader = (!grp->members.empty() && grp->members.front() == slot);
    if (!allReady && !isLeader) {
        return;
    }

    const int32_t totalNdiChannels = std::clamp(highestChannel, 1, kMaxNdiChannels);
    const size_t frameSize = static_cast<size_t>(totalNdiChannels) * static_cast<size_t>(numSamples);
    if (frameSize > grp->planarScratch.size()) {
        return;
    }
    std::fill_n(grp->planarScratch.data(), frameSize, 0.0f);

    for (const auto& member : grp->members) {
        if (!member->hasPendingAudio) {
            continue;
        }
        const int32_t copySamples = std::min(numSamples, member->stagedSamples);
        const int32_t copyChans = std::min(member->channelCount, totalNdiChannels - member->channelOffset);
        for (int32_t c = 0; c < copyChans; ++c) {
            const float* src = member->stagedAudio.data() + static_cast<size_t>(c) * member->stagedSamples;
            float* dst = grp->planarScratch.data() +
                         static_cast<size_t>(member->channelOffset + c) * numSamples;
            for (int32_t s = 0; s < copySamples; ++s) {
                dst[s] += src[s];
            }
        }
        member->hasPendingAudio = false;
    }

    const NDIlib_v6* ndi = NdiRuntime::instance().get();
    if (ndi && ndi->send_send_audio_v2 && grp->sender) {
        NDIlib_audio_frame_v2_t frame{};
        frame.sample_rate = sampleRate;
        frame.no_channels = totalNdiChannels;
        frame.no_samples = numSamples;
        frame.timecode = NDIlib_send_timecode_synthesize;
        frame.p_data = grp->planarScratch.data();
        frame.channel_stride_in_bytes = numSamples * static_cast<int32_t>(sizeof(float));
        frame.p_metadata = nullptr;
        frame.timestamp = 0;
        ndi->send_send_audio_v2(grp->sender, &frame);
    }
}

} // namespace ndi_vst
