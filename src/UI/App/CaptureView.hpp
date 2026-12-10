#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/TableView.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/Widget.hpp>
#include <CloverUIKit/Util/Settings.hpp>

#include "Core/PacketTypes.hpp"
#include "Data/PacketStore.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class CaptureView final : public Widget {
public:
    CaptureView();

    void appendPackets(std::vector<PacketRecord>& batch);
    void replaceAllPackets(std::vector<PacketRecord> records);
    void clearAll();

    [[nodiscard]] const PacketBuffer& buffer() const noexcept {
        return mBuffer;
    }
    [[nodiscard]] const PacketRecord* selectedPacket() const noexcept;

    void              setDirectionFilter(int dir);
    [[nodiscard]] int directionFilter() const noexcept {
        return mDirFilter;
    }

    void              setChannelFilter(int chan);
    [[nodiscard]] int channelFilter() const noexcept {
        return mChanFilter;
    }

    void               setFollowTail(bool follow);
    [[nodiscard]] bool followTail() const noexcept {
        return mBtnFollow.isChecked();
    }

    void focusSearchBox();
    void resetColumns() {
        mTable.resetColumns();
    }

    void saveSettings(Util::Settings& s) const;
    void restoreSettings(const Util::Settings& s);

    std::function<void(const PacketRecord*)>                   onPacketSelected;
    std::function<void(const PacketRecord&)>                   onEditAndResend;
    std::function<void(std::string_view cmd, PacketKind kind)> onCreateRuleFromPacket;
    std::function<void()>                                      onCountsChanged;

    void onLayout() override;
    void paint(Canvas& canvas) override;
    bool onKeyDown(Key key, std::uint8_t mods) override;

private:
    enum ColId {
        ColIdNum = 0,
        ColTime,
        ColDir,
        ColChan,
        ColSeq,
        ColCommand,
        ColUin,
        ColEnc,
        ColLen,
    };

    void queryCellFast(int row, int colId, TableView::FastCell& out) const noexcept;
    void refreshAfterFilterChange();
    void showRowMenu(int row, PointF screenPt);

    PacketBuffer  mBuffer;
    std::uint64_t mSelectedCaptureId{};
    int           mDirFilter{PacketBuffer::DirAll};
    int           mChanFilter{PacketBuffer::ChanAll};

    ComboBox   mDirCombo;
    ComboBox   mChanCombo;
    ToolButton mBtnFollow{IconId::FollowTail, "跟随最新", true};
    ToolButton mBtnSearchBody{IconId::FilterBody, "搜索载荷", true};
    TextEdit   mSearchEdit{false};
    TableView  mTable;
    PopupMenu  mMenu;
};

} // namespace PacketHelper::UI
