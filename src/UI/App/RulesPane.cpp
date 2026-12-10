#include "App/RulesPane.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Json.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "App/AppPaths.hpp"
#include "Data/OutputLog.hpp"

namespace PacketHelper::UI {

namespace {

    constexpr std::uint8_t bitFor(const PacketKind kind) noexcept {
        return static_cast<std::uint8_t>(1u << static_cast<std::uint8_t>(kind));
    }

} // namespace

std::uint8_t RulesPane::kindMaskForPreset(const int preset) noexcept {
    switch (preset) {
    case 0:
        return bitFor(PacketKind::SsoSend);
    case 1:
        return bitFor(PacketKind::SsoRecv);
    case 2:
        return static_cast<std::uint8_t>(bitFor(PacketKind::SsoSend) | bitFor(PacketKind::SsoRecv));
    case 3:
        return bitFor(PacketKind::O3Send);
    case 4:
        return bitFor(PacketKind::O3Recv);
    case 5:
        return static_cast<std::uint8_t>(bitFor(PacketKind::SsoSend) | bitFor(PacketKind::O3Send));
    case 6:
    default:
        return 0x0Fu;
    }
}

std::string_view RulesPane::presetName(const int preset) noexcept {
    switch (preset) {
    case 0:
        return "SSO 发送";
    case 1:
        return "SSO 接收";
    case 2:
        return "SSO 双向";
    case 3:
        return "o3 发送";
    case 4:
        return "o3 接收";
    case 5:
        return "全部发送";
    case 6:
    default:
        return "全部通道";
    }
}

std::string_view RulesPane::matchName(const MatchMode mode) noexcept {
    switch (mode) {
    case MatchMode::Prefix:
        return "前缀匹配";
    case MatchMode::Exact:
        return "精确匹配";
    case MatchMode::Substring:
    default:
        return "包含子串";
    }
}

std::string_view RulesPane::actionName(const RuleAction act) noexcept {
    switch (act) {
    case RuleAction::Drop:
        return "丢弃数据包";
    case RuleAction::Replace:
        return "替换载荷";
    case RuleAction::Observe:
    default:
        return "仅记录";
    }
}

std::string RulesPane::validateRuleWarning(const RuleItem& r, bool& isError) {
    isError = false;
    if (Util::trim(r.pattern).empty()) {
        isError = true;
        return "命令匹配表达式为空";
    }

    const std::uint8_t mask = kindMaskForPreset(r.streamPreset);
    if (mask == bitFor(PacketKind::O3Recv) && r.action != RuleAction::Observe) {
        isError = true;
        return "o3 接收通道仅支持记录，不支持丢弃或替换载荷";
    }
    if (mask == bitFor(PacketKind::SsoRecv) && r.action == RuleAction::Replace) {
        isError = true;
        return "SSO 接收通道不支持替换载荷，仅支持记录或丢弃";
    }
    if (((mask & bitFor(PacketKind::O3Recv)) != 0 && r.action != RuleAction::Observe) ||
        ((mask & bitFor(PacketKind::SsoRecv)) != 0 && r.action == RuleAction::Replace)) {
        return "所选通道包含不支持该动作的接收方向，对应方向将跳过处理";
    }

    if (r.action == RuleAction::Replace) {
        int hexDigits = 0;
        for (const char ch: r.payloadHex) {
            const auto uc = static_cast<unsigned char>(ch);
            if (std::isspace(uc) || ch == '-' || ch == ':')
                continue;
            if (!std::isxdigit(uc)) {
                isError = true;
                return "替换载荷包含无效十六进制字符";
            }
            ++hexDigits;
        }
        if ((hexDigits & 1) != 0) {
            isError = true;
            return "替换载荷十六进制位数必须为偶数";
        }
    }
    return {};
}

RulesPane::RulesPane(HostController* const host) : mHost(host) {
    mBtnUp.setTooltip("上移规则");
    mBtnDown.setTooltip("下移规则");
    mBtnApply.setTooltip("应用当前规则");
    mBtnReload.setTooltip("放弃未保存修改");

    mBtnAdd.onClick = [this]() {
        RuleItem item;
        item.enabled      = true;
        item.streamPreset = 0;
        item.matchMode    = MatchMode::Substring;
        item.pattern      = "OidbSvcTrpcTcp.";
        item.action       = RuleAction::Observe;
        mRules.push_back(std::move(item));
        mTable.setRowCount(static_cast<int>(mRules.size()));
        mTable.setSelectedRow(static_cast<int>(mRules.size()) - 1, false, true);
        setDirty(true);
    };

    mBtnDel.onClick = [this]() {
        const int r = mTable.selectedRow();
        if (r >= 0 && r < static_cast<int>(mRules.size())) {
            mRules.erase(mRules.begin() + r);
            mTable.setRowCount(static_cast<int>(mRules.size()));
            setDirty(true);
        }
    };

    mBtnUp.onClick = [this]() {
        const int r = mTable.selectedRow();
        if (r > 0 && r < static_cast<int>(mRules.size())) {
            std::swap(mRules[r], mRules[r - 1]);
            mTable.setSelectedRow(r - 1, false, true);
            setDirty(true);
        }
    };

    mBtnDown.onClick = [this]() {
        const int r = mTable.selectedRow();
        if (r >= 0 && r + 1 < static_cast<int>(mRules.size())) {
            std::swap(mRules[r], mRules[r + 1]);
            mTable.setSelectedRow(r + 1, false, true);
            setDirty(true);
        }
    };

    mBtnApply.onClick  = [this]() { applyRulesToCore(); };
    mBtnReload.onClick = [this]() { loadFromDisk(); };

    mTable.setShowGridLines(true);
    mTable.setAllowColumnReorder(false);
    mTable.setEmptyText("暂无拦截规则。点击“新建规则”或在捕获列表中右键数据包创建。");
    mTable.setColumns({
            {ColEnable, "启用", 48.0f, 48.0f, 42.0f, true, false, false, HAlign::Center, FontRole::UiRegular},
            {ColStream, "匹配范围", 104.0f, 104.0f, 80.0f, true, false, false, HAlign::Left, FontRole::UiRegular},
            {ColMatch, "匹配方式", 94.0f, 94.0f, 76.0f, true, false, false, HAlign::Left, FontRole::UiRegular},
            {ColPattern, "命令匹配", 230.0f, 230.0f, 120.0f, true, false, false, HAlign::Left, FontRole::Mono},
            {ColAction, "动作", 120.0f, 120.0f, 90.0f, true, false, false, HAlign::Left, FontRole::UiRegular},
            {ColPayload, "替换载荷 (Hex)", 220.0f, 220.0f, 110.0f, true, true, true, HAlign::Left, FontRole::Mono},
    });

    mTable.onQueryCell    = [this](const int r, const int c) { return queryCell(r, c); };
    mTable.onCellClicked  = [this](const int r, const int c, PointF) { handleCellClick(r, c); };
    mTable.onRowActivated = [this](const int r, const int c) { handleRowDoubleClick(r, c); };
    mTable.onContextMenu  = [this](const int r, const PointF scr) { showRowContextMenu(r, scr); };

    for (Widget* w:
         std::initializer_list<Widget*>{&mBtnAdd, &mBtnDel, &mBtnUp, &mBtnDown, &mBtnApply, &mBtnReload, &mTable}) {
        addChild(w);
    }
}

void RulesPane::setDirty(const bool d) {
    if (mDirty != d) {
        mDirty = d;
        if (onDirtyChanged)
            onDirtyChanged(mDirty);
    }
    invalidate();
}

void RulesPane::addRuleForPacket(const std::string_view command, const PacketKind kind) {
    RuleItem r;
    r.enabled = true;
    switch (kind) {
    case PacketKind::SsoSend:
        r.streamPreset = 0;
        break;
    case PacketKind::SsoRecv:
        r.streamPreset = 1;
        break;
    case PacketKind::O3Send:
        r.streamPreset = 3;
        break;
    case PacketKind::O3Recv:
        r.streamPreset = 4;
        break;
    }
    r.matchMode = MatchMode::Exact;
    r.pattern   = std::string(command);
    r.action    = (kind == PacketKind::O3Recv) ? RuleAction::Observe : RuleAction::Drop;

    mRules.push_back(std::move(r));
    mTable.setRowCount(static_cast<int>(mRules.size()));
    mTable.setSelectedRow(static_cast<int>(mRules.size()) - 1, false, true);
    setDirty(true);
}

TableView::CellData RulesPane::queryCell(const int row, const int colId) const {
    TableView::CellData cd;
    if (row < 0 || row >= static_cast<int>(mRules.size()))
        return cd;
    const RuleItem& r  = mRules[row];
    const auto&     tk = theme();

    bool              isErr = false;
    const std::string warn  = validateRuleWarning(r, isErr);

    switch (colId) {
    case ColEnable:
        cd.checkable = true;
        cd.checked   = r.enabled;
        break;
    case ColStream:
        cd.text = std::string(presetName(r.streamPreset));
        break;
    case ColMatch:
        cd.text = std::string(matchName(r.matchMode));
        cd.fg   = tk.textSecondary;
        break;
    case ColPattern:
        cd.text = r.pattern.empty() ? "(双击输入命令)" : r.pattern;
        cd.fg   = r.pattern.empty() ? tk.textMuted : tk.textPrimary;
        if (!warn.empty()) {
            cd.badgeIcon  = isErr ? IconId::ErrorCircle : IconId::WarningTri;
            cd.badgeColor = isErr ? tk.semanticError : tk.semanticWarning;
            cd.tooltip    = warn;
        }
        break;
    case ColAction:
        cd.text = std::string(actionName(r.action));
        if (r.action == RuleAction::Drop)
            cd.fg = tk.semanticError;
        else if (r.action == RuleAction::Replace)
            cd.fg = tk.accent;
        else
            cd.fg = tk.semanticSuccess;
        if (!warn.empty())
            cd.tooltip = warn;
        break;
    case ColPayload:
        if (r.action != RuleAction::Replace) {
            cd.text = "—";
            cd.fg   = tk.textDisabled;
        } else {
            cd.text = r.payloadHex.empty() ? "(0 字节，双击编辑 Hex)" : r.payloadHex;
            cd.fg   = r.payloadHex.empty() ? tk.textMuted : tk.textPrimary;
        }
        break;
    }
    return cd;
}

void RulesPane::handleCellClick(const int row, const int colId) {
    if (row < 0 || row >= static_cast<int>(mRules.size()))
        return;

    if (colId == ColEnable) {
        mRules[row].enabled = !mRules[row].enabled;
        setDirty(true);
        return;
    }
    if (colId == ColStream) {
        std::vector<std::string> opts = {
                "SSO 发送", "SSO 接收", "SSO 双向", "o3 发送", "o3 接收", "全部发送", "全部通道"};
        mTable.beginInlineComboEdit(
                row, ColStream, std::move(opts), mRules[row].streamPreset, [this, row](const int idx) {
                    if (row < static_cast<int>(mRules.size())) {
                        mRules[row].streamPreset = idx;
                        if (idx == 4 && mRules[row].action != RuleAction::Observe) {
                            mRules[row].action = RuleAction::Observe;
                        } else if (idx == 1 && mRules[row].action == RuleAction::Replace) {
                            mRules[row].action = RuleAction::Drop;
                        }
                        setDirty(true);
                    }
                });
        return;
    }
    if (colId == ColMatch) {
        std::vector<std::string> opts = {"包含子串", "前缀匹配", "精确匹配"};
        mTable.beginInlineComboEdit(
                row, ColMatch, std::move(opts), static_cast<int>(mRules[row].matchMode), [this, row](const int idx) {
                    if (row < static_cast<int>(mRules.size())) {
                        mRules[row].matchMode = static_cast<MatchMode>(std::clamp(idx, 0, 2));
                        setDirty(true);
                    }
                });
        return;
    }
    if (colId == ColAction) {
        const int                preset = mRules[row].streamPreset;
        std::vector<std::string> opts;
        if (preset == 4) {
            opts = {"仅记录"};
        } else if (preset == 1) {
            opts = {"仅记录", "丢弃数据包"};
        } else {
            opts = {"仅记录", "丢弃数据包", "替换载荷"};
        }
        mTable.beginInlineComboEdit(row,
                                    ColAction,
                                    std::move(opts),
                                    std::min(static_cast<int>(mRules[row].action), static_cast<int>(opts.size()) - 1),
                                    [this, row](const int idx) {
                                        if (row < static_cast<int>(mRules.size())) {
                                            mRules[row].action = static_cast<RuleAction>(std::clamp(idx, 0, 2));
                                            setDirty(true);
                                        }
                                    });
    }
}

void RulesPane::handleRowDoubleClick(const int row, int colId) {
    if (row < 0 || row >= static_cast<int>(mRules.size()))
        return;
    if (colId < 0)
        colId = ColPattern;

    if (colId == ColPattern) {
        mTable.beginInlineTextEdit(row, ColPattern, mRules[row].pattern, [this, row](const std::string& val) {
            if (row < static_cast<int>(mRules.size())) {
                mRules[row].pattern = Util::trim(val);
                setDirty(true);
            }
        });
    } else if (colId == ColPayload && mRules[row].action == RuleAction::Replace) {
        mTable.beginInlineTextEdit(row, ColPayload, mRules[row].payloadHex, [this, row](const std::string& val) {
            if (row < static_cast<int>(mRules.size())) {
                mRules[row].payloadHex = Util::trim(val);
                setDirty(true);
            }
        });
    } else {
        handleCellClick(row, colId);
    }
}

void RulesPane::showRowContextMenu(const int row, const PointF screenPt) {
    if (!mCtx || !mCtx->window())
        return;
    std::vector<MenuItem> items;
    items.push_back(MenuItem::makeAction("新建规则(&N)", [this]() { mBtnAdd.onClick(); }, {}, IconId::Add));
    if (row >= 0 && row < static_cast<int>(mRules.size())) {
        items.push_back(MenuItem::makeAction(
                "编辑命令匹配(&E)", [this, row]() { handleRowDoubleClick(row, ColPattern); }, {}, IconId::EditResend));
        items.push_back(MenuItem::makeAction("删除规则(&D)", [this]() { mBtnDel.onClick(); }, "Del", IconId::Delete));
    }
    items.push_back(MenuItem::makeSeparator());
    items.push_back(MenuItem::makeAction("应用规则(&A)", [this]() { applyRulesToCore(); }, {}, IconId::Check));
    mMenu.showAtScreen(mCtx->window(), screenPt, std::move(items));
}

void RulesPane::loadFromDisk() {
    mRules.clear();
    const auto  path = AppPaths::pluginDir() / "rules.json";
    std::string raw;
    if (Util::readFileBytes(path, raw)) {
        Util::JsonValue root;
        if (Util::parseJson(raw, root) && root.isArray()) {
            for (const auto& item: root.asArray()) {
                if (!item.isObject())
                    continue;
                RuleItem r;
                r.enabled      = item.get("enabled").asBool(true);
                r.streamPreset = std::clamp(item.get("streamPreset").asInt(0), 0, 6);
                r.matchMode    = static_cast<MatchMode>(std::clamp(item.get("matchMode").asInt(0), 0, 2));
                r.pattern      = item.get("pattern").asString();
                r.action       = static_cast<RuleAction>(std::clamp(item.get("action").asInt(0), 0, 2));
                r.payloadHex   = item.get("payloadHex").asString();
                mRules.push_back(std::move(r));
            }
        }
    }
    mTable.setRowCount(static_cast<int>(mRules.size()));
    setDirty(false);
    applyRulesToCore();
}

bool RulesPane::saveToDisk() const {
    const auto path = AppPaths::pluginDir() / "rules.json";
    if (AppPaths::pluginDir().empty())
        return false;

    Util::JsonValue::Array arr;
    for (const auto& r: mRules) {
        Util::JsonValue::Object obj;
        obj.emplace_back("enabled", r.enabled);
        obj.emplace_back("streamPreset", r.streamPreset);
        obj.emplace_back("matchMode", static_cast<int>(r.matchMode));
        obj.emplace_back("pattern", r.pattern);
        obj.emplace_back("action", static_cast<int>(r.action));
        obj.emplace_back("payloadHex", r.payloadHex);
        arr.emplace_back(std::move(obj));
    }
    return Util::writeFileBytes(path, Util::dumpJson(Util::JsonValue(std::move(arr)), true));
}

void RulesPane::applyRulesToCore() {
    mTable.commitOrCancelInlineEdit(true);

    std::vector<InterceptRule> rules;
    rules.reserve(mRules.size());

    int activeCount = 0;
    for (const auto& r: mRules) {
        bool isErr = false;
        (void) validateRuleWarning(r, isErr);
        if (isErr || r.pattern.empty()) {
            continue;
        }

        InterceptRule ir;
        ir.kindMask  = kindMaskForPreset(r.streamPreset);
        ir.matchMode = r.matchMode;
        ir.pattern   = r.pattern;
        ir.action    = r.action;
        if (r.action == RuleAction::Replace) {
            ir.payload = Util::parseHex(r.payloadHex);
        }
        ir.enabled = r.enabled;
        if (r.enabled)
            ++activeCount;
        rules.push_back(std::move(ir));
    }

    const std::size_t totalApplied = rules.size();
    if (mHost) {
        mHost->setRules(std::move(rules));
    }
    (void) saveToDisk();
    setDirty(false);

    char msg[128]{};
    std::snprintf(msg, sizeof(msg), "已应用 %zu 条规则（启用 %d 条）", totalApplied, activeCount);
    logRules(msg);
}

void RulesPane::onLayout() {
    constexpr float kSubH = 30.0f;
    const float     y     = mRect.y + 3.0f;
    float           x     = mRect.x + 6.0f;

    mBtnAdd.setRect({x, y, 96.0f, 24.0f});
    x += 100.0f;
    mBtnDel.setRect({x, y, 68.0f, 24.0f});
    x += 72.0f;
    mBtnUp.setRect({x, y, 26.0f, 24.0f});
    x += 28.0f;
    mBtnDown.setRect({x, y, 26.0f, 24.0f});
    x += 36.0f;
    mBtnApply.setRect({x, y, 96.0f, 24.0f});
    x += 100.0f;
    mBtnReload.setRect({x, y, 68.0f, 24.0f});

    mTable.setRect({mRect.x, mRect.y + kSubH, mRect.w, std::max(0.0f, mRect.h - kSubH)});
}

void RulesPane::paint(Canvas& canvas) {
    if (!mVisible || mRect.empty())
        return;
    const auto& tk = theme();
    canvas.fillRect(mRect, tk.panelSurface);

    mBtnApply.setPrimary(mDirty);
    for (Widget* w: std::initializer_list<Widget*>{&mBtnAdd, &mBtnDel, &mBtnUp, &mBtnDown, &mBtnApply, &mBtnReload}) {
        w->paint(canvas);
    }
    canvas.drawLine({mBtnDown.rect().right() + 4.0f, mRect.y + 7.0f},
                    {mBtnDown.rect().right() + 4.0f, mRect.y + 23.0f},
                    tk.strokeSubtle,
                    1.0f);

    if (mDirty) {
        canvas.drawText("● 有未应用的修改",
                        {mBtnReload.rect().right() + 12.0f,
                         mRect.y,
                         std::max(0.0f, mRect.right() - mBtnReload.rect().right() - 20.0f),
                         30.0f},
                        FontRole::UiSmall,
                        tk.semanticWarning,
                        HAlign::Left,
                        VAlign::Center,
                        true);
    }

    canvas.drawLine({mRect.x, mRect.y + 29.5f}, {mRect.right(), mRect.y + 29.5f}, tk.strokeSubtle, 1.0f);
    mTable.paint(canvas);
}

} // namespace PacketHelper::UI
