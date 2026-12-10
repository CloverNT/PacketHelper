#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include <CloverUIKit/Framework/Animation.hpp>
#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/TreeView.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "App/InspectorPanes.hpp"
#include "Data/PacketRecord.hpp"
#include "Data/Protobuf.hpp"
#include "Data/SendWorker.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class ComposerView final : public Widget {
public:
    explicit ComposerView(SendWorker* worker);

    void loadFromPacket(const PacketRecord& rec);
    void refreshCompletions();
    void refreshThemeColors();
    bool handleSendResult(const SendWorker::Result& res);

    [[nodiscard]] std::string currentCommand() const {
        return mCmdEdit.text();
    }

    void                     onLayout() override;
    void                     paint(Canvas& canvas) override;
    [[nodiscard]] CursorKind cursorAt(PointF pos) const override;
    bool                     onMouseMove(PointF pos, std::uint8_t mods) override;
    bool                     onMouseDown(PointF pos, MouseButton button, std::uint8_t mods) override;
    bool                     onMouseUp(PointF pos, MouseButton button, std::uint8_t mods) override;
    void                     onMouseLeave() override;

private:
    enum class ReqMode : std::uint8_t { ProtoTree = 0, HexText = 1, Utf8Text = 2 };

    void                                    switchReqMode(ReqMode newMode);
    [[nodiscard]] std::vector<std::uint8_t> buildRequestBytes() const;

    void rebuildReqTree();
    void applyReqSchema();
    void handleReqTreeDoubleClick(int rowIdx, int colIdx, void* ptr);
    void showReqTreeMenu(pb::Node* node, PointF screenPt);

    void doSend(bool waitResponse);
    void switchRespTab(int idx);

    SendWorker*                           mWorker{};
    std::uint64_t                         mPendingReqId{};
    std::chrono::steady_clock::time_point mSendStartTime{};

    TextEdit    mCmdEdit{false};
    SpinBox     mTimeoutSpin{100, 60000, 500, 5000};
    SplitButton mSendBtn{"发送并等待", IconId::SendWait};

    ReqMode    mReqMode{ReqMode::ProtoTree};
    RectF      mReqTabRects[3]{};
    int        mHoverReqTab{-1};
    AnimFloat  mReqTabHover[3]{};
    AnimRect   mReqIndicator;
    float      mReqDividerX{0.0f};
    ToolButton mBtnAddField{IconId::Add, "字段"};
    ToolButton mBtnAddSub{IconId::AddChild, "子字段"};
    ToolButton mBtnDelNode{IconId::Delete, "删除"};
    TextEdit   mReqSchemaEdit{false};

    pb::TreeDocument mReqDoc;
    TreeView         mReqTree;
    TextEdit         mReqHexEdit{true};
    TextEdit         mReqUtf8Edit{true};
    PopupMenu        mReqMenu;

    float     mReqRatio{0.55f};
    RectF     mSplitterRect{};
    bool      mHoverSplit{false};
    bool      mDragSplit{false};
    AnimFloat mSplitAnim;

    InfoBar       mRespInfo;
    int           mRespTab{0};
    RectF         mRespTabRects[3]{};
    int           mHoverRespTab{-1};
    AnimFloat     mRespTabHover[3]{};
    AnimRect      mRespIndicator;
    StructurePane mRespStruct;
    BytesPane     mRespBytes;
    TextPane      mRespText;
};

} // namespace PacketHelper::UI
