#pragma once

#include <functional>
#include <string>

#include <CloverUIKit/Framework/Controls.hpp>
#include <CloverUIKit/Framework/Widget.hpp>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class ToolBar final : public Widget {
public:
    ToolBar();

    void setPaused(bool paused);
    void setHasSelection(bool hasSel);
    void setSchemaStatus(std::string status);

    std::function<void()>       onNewPacket;
    std::function<void()>       onOpenSession;
    std::function<void()>       onSaveSession;
    std::function<void(bool)>   onTogglePause;
    std::function<void()>       onClearCapture;
    std::function<void()>       onEditResend;
    std::function<void()>       onFocusSearch;
    std::function<void(PointF)> onSchemaBadgeClicked;

    void                     onLayout() override;
    void                     paint(Canvas& canvas) override;
    [[nodiscard]] CursorKind cursorAt(PointF pos) const override;
    bool                     onMouseMove(PointF pos, std::uint8_t mods) override;
    bool                     onMouseDown(PointF pos, MouseButton button, std::uint8_t mods) override;
    void                     onMouseLeave() override;

private:
    ToolButton mBtnNew{IconId::NewPacket, {}};
    ToolButton mBtnOpen{IconId::OpenSession, {}};
    ToolButton mBtnSave{IconId::SaveSession, {}};

    ToolButton mBtnPause{IconId::PauseCapture, "暂停捕获", true};
    ToolButton mBtnClear{IconId::ClearList, "清空"};

    ToolButton mBtnResend{IconId::EditResend, "编辑并重发"};
    ToolButton mBtnFind{IconId::Search, {}};

    float       mDiv1X{};
    float       mDiv2X{};
    std::string mSchemaStatus{"未加载 Proto"};
    RectF       mSchemaRect{};
    bool        mHoverSchema{false};
    AnimFloat   mSchemaHoverAnim;
};

} // namespace PacketHelper::UI
