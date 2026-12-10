#include "Data/SendWorker.hpp"

#include <utility>

namespace PacketHelper::UI {

SendWorker::SendWorker(HostController* const host, std::function<void()> wakeUi)
    : mHost(host), mWakeUi(std::move(wakeUi)), mThread([this] { threadLoop(); }) {}

SendWorker::~SendWorker() {
    stop();
}

std::uint64_t SendWorker::nextRequestId() noexcept {
    static std::atomic<std::uint64_t> sCounter{0};
    return ++sCounter;
}

void SendWorker::enqueueSend(const std::uint64_t id, std::string command, std::vector<std::uint8_t> body) {
    {
        const std::lock_guard lock(mReqMutex);
        mRequests.push_back(Request{false, id, std::move(command), std::move(body), 0});
    }
    mReqCv.notify_one();
}

void SendWorker::enqueueCall(const std::uint64_t       id,
                             std::string               command,
                             std::vector<std::uint8_t> body,
                             const int                 timeoutMs) {
    {
        const std::lock_guard lock(mReqMutex);
        mRequests.push_back(Request{true, id, std::move(command), std::move(body), timeoutMs});
    }
    mReqCv.notify_one();
}

void SendWorker::drainResults(std::vector<Result>& out) {
    const std::lock_guard lock(mResMutex);
    while (!mResults.empty()) {
        out.push_back(std::move(mResults.front()));
        mResults.pop_front();
    }
}

void SendWorker::stop() {
    {
        const std::lock_guard lock(mReqMutex);
        mStopping = true;
    }
    mReqCv.notify_all();
    if (mThread.joinable()) {
        mThread.join();
    }
}

void SendWorker::threadLoop() {
    while (true) {
        Request req;
        {
            std::unique_lock lock(mReqMutex);
            mReqCv.wait(lock, [this] { return mStopping || !mRequests.empty(); });
            if (mStopping && mRequests.empty()) {
                return;
            }
            req = std::move(mRequests.front());
            mRequests.pop_front();
        }

        Result res;
        res.isCall = req.isCall;
        res.id     = req.id;

        if (!req.isCall) {
            if (mHost != nullptr) {
                if (const auto seq = mHost->send(req.command, req.body); seq.has_value()) {
                    res.ok  = true;
                    res.seq = *seq;
                }
            }
        } else {
            if (mHost != nullptr) {
                CallResponse resp = mHost->call(req.command, req.body, static_cast<std::uint32_t>(req.timeoutMs));
                res.ok            = resp.ok;
                res.seq           = resp.seq;
                res.command       = std::move(resp.command);
                res.body          = std::move(resp.body);
            }
        }

        {
            const std::lock_guard lock(mResMutex);
            mResults.push_back(std::move(res));
        }
        if (mWakeUi) {
            mWakeUi();
        }
    }
}

} // namespace PacketHelper::UI
