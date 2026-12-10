#pragma once

#include <atomic>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>

#include <CloverUIKit/Pal/Platform.hpp>

#include "Core/PacketTypes.hpp"
#include "Data/PacketStore.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class UiApp {
public:
    UiApp() = default;
    ~UiApp();

    UiApp(const UiApp&)            = delete;
    UiApp& operator=(const UiApp&) = delete;

    bool start(HostController& host, const std::filesystem::path& pluginDir);
    void stop();

    void onPacket(const PacketView& pkt) noexcept;
    void onCredential(SessionCredential cred) noexcept;
    bool consumeWakeupAndCredential(SessionCredential& outCred) noexcept;

private:
    void guiThreadEntry(std::promise<bool> readyPromise);
    void requestWakeupCoalesced() noexcept;

    std::mutex      mLifecycleMutex;
    std::thread     mGuiThread;
    HostController* mHost{};
    bool            mStarted{false};

    std::atomic<bool> mAccepting{false};
    std::atomic<bool> mWakeQueued{false};

    mutable std::mutex mWindowMutex;
    PlatformWindow*    mActiveWindow{};

    PacketStore mPacketStore;

    std::mutex        mCredMutex;
    SessionCredential mPendingCred;
    bool              mHasPendingCred{false};
};

} // namespace PacketHelper::UI
