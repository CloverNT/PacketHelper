#include "Core/Plugin.hpp"

#include <CloverNT/API/Events/EventBus.hpp>
#include <CloverNT/API/Logger.hpp>
#include <CloverNT/Runtime/Host.h>

#include "Core/Log.hpp"
#include "Core/NtGateway.hpp"

#if defined(_WIN32)
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif

namespace PacketHelper::Core {
namespace {

    void* resolveHostLoaderSymbol(const char* const name) noexcept {
        if (name == nullptr || name[0] == '\0') {
            return nullptr;
        }
#if defined(_WIN32)
        if (const HMODULE loaderDll = ::GetModuleHandleW(L"CloverLoader.dll"); loaderDll != nullptr) {
            if (auto* const fn = ::GetProcAddress(loaderDll, name); fn != nullptr) {
                return reinterpret_cast<void*>(fn);
            }
        }
        if (const HMODULE hostExe = ::GetModuleHandleW(nullptr); hostExe != nullptr) {
            if (auto* const fn = ::GetProcAddress(hostExe, name); fn != nullptr) {
                return reinterpret_cast<void*>(fn);
            }
        }
        return nullptr;
#else
        if (void* const fn = ::dlsym(RTLD_DEFAULT, name); fn != nullptr) {
            return fn;
        }
        if (void* const handle = ::dlopen("libCloverLoader.so", RTLD_NOLOAD | RTLD_NOW); handle != nullptr) {
            void* const fn = ::dlsym(handle, name);
            ::dlclose(handle);
            return fn;
        }
        return nullptr;
#endif
    }

    const char* queryHostModeName() noexcept {
        using GetModeFn      = std::uint32_t(CloverNT_KERNEL_CALL*)();
        static const auto fn = reinterpret_cast<GetModeFn>(resolveHostLoaderSymbol("CloverHostGetMode"));
        return (fn != nullptr && fn() == CLOVER_HOST_MODE_HEADLESS) ? "headless" : "desktop";
    }

} // namespace

PacketHelperPlugin::PacketHelperPlugin()
    : mBridge(
              mRules,
              mCapturing,
              [this](const PacketView& packet) { forwardPacket(packet); },
              [this](SessionCredential credential) { forwardCredential(std::move(credential)); }) {}

bool PacketHelperPlugin::load() {
    mLog                        = &logger();
    const char* const modeLabel = queryHostModeName();
    logInfo(mLog, "Loading PacketHelper (mode={}, dir={})", modeLabel, directory().string());

    if (!mUi.start(*this, directory())) {
        logError(mLog, "Failed to start PacketHelper UI");
        return true;
    }

    mUiAlive.store(true, std::memory_order_release);
    mCapturing.store(true, std::memory_order_release);

    if (!mBridge.subscribe(name(), mLog)) {
        logWarn(mLog, "One or more packet event subscriptions failed");
    }

    logInfo(mLog, "PacketHelper loaded (mode={})", modeLabel);
    return true;
}

bool PacketHelperPlugin::unload() {
    mCapturing.store(false, std::memory_order_release);
    mUiAlive.store(false, std::memory_order_release);

    mBridge.unsubscribe();
    (void) CloverNT::Event::EventBus::waitPluginIdle(name());
    mUi.stop();

    logInfo(mLog, "PacketHelper unloaded");
    return true;
}

bool PacketHelperPlugin::ready() const noexcept {
    return NtGateway::ready();
}

std::optional<std::uint32_t> PacketHelperPlugin::send(const std::string_view              command,
                                                      const std::span<const std::uint8_t> body) noexcept {
    return NtGateway::send(command, body);
}

CallResponse PacketHelperPlugin::call(const std::string_view              command,
                                      const std::span<const std::uint8_t> body,
                                      const std::uint32_t                 timeoutMs) noexcept {
    return NtGateway::call(command, body, timeoutMs);
}

std::optional<SessionCredential> PacketHelperPlugin::credential() const noexcept {
    return NtGateway::credential();
}

void PacketHelperPlugin::setCaptureEnabled(const bool enabled) noexcept {
    mCapturing.store(enabled, std::memory_order_release);
}

void PacketHelperPlugin::setRules(std::vector<InterceptRule> rules) noexcept {
    try {
        mRules.setRules(std::move(rules));
    } catch (...) {}
}

void PacketHelperPlugin::forwardPacket(const PacketView& packet) noexcept {
    if (mCapturing.load(std::memory_order_acquire) && mUiAlive.load(std::memory_order_acquire)) {
        mUi.onPacket(packet);
    }
}

void PacketHelperPlugin::forwardCredential(SessionCredential credential) noexcept {
    if (mUiAlive.load(std::memory_order_acquire)) {
        mUi.onCredential(std::move(credential));
    }
}

} // namespace PacketHelper::Core
