#include "UI/UiApp.hpp"

#include <memory>
#include <utility>

#include "App/AppPaths.hpp"
#include "App/MainWindow.hpp"

namespace PacketHelper::UI {

UiApp::~UiApp() {
    stop();
}

bool UiApp::start(HostController& host, const std::filesystem::path& pluginDir) {
    const std::lock_guard lock(mLifecycleMutex);
    if (mStarted) {
        return true;
    }

    mHost = &host;
    if (!pluginDir.empty()) {
        AppPaths::setPluginDir(pluginDir);
        Pal::setFontSearchDir(AppPaths::fontsDir());
    }

    mPacketStore.clear();
    {
        const std::lock_guard credLock(mCredMutex);
        mPendingCred    = {};
        mHasPendingCred = false;
    }

    std::promise<bool> readyPromise;
    std::future<bool>  readyFuture = readyPromise.get_future();

    mWakeQueued.store(false, std::memory_order_relaxed);
    mGuiThread = std::thread(&UiApp::guiThreadEntry, this, std::move(readyPromise));

    const bool ok = readyFuture.get();
    if (!ok) {
        if (mGuiThread.joinable()) {
            mGuiThread.join();
        }
        mHost = nullptr;
        return false;
    }

    mStarted = true;
    return true;
}

void UiApp::stop() {
    const std::lock_guard lock(mLifecycleMutex);
    mAccepting.store(false, std::memory_order_release);

    {
        const std::lock_guard wlock(mWindowMutex);
        if (mActiveWindow != nullptr) {
            mActiveWindow->postQuit();
        }
    }

    if (mGuiThread.joinable()) {
        mGuiThread.join();
    }
    Pal::shutdownGraphics();
    mPacketStore.clear();
    mHost    = nullptr;
    mStarted = false;
}

void UiApp::requestWakeupCoalesced() noexcept {
    if (mWakeQueued.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    const std::lock_guard wlock(mWindowMutex);
    if (mActiveWindow != nullptr) {
        mActiveWindow->postWakeup();
    }
}

void UiApp::onPacket(const PacketView& pkt) noexcept {
    if (!mAccepting.load(std::memory_order_acquire)) {
        return;
    }
    try {
        mPacketStore.push(makeRecord(pkt));
        requestWakeupCoalesced();
    } catch (...) {}
}

void UiApp::onCredential(SessionCredential cred) noexcept {
    if (!mAccepting.load(std::memory_order_acquire)) {
        return;
    }
    try {
        {
            const std::lock_guard credLock(mCredMutex);
            mPendingCred    = std::move(cred);
            mHasPendingCred = true;
        }
        requestWakeupCoalesced();
    } catch (...) {}
}

bool UiApp::consumeWakeupAndCredential(SessionCredential& outCred) noexcept {
    mWakeQueued.store(false, std::memory_order_release);
    const std::lock_guard credLock(mCredMutex);
    if (!mHasPendingCred) {
        return false;
    }
    outCred         = std::move(mPendingCred);
    mHasPendingCred = false;
    return true;
}

void UiApp::guiThreadEntry(std::promise<bool> readyPromise) {
    bool signaled = false;
    try {
        std::unique_ptr<PlatformWindow> wnd = PlatformWindow::create();
        if (!wnd || mHost == nullptr) {
            readyPromise.set_value(false);
            return;
        }

        auto mainWin = std::make_unique<MainWindow>(*mHost, *this, mPacketStore, *wnd);
        if (!mainWin->initialize()) {
            readyPromise.set_value(false);
            return;
        }

        {
            const std::lock_guard wlock(mWindowMutex);
            mActiveWindow = wnd.get();
        }
        mAccepting.store(true, std::memory_order_release);

        readyPromise.set_value(true);
        signaled = true;

        wnd->runEventLoop();

        mAccepting.store(false, std::memory_order_release);
        {
            const std::lock_guard wlock(mWindowMutex);
            mActiveWindow = nullptr;
        }
        mainWin.reset();
        wnd.reset();
        Pal::shutdownGraphics();
    } catch (...) {
        mAccepting.store(false, std::memory_order_release);
        {
            const std::lock_guard wlock(mWindowMutex);
            mActiveWindow = nullptr;
        }
        Pal::shutdownGraphics();
        if (!signaled) {
            try {
                readyPromise.set_value(false);
            } catch (...) {}
        }
    }
}

} // namespace PacketHelper::UI
