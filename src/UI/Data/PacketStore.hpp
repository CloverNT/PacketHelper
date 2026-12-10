#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "Data/PacketRecord.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class PacketStore {
public:
    static constexpr std::size_t kSoftCap = 500'000;

    void                      push(PacketRecord&& record);
    std::size_t               drain(std::vector<PacketRecord>& out, std::size_t maxCount);
    void                      clear();
    [[nodiscard]] std::size_t pending() const;
    [[nodiscard]] std::size_t droppedCount() const;

private:
    mutable std::mutex       mMutex;
    std::deque<PacketRecord> mPending;
    std::size_t              mDropped{};
};

class PacketBuffer {
public:
    enum Direction { DirAll = 0, DirSend = 1, DirRecv = 2 };
    enum Channel { ChanAll = 0, ChanSso = 1, ChanO3 = 2 };

    static constexpr std::size_t kMaxRows = 200'000;

    std::size_t appendBatch(std::vector<PacketRecord>& batch);
    void        clear();

    void setDirectionFilter(int dir);
    void setChannelFilter(int chan);
    void setSearch(std::string_view query, bool searchBody);

    [[nodiscard]] int totalCount() const noexcept {
        return static_cast<int>(mRecords.size());
    }
    [[nodiscard]] int shownCount() const noexcept {
        return static_cast<int>(mFiltered.size());
    }
    [[nodiscard]] const PacketRecord*             shownAt(int shownRow) const noexcept;
    [[nodiscard]] const PacketRecord*             rawAt(int rawRow) const noexcept;
    [[nodiscard]] const std::deque<PacketRecord>& allRecords() const noexcept {
        return mRecords;
    }

    [[nodiscard]] int findShownRowByCaptureId(std::uint64_t captureId) const noexcept;

private:
    [[nodiscard]] bool matches(const PacketRecord& rec) const;
    void               rebuildIndex();

    std::deque<PacketRecord> mRecords;
    std::vector<int>         mFiltered;

    int         mDir{DirAll};
    int         mChan{ChanAll};
    std::string mQuery;
    std::string mQueryNoSpaceLower;
    bool        mSearchBody{false};
};

} // namespace PacketHelper::UI
