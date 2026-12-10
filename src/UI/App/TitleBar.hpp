#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include <CloverUIKit/Framework/Animation.hpp>
#include <CloverUIKit/Framework/PopupMenu.hpp>
#include <CloverUIKit/Framework/Widget.hpp>
#include <CloverUIKit/Gfx/Theme.hpp>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class TitleBar final : public Widget {
public:
    TitleBar();

    void                setPaused(bool paused);
    void                setCustomChromeMode(bool customChrome);
    [[nodiscard]] float preferredHeight() const noexcept {
        return mCustomChrome ? Metrics::kTitleBarHeight : 28.0f;
    }

    std::function<std::vector<MenuItem>(int menuIndex)> onBuildMenu;
    std::function<void()>                               onMinimize;
    std::function<void()>                               onToggleMaximize;
    std::function<void()>                               onClose;

    bool                     openMenuByMnemonic(char upperChar);
    [[nodiscard]] CaptionHit hitTestCaption(PointF pos) const noexcept;

    void                     onLayout() override;
    void                     paint(Canvas& canvas) override;
    [[nodiscard]] CursorKind cursorAt(PointF pos) const override;
    bool                     onMouseMove(PointF pos, std::uint8_t mods) override;
    bool                     onMouseDown(PointF pos, MouseButton button, std::uint8_t mods) override;
    bool                     onMouseUp(PointF pos, MouseButton button, std::uint8_t mods) override;
    void                     onMouseLeave() override;

private:
    struct TopMenuDef {
        std::string label;
        char        mnemonic{};
        RectF       rect{};
        AnimFloat   hoverAnim;
    };

    void updateMenuRects(Canvas* canvasOrNull);
    void openTopMenu(int index);

    std::array<TopMenuDef, 7> mMenus;
    bool                      mCustomChrome{true};
    bool                      mPaused{false};

    int       mHoverMenu{-1};
    int       mOpenMenu{-1};
    int       mLastClosedMenu{-1};
    double    mLastClosedAt{0.0};
    AnimRect  mOpenPill;
    AnimFloat mOpenPillAlpha;

    int       mHoverCapBtn{0};
    int       mPressCapBtn{0};
    AnimFloat mMinAnim;
    AnimFloat mMaxAnim;
    AnimFloat mCloseAnim;
    AnimFloat mPauseBadgeAnim;

    RectF     mMinRect{};
    RectF     mMaxRect{};
    RectF     mCloseRect{};
    RectF     mBadgeRect{};
    PopupMenu mPopup;
};

} // namespace PacketHelper::UI
