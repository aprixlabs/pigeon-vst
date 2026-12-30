#include "common/linux_runloop_support.h"

#include "public.sdk/source/vst/vstgui_linux_runloop_support.h"
#include "vstgui/lib/platform/linux/linuxfactory.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/gui/iplugview.h"

#include <mutex>
#include <vector>

namespace {

std::mutex& runLoopMutex() {
    static std::mutex m;
    return m;
}

// Wraps host Steinberg::Linux::IRunLoop for VSTGUI and cleans up any remaining
// event/timer registrations on teardown or replacement so the host never invokes
// a destroyed handler pointer.
class RunLoop : public VSTGUI::IRunLoop, public VSTGUI::AtomicReferenceCounted {
public:
    struct EventHandler : Steinberg::U::Implements<Steinberg::U::Directly<Steinberg::Linux::IEventHandler>> {
        VSTGUI::IEventHandler* handler{nullptr};

        void PLUGIN_API onFDIsSet(Steinberg::Linux::FileDescriptor) override {
            if (handler) {
                handler->onEvent();
            }
        }
    };

    struct TimerHandler : Steinberg::U::Implements<Steinberg::U::Directly<Steinberg::Linux::ITimerHandler>> {
        VSTGUI::ITimerHandler* handler{nullptr};

        void PLUGIN_API onTimer() final {
            if (handler) {
                handler->onTimer();
            }
        }
    };

    RunLoop(Steinberg::Linux::IRunLoop* hostRunLoop, bool fromPlugFrame)
        : runLoop(hostRunLoop), fromPlugFrame_(fromPlugFrame) {}

    ~RunLoop() override { cleanupAll(); }

    Steinberg::Linux::IRunLoop* getHostRunLoop() const noexcept { return runLoop.get(); }
    bool isFromPlugFrame() const noexcept { return fromPlugFrame_; }

    bool hasActiveHandlers() {
        std::lock_guard<std::mutex> lock(mutex_);
        return !eventHandlers.empty() || !timerHandlers.empty();
    }

    void cleanupAll() {
        EventHandlers staleEvents;
        TimerHandlers staleTimers;
        Steinberg::FUnknownPtr<Steinberg::Linux::IRunLoop> hostLoop;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            staleEvents.swap(eventHandlers);
            staleTimers.swap(timerHandlers);
            hostLoop = runLoop;
        }
        for (auto& h : staleEvents) {
            h->handler = nullptr;
            if (hostLoop) {
                hostLoop->unregisterEventHandler(h);
            }
        }
        for (auto& h : staleTimers) {
            h->handler = nullptr;
            if (hostLoop) {
                hostLoop->unregisterTimer(h);
            }
        }
    }

    bool registerEventHandler(int fd, VSTGUI::IEventHandler* handler) final {
        if (!runLoop) {
            return false;
        }

        auto smtgHandler = Steinberg::owned(new EventHandler());
        smtgHandler->handler = handler;
        if (runLoop->registerEventHandler(smtgHandler, fd) == Steinberg::kResultTrue) {
            std::lock_guard<std::mutex> lock(mutex_);
            eventHandlers.push_back(smtgHandler);
            return true;
        }
        return false;
    }

