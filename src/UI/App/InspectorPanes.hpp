#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/HexView.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/TreeView.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "Data/Protobuf.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class StructurePane final : public Widget {
public:
    StructurePane();

    void inspectPayload(std::span<const std::uint8_t> bytes, std::string_view command, bool isSend);
    void clear();

    void selectNodeAtByteOffset(std::size_t byteOffset);
    void refreshSchemaCompletions();
    void refreshThemeColors();

    [[nodiscard]] std::vector<pb::Span> currentSpans() const;

    std::function<void(std::size_t offset, std::size_t len)> onSpanSelected;
    std::function<void()>                                    onSpansChanged;

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    void applyCurrentSchema();
    void rebuildTreeRows();
    void setAllExpanded(bool exp);
    void showNodeMenu(pb::Node* node, PointF screenPt);

    ToolButton mBtnExpand{IconId::ExpandAll, {}};
    ToolButton mBtnCollapse{IconId::CollapseAll, {}};
    TextEdit   mSchemaEdit{false};
    TreeView   mTree;
    PopupMenu  mMenu;

    pb::TreeDocument          mDoc;
    std::vector<std::uint8_t> mRawBytes;
    std::string               mCommand;
    bool                      mIsSend{true};
    bool                      mAutoMapped{false};
    bool                      mApplyingAutoText{false};
};

class BytesPane final : public Widget {
public:
    BytesPane();

    void setPayload(std::span<const std::uint8_t> bytes, std::vector<pb::Span> spans);
    void updateSpans(std::vector<pb::Span> spans);
    void selectSpan(std::size_t offset, std::size_t len);
    void clear();

    std::function<void(std::size_t byteOffset)> onByteClicked;

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    HexView mHex;
};

class TextPane final : public Widget {
public:
    TextPane();

    void setPayload(std::span<const std::uint8_t> bytes);
    void clear();

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    ToolButton  mBtnWrap{IconId::WordWrap, "自动换行", true};
    ToolButton  mBtnCopy{IconId::Copy, "复制"};
    TextEdit    mEdit{true};
    std::string mModeBadge{"无数据"};
};

} // namespace PacketHelper::UI
