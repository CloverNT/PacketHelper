#pragma once

#include <cstddef>
#include <string>

#include <CloverUIKit/Framework/Widget.hpp>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class StatusBar final : public Widget {
public:
    void setPaused(bool paused);
    void setCounts(int shown, int total, std::size_t dropped);
    void setChannelReady(bool ready);
    void showTransientMessage(std::string msg, int durationTicks = 140);
    bool tick();

    void paint(Canvas& canvas) override;

private:
    bool        mPaused{false};
    int         mShown{};
    int         mTotal{};
    std::size_t mDropped{};
    bool        mChannelReady{false};

    std::string mTransientMsg;
    int         mTransientTicksLeft{};
};

} // namespace PacketHelper::UI