    bool unregisterEventHandler(VSTGUI::IEventHandler* handler) final {
        if (!runLoop) {
            return false;
        }

        Steinberg::IPtr<EventHandler> found;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto it = eventHandlers.begin(), end = eventHandlers.end(); it != end; ++it) {
                if ((*it)->handler == handler) {
                    found = *it;
                    found->handler = nullptr;
                    eventHandlers.erase(it);
                    break;
                }
            }
        }
        if (found) {
            runLoop->unregisterEventHandler(found);
            return true;
        }
        return false;
    }

    bool registerTimer(uint64_t interval, VSTGUI::ITimerHandler* handler) final {
        if (!runLoop) {
            return false;
        }

        auto smtgHandler = Steinberg::owned(new TimerHandler());
        smtgHandler->handler = handler;
        if (runLoop->registerTimer(smtgHandler, interval) == Steinberg::kResultTrue) {
            std::lock_guard<std::mutex> lock(mutex_);
            timerHandlers.push_back(smtgHandler);
            return true;
        }
        return false;
    }

    bool unregisterTimer(VSTGUI::ITimerHandler* handler) final {
        if (!runLoop) {
            return false;
        }

        Steinberg::IPtr<TimerHandler> found;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto it = timerHandlers.begin(), end = timerHandlers.end(); it != end; ++it) {
                if ((*it)->handler == handler) {
                    found = *it;
                    found->handler = nullptr;
                    timerHandlers.erase(it);
                    break;
                }
            }
        }
        if (found) {
            runLoop->unregisterTimer(found);
            return true;
        }
        return false;
    }

private:
    using EventHandlers = std::vector<Steinberg::IPtr<EventHandler>>;
    using TimerHandlers = std::vector<Steinberg::IPtr<TimerHandler>>;

    std::mutex mutex_;
    EventHandlers eventHandlers;
    TimerHandlers timerHandlers;
    Steinberg::FUnknownPtr<Steinberg::Linux::IRunLoop> runLoop;
    bool fromPlugFrame_{false};
};

bool installRunLoop(Steinberg::FUnknown* context, bool fromPlugFrame) {
    std::lock_guard<std::mutex> lock(runLoopMutex());

    auto linuxFactory = VSTGUI::getPlatformFactory().asLinuxFactory();
    if (!linuxFactory) {
        return false;
    }

    auto hostRunLoop = Steinberg::U::cast<Steinberg::Linux::IRunLoop>(context);
    if (!hostRunLoop) {
        if (!fromPlugFrame && context == nullptr) {
            if (auto existing = dynamic_cast<RunLoop*>(linuxFactory->getRunLoop().get())) {
                if (!existing->isFromPlugFrame() && !existing->hasActiveHandlers()) {
                    existing->cleanupAll();
                    linuxFactory->setRunLoop(nullptr);
                }
            }
        }
        return false;
    }

    if (auto existing = dynamic_cast<RunLoop*>(linuxFactory->getRunLoop().get())) {
        if (existing->getHostRunLoop() == hostRunLoop.get()) {
            return true;
        }
        if (existing->hasActiveHandlers()) {
            return true;
        }
        existing->cleanupAll();
    }

    linuxFactory->setRunLoop(VSTGUI::makeOwned<RunLoop>(hostRunLoop.get(), fromPlugFrame));
    return true;
}

} // namespace

namespace Steinberg::Linux {

bool setupVSTGUIRunloop(FUnknown* hostContext) {
    return installRunLoop(hostContext, false);
}

} // namespace Steinberg::Linux

namespace ndi_vst {

bool ensureRunLoopFromFrame(Steinberg::FUnknown* plugFrame) {
    return installRunLoop(plugFrame, true);
}

void releaseFrameRunLoopIfIdle(Steinberg::FUnknown* plugFrame) {
    std::lock_guard<std::mutex> lock(runLoopMutex());

    auto linuxFactory = VSTGUI::getPlatformFactory().asLinuxFactory();
    if (!linuxFactory) {
        return;
    }

    auto existing = dynamic_cast<RunLoop*>(linuxFactory->getRunLoop().get());
    if (!existing || !existing->isFromPlugFrame() || existing->hasActiveHandlers()) {
        return;
    }

    if (plugFrame) {
        auto frameLoop = Steinberg::U::cast<Steinberg::Linux::IRunLoop>(plugFrame);
        if (!frameLoop || existing->getHostRunLoop() != frameLoop.get()) {
            return;
        }
    }

    existing->cleanupAll();
    linuxFactory->setRunLoop(nullptr);
}

} // namespace ndi_vst
