#include "Data/PacketStore.hpp"

#include <algorithm>
#include <utility>

#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI {

void PacketStore::push(PacketRecord&& record) {
    const std::lock_guard lock(mMutex);
    if (mPending.size() >= kSoftCap) {
        const std::size_t drop = mPending.size() / 4 + 1;
        for (std::size_t i = 0; i < drop && !mPending.empty(); ++i) {
            mPending.pop_front();
        }
        mDropped += drop;
    }
    mPending.push_back(std::move(record));
}

std::size_t PacketStore::drain(std::vector<PacketRecord>& out, const std::size_t maxCount) {
    const std::lock_guard lock(mMutex);
    const std::size_t     take = (maxCount == 0) ? mPending.size() : std::min(maxCount, mPending.size());
    out.reserve(out.size() + take);
    for (std::size_t i = 0; i < take; ++i) {
        out.push_back(std::move(mPending.front()));
        mPending.pop_front();
    }
    return take;
}

void PacketStore::clear() {
    const std::lock_guard lock(mMutex);
    mPending.clear();
}

std::size_t PacketStore::pending() const {
    const std::lock_guard lock(mMutex);
    return mPending.size();
}

std::size_t PacketStore::droppedCount() const {
    const std::lock_guard lock(mMutex);
    return mDropped;
}

std::size_t PacketBuffer::appendBatch(std::vector<PacketRecord>& batch) {
    if (batch.empty()) {
        return 0;
    }
    if (batch.size() > kMaxRows) {
        batch.erase(batch.begin(), batch.begin() + static_cast<std::ptrdiff_t>(batch.size() - kMaxRows));
    }

    std::size_t droppedFront = 0;
    if (mRecords.size() + batch.size() > kMaxRows) {
        droppedFront = std::min(mRecords.size(), mRecords.size() + batch.size() - kMaxRows);
        for (std::size_t i = 0; i < droppedFront; ++i) {
            mRecords.pop_front();
        }
        if (!mFiltered.empty()) {
            const int  dropInt   = static_cast<int>(droppedFront);
            const auto firstKeep = std::ranges::lower_bound(mFiltered, dropInt);
            if (firstKeep == mFiltered.end()) {
                mFiltered.clear();
            } else {
                if (firstKeep != mFiltered.begin()) {
                    mFiltered.erase(mFiltered.begin(), firstKeep);
                }
                for (int& idx: mFiltered) {
                    idx -= dropInt;
                }
            }
        }
    }

    const int startIdx = static_cast<int>(mRecords.size());
    for (auto& r: batch) {
        mRecords.push_back(std::move(r));
    }

    const int endIdx = static_cast<int>(mRecords.size());
    for (int i = startIdx; i < endIdx; ++i) {
        if (matches(mRecords[static_cast<std::size_t>(i)])) {
            mFiltered.push_back(i);
        }
    }
    return droppedFront;
}

void PacketBuffer::clear() {
    mRecords.clear();
    mFiltered.clear();
}

void PacketBuffer::setDirectionFilter(const int dir) {
    if (mDir != dir) {
        mDir = dir;
        rebuildIndex();
    }
}

void PacketBuffer::setChannelFilter(const int chan) {
    if (mChan != chan) {
        mChan = chan;
        rebuildIndex();
    }
}

void PacketBuffer::setSearch(const std::string_view query, const bool searchBody) {
    const std::string trimmed = Util::trim(query);
    if (mQuery == trimmed && mSearchBody == searchBody) {
        return;
    }
    mQuery      = trimmed;
    mSearchBody = searchBody;
    mQueryNoSpaceLower.clear();
    for (const char c: mQuery) {
        if (c != ' ' && c != '\t') {
            mQueryNoSpaceLower.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
        }
    }
    rebuildIndex();
}

const PacketRecord* PacketBuffer::shownAt(const int shownRow) const noexcept {
    if (shownRow < 0 || shownRow >= static_cast<int>(mFiltered.size())) {
        return nullptr;
    }
    return rawAt(mFiltered[static_cast<std::size_t>(shownRow)]);
}

const PacketRecord* PacketBuffer::rawAt(const int rawRow) const noexcept {
    if (rawRow < 0 || rawRow >= static_cast<int>(mRecords.size())) {
        return nullptr;
    }
    return &mRecords[static_cast<std::size_t>(rawRow)];
}

int PacketBuffer::findShownRowByCaptureId(const std::uint64_t captureId) const noexcept {
    if (mFiltered.empty()) {
        return -1;
    }
    const auto it = std::lower_bound(mFiltered.begin(),
                                     mFiltered.end(),
                                     captureId,
                                     [this](const int rawIdx, const std::uint64_t targetId) noexcept {
                                         return mRecords[static_cast<std::size_t>(rawIdx)].captureId < targetId;
                                     });
    if (it != mFiltered.end()) {
        const auto& rec = mRecords[static_cast<std::size_t>(*it)];
        if (rec.captureId == captureId) {
            return static_cast<int>(std::distance(mFiltered.begin(), it));
        }
    }
    for (std::size_t i = 0; i < mFiltered.size(); ++i) {
        if (mRecords[static_cast<std::size_t>(mFiltered[i])].captureId == captureId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool PacketBuffer::matches(const PacketRecord& rec) const {
    if (mDir == DirSend && !rec.isSend())
        return false;
    if (mDir == DirRecv && rec.isSend())
        return false;
    if (mChan == ChanSso && rec.isO3())
        return false;
    if (mChan == ChanO3 && !rec.isO3())
        return false;

    if (!mQuery.empty()) {
        if (Util::containsInsensitive(rec.command, mQuery)) {
            return true;
        }
        if (!mSearchBody) {
            return false;
        }
        const std::string_view bodyStr(reinterpret_cast<const char*>(rec.body.data()), rec.body.size());
        if (Util::containsInsensitive(bodyStr, mQuery)) {
            return true;
        }
        if (!mQueryNoSpaceLower.empty() && !rec.body.empty()) {
            if (Util::containsHexNibbles(rec.body, mQueryNoSpaceLower)) {
                return true;
            }
        }
        return false;
    }
    return true;
}

void PacketBuffer::rebuildIndex() {
    mFiltered.clear();
    mFiltered.reserve(mRecords.size());
    for (int i = 0; i < static_cast<int>(mRecords.size()); ++i) {
        if (matches(mRecords[static_cast<std::size_t>(i)])) {
            mFiltered.push_back(i);
        }
    }
}

} // namespace PacketHelper::UI
