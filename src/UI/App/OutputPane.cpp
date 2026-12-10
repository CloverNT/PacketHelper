#include "App/OutputPane.hpp"

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI {

OutputPane::OutputPane() {
    mSourceCombo.setItems({"全部", "常规", "发送", "协议", "规则"});
    mSourceCombo.setCurrentIndex(0, false);
    mSourceCombo.onChanged = [this](const int idx) {
        mFilterIndex = idx;
        refreshFromLog();
    };

    mBtnWrap.setChecked(false);
    mBtnFollow.setChecked(true);

    mBtnClear.onClick    = [this]() { clearOutput(); };
    mBtnWrap.onToggled   = [this](const bool w) { mEdit.setWordWrap(w); };
    mBtnFollow.onToggled = [this](const bool f) {
        if (f)
            mEdit.scrollToBottom();
    };

    mEdit.setReadOnly(true);
    mEdit.setBorderless(true);
    mEdit.setFontRole(FontRole::Mono);
    mEdit.setWordWrap(false);
    mEdit.setPlaceholder("暂无日志");
    mEdit.setLineColorizer([](const std::string_view line) -> Color {
        const auto& tk = theme();
        if (Util::containsInsensitive(line, "失败") || Util::containsInsensitive(line, "错误") ||
            Util::containsInsensitive(line, "超时")) {
            return tk.semanticError;
        }
        if (Util::containsInsensitive(line, "警告") || Util::containsInsensitive(line, "丢弃")) {
            return tk.semanticWarning;
        }
        if (line.find("[发送]") != std::string_view::npos) {
            return tk.semanticSend;
        }
        if (line.find("[规则]") != std::string_view::npos) {
            return tk.accent;
        }
        return tk.textPrimary;
    });

    addChild(&mSourceCombo);
    addChild(&mBtnClear);
    addChild(&mBtnWrap);
    addChild(&mBtnFollow);
    addChild(&mEdit);
}

void OutputPane::clearOutput() {
    OutputLog::instance().clear();
    refreshFromLog();
}

void OutputPane::refreshFromLog() {
    std::string combined;
    for (const auto& e: OutputLog::instance().entries()) {
        if (mFilterIndex > 0 && static_cast<int>(e.source) != (mFilterIndex - 1)) {
            continue;
        }
        if (!combined.empty())
            combined.push_back('\n');
        combined.push_back('[');
        combined.append(e.time);
        combined.append("] [");
        combined.append(OutputLog::sourceName(e.source));
        combined.append("] ");
        combined.append(e.text);
    }

    mEdit.setText(std::move(combined), false);
    if (mBtnFollow.isChecked()) {
        mEdit.scrollToBottom();
    }
}

void OutputPane::onLayout() {
    constexpr float kSubH = 30.0f;
    const float     y     = mRect.y + 3.0f;

    mSourceCombo.setRect({mRect.x + 56.0f, y, 102.0f, 24.0f});
    mBtnClear.setRect({mRect.x + 170.0f, y, 72.0f, 24.0f});
    mBtnWrap.setRect({mRect.x + 246.0f, y, 96.0f, 24.0f});
    mBtnFollow.setRect({mRect.x + 346.0f, y, 96.0f, 24.0f});

    mEdit.setRect({mRect.x, mRect.y + kSubH, mRect.w, std::max(0.0f, mRect.h - kSubH)});
}

void OutputPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();
    canvas.fillRect(mRect, tk.panelSurface);

    canvas.drawText("来源：",
                    {mRect.x + 10.0f, mRect.y, 46.0f, 30.0f},
                    FontRole::UiRegular,
                    tk.textSecondary,
                    HAlign::Left,
                    VAlign::Center,
                    false);
    mSourceCombo.paint(canvas);
    canvas.drawLine({mRect.x + 163.0f, mRect.y + 7.0f}, {mRect.x + 163.0f, mRect.y + 23.0f}, tk.strokeSubtle, 1.0f);
    mBtnClear.paint(canvas);
    mBtnWrap.paint(canvas);
    mBtnFollow.paint(canvas);
    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);

    mEdit.paint(canvas);
}

} // namespace PacketHelper::UI
