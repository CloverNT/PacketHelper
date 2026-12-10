#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Core/PacketTypes.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class SendWorker {
public:
    struct Result {
        bool                      isCall{false};
        std::uint64_t             id{};
        bool                      ok{false};
        std::uint32_t             seq{};
        std::string               command;
        std::vector<std::uint8_t> body;
    };

    SendWorker(HostController* host, std::function<void()> wakeUi);
    ~SendWorker();

    SendWorker(const SendWorker&)            = delete;
    SendWorker& operator=(const SendWorker&) = delete;

    [[nodiscard]] static std::uint64_t nextRequestId() noexcept;

    void enqueueSend(std::uint64_t id, std::string command, std::vector<std::uint8_t> body);
    void enqueueCall(std::uint64_t id, std::string command, std::vector<std::uint8_t> body, int timeoutMs);

    void drainResults(std::vector<Result>& out);
    void stop();

private:
    struct Request {
        bool                      isCall{false};
        std::uint64_t             id{};
        std::string               command;
        std::vector<std::uint8_t> body;
        int                       timeoutMs{5000};
    };

    void threadLoop();

    HostController*       mHost{};
    std::function<void()> mWakeUi;

    std::mutex              mReqMutex;
    std::condition_variable mReqCv;
    std::deque<Request>     mRequests;
    bool                    mStopping{false};

    std::mutex         mResMutex;
    std::deque<Result> mResults;

    std::thread mThread;
};

} // namespace PacketHelper::UI
