#include "App/StatusBar.hpp"

#include <cstdio>

#include <CloverUIKit/Gfx/Theme.hpp>

namespace PacketHelper::UI {

void StatusBar::setPaused(const bool paused) {
    if (mPaused != paused) {
        mPaused = paused;
        invalidate();
    }
}

void StatusBar::setCounts(const int shown, const int total, const std::size_t dropped) {
    if (mShown != shown || mTotal != total || mDropped != dropped) {
        mShown   = shown;
        mTotal   = total;
        mDropped = dropped;
        invalidate();
    }
}

void StatusBar::setChannelReady(const bool ready) {
    if (mChannelReady != ready) {
        mChannelReady = ready;
        invalidate();
    }
}

void StatusBar::showTransientMessage(std::string msg, const int durationTicks) {
    mTransientMsg       = std::move(msg);
    mTransientTicksLeft = durationTicks;
    invalidate();
}

bool StatusBar::tick() {
    if (mTransientTicksLeft > 0) {
        --mTransientTicksLeft;
        if (mTransientTicksLeft == 0) {
            mTransientMsg.clear();
            return true;
        }
    }
    return false;
}

void StatusBar::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();

    const Color bg    = mPaused ? tk.statusPausedBg : tk.shellCanvas;
    const Color fg    = mPaused ? tk.textOnAccent : tk.textSecondary;
    const Color priFg = mPaused ? tk.textOnAccent : tk.textPrimary;

    canvas.fillRect(mRect, bg);
    if (!mPaused) {
        canvas.drawLine({mRect.x, mRect.y + 0.5f}, {mRect.right(), mRect.y + 0.5f}, tk.strokeSubtle, 1.0f);
    }

    const Color dotCol = mPaused ? tk.textOnAccent : tk.semanticSuccess;
    canvas.fillCircle({mRect.x + 14.0f, mRect.centerY()}, 3.5f, dotCol);

    std::string leftText = mPaused ? "已暂停" : "正在捕获";
    if (!mTransientMsg.empty()) {
        leftText += "  ·  " + mTransientMsg;
    }

    canvas.drawText(leftText,
                    {mRect.x + 24.0f, mRect.y, std::max(60.0f, mRect.w - 380.0f), mRect.h},
                    FontRole::UiSmall,
                    priFg,
                    HAlign::Left,
                    VAlign::Center,
                    true);

    float rightX = mRect.right() - 12.0f;

    const auto drawSegment = [&](const std::string_view text, const Color col) {
        const float w = canvas.measureText(text, FontRole::UiSmall).w;
        rightX -= w;
        canvas.drawText(text,
                        {rightX, mRect.y, w + 4.0f, mRect.h},
                        FontRole::UiSmall,
                        col,
                        HAlign::Left,
                        VAlign::Center,
                        false);
        rightX -= 16.0f;
    };

    const std::string chanText = mChannelReady ? "发送通道：就绪" : "发送通道：未就绪";
    drawSegment(chanText, mPaused ? fg : (mChannelReady ? fg : tk.textMuted));

    char countBuf[96]{};
    if (mShown == mTotal) {
        std::snprintf(countBuf, sizeof(countBuf), "共 %d 条", mTotal);
    } else {
        std::snprintf(countBuf, sizeof(countBuf), "已筛选 %d / %d", mShown, mTotal);
    }
    drawSegment(countBuf, fg);

    if (mDropped > 0) {
        char dropBuf[64]{};
        std::snprintf(dropBuf, sizeof(dropBuf), "溢出丢弃 %zu", mDropped);
        drawSegment(dropBuf, mPaused ? tk.textOnAccent : tk.semanticWarning);
    }
}

} // namespace PacketHelper::UI
