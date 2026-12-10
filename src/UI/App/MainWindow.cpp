#include "App/MainWindow.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include <CloverUIKit/Gfx/Theme.hpp>
#include <CloverUIKit/Util/Utf.hpp>

#include "App/AppPaths.hpp"
#include "Data/OutputLog.hpp"
#include "Data/SchemaStore.hpp"
#include "Data/SessionIo.hpp"
#include "UI/UiApp.hpp"

namespace PacketHelper::UI {

MainWindow::MainWindow(HostController& host, UiApp& app, PacketStore& store, PlatformWindow& window)
    : mHost(host),
      mApp(app),
      mStore(store),
      mWindow(window),
      mUiCtx(&window),
      mRulesPane(&host),
      mCredentialPane(&host) {
    mDrainScratch.reserve(2048);
}

MainWindow::~MainWindow() {
    closeAllFloatingWindowsForShutdown();
    if (mThemeListenerId != 0) {
        Theme::instance().removeListener(mThemeListenerId);
    }
    if (mSchemaListenerId != 0) {
        SchemaStore::instance().removeChangeListener(mSchemaListenerId);
    }
    OutputLog::instance().setListener(nullptr);
    if (mSendWorker) {
        mSendWorker->stop();
    }
}

bool MainWindow::initialize() {
    mSettings.load(AppPaths::settingsFile());

    std::string savedTheme = mSettings.getString("ui.theme");
    if (savedTheme.empty()) {
        const int legacyMode = mSettings.getInt("ui.themeMode", 1);
        if (legacyMode == 0) {
            savedTheme = "system";
        } else if (legacyMode == 2) {
            savedTheme = "light-modern";
        } else {
            savedTheme = "dark-modern";
        }
    }
    if (!Theme::instance().setThemeByKey(savedTheme)) {
        Theme::instance().setTheme(ThemeId::DarkModern);
    }

    mThemeListenerId = Theme::instance().addListener([this]() {
        mStructurePane.refreshThemeColors();
        mBytesPane.updateSpans(mStructurePane.currentSpans());
        for (auto& [_, comp]: mLiveComposers) {
            if (comp)
                comp->refreshThemeColors();
        }
        applyThemeToChrome();
        for (auto& fw: mFloatingWindows) {
            if (fw)
                fw->applyThemeToChrome();
        }
        mWindow.invalidate();
    });

    const bool customChrome = mSettings.getBool("ui.customChrome", true);

    WindowGeometry geom;
    geom.x         = mSettings.getInt("window.x", -1);
    geom.y         = mSettings.getInt("window.y", -1);
    geom.width     = std::clamp(mSettings.getInt("window.width", 1320), 760, 3840);
    geom.height    = std::clamp(mSettings.getInt("window.height", 820), 480, 2400);
    geom.maximized = mSettings.getBool("window.maximized", false);

    WindowCallbacks wcb;
    wcb.onPaint     = [this](Canvas& c) { onPaint(c); };
    wcb.onResize    = [this](const SizeF sz) { onResize(sz); };
    wcb.onMouseMove = [this](const PointF p, const std::uint8_t m) { onMouseMove(p, m); };
    wcb.onMouseDown = [this](const PointF p, const MouseButton b, const std::uint8_t m) { onMouseDown(p, b, m); };
    wcb.onMouseUp   = [this](const PointF p, const MouseButton b, const std::uint8_t m) { onMouseUp(p, b, m); };
    wcb.onMouseDoubleClick = [this](const PointF p, const MouseButton b, const std::uint8_t m) {
        onMouseDoubleClick(p, b, m);
    };
    wcb.onMouseWheel       = [this](const PointF p, const float d, const std::uint8_t m) { onMouseWheel(p, d, m); };
    wcb.onMouseLeave       = [this]() { onMouseLeave(); };
    wcb.onMouseCaptureLost = [this]() { mUiCtx.cancelMouseCapture(); };
    wcb.onKeyDown          = [this](const Key k, const std::uint8_t m) { return onKeyDown(k, m); };
    wcb.onKeyUp            = [this](const Key k, const std::uint8_t m) { onKeyUp(k, m); };
    wcb.onTextInput        = [this](const std::string_view s) { onTextInput(s); };
    wcb.onImeComposition   = [this](const std::string_view s) { onImeComposition(s); };
    wcb.onFocusChanged     = [this](const bool f) { onFocusChanged(f); };
    wcb.onActiveChanged    = [this](const bool a) { onActiveChanged(a); };
    wcb.onThemeChanged     = [this]() { onThemeChanged(); };
    wcb.onTick             = [this]() { onTick(); };
    wcb.onWakeup           = [this]() { onWakeup(); };
    wcb.onHitTestCaption   = [this](const PointF p) { return onHitTestCaption(p); };
    wcb.onCloseRequested   = [this]() { return onCloseRequested(); };

    if (!mWindow.createMainWindow("PacketHelper", geom, customChrome, std::move(wcb))) {
        return false;
    }

    mSendWorker = std::make_unique<SendWorker>(&mHost, [this]() { mWindow.postWakeup(); });

    OutputLog::instance().setListener([this]() { mOutputPane.refreshFromLog(); });

    mTitleBar.setContext(&mUiCtx);
    mToolBar.setContext(&mUiCtx);
    mWorkspace.setContext(&mUiCtx);
    mStatusBar.setContext(&mUiCtx);
    mModal.setContext(&mUiCtx);
    mModal.setDefaultDirectory(AppPaths::pluginDir());

    mTitleBar.setCustomChromeMode(customChrome);
    mTitleBar.onBuildMenu      = [this](const int idx) { return buildMenu(idx); };
    mTitleBar.onMinimize       = [this]() { mWindow.minimize(); };
    mTitleBar.onToggleMaximize = [this]() { mWindow.toggleMaximize(); };
    mTitleBar.onClose          = [this]() {
        if (onCloseRequested())
            mWindow.postQuit();
    };

    mToolBar.onNewPacket    = [this]() { createNewComposer(nullptr); };
    mToolBar.onOpenSession  = [this]() { openSessionDialog(); };
    mToolBar.onSaveSession  = [this]() { saveSessionDialog(); };
    mToolBar.onTogglePause  = [this](const bool paused) { setCapturePaused(paused); };
    mToolBar.onClearCapture = [this]() { mCaptureView.clearAll(); };
    mToolBar.onEditResend   = [this]() {
        if (const PacketRecord* rec = mCaptureView.selectedPacket())
            createNewComposer(rec);
    };
    mToolBar.onFocusSearch = [this]() {
        mWorkspace.activateDocumentById(mCaptureDocId);
        mCaptureView.focusSearchBox();
    };
    mToolBar.onSchemaBadgeClicked = [this](const PointF scrPt) {
        mQuickMenu.showAtScreen(&mWindow, scrPt, buildProtoToolsMenu());
    };

    mCaptureView.onPacketSelected = [this](const PacketRecord* const rec) {
        mToolBar.setHasSelection(rec != nullptr);
        if (!rec) {
            mStructurePane.clear();
            mBytesPane.clear();
            mTextPane.clear();
            mPropertyPane.inspectPacket(nullptr);
            return;
        }
        mStructurePane.inspectPayload(rec->body, rec->command, rec->isSend());
        mBytesPane.setPayload(rec->body, mStructurePane.currentSpans());
        mTextPane.setPayload(rec->body);
        mPropertyPane.inspectPacket(rec);
    };
    mCaptureView.onEditAndResend        = [this](const PacketRecord& rec) { createNewComposer(&rec); };
    mCaptureView.onCreateRuleFromPacket = [this](const std::string_view cmd, const PacketKind kind) {
        mRulesPane.addRuleForPacket(cmd, kind);
        mWorkspace.showToolPane("rules");
        mStatusBar.showTransientMessage("已创建规则草稿，请点击“应用规则”生效");
    };
    mCaptureView.onCountsChanged = [this]() { updateStatusTelemetry(); };

    mStructurePane.onSpanSelected = [this](const std::size_t off, const std::size_t len) {
        mBytesPane.selectSpan(off, len);
    };
    mStructurePane.onSpansChanged = [this]() { mBytesPane.updateSpans(mStructurePane.currentSpans()); };
    mBytesPane.onByteClicked      = [this](const std::size_t off) { mStructurePane.selectNodeAtByteOffset(off); };

    mRulesPane.onDirtyChanged = [this](const bool dirty) {
        mWorkspace.setToolPaneDirty("rules", dirty);
        if (FloatingHostWindow* fw = findFloatingPane("rules")) {
            fw->setDirty(dirty);
        }
    };

    mWorkspace.setNewDocumentActionText("新建请求(&N)", "新建请求 (Ctrl+N)");
    mCaptureDocId                     = mWorkspace.addDocument("捕获", IconId::CaptureWave, &mCaptureView, false);
    mWorkspace.onNewDocumentRequested = [this]() { createNewComposer(nullptr); };
    mWorkspace.onDocumentClosed       = [this](const int closedId) { mLiveComposers.erase(closedId); };
    mWorkspace.onRequestFloatToolPane = [this](const std::string_view paneId,
                                               const bool             liveDrag,
                                               const PointF           cursorScreenDip,
                                               const PointF           grabOffset) {
        floatToolPane(paneId, liveDrag, cursorScreenDip, grabOffset, nullptr);
    };
    mWorkspace.onRequestFloatDocument =
            [this](const int docId, const bool liveDrag, const PointF cursorScreenDip, const PointF grabOffset) {
                floatDocument(docId, liveDrag, cursorScreenDip, grabOffset);
            };
    mWorkspace.onLiveTearOffMove = [this](const PointF cursorScreenDip) {
        if (mLiveTearOffFloatingId < 0)
            return;
        if (FloatingHostWindow* fw = findFloatingById(mLiveTearOffFloatingId)) {
            fw->moveToScreen(
                    {cursorScreenDip.x - mLiveTearOffGrabOffset.x, cursorScreenDip.y - mLiveTearOffGrabOffset.y});
            updateFloatingDockGuide(mLiveTearOffFloatingId, cursorScreenDip);
        }
    };
    mWorkspace.onLiveTearOffEnd = [this](const PointF cursorScreenDip) {
        if (mLiveTearOffFloatingId < 0)
            return;
        const int  fid         = mLiveTearOffFloatingId;
        const bool cancelled   = (cursorScreenDip.x < -5000.0f);
        mLiveTearOffFloatingId = -1;
        if (!cancelled) {
            updateFloatingDockGuide(fid, cursorScreenDip);
        }
        const std::optional<DockZone> dropZone = cancelled ? std::nullopt : mWorkspace.hoveredDockGuideZone();
        mWorkspace.updateDockGuide(false, false, {});
        if (dropZone.has_value()) {
            queueFloatingOp(PendingFloatingOp::Kind::DockBack, fid, dropZone);
        } else if (FloatingHostWindow* fw = findFloatingById(fid)) {
            if (!cancelled) {
                fw->setLiveDragging(false);
            }
        }
    };
    mWorkspace.onRequestActivateFloatingPane = [this](const std::string_view paneId) {
        if (FloatingHostWindow* fw = findFloatingPane(paneId)) {
            fw->activate();
        }
    };

    mWorkspace.addToolPane(
            {"structure", "结构", "结构", IconId::Structure, DockZone::RightTop, true, false, false, &mStructurePane});
    mWorkspace.addToolPane(
            {"bytes", "字节", "十六进制字节", IconId::HexBytes, DockZone::RightTop, true, false, false, &mBytesPane});
    mWorkspace.addToolPane(
            {"text", "文本", "文本载荷", IconId::TextDoc, DockZone::RightTop, true, false, false, &mTextPane});

    mWorkspace.addToolPane(
            {"props", "属性", "属性", IconId::Properties, DockZone::RightBottom, true, false, false, &mPropertyPane});

    mWorkspace.addToolPane(
            {"output", "输出", "输出", IconId::Output, DockZone::Bottom, true, false, false, &mOutputPane});
    mWorkspace.addToolPane(
            {"rules", "规则", "拦截规则", IconId::Rules, DockZone::Bottom, true, false, false, &mRulesPane});
    mWorkspace.addToolPane(
            {"cred", "凭据", "会话凭据", IconId::Credentials, DockZone::Bottom, true, false, false, &mCredentialPane});

    mSchemaListenerId = SchemaStore::instance().addChangeListener([this]() {
        mToolBar.setSchemaStatus(SchemaStore::instance().statusText());
        mStructurePane.refreshSchemaCompletions();
        for (auto& [_, comp]: mLiveComposers) {
            if (comp)
                comp->refreshCompletions();
        }
        if (const PacketRecord* rec = mCaptureView.selectedPacket()) {
            mCaptureView.onPacketSelected(rec);
        }
    });
    SchemaStore::instance().ensureBundled();
    mToolBar.setSchemaStatus(SchemaStore::instance().statusText());
    mStructurePane.refreshSchemaCompletions();

    mCaptureView.restoreSettings(mSettings);
    mWorkspace.restoreLayout(mSettings);
    mRulesPane.loadFromDisk();
    mCredentialPane.refreshFromHost();

    mStatusBar.setChannelReady(mHost.ready());
    updateStatusTelemetry();
    applyThemeToChrome();
    layoutRoot();

    logGeneral("图形后端：" + std::string(Pal::activeBackendDescription()));
    mOutputPane.refreshFromLog();

    mWindow.show();
    restoreFloatingLayout(mSettings);
    return true;
}

void MainWindow::applyThemeToChrome() {
    const auto& tk = theme();
    mWindow.syncThemeFrame(tk.isDark, tk.strokePanel, tk.shellCanvas);
}

void MainWindow::layoutRoot() {
    const SizeF sz = mWindow.clientSize();
    if (sz.w <= 0.0f || sz.h <= 0.0f)
        return;

    const float titleH  = mTitleBar.preferredHeight();
    const float toolH   = Metrics::kToolBarHeight;
    const float statusH = Metrics::kStatusBarHeight;
    const float workH   = std::max(80.0f, sz.h - titleH - toolH - statusH);

    mTitleBar.setRect({0.0f, 0.0f, sz.w, titleH});
    mToolBar.setRect({0.0f, titleH, sz.w, toolH});
    mWorkspace.setRect({0.0f, titleH + toolH, sz.w, workH});
    mStatusBar.setRect({0.0f, sz.h - statusH, sz.w, statusH});
    mModal.setRect({0.0f, 0.0f, sz.w, sz.h});
}

void MainWindow::createNewComposer(const PacketRecord* const seed) {
    auto          comp = std::make_unique<ComposerView>(mSendWorker.get());
    ComposerView* raw  = comp.get();
    if (seed) {
        comp->loadFromPacket(*seed);
    }

    const int   num   = mNextComposerNum++;
    std::string title = "请求 #" + std::to_string(num);
    if (seed && !seed->command.empty()) {
        const auto             dot      = seed->command.rfind('.');
        const std::string_view shortCmd = (dot != std::string::npos && dot + 1 < seed->command.size())
                                                  ? std::string_view(seed->command).substr(dot + 1)
                                                  : std::string_view(seed->command);
        title += " · " + std::string(shortCmd.substr(0, 18));
    }

    const int docId       = mWorkspace.addOwnedDocument(std::move(title), IconId::EditResend, std::move(comp), true);
    mLiveComposers[docId] = raw;
}

void MainWindow::setCapturePaused(const bool paused) {
    if (mPaused == paused)
        return;
    mPaused = paused;
    mHost.setCaptureEnabled(!mPaused);
    mTitleBar.setPaused(mPaused);
    mToolBar.setPaused(mPaused);
    mStatusBar.setPaused(mPaused);
    logGeneral(mPaused ? "已暂停捕获" : "已恢复捕获");
    mWindow.invalidate();
}

void MainWindow::drainQueues() {
    SessionCredential pushedCred;
    if (mApp.consumeWakeupAndCredential(pushedCred)) {
        mCredentialPane.applyCredential(pushedCred);
    }

    bool dirty = false;

    mDrainScratch.clear();
    if (mStore.drain(mDrainScratch, 8192) > 0) {
        mCaptureView.appendPackets(mDrainScratch);
        dirty = true;
    }

    if (mSendWorker) {
        mSendResultsScratch.clear();
        mSendWorker->drainResults(mSendResultsScratch);
        for (const auto& res: mSendResultsScratch) {
            for (auto& [_, comp]: mLiveComposers) {
                if (comp && comp->handleSendResult(res)) {
                    break;
                }
            }
            dirty = true;
        }
    }

    if (dirty) {
        updateStatusTelemetry();
        mWindow.invalidate();
    }
}

void MainWindow::updateStatusTelemetry() {
    mStatusBar.setCounts(mCaptureView.buffer().shownCount(), mCaptureView.buffer().totalCount(), mStore.droppedCount());
}

void MainWindow::openSessionDialog() {
    if (Pal::hasNativeFileDialogs()) {
        const auto files = Pal::openFileDialog(&mWindow, "打开会话", {{"会话文件 (*.json)", "*.json"}}, false);
        if (!files.empty())
            doImportSession(files.front());
    } else {
        mModal.showFilePicker("打开会话",
                              ModalOverlay::FileMode::OpenSingle,
                              ".json",
                              {},
                              [this](const std::vector<std::filesystem::path>& files) {
                                  if (!files.empty())
                                      doImportSession(files.front());
                              });
    }
}

void MainWindow::saveSessionDialog() {
    if (mCaptureView.buffer().totalCount() == 0) {
        mModal.showMessageDialog("保存会话", "捕获列表为空，无可保存的数据包记录。", false);
        return;
    }
    const std::string defName = "session.json";
    if (Pal::hasNativeFileDialogs()) {
        const auto p = Pal::saveFileDialog(&mWindow, "保存会话", defName, {{"会话文件 (*.json)", "*.json"}});
        if (!p.empty())
            doExportSession(p);
    } else {
        mModal.showFilePicker("保存会话",
                              ModalOverlay::FileMode::SaveFile,
                              ".json",
                              defName,
                              [this](const std::vector<std::filesystem::path>& files) {
                                  if (!files.empty())
                                      doExportSession(files.front());
                              });
    }
}

void MainWindow::doImportSession(const std::filesystem::path& path) {
    std::vector<PacketRecord> records;
    std::string               err;
    if (!SessionIo::importFromFile(path, records, err)) {
        mModal.showMessageDialog("打开会话失败", err, true);
        return;
    }
    const std::size_t n = records.size();
    mCaptureView.replaceAllPackets(std::move(records));
    mWorkspace.activateDocumentById(mCaptureDocId);
    const std::string msg = "已导入会话：" + Util::pathToUtf8(path.filename()) + "（共 " + std::to_string(n) + " 条）";
    mStatusBar.showTransientMessage(msg);
    logGeneral(msg);
}

void MainWindow::doExportSession(const std::filesystem::path& path) {
    std::string err;
    if (!SessionIo::exportToFile(path, mCaptureView.buffer().allRecords(), err)) {
        mModal.showMessageDialog("保存会话失败", err, true);
        return;
    }
    const std::string msg = "已保存会话：" + Util::pathToUtf8(path.filename());
    mStatusBar.showTransientMessage(msg);
    logGeneral(msg);
}

void MainWindow::importProtoFolderDialog() {
    if (Pal::hasNativeFileDialogs()) {
        const auto dir = Pal::pickFolderDialog(&mWindow, "选择 Proto 文件夹");
        if (!dir.empty()) {
            std::string err;
            const auto  n = SchemaStore::instance().importFolder(dir, &err);
            logProtocol("已导入 " + std::to_string(n) + " 份 .proto 文件");
            mStatusBar.showTransientMessage("已导入 " + std::to_string(n) + " 份 .proto 文件");
        }
    } else {
        mModal.showFilePicker("选择 Proto 文件夹",
                              ModalOverlay::FileMode::PickFolder,
                              {},
                              {},
                              [this](const std::vector<std::filesystem::path>& dirs) {
                                  if (!dirs.empty()) {
                                      std::string err;
                                      const auto  n = SchemaStore::instance().importFolder(dirs.front(), &err);
                                      logProtocol("已导入 " + std::to_string(n) + " 份 .proto 文件");
                                      mStatusBar.showTransientMessage("已导入 " + std::to_string(n) +
                                                                      " 份 .proto 文件");
                                  }
                              });
    }
}

void MainWindow::importProtoFilesDialog() {
    if (Pal::hasNativeFileDialogs()) {
        const auto files =
                Pal::openFileDialog(&mWindow, "导入 Proto 文件", {{"Protobuf 定义 (*.proto)", "*.proto"}}, true);
        if (!files.empty()) {
            std::string err;
            const auto  n = SchemaStore::instance().importFiles(files, &err);
            logProtocol("已导入 " + std::to_string(n) + " 份 .proto 文件");
            mStatusBar.showTransientMessage("已导入 " + std::to_string(n) + " 份 .proto 文件");
        }
    } else {
        mModal.showFilePicker("导入 Proto 文件",
                              ModalOverlay::FileMode::OpenSingle,
                              ".proto",
                              {},
                              [this](const std::vector<std::filesystem::path>& files) {
                                  if (!files.empty()) {
                                      std::string err;
                                      const auto  n = SchemaStore::instance().importFiles(files, &err);
                                      logProtocol("已导入 " + std::to_string(n) + " 份 .proto 文件");
                                      mStatusBar.showTransientMessage("已导入 " + std::to_string(n) +
                                                                      " 份 .proto 文件");
                                  }
                              });
    }
}

void MainWindow::importCmdMapDialog() {
    if (Pal::hasNativeFileDialogs()) {
        const auto files = Pal::openFileDialog(&mWindow, "导入命令映射 JSON", {{"命令映射 (*.json)", "*.json"}}, false);
        if (!files.empty()) {
            std::string err;
            const auto  n = SchemaStore::instance().importCmdMap(files.front(), &err);
            if (n == 0 && !err.empty()) {
                mModal.showMessageDialog("导入命令映射失败", err, true);
            } else {
                logProtocol("已导入 " + std::to_string(n) + " 条命令映射");
                mStatusBar.showTransientMessage("已导入 " + std::to_string(n) + " 条命令映射");
            }
        }
    } else {
        mModal.showFilePicker("导入命令映射 JSON",
                              ModalOverlay::FileMode::OpenSingle,
                              ".json",
                              {},
                              [this](const std::vector<std::filesystem::path>& files) {
                                  if (!files.empty()) {
                                      std::string err;
                                      const auto  n = SchemaStore::instance().importCmdMap(files.front(), &err);
                                      if (n == 0 && !err.empty()) {
                                          mModal.showMessageDialog("导入命令映射失败", err, true);
                                      } else {
                                          logProtocol("已导入 " + std::to_string(n) + " 条命令映射");
                                      }
                                  }
                              });
    }
}

std::vector<MenuItem> MainWindow::buildProtoToolsMenu() {
    return {
            MenuItem::makeAction(
                    "导入 Proto 文件夹(&F)...", [this]() { importProtoFolderDialog(); }, {}, IconId::OpenSession),
            MenuItem::makeAction(
                    "导入 Proto 文件(&P)...", [this]() { importProtoFilesDialog(); }, {}, IconId::ImportProto),
            MenuItem::makeAction(
                    "导入命令映射 JSON(&M)...", [this]() { importCmdMapDialog(); }, {}, IconId::Structure),
            MenuItem::makeSeparator(),
            MenuItem::makeAction(
                    "重新加载默认协议定义(&R)", []() { SchemaStore::instance().reloadBundled(); }, {}, IconId::Refresh),
            MenuItem::makeAction(
                    "清空协议定义(&C)", []() { SchemaStore::instance().clearAll(); }, {}, IconId::ClearList),
    };
}

std::vector<MenuItem> MainWindow::buildMenu(const int menuIndex) {
    const PacketRecord* selPkt = mCaptureView.selectedPacket();

    switch (menuIndex) {
    case 0:
        return {
                MenuItem::makeAction(
                        "新建请求(&N)", [this]() { createNewComposer(nullptr); }, "Ctrl+N", IconId::NewPacket),
                MenuItem::makeSeparator(),
                MenuItem::makeAction(
                        "打开会话(&O)...", [this]() { openSessionDialog(); }, "Ctrl+O", IconId::OpenSession),
                MenuItem::makeAction(
                        "保存会话(&S)...",
                        [this]() { saveSessionDialog(); },
                        "Ctrl+S",
                        IconId::SaveSession,
                        mCaptureView.buffer().totalCount() > 0),
                MenuItem::makeSeparator(),
                MenuItem::makeAction(
                        "关闭当前标签页(&W)",
                        [this]() { mWorkspace.closeCurrentDocument(); },
                        "Ctrl+W",
                        IconId::CloseSmall,
                        mWorkspace.activeDocumentId() != mCaptureDocId),
                MenuItem::makeSeparator(),
                MenuItem::makeAction("关闭窗口(&X)",
                                     [this]() {
                                         if (onCloseRequested())
                                             mWindow.postQuit();
                                     }),
        };

    case 1:
        return {
                MenuItem::makeAction(
                        "复制命令(&C)",
                        [this]() {
                            if (const PacketRecord* r = mCaptureView.selectedPacket()) {
                                Pal::setClipboardText(r->command, &mWindow);
                            }
                        },
                        "Ctrl+C",
                        IconId::Copy,
                        selPkt != nullptr),
                MenuItem::makeAction(
                        "复制载荷十六进制(&H)",
                        [this]() {
                            if (const PacketRecord* r = mCaptureView.selectedPacket()) {
                                Pal::setClipboardText(Util::toHex(r->body, true), &mWindow);
                            }
                        },
                        {},
                        IconId::HexBytes,
                        selPkt != nullptr && !selPkt->body.empty()),
                MenuItem::makeAction(
                        "编辑并重发(&R)",
                        [this]() {
                            if (const PacketRecord* r = mCaptureView.selectedPacket())
                                createNewComposer(r);
                        },
                        "Ctrl+R",
                        IconId::EditResend,
                        selPkt != nullptr),
                MenuItem::makeSeparator(),
                MenuItem::makeAction(
                        "搜索数据包(&F)",
                        [this]() {
                            mWorkspace.activateDocumentById(mCaptureDocId);
                            mCaptureView.focusSearchBox();
                        },
                        "Ctrl+F",
                        IconId::Search),
        };

    case 2: {
        const ThemeId         curTheme = Theme::instance().themeId();
        std::vector<MenuItem> themeSub;
        for (const auto& preset: Theme::presets()) {
            if (preset.isSystem) {
                themeSub.push_back(MenuItem::makeCheck(std::string(preset.displayName),
                                                       curTheme == preset.id,
                                                       [id = preset.id]() { Theme::instance().setTheme(id); }));
            }
        }
        themeSub.push_back(MenuItem::makeSeparator());
        for (const auto& preset: Theme::presets()) {
            if (!preset.isSystem && preset.isDark) {
                themeSub.push_back(MenuItem::makeCheck(std::string(preset.displayName),
                                                       curTheme == preset.id,
                                                       [id = preset.id]() { Theme::instance().setTheme(id); }));
            }
        }
        themeSub.push_back(MenuItem::makeSeparator());
        for (const auto& preset: Theme::presets()) {
            if (!preset.isSystem && !preset.isDark) {
                themeSub.push_back(MenuItem::makeCheck(std::string(preset.displayName),
                                                       curTheme == preset.id,
                                                       [id = preset.id]() { Theme::instance().setTheme(id); }));
            }
        }

        return {
                MenuItem::makeCheck("结构(&S)",
                                    mWorkspace.isToolPaneVisible("structure"),
                                    [this]() { toggleToolPaneVisibility("structure"); }),
                MenuItem::makeCheck("十六进制字节(&B)",
                                    mWorkspace.isToolPaneVisible("bytes"),
                                    [this]() { toggleToolPaneVisibility("bytes"); }),
                MenuItem::makeCheck("文本载荷(&T)",
                                    mWorkspace.isToolPaneVisible("text"),
                                    [this]() { toggleToolPaneVisibility("text"); }),
                MenuItem::makeCheck(
                        "属性(&P)",
                        mWorkspace.isToolPaneVisible("props"),
                        [this]() { toggleToolPaneVisibility("props"); },
                        "F4"),
                MenuItem::makeSeparator(),
                MenuItem::makeCheck(
                        "输出(&O)",
                        mWorkspace.isToolPaneVisible("output"),
                        [this]() { toggleToolPaneVisibility("output"); },
                        "Ctrl+Alt+O"),
                MenuItem::makeCheck("拦截规则(&R)",
                                    mWorkspace.isToolPaneVisible("rules"),
                                    [this]() { toggleToolPaneVisibility("rules"); }),
                MenuItem::makeCheck("会话凭据(&K)",
                                    mWorkspace.isToolPaneVisible("cred"),
                                    [this]() { toggleToolPaneVisibility("cred"); }),
                MenuItem::makeSeparator(),
                MenuItem::makeSubmenu("主题(&M)", std::move(themeSub)),
                MenuItem::makeCheck("使用系统标题栏(&Y)",
                                    !mWindow.isCustomChrome(),
                                    [this]() {
                                        const bool newCustom = !mWindow.isCustomChrome();
                                        mWindow.setCustomChrome(newCustom);
                                        mTitleBar.setCustomChromeMode(newCustom);
                                        layoutRoot();
                                        mWindow.invalidate();
                                    }),
        };
    }

    case 3: {
        const int             curDir  = mCaptureView.directionFilter();
        const int             curChan = mCaptureView.channelFilter();
        std::vector<MenuItem> dirSub  = {
                MenuItem::makeCheck("全部方向(&A)", curDir == 0, [this]() { mCaptureView.setDirectionFilter(0); }),
                MenuItem::makeCheck("仅发送(&S)", curDir == 1, [this]() { mCaptureView.setDirectionFilter(1); }),
                MenuItem::makeCheck("仅接收(&R)", curDir == 2, [this]() { mCaptureView.setDirectionFilter(2); }),
        };
        std::vector<MenuItem> chanSub = {
                MenuItem::makeCheck("全部通道(&A)", curChan == 0, [this]() { mCaptureView.setChannelFilter(0); }),
                MenuItem::makeCheck("仅 SSO(&S)", curChan == 1, [this]() { mCaptureView.setChannelFilter(1); }),
                MenuItem::makeCheck("仅 o3(&O)", curChan == 2, [this]() { mCaptureView.setChannelFilter(2); }),
        };

        return {
                MenuItem::makeAction(
                        mPaused ? "继续捕获(&P)" : "暂停捕获(&P)",
                        [this]() { setCapturePaused(!mPaused); },
                        "Ctrl+E",
                        mPaused ? IconId::ResumeCapture : IconId::PauseCapture),
                MenuItem::makeAction(
                        "清空列表(&L)", [this]() { mCaptureView.clearAll(); }, "Ctrl+L", IconId::ClearList),
                MenuItem::makeCheck("跟随最新数据包(&F)",
                                    mCaptureView.followTail(),
                                    [this]() { mCaptureView.setFollowTail(!mCaptureView.followTail()); }),
                MenuItem::makeSeparator(),
                MenuItem::makeSubmenu("方向筛选(&D)", std::move(dirSub)),
                MenuItem::makeSubmenu("通道筛选(&N)", std::move(chanSub)),
        };
    }

    case 4:
        return buildProtoToolsMenu();

    case 5:
        return {
                MenuItem::makeAction(
                        "新建请求(&N)", [this]() { createNewComposer(nullptr); }, "Ctrl+N", IconId::NewPacket),
                MenuItem::makeAction(
                        "停靠全部浮动窗口(&D)",
                        [this]() { dockAllFloatingWindows(); },
                        {},
                        IconId::DockIn,
                        !mFloatingWindows.empty()),
                MenuItem::makeSeparator(),
                MenuItem::makeCheck("自动隐藏底部面板组(&B)",
                                    mWorkspace.isZoneAutoHidden(DockZone::Bottom),
                                    [this]() { mWorkspace.toggleZoneAutoHidden(DockZone::Bottom); }),
                MenuItem::makeCheck("自动隐藏右上检查器组(&T)",
                                    mWorkspace.isZoneAutoHidden(DockZone::RightTop),
                                    [this]() { mWorkspace.toggleZoneAutoHidden(DockZone::RightTop); }),
                MenuItem::makeCheck("自动隐藏右下属性组(&P)",
                                    mWorkspace.isZoneAutoHidden(DockZone::RightBottom),
                                    [this]() { mWorkspace.toggleZoneAutoHidden(DockZone::RightBottom); }),
                MenuItem::makeSeparator(),
                MenuItem::makeAction(
                        "重置表格列宽(&C)", [this]() { mCaptureView.resetColumns(); }, {}, IconId::Refresh),
                MenuItem::makeAction(
                        "重置窗口布局(&R)",
                        [this]() {
                            dockAllFloatingWindows();
                            mWorkspace.resetDefaultLayout();
                        },
                        {},
                        IconId::RestorePane),
        };

    case 6:
        return {
                MenuItem::makeAction("键盘快捷键(&K)...",
                                     [this]() {
                                         mModal.showShortcutsDialog("键盘快捷键",
                                                                    {
                                                                            {"新建请求", "Ctrl+N"},
                                                                            {"打开会话", "Ctrl+O"},
                                                                            {"保存会话", "Ctrl+S"},
                                                                            {"关闭当前标签页 / 停靠浮动面板", "Ctrl+W"},
                                                                            {"搜索数据包", "Ctrl+F"},
                                                                            {"暂停或继续捕获", "Ctrl+E"},
                                                                            {"清空列表", "Ctrl+L"},
                                                                            {"编辑并重发", "Ctrl+R / Enter"},
                                                                            {"打开属性面板", "F4"},
                                                                            {"打开输出面板", "Ctrl+Alt+O"},
                                                                            {"复制选中项", "Ctrl+C"},
                                                                            {"全选", "Ctrl+A"},
                                                                    });
                                     }),
                MenuItem::makeSeparator(),
                MenuItem::makeAction(
                        "关于 PacketHelper(&A)...",
                        [this]() {
                            mModal.showAboutDialog({
                                    .title       = "关于 PacketHelper",
                                    .heading     = "PacketHelper",
                                    .subheading  = std::string(Pal::activeBackendDescription()),
                                    .description = "SSO / o3 数据包捕获、Protobuf 解码、请求构造与拦截规则工具。",
                                    .icon        = IconId::AppLogo,
                            });
                        },
                        {},
                        IconId::InfoCircle),
        };

    default:
        return {};
    }
}

FloatingHostWindow* MainWindow::findFloatingById(const int floatingId) noexcept {
    for (auto& fw: mFloatingWindows) {
        if (fw && fw->floatingId() == floatingId)
            return fw.get();
    }
    return nullptr;
}

FloatingHostWindow* MainWindow::findFloatingPane(const std::string_view paneId) noexcept {
    for (auto& fw: mFloatingWindows) {
        if (fw && !fw->isDocument() && fw->paneId() == paneId)
            return fw.get();
    }
    return nullptr;
}

void MainWindow::bindFloatingCallbacks(FloatingHostWindow& fw) {
    fw.onRequestDockBack    = [this](const int id) { queueFloatingOp(PendingFloatingOp::Kind::DockBack, id); };
    fw.onRequestClose       = [this](const int id) { queueFloatingOp(PendingFloatingOp::Kind::Close, id); };
    fw.onSystemMove         = [this](const int id, const PointF scr) { onFloatingSystemMove(id, scr); };
    fw.onSystemMoveEnd      = [this](const int id, const PointF scr) { onFloatingSystemMoveEnd(id, scr); };
    fw.onUnhandledGlobalKey = [this](const Key k, const std::uint8_t mods) { return handleGlobalShortcut(k, mods); };
}

void MainWindow::floatToolPane(const std::string_view paneId,
                               const bool             liveDrag,
                               const PointF           cursorScreenDip,
                               const PointF           grabOffset,
                               const WindowGeometry*  savedGeom) {
    if (FloatingHostWindow* existing = findFloatingPane(paneId)) {
        existing->activate();
        return;
    }

    const auto* pane = mWorkspace.findToolPane(paneId);
    if (!pane || !pane->content)
        return;

    const DockZone prefZone = pane->zone;
    const RectF    curRect  = pane->content->rect();

    WindowGeometry        geom{};
    std::optional<PointF> screenDipPos;
    if (savedGeom != nullptr) {
        geom = *savedGeom;
    } else {
        geom.x     = -1;
        geom.y     = -1;
        geom.width = (curRect.w > 120.0f) ? std::clamp(static_cast<int>(std::lround(curRect.w)), 340, 740) : 460;
        geom.height =
                (curRect.h > 90.0f) ? std::clamp(static_cast<int>(std::lround(curRect.h + 28.0f)), 240, 580) : 360;

        if (liveDrag) {
            const float gx = std::clamp(grabOffset.x, 28.0f, std::max(28.0f, static_cast<float>(geom.width) - 105.0f));
            const float gy = std::clamp(grabOffset.y, 6.0f, 22.0f);
            screenDipPos   = PointF{cursorScreenDip.x - gx, cursorScreenDip.y - gy};
            mLiveTearOffGrabOffset = {gx, gy};
        } else if (cursorScreenDip.x != 0.0f || cursorScreenDip.y != 0.0f) {
            const RectF work = mWindow.screenWorkArea(cursorScreenDip);
            const float x = std::clamp(cursorScreenDip.x - static_cast<float>(geom.width) * 0.35f,
                                       work.x + 12.0f,
                                       std::max(work.x + 12.0f, work.right() - static_cast<float>(geom.width) - 12.0f));
            const float y =
                    std::clamp(cursorScreenDip.y - 14.0f,
                               work.y + 12.0f,
                               std::max(work.y + 12.0f, work.bottom() - static_cast<float>(geom.height) - 12.0f));
            screenDipPos = PointF{x, y};
        } else {
            const RectF mainBounds = mWindow.windowScreenBounds();
            const float cascade    = static_cast<float>((mFloatingWindows.size() % 6u) * 26u);
            screenDipPos           = PointF{mainBounds.x + 80.0f + cascade, mainBounds.y + 72.0f + cascade};
        }
    }

    FloatingHostWindow::Spec spec;
    spec.floatingId        = mNextFloatingId++;
    spec.isDocument        = false;
    spec.paneId            = std::string(paneId);
    spec.preferredZone     = prefZone;
    spec.title             = pane->headTitle;
    spec.windowTitleSuffix = " — PacketHelper";
    spec.icon              = pane->icon;
    spec.dirty             = pane->dirty;
    spec.content           = pane->content;
    spec.initialGeom       = geom;
    spec.initialScreenDip  = screenDipPos;
    spec.startLiveDrag     = liveDrag;

    mWorkspace.setToolPaneFloating(paneId, true);

    auto fw = std::make_unique<FloatingHostWindow>();
    bindFloatingCallbacks(*fw);
    if (!fw->initialize(&mWindow, std::move(spec))) {
        mWorkspace.setToolPaneFloating(paneId, false, prefZone);
        return;
    }

    if (liveDrag) {
        mLiveTearOffFloatingId = fw->floatingId();
    }
    mFloatingWindows.push_back(std::move(fw));
    mWindow.invalidate();
}

void MainWindow::floatDocument(const int    docId,
                               const bool   liveDrag,
                               const PointF cursorScreenDip,
                               const PointF grabOffset) {
    auto ex = mWorkspace.extractDocumentById(docId);
    if (!ex.has_value())
        return;

    const RectF curRect = ex->content ? ex->content->rect() : RectF{};

    WindowGeometry geom{};
    geom.x      = -1;
    geom.y      = -1;
    geom.width  = (curRect.w > 200.0f) ? std::clamp(static_cast<int>(std::lround(curRect.w)), 520, 880) : 640;
    geom.height = (curRect.h > 160.0f) ? std::clamp(static_cast<int>(std::lround(curRect.h + 28.0f)), 360, 680) : 480;

    PointF screenPos{};
    if (liveDrag) {
        const float gx = std::clamp(grabOffset.x, 32.0f, std::max(32.0f, static_cast<float>(geom.width) - 110.0f));
        const float gy = std::clamp(grabOffset.y, 6.0f, 22.0f);
        screenPos      = {cursorScreenDip.x - gx, cursorScreenDip.y - gy};
        mLiveTearOffGrabOffset = {gx, gy};
    } else {
        const RectF work = mWindow.screenWorkArea(cursorScreenDip);
        screenPos.x      = std::clamp(cursorScreenDip.x - static_cast<float>(geom.width) * 0.35f,
                                      work.x + 12.0f,
                                      std::max(work.x + 12.0f, work.right() - static_cast<float>(geom.width) - 12.0f));
        screenPos.y = std::clamp(cursorScreenDip.y - 14.0f,
                                 work.y + 12.0f,
                                 std::max(work.y + 12.0f, work.bottom() - static_cast<float>(geom.height) - 12.0f));
    }

    FloatingHostWindow::Spec spec;
    spec.floatingId        = mNextFloatingId++;
    spec.isDocument        = true;
    spec.docId             = ex->id;
    spec.preferredZone     = DockZone::DocumentWell;
    spec.title             = std::move(ex->title);
    spec.windowTitleSuffix = " — PacketHelper";
    spec.icon              = ex->icon;
    spec.content           = ex->content;
    spec.ownedContent      = std::move(ex->ownedContent);
    spec.initialGeom       = geom;
    spec.initialScreenDip  = screenPos;
    spec.startLiveDrag     = liveDrag;

    auto fw = std::make_unique<FloatingHostWindow>();
    bindFloatingCallbacks(*fw);
    if (!fw->initialize(&mWindow, std::move(spec))) {
        DockWorkspace::ExtractedDoc rollback;
        rollback.id           = docId;
        rollback.title        = fw->title();
        rollback.icon         = fw->icon();
        rollback.content      = fw->content();
        rollback.ownedContent = fw->releaseOwnedContent();
        fw->detachBorrowedContent(&mUiCtx);
        mWorkspace.insertExtractedDocument(std::move(rollback));
        return;
    }

    if (liveDrag) {
        mLiveTearOffFloatingId = fw->floatingId();
    }
    mFloatingWindows.push_back(std::move(fw));
    mWindow.invalidate();
}

void MainWindow::toggleToolPaneVisibility(const std::string_view paneId) {
    if (FloatingHostWindow* fw = findFloatingPane(paneId)) {
        queueFloatingOp(PendingFloatingOp::Kind::Close, fw->floatingId());
        processPendingFloatingOps();
        return;
    }
    mWorkspace.toggleToolPane(paneId);
    if (paneId == "cred" && mWorkspace.isToolPaneVisible("cred")) {
        mCredentialPane.refreshFromHost();
    }
}

void MainWindow::updateFloatingDockGuide(const int floatingId, const PointF cursorScreenDip) {
    const FloatingHostWindow* fw = findFloatingById(floatingId);
    if (!fw) {
        mWorkspace.updateDockGuide(false, false, {});
        return;
    }
    const PointF originScreen = mWindow.clientToScreen({0.0f, 0.0f});
    const PointF clientPos{cursorScreenDip.x - originScreen.x, cursorScreenDip.y - originScreen.y};
    mWorkspace.updateDockGuide(true, fw->isDocument(), clientPos);
}

void MainWindow::onFloatingSystemMove(const int floatingId, const PointF cursorScreenDip) {
    updateFloatingDockGuide(floatingId, cursorScreenDip);
}

void MainWindow::onFloatingSystemMoveEnd(const int floatingId, const PointF cursorScreenDip) {
    updateFloatingDockGuide(floatingId, cursorScreenDip);
    const std::optional<DockZone> dropZone = mWorkspace.hoveredDockGuideZone();
    mWorkspace.updateDockGuide(false, false, {});
    if (dropZone.has_value()) {
        queueFloatingOp(PendingFloatingOp::Kind::DockBack, floatingId, dropZone);
    }
}

void MainWindow::queueFloatingOp(const PendingFloatingOp::Kind kind,
                                 const int                     floatingId,
                                 const std::optional<DockZone> targetZone) {
    for (const auto& op: mPendingFloatingOps) {
        if (op.floatingId == floatingId)
            return;
    }
    mPendingFloatingOps.push_back({kind, floatingId, targetZone});
    mWindow.postWakeup();
}

void MainWindow::processPendingFloatingOps() {
    if (mPendingFloatingOps.empty())
        return;

    std::vector<PendingFloatingOp> ops;
    ops.swap(mPendingFloatingOps);

    for (const auto& op: ops) {
        const auto it = std::find_if(mFloatingWindows.begin(), mFloatingWindows.end(), [&](const auto& p) {
            return p && p->floatingId() == op.floatingId;
        });
        if (it == mFloatingWindows.end())
            continue;

        std::unique_ptr<FloatingHostWindow> fw = std::move(*it);
        mFloatingWindows.erase(it);

        if (mLiveTearOffFloatingId == op.floatingId) {
            mLiveTearOffFloatingId = -1;
        }
        mWorkspace.updateDockGuide(false, false, {});

        if (op.kind == PendingFloatingOp::Kind::DockBack) {
            if (fw->isDocument()) {
                DockWorkspace::ExtractedDoc doc;
                doc.id           = fw->docId();
                doc.title        = fw->title();
                doc.icon         = fw->icon();
                doc.content      = fw->content();
                doc.ownedContent = fw->releaseOwnedContent();
                fw->detachBorrowedContent(&mUiCtx);
                fw.reset();
                mWorkspace.insertExtractedDocument(std::move(doc));
                mWindow.activateWindow();
            } else {
                const std::string paneId = fw->paneId();
                const DockZone    zone   = (op.targetZone.has_value() && *op.targetZone != DockZone::DocumentWell)
                                                   ? *op.targetZone
                                                   : fw->preferredZone();
                fw->detachBorrowedContent(&mUiCtx);
                fw.reset();
                mWorkspace.setToolPaneFloating(paneId, false, zone);
                mWindow.activateWindow();
            }
        } else {
            if (fw->isDocument()) {
                mLiveComposers.erase(fw->docId());
                fw.reset();
            } else {
                const std::string paneId = fw->paneId();
                fw->detachBorrowedContent(&mUiCtx);
                fw.reset();
                mWorkspace.hideToolPane(paneId);
            }
        }
        mWindow.invalidate();
    }
}

void MainWindow::dockAllFloatingWindows() {
    mPendingFloatingOps.clear();
    std::vector<int> ids;
    ids.reserve(mFloatingWindows.size());
    for (const auto& fw: mFloatingWindows) {
        if (fw)
            ids.push_back(fw->floatingId());
    }
    for (const int id: ids) {
        mPendingFloatingOps.push_back({PendingFloatingOp::Kind::DockBack, id, std::nullopt});
    }
    processPendingFloatingOps();
}

void MainWindow::closeAllFloatingWindowsForShutdown() {
    mPendingFloatingOps.clear();
    mLiveTearOffFloatingId = -1;
    std::vector<std::unique_ptr<FloatingHostWindow>> closing;
    closing.swap(mFloatingWindows);
    for (auto& fw: closing) {
        if (!fw)
            continue;
        if (fw->isDocument()) {
            mLiveComposers.erase(fw->docId());
        } else {
            fw->detachBorrowedContent(nullptr);
        }
        fw.reset();
    }
}

void MainWindow::saveFloatingLayout(Util::Settings& s) const {
    static constexpr std::array<std::string_view, 7> kPaneIds{
            "structure", "bytes", "text", "props", "output", "rules", "cred"};
    for (const std::string_view pid: kPaneIds) {
        const std::string         key(pid);
        const FloatingHostWindow* found = nullptr;
        for (const auto& fw: mFloatingWindows) {
            if (fw && !fw->isDocument() && fw->paneId() == pid) {
                found = fw.get();
                break;
            }
        }
        if (found && found->window()) {
            const WindowGeometry fg = found->window()->geometry();
            s.setBool("dock.float." + key, true);
            s.setInt("dock.floatX." + key, fg.x);
            s.setInt("dock.floatY." + key, fg.y);
            s.setInt("dock.floatW." + key, fg.width);
            s.setInt("dock.floatH." + key, fg.height);
            s.setBool("dock.floatMax." + key, fg.maximized);
        } else {
            s.setBool("dock.float." + key, false);
        }
    }
}

void MainWindow::restoreFloatingLayout(const Util::Settings& s) {
    static constexpr std::array<std::string_view, 7> kPaneIds{
            "structure", "bytes", "text", "props", "output", "rules", "cred"};
    for (const std::string_view pid: kPaneIds) {
        const std::string key(pid);
        if (!s.getBool("dock.float." + key, false))
            continue;
        if (!mWorkspace.isToolPaneVisible(pid))
            continue;

        WindowGeometry fg{};
        fg.x         = s.getInt("dock.floatX." + key, -1);
        fg.y         = s.getInt("dock.floatY." + key, -1);
        fg.width     = std::clamp(s.getInt("dock.floatW." + key, 460), 280, 3840);
        fg.height    = std::clamp(s.getInt("dock.floatH." + key, 360), 190, 2400);
        fg.maximized = s.getBool("dock.floatMax." + key, false);
        floatToolPane(pid, false, {}, {}, &fg);
    }
}

void MainWindow::onPaint(Canvas& canvas) {
    canvas.clear(theme().shellCanvas);

    mTitleBar.paint(canvas);
    mToolBar.paint(canvas);
    mWorkspace.paint(canvas);
    mStatusBar.paint(canvas);

    if (mModal.isAnimatingOrOpen()) {
        mModal.paint(canvas);
    }
    if (!mModal.isOpen()) {
        mUiCtx.paintTooltip(canvas, mWindow.clientSize());
    }
}

void MainWindow::onResize(const SizeF) {
    layoutRoot();
}

Widget* MainWindow::topTargetAt(const PointF pos) {
    if (mModal.isOpen())
        return &mModal;
    if (mTitleBar.rect().contains(pos))
        return &mTitleBar;
    if (mToolBar.rect().contains(pos))
        return &mToolBar;
    if (mWorkspace.rect().contains(pos))
        return &mWorkspace;
    if (mStatusBar.rect().contains(pos))
        return &mStatusBar;
    return nullptr;
}

void MainWindow::onMouseMove(const PointF pos, const std::uint8_t mods) {
    if (Widget* cap = mUiCtx.capturedWidget()) {
        cap->onMouseMove(pos, mods);
        mUiCtx.setCursor(cap->cursorAt(pos));
        return;
    }

    Widget* target = topTargetAt(pos);
    if (mRootHovered != target) {
        if (mRootHovered)
            mRootHovered->onMouseLeave();
        mRootHovered = target;
    }

    if (target) {
        target->onMouseMove(pos, mods);
        mUiCtx.setCursor(target->cursorAt(pos));
        if (!mModal.isOpen()) {
            mUiCtx.updateHoverTooltip(target->tooltipAt(pos), pos);
        }
    } else {
        mUiCtx.setCursor(CursorKind::Arrow);
        mUiCtx.clearTooltip();
    }
}

void MainWindow::onMouseDown(const PointF pos, const MouseButton btn, const std::uint8_t mods) {
    mUiCtx.clearTooltip();
    Widget* target = topTargetAt(pos);
    if (target != &mWorkspace && target != &mTitleBar && mWorkspace.hasOpenAutoHideFlyout()) {
        mWorkspace.dismissAutoHideFlyout();
    }
    if (target) {
        target->onMouseDown(pos, btn, mods);
    }
}

void MainWindow::onMouseUp(const PointF pos, const MouseButton btn, const std::uint8_t mods) {
    if (Widget* cap = mUiCtx.capturedWidget()) {
        cap->onMouseUp(pos, btn, mods);
        return;
    }
    if (Widget* target = topTargetAt(pos)) {
        target->onMouseUp(pos, btn, mods);
    }
}

void MainWindow::onMouseDoubleClick(const PointF pos, const MouseButton btn, const std::uint8_t mods) {
    if (Widget* target = topTargetAt(pos)) {
        target->onMouseDoubleClick(pos, btn, mods);
    }
}

void MainWindow::onMouseWheel(const PointF pos, const float deltaY, const std::uint8_t mods) {
    if (Widget* target = topTargetAt(pos)) {
        target->onMouseWheel(pos, deltaY, mods);
    }
}

void MainWindow::onMouseLeave() {
    mUiCtx.clearTooltip();
    if (mRootHovered) {
        mRootHovered->onMouseLeave();
        mRootHovered = nullptr;
    }
}

bool MainWindow::handleGlobalShortcut(const Key key, const std::uint8_t mods) {
    const bool ctrl  = (mods & ModCtrl) != 0;
    const bool alt   = (mods & ModAlt) != 0;
    const bool shift = (mods & ModShift) != 0;

    if (ctrl && !alt && !shift) {
        switch (key) {
        case Key::N:
            createNewComposer(nullptr);
            return true;
        case Key::O:
            openSessionDialog();
            return true;
        case Key::S:
            saveSessionDialog();
            return true;
        case Key::F:
            mWindow.activateWindow();
            mWorkspace.activateDocumentById(mCaptureDocId);
            mCaptureView.focusSearchBox();
            return true;
        case Key::E:
            setCapturePaused(!mPaused);
            return true;
        case Key::L:
            mCaptureView.clearAll();
            return true;
        case Key::R:
            if (const PacketRecord* rec = mCaptureView.selectedPacket()) {
                createNewComposer(rec);
            }
            return true;
        default:
            break;
        }
    }

    if (!ctrl && !alt && !shift && key == Key::F4) {
        mWorkspace.showToolPane("props");
        return true;
    }
    if (ctrl && alt && !shift && key == Key::O) {
        mWorkspace.showToolPane("output");
        return true;
    }
    return false;
}

bool MainWindow::onKeyDown(const Key key, const std::uint8_t mods) {
    if (mModal.isOpen()) {
        return mModal.onKeyDown(key, mods);
    }

    const bool ctrl  = (mods & ModCtrl) != 0;
    const bool alt   = (mods & ModAlt) != 0;
    const bool shift = (mods & ModShift) != 0;

    if (alt && !ctrl && !shift && key >= Key::A && key <= Key::Z) {
        const char ch = static_cast<char>('A' + (static_cast<int>(key) - static_cast<int>(Key::A)));
        if (mTitleBar.openMenuByMnemonic(ch)) {
            return true;
        }
    }

    if (ctrl && !alt && !shift && key == Key::W) {
        mWorkspace.closeCurrentDocument();
        return true;
    }

    if (handleGlobalShortcut(key, mods)) {
        return true;
    }

    if (Widget* fw = mUiCtx.focusedWidget()) {
        if (fw->onKeyDown(key, mods)) {
            return true;
        }
    }

    if (!ctrl && !alt && !shift && key == Key::Escape && mWorkspace.hasOpenAutoHideFlyout()) {
        mWorkspace.dismissAutoHideFlyout();
        return true;
    }
    return false;
}

void MainWindow::onKeyUp(const Key key, const std::uint8_t mods) {
    if (Widget* fw = mUiCtx.focusedWidget()) {
        fw->onKeyUp(key, mods);
    }
}

void MainWindow::onTextInput(const std::string_view utf8) {
    if (mModal.isOpen()) {
        mModal.onTextInput(utf8);
        return;
    }
    if (Widget* fw = mUiCtx.focusedWidget()) {
        fw->onTextInput(utf8);
    }
}

void MainWindow::onImeComposition(const std::string_view utf8Comp) {
    if (mModal.isOpen()) {
        mModal.onImeComposition(utf8Comp);
        return;
    }
    if (Widget* fw = mUiCtx.focusedWidget()) {
        fw->onImeComposition(utf8Comp);
    }
}

void MainWindow::onFocusChanged(const bool focused) {
    if (!focused) {
        mUiCtx.clearTooltip();
    }
    mWindow.invalidate();
}

void MainWindow::onActiveChanged(const bool active) {
    mUiCtx.setWindowActive(active);
}

void MainWindow::onThemeChanged() {
    Theme::instance().refreshSystemTheme();
}

void MainWindow::onTick() {
    processPendingFloatingOps();
    drainQueues();

    const bool needPaint = mUiCtx.tick() || mStatusBar.tick();

    if (++mChannelPollTicks >= 35) {
        mChannelPollTicks = 0;
        mStatusBar.setChannelReady(mHost.ready());
    }
    if (needPaint) {
        mWindow.invalidate();
    }
}

void MainWindow::onWakeup() {
    processPendingFloatingOps();
    drainQueues();
}

CaptionHit MainWindow::onHitTestCaption(const PointF pos) const {
    if (mModal.isOpen()) {
        return CaptionHit::Client;
    }
    return mTitleBar.hitTestCaption(pos);
}

bool MainWindow::onCloseRequested() {
    const WindowGeometry g = mWindow.geometry();
    mSettings.setInt("window.x", g.x);
    mSettings.setInt("window.y", g.y);
    mSettings.setInt("window.width", g.width);
    mSettings.setInt("window.height", g.height);
    mSettings.setBool("window.maximized", g.maximized);
    mSettings.setString("ui.theme", std::string(Theme::instance().themeKey()));
    mSettings.setBool("ui.customChrome", mWindow.isCustomChrome());

    mWorkspace.saveLayout(mSettings);
    saveFloatingLayout(mSettings);
    mCaptureView.saveSettings(mSettings);
    (void) mSettings.save(AppPaths::settingsFile());

    closeAllFloatingWindowsForShutdown();

    mHost.setCaptureEnabled(false);
    return true;
}

} // namespace PacketHelper::UI
