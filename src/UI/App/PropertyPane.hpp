#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/TreeView.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "Data/PacketRecord.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class PropertyPane final : public Widget {
public:
    PropertyPane();

    void inspectPacket(const PacketRecord* rec);

    void onLayout() override;
    void paint(Canvas& canvas) override;
    bool onKeyDown(Key key, std::uint8_t mods) override;

private:
    struct PropEntry {
        std::string category;
        std::string name;
        std::string value;
        std::string description;
        FontRole    valFont{FontRole::UiRegular};
    };

    void rebuildGrid();
    void showContextMenu(int rowIdx, PointF screenPt);

    ToolButton mBtnCat{IconId::Categorized, {}, true};
    ToolButton mBtnAlpha{IconId::SortAlpha, {}, true};
    TextEdit   mFilterEdit{false};
    TreeView   mGrid;
    PopupMenu  mMenu;

    bool                   mCategorized{true};
    bool                   mCatCollapsed[3]{false, false, false};
    std::vector<PropEntry> mProps;
    int                    mSelectedPropIdx{-1};
};

} // namespace PacketHelper::UI
