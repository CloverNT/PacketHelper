#pragma once

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/TextEdit.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "Data/OutputLog.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class OutputPane final : public Widget {
public:
    OutputPane();

    void refreshFromLog();
    void clearOutput();

    void onLayout() override;
    void paint(Canvas& canvas) override;

private:
    ComboBox   mSourceCombo;
    ToolButton mBtnClear{IconId::ClearList, "清空"};
    ToolButton mBtnWrap{IconId::WordWrap, "自动换行", true};
    ToolButton mBtnFollow{IconId::FollowTail, "跟随最新", true};
    TextEdit   mEdit{true};
    int        mFilterIndex{0};
};

} // namespace PacketHelper::UI
