// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/audio_engine.hpp"
#include "core/session_file.hpp"
#include "core/session_package.hpp"
#include "platform/platform.hpp"
#if defined(_WIN32)
#include "platform/windows/window_icon.hpp"
#elif defined(__APPLE__)
#include "platform/macos/session_open.hpp"
#endif
#include "workspace.hpp"
#include "stage.hpp"
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <visage_graphics/screenshot.h>
namespace lab {
enum class AudioDropdown { None, Driver, Device, Buffer, Rate };
enum class PendingSessionAction { None, New, Open, OpenRecent, OpenFile, ImportArchive, LoadExample, Exit };
struct LoadedSessionJob {
    SessionDocument doc;
    fs::path file;
    std::map<string, audio::DecodeResult> decoded;
    int failed = 0;
    bool budgetExceeded = false;
    bool relinkedAny = false;
    string error;
};
using Clock = std::chrono::steady_clock;
#ifdef _WIN32
void fullscreenWindow(void*, bool);
#endif
void changeFullscreen(visage::ApplicationWindow& app, bool on) {
#ifdef _WIN32
    if (app.window())
        fullscreenWindow(app.window()->nativeHandle(), on);
#else
    if (on)
        app.showMaximized();
    else
        app.setWindowDimensions(1200, 800);
#endif
}
struct Desk : visage::ApplicationWindow {
    Paint paint;
    Kit kit;
    Layout board;
    Values controls;
    Camera cam, target;
    ui::Shell shell;
    ui::Stage stage;
    AuditionTarget audition{AuditionBus::Main, AuditionLegs::Stereo};
    int pendingLive = 0;
    std::optional<fs::path> currentSessionPath;
    uint64_t savedSessionFingerprint = 0;
    bool boardNameEditing = false, selectBoardName = false;
    string boardNameDraft;
    bool fxGuide = false;
    Rect guideRect{};
    RecentSessions recentSessions;
    fs::path recentConfigPath;
    fs::path legacyNoticeConfigPath;
    bool legacyNoticeSeen = false;
    bool unsavedModal = false, missingMediaModal = false, forceClosing = false;
    PendingSessionAction pendingAction = PendingSessionAction::None;
    fs::path pendingRecentPath;
    SessionDocument pendingLoadDoc;
    fs::path pendingLoadFile;
    MediaResolution pendingMedia;
    int missingMediaScroll = 0;
    Rect missingMediaListRect{};
    bool pendingMediaRelinked = false;
    std::future<LoadedSessionJob> sessionLoadJob;
    std::future<fs::path> packageJob;
    ui::Action packageAction = ui::Action::None;
    uint64_t loadingFingerprint = 0;
    std::function<std::optional<fs::path>(ui::Action)> archiveDialogFn;
    std::function<std::optional<fs::path>(void*)> openSessionDialogFn;
    std::function<std::optional<fs::path>(const fs::path&, void*)> saveSessionDialogFn;
    std::function<std::optional<fs::path>(const string&, void*)> locateAudioDialogFn;
    std::function<std::optional<fs::path>(void*)> browseFolderDialogFn;
    Location world(visage::Point p) const {
        return {cam.x + (p.x - width() * .5f) / cam.z, cam.y + (p.y - height() * .5f) / cam.z};
    }
    Rect boardNameTabScreen() const {
        const Rect local = WorkspaceLayout::boardNameTab(board.h);
        return {width() * .5f + (stage.layout.desk.x + local.x - cam.x) * cam.z,
                height() * .5f + (stage.layout.desk.y + local.y - cam.y) * cam.z,
                local.w * cam.z, local.h * cam.z};
    }
    ui::Tracks tracks{shell, paint, stage.registry};
    audio::AudioSettingsConfig audioSettings;
    audio::AudioEngine audioEngine;
    bool audioStarted = false, interactive = false, showAudioSettings = false;
    std::vector<audio::AudioDeviceInfo> cachedAudioDevices;
    std::vector<string> cachedAudioDrivers;
    audio::AudioStatus cachedAudioStatus;
    AudioDropdown audioDropdown = AudioDropdown::None;
    int audioOutScroll = 0, audioInScroll = 0;
    int audioDropdownScroll = 0, audioDropdownTotal = 0;
    int deviceFocus = -1;
    Rect audioOutListRect{}, audioInListRect{}, audioDropdownRect{};
    uint64_t lastAudioSyncFingerprint = 0;
    uint64_t lastLoadedBytesRev = UINT64_MAX;
    double lastTracksRedrawCursor = -1.0;
    bool lastTracksPlaying = false;
    double ignoreTransportTelUntil = 0, expectedTransportSeekSec = 0;
    bool expectTransportSeek = false;
    bool workspace = true, help = false, spaceMoved = false, replaceExample = false;
    double previousTick = 0;
    ~Desk() override {
        if (audioStarted)
            audioEngine.stop();
    }
    visage::HitTestResult hitTest(const visage::Point& point) const override {
        if (workspace && shell.overMenu(point))
            return visage::HitTestResult::Client;
        return visage::ApplicationWindow::hitTest(point);
    }
    void mouseExit(const visage::MouseEvent&) override {
        linkCursor = false;
        setCursorStyle(visage::MouseCursor::Arrow);
    }
    void mouseMove(const visage::MouseEvent& e) override {
        shell.move(e.position);
        stage.mouse = e.position;
        hoverUntil = now() + 2;
        if (!workspace || setup || confirm || showAudioSettings || unsavedModal || missingMediaModal ||
            stage.popup != ui::Stage::Popup::None)
            return;
        updateCursor();
        auto p = world(stage.mouse);
        auto id = stage.socket(p);
        auto port = stage.port(p, board);
        auto outPort = stage.outputPort(p, board);
        if (id) {
            auto srcIt = stage.registry.sources.find(*id);
            if (srcIt == stage.registry.sources.end())
                return;
            auto& src = srcIt->second;
            const auto& props = src.properties;
            string kind = props.signal == Signal::Microphone
                              ? (props.condenser ? "Condenser mic" : "Dynamic mic")
                          : props.signal == Signal::Instrument ? "Instrument"
                          : props.signal == Signal::Line       ? "Line"
                                                               : "Custom";
            tip = src.name + "    /    " + kind + "    /    " + std::to_string(int(props.dbu)) + " dBu";
            tipUntil = now() + 1.8;
        } else if (!port.empty()) {
            tip = inputLabel(port) + "     /     Click to patch";
            tipUntil = now() + 1.8;
        } else if (!outPort.empty() && shell.panel.find(e.position).action == ui::Action::None) {
            tip = outputSocketLabel(outPort) + "  /  Ctrl+Click to audition  /  ";
            if (isStereoOutputSocket(outPort))
                tip += "Ctrl+Double-Click for mono leg  /  ";
            tip += "Right-click for options";
            tipUntil = now() + 1.8;
        }
    }
    visage::MouseCursor updateCursor() {
        using Cursor = visage::MouseCursor;
        auto p = world(stage.mouse);
        auto r = stage.layout.cloud;
        Cursor icon = Cursor::Arrow;
        linkCursor = false;
        if (stage.popup != ui::Stage::Popup::None) {
            setCursorStyle(icon);
            return icon;
        }
        if (panning || stage.drag == ui::Stage::Drag::Desk || stage.drag == ui::Stage::Drag::Cloud ||
            stage.drag == ui::Stage::Drag::Source)
            icon = Cursor::Dragging;
        else if (space)
            icon = Cursor::Drag;
        else if (stage.held)
            icon = Cursor::Crosshair;
        else if (linked >= 0 || (dragged < 0 && !fxGuide && shell.menu < 0 &&
                 shell.panel.find(stage.mouse).action == ui::Action::None &&
                 board.linkAt(p.x - stage.layout.desk.x, p.y - stage.layout.desk.y,
                              controls, cam.z).left >= 0)) {
            icon = Cursor::Invisible;
            linkCursor = true;
        }
        else if (board.fxHelp.contains(p.x - stage.layout.desk.x, p.y - stage.layout.desk.y) ||
                 (fxGuide && guideClose().contains(stage.mouse.x, stage.mouse.y)))
            icon = Cursor::Pointing;
        else if (r.contains(p.x, p.y)) {
            bool x = p.x > r.x + r.w - 8, y = p.y > r.y + r.h - 8;
            if (x || y)
                icon = p.x > r.x + r.w - 17 && p.y > r.y + r.h - 17 ? Cursor::BottomRightResize
                       : x                                          ? Cursor::HorizontalResize
                                                                    : Cursor::VerticalResize;
            else if (p.y < r.y + WorkspaceLayout::header)
                icon = Cursor::Drag;
            else if (stage.socket(p))
                icon = Cursor::Pointing;
        } else if (WorkspaceLayout::optionsTab(board.w, board.h)
                       .contains(p.x - stage.layout.desk.x, p.y - stage.layout.desk.y))
            icon = Cursor::Pointing;
        else if (dragged < 0 && !fxGuide && shell.menu < 0 && !shell.outputPopupOpen &&
                 shell.panel.find(stage.mouse).action == ui::Action::None &&
                 (boardNameTabScreen().contains(stage.mouse.x, stage.mouse.y) ||
                  board.tape.contains(p.x - stage.layout.desk.x, p.y - stage.layout.desk.y)))
            icon = Cursor::IBeam;
        else if (stage.handle(p, board, kit.theme.wood))
            icon = Cursor::Drag;
        else if (!stage.port(p, board).empty() || !stage.outputPort(p, board).empty())
            icon = Cursor::Pointing;
        setCursorStyle(icon);
        return icon;
    }
    void command(ui::Hit hit) {
        using A = ui::Action;
        double prevCursor = shell.session.cursor;
        if (shell.transport(hit.action)) {
            syncAudioTransport(hit.action == A::Home || hit.action == A::Next ||
                               shell.session.cursor != prevCursor);
            return;
        }
        auto press = [&](visage::KeyCode k) { keyPress(visage::KeyEvent(k, 0, true)); };
        switch (hit.action) {
        case A::NewSession:
            requestSessionTransition(PendingSessionAction::New);
            break;
        case A::OpenSession:
            requestSessionTransition(PendingSessionAction::Open);
            break;
        case A::OpenRecentItem:
            if (hit.index >= 0 && size_t(hit.index) < recentSessions.entries.size())
                requestSessionTransition(PendingSessionAction::OpenRecent,
                                         recentSessions.entries[size_t(hit.index)].path);
            break;
        case A::ClearRecent:
            clearRecentSessions();
            break;
        case A::SaveSession:
            saveSession(false);
            break;
        case A::SaveSessionAs:
            saveSession(true);
            break;
        case A::SaveBundle:
        case A::ExportArchive:
        case A::ImportArchive:
            choosePackage(hit.action);
            break;
        case A::Import: {
            void* owner = window() ? window()->nativeHandle() : nullptr;
            tracks.importFromDialog(owner);
            if (tracks.job.valid())
                tracks.open();
            break;
        }
        case A::Demo:
            requestSessionTransition(PendingSessionAction::LoadExample);
            break;
        case A::Exit:
            requestSessionTransition(PendingSessionAction::Exit);
            break;
        case A::Setup:
            press(visage::KeyCode::F2);
            break;
        case A::AudioSettings:
            if (!unsavedModal && !missingMediaModal && !setup && !confirm)
                openAudioSettings();
            break;
        case A::Reset:
            press(visage::KeyCode::R);
            break;
        case A::Camera:
            preset(hit.index);
            break;
        case A::Collapse:
            shell.transportView.minimized = !shell.transportView.minimized;
            shell.outputPopupOpen = false;
            break;
        case A::OutputPopup:
            break;
        case A::OutputVolume:
            setOutputGainDb(shell.outGainDb);
            break;
        case A::ResetOutputVolume:
            setOutputGainDb(0.f);
            flash("Output volume 0.0 dB");
            break;
        case A::ClearClip:
            clearOutputClip();
            flash("Clip indicator cleared");
            break;
        case A::ToggleLimiter:
            setLimiterEnabled(!audioSettings.limiterEnabled);
            flash(audioSettings.limiterEnabled ? "Safety limiter ON (−0.5 dBFS)"
                                               : "Safety limiter OFF");
            break;
        case A::Tracks:
            tracks.open();
            break;
        case A::SmoothNavigation:
            shell.smoothNavigation = !shell.smoothNavigation;
            if (!shell.smoothNavigation)
                cam = target;
            break;
        case A::Theme:
            shell.dark = !shell.dark;
            break;
        case A::Grid:
            shell.grid = !shell.grid;
            break;
        case A::Values:
            press(visage::KeyCode::T);
            break;
        case A::Fullscreen:
            press(visage::KeyCode::F11);
            break;
        case A::Help:
            help = true;
            break;
        default:
            break;
        }
    }
    int selected = 0, view = 1;
    bool masterBank = false;
    fs::path root;
    Desk(fs::path bin, fs::path data) : root(data) {
        std::ifstream in(bin / "Lato-Regular.ttf", std::ios::binary);
        paint.font.assign(std::istreambuf_iterator<char>(in), {});
        if (paint.font.empty())
            throw std::runtime_error("Font missing");
        auto readMarker = [&](const char* name, std::vector<unsigned char>& bytes) {
            std::ifstream tape(root / name, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(tape), {});
            if (bytes.empty())
                throw std::runtime_error("Tape font missing");
        };
        readMarker("PermanentMarker-Regular.ttf", paint.marker);
        readMarker("Marker.ttf", paint.fallbackMarker);
        setWindowDecoration(visage::Window::Decoration::Client);
        onHide() += [this] {
            if (tracks.isShowing())
                tracks.hide();
        };
        onCloseRequested() += [this]() -> bool {
            if (forceClosing || !workspace)
                return true;
            if (packageJob.valid()) {
                flash("Wait for the current file operation to finish");
                return false;
            }
            if (!isSessionDirty())
                return true;
            requestSessionTransition(PendingSessionAction::Exit);
            return false;
        };
        setTitle(boardName);
        setAcceptsKeystrokes(true);
        setMinimumDimensions(720, 520);
        kit = readKit(root);
        board = compose(kit.spec, kit.theme);
        controls = board.defaults();
        setAudition(audition);
        paint.wordmark = loadWordmark("AM2442.svg");
        paint.fxBrand = loadWordmark("kessler-vogt.svg");
        paint.appIcon = loadWordmark("consolelab.svg");
        paint.load(kit, true);
        stage.layout.init(board.w);
        stage.sync(shell.session, board, kit.theme.wood);
        shell.outGainDb = audioSettings.outputGainDb;
        shell.limiterEnabled = audioSettings.limiterEnabled;
        cachedAudioDrivers = audioEngine.availableDrivers();
        cachedAudioStatus = audioEngine.status();
        shell.audioDriverName = cachedAudioStatus.driverName;
        if (shell.audioDriverName.empty())
            shell.audioDriverName = cachedAudioDrivers.empty() ? "WASAPI" : cachedAudioDrivers.front();
        audioSettings.driver = shell.audioDriverName;
        shell.onSessionChanged = [this] {
            stage.sync(shell.session, board, kit.theme.wood);
            syncAudioSessionAndPatch();
            updateSessionTitle();
        };
        shell.onTransportChanged = [this](bool /*playing*/, double /*seekSec*/, bool doSeek) {
            syncAudioTransport(doSeek);
        };
        shell.onSessionAction = [this](ui::Action act) {
            command({{}, act});
            redraw();
        };
        lastAudioSyncFingerprint = computeAudioFingerprint();
        view = 5;
        markSessionClean();
    }
    visage::Svg loadWordmark(const char* fileName) const {
        std::ifstream file(root / fileName, std::ios::binary);
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
        if (bytes.empty())
            throw std::runtime_error("Missing console wordmark");
        visage::Svg svg(bytes.data(), int(bytes.size()));
        if (!svg.drawable())
            throw std::runtime_error("Invalid console wordmark");
        return svg;
    }
    void preset(int which, bool jump = false) {
        auto& l = board;
        float bank = std::min(4.f, float(l.strips.size()));
        float x = std::clamp(float(selected) - 1, 0.f, float(l.strips.size()) - bank) * l.pitch;
        Rect r{-kit.theme.wood - 6, -13, l.w + 2 * kit.theme.wood + 12, l.h + 26};
        if (which == 2) {
            float h = bank * l.pitch * float(height()) / float(width());
            r = {x, l.firstSend + kit.theme.row - h / 2, bank * l.pitch, h};
        }
        if (which == 4)
            masterBank = true;
        if (which == 3) {
            float bankLeft = masterBank ? l.w - 8 * l.pitch : std::min(x, l.w - 8 * l.pitch);
            r = {bankLeft, l.bed - 46, 8 * l.pitch, l.h - l.bed + 52};
        }
        if (which == 4)
            r = {l.master - 5, kit.theme.jacks - 3, l.w - l.master + 12, l.bed - kit.theme.jacks + 5};
        bool overview = which == 1 || which >= 5;
        if (workspace) {
            if (which == 1 || which == 5) {
                r.y = -34;
                r.h = l.h + 73;
            }
            r.x += stage.layout.desk.x;
            r.y += stage.layout.desk.y;
            if (which == 5)
                r = stage.layout.bounds(r);
            if (which == 6)
                r = stage.layout.cloud;
            if (which >= 5)
                r = {r.x - 14, r.y - 10, r.w + 28, r.h + 20};
        }
        float reserved = workspace ? (overview ? 141.f : 52.f) : 0.f;
        target.frame(r, float(width()), std::max(1.f, float(height()) - reserved));
        if (workspace)
            target.y += (overview ? 24.f : -17.f) / target.z;
        if (which == 3 || which == 4) {
            float half = float(width()) / (2 * target.z);
            float dx = workspace ? stage.layout.desk.x : 0;
            target.x = dx + std::clamp(target.x - dx, std::min(half - 5, l.w / 2),
                                       std::max(l.w - half + 8, l.w / 2));
        }
        if (jump || !shell.smoothNavigation)
            cam = target;
        view = which;
    }
    void resized() override {
        if (view && width() > 0 && height() > 0)
            preset(view, true);
    }
    visage::EventTimer timer;
    using Key = visage::KeyCode;
    static constexpr std::array navigationKeys{Key::W, Key::A, Key::S, Key::D, Key::Q, Key::E};
    std::array<bool, navigationKeys.size()> navigating{};
    void zoomAtPointer(float factor) {
        auto p = stage.mouse;
        if (p.x <= 0 || p.y <= 0 || p.x >= width() || p.y >= height())
            p = {width() / 2, height() / 2};
        target.zoom(p.x - width() * .5f, p.y - height() * .5f, factor);
        view = 0;
        if (!shell.smoothNavigation)
            cam = target;
    }
    void navigate(float dt) {
        const auto before = cam;
        if (receivesTextInput() || setup || confirm || help || replaceExample || showAudioSettings ||
            unsavedModal || missingMediaModal || stage.popup != ui::Stage::Popup::None ||
            shell.menu >= 0 || shell.outputPopupOpen || dragged >= 0 || stage.held ||
            stage.drag != ui::Stage::Drag::None || panning)
            navigating.fill(false);
        const auto [up, left, down, right, out, in] = navigating;
        const float dx = float(right - left), dy = float(down - up);
        if (in != out)
            zoomAtPointer(std::exp2(dt * (in ? 1.25f : -1.25f)));
        if (dx || dy) {
            const float step = 620.f * dt / (target.z * std::hypot(dx, dy));
            target.x += dx * step;
            target.y += dy * step;
            view = 0;
        }
        // Ease translation in screen coordinates so the point under the cursor stays fixed.
        const float k = shell.smoothNavigation ? -std::expm1(-18.f * dt) : 1.f;
        const float z = std::lerp(cam.z, target.z, k);
        cam = {std::lerp(cam.x * cam.z, target.x * target.z, k) / z,
               std::lerp(cam.y * cam.z, target.y * target.z, k) / z, z};
        if (std::abs(cam.z - target.z) < .0001f && std::abs(cam.x - target.x) < .001f &&
            std::abs(cam.y - target.y) < .001f)
            cam = target;
        if (workspace && (cam.x != before.x || cam.y != before.y || cam.z != before.z) &&
            !setup && !confirm && !showAudioSettings && !unsavedModal && !missingMediaModal)
            updateCursor();
    }
    using Mouse = visage::MouseEvent;
    using Point = visage::Point;
    Clock::time_point start = Clock::now();
    double now() const { return std::chrono::duration<double>(Clock::now() - start).count(); }
    double tipUntil = 0, noticeUntil = 0, checkAt = 0, dirtyAt = 0;
    string tip, notice;
    double hoverUntil = 0;
    int dragged = -1;
    int linked = -1;
    bool linkCursor = false;
    float linkOffset = 0;
    bool space = false, panning = false, showValues = true, fullscreen = false, fixedTime = false;
    bool clearConnections = false;
    bool setup = false, confirm = false, pendingValues = true;
    Point last{};
    Spec pending;
    std::map<fs::path, fs::file_time_type> watched;
    std::vector<std::pair<Rect, string>> buttons;
    void watch() {
        watched.clear();
        for (auto name : {"console.json", "layout.json", "assets.json", "AM2442.svg", "kessler-vogt.svg"})
            watched[root / name] = {};
        for (auto& [name, asset] : kit.art)
            watched[asset.path] = {};
        for (auto& [p, stamp] : watched) {
            std::error_code ec;
            stamp = fs::last_write_time(p, ec);
        }
    }
    uint64_t computeAudioFingerprint() const {
        uint64_t h = 14695981039346656037ull;
        auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ull;
        };
        auto mixFloat = [&](float f) {
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            mix(bits);
        };
        auto mixDouble = [&](double d) {
            uint64_t bits = 0;
            std::memcpy(&bits, &d, sizeof(bits));
            mix(bits);
        };
        auto mixStr = [&](const string& s) {
            mix(s.size());
            for (unsigned char ch : s)
                mix(ch);
        };
        mix(shell.session.demo ? 1u : 0u);
        mix(shell.session.revision);
        mix(shell.session.tracks.size());
        for (const auto& tr : shell.session.tracks) {
            mix(tr.id);
            mix(tr.on ? 1u : 0u);
            mixFloat(tr.gain);
            mix(tr.channels);
            mix(tr.clips.size());
            for (const auto& clip : tr.clips) {
                mixDouble(clip.start);
                mixDouble(clip.length);
                mixDouble(clip.sourceOffset);
                mix(reinterpret_cast<uintptr_t>(clip.audio.get()));
            }
        }
        mix(board.strips.size());
        mix(stage.bay.cables.size());
        for (const auto& [src, input] : stage.bay.cables) {
            mix(src.track);
            mix(src.channel);
            mixStr(input);
            if (auto it = stage.registry.sources.find(src); it != stage.registry.sources.end()) {
                const auto& p = it->second.properties;
                mix(it->second.hidden ? 1u : 0u);
                mix(uint64_t(p.signal));
                mix(uint64_t(p.connector));
                mix(p.balanced ? 1u : 0u);
                mix(p.requiresPhantom ? 1u : 0u);
                mixFloat(p.dbu);
            }
        }
        return h;
    }
    void syncAudioControl(const string& id, float v) {
        if (audioStarted)
            audioEngine.setControl(id, v);
    }
    void syncAudioControls() {
        if (audioStarted)
            audioEngine.syncAllControls(controls);
    }
    void syncAudioSessionAndPatch() {
        lastAudioSyncFingerprint = computeAudioFingerprint();
        if (audioStarted)
            audioEngine.syncSessionAndPatch(shell.session, stage.registry, stage.bay, board,
                                            !interactive);
    }
    void syncAudioSessionIfChanged() {
        if (computeAudioFingerprint() != lastAudioSyncFingerprint)
            syncAudioSessionAndPatch();
    }
    void syncAudioTransport(bool doSeek) {
        if (!audioStarted)
            return;
        ignoreTransportTelUntil = now() + 0.14;
        expectTransportSeek = doSeek;
        expectedTransportSeekSec = shell.session.cursor;
        audioEngine.sendTransport(shell.session.playing, shell.session.cursor, doSeek,
                                  shell.session.cycling, shell.session.loopIn,
                                  shell.session.loopOut);
    }
    void setAudition(AuditionTarget targetAudition) {
        audition = reconcileAudition(targetAudition, kit.spec);
        paint.audition = audition;
        shell.auditionLabel =
            audition.bus == AuditionBus::None ? "OFF" : ui::auditionLabel(audition, board);
        if (audioStarted)
            audioEngine.setAudition(audition);
    }
    void setOutputGainDb(float db) {
        audioSettings.outputGainDb = std::isfinite(db) ? std::clamp(db, -96.f, 18.f) : 0.f;
        shell.outGainDb = audioSettings.outputGainDb;
        if (audioStarted)
            audioEngine.setOutputGainDb(audioSettings.outputGainDb);
    }
    void setLimiterEnabled(bool on) {
        audioSettings.limiterEnabled = on;
        shell.limiterEnabled = on;
        if (!on) {
            shell.limiting = false;
            shell.limHoldUntil = 0;
        }
        if (audioStarted)
            audioEngine.setLimiterEnabled(on);
    }
    void clearOutputClip() {
        shell.clipped = false;
        if (audioStarted)
            audioEngine.clearClip();
    }
    static void sortAudioDevices(std::vector<audio::AudioDeviceInfo>& devices, bool isAsio) {
        auto lowerCmp = [](const string& a, const string& b) {
            const size_t n = std::min(a.size(), b.size());
            for (size_t i = 0; i < n; ++i) {
                const unsigned char ca = static_cast<unsigned char>(a[i]);
                const unsigned char cb = static_cast<unsigned char>(b[i]);
                const int la = (ca >= 'A' && ca <= 'Z') ? (ca + 32) : ca;
                const int lb = (cb >= 'A' && cb <= 'Z') ? (cb + 32) : cb;
                if (la != lb)
                    return la < lb;
            }
            return a.size() < b.size();
        };
        std::stable_sort(devices.begin(), devices.end(),
                         [&](const audio::AudioDeviceInfo& a, const audio::AudioDeviceInfo& b) {
                             if (!isAsio && a.isDefault != b.isDefault)
                                 return a.isDefault;
                             return lowerCmp(a.name, b.name);
                         });
    }
    void refreshAudioDeviceList() {
        deviceFocus = -1;
        cachedAudioStatus = audioEngine.status();
        cachedAudioDevices = audioEngine.outputDevices();
        const bool isAsio = audioSettings.driver == "ASIO";
        sortAudioDevices(cachedAudioDevices, isAsio);
    }
    void resetToExampleSession() {
        applyExampleSession();
    }
    void openAudioSettings() {
        showAudioSettings = true;
        audioDropdown = AudioDropdown::None;
        audioDropdownScroll = 0;
        audioDropdownTotal = 0;
        setup = confirm = help = replaceExample = unsavedModal = missingMediaModal = false;
        shell.menu = -1;
        shell.outputPopupOpen = false;
        audioOutScroll = audioInScroll = 0;
        buttons.clear();
        linked = dragged = -1;
        linkCursor = false;
        tipUntil = 0;
        if (window())
            audioEngine.setOwnerWindow(window()->nativeHandle());
        cachedAudioDrivers = audioEngine.availableDrivers();
        if (audioSettings.driver.empty() && !cachedAudioDrivers.empty())
            audioSettings.driver = cachedAudioDrivers.front();
        refreshAudioDeviceList();
    }
    void closeAudioSettings() {
        if (audioEngine.testToneEnabled())
            audioEngine.setTestTone(false);
        showAudioSettings = false;
        audioDropdown = AudioDropdown::None;
        audioDropdownScroll = 0;
        audioDropdownTotal = 0;
        buttons.clear();
    }
    void holdForOutput(double position) {
        audioStarted = false;
        shell.outputOffline = true;
        shell.outPeakL = shell.outPeakR = 0.f;
        shell.limiting = false;
        if (!shell.session.demo) {
            shell.session.paused = shell.session.playing || shell.session.paused;
            shell.session.playing = false;
            shell.session.cursor = position;
        }
        cachedAudioStatus = audioEngine.status();
        if (showAudioSettings)
            refreshAudioDeviceList();
        flash("Audio offline. Choose a device in Audio Settings.", 6);
    }
    void reconfigureAudio(const audio::AudioSettingsConfig& nextCfg, bool forceRestart = false,
                          audio::AudioEngine::Change change = audio::AudioEngine::Change::Settings) {
        if (interactive) {
            if (const auto at = audioEngine.pollOutputLoss())
                holdForOutput(*at);
        }
        const bool driverChanged = nextCfg.driver != audioSettings.driver;
        const bool sameStream = !forceRestart && !driverChanged &&
                                nextCfg.deviceId == audioSettings.deviceId &&
                                nextCfg.sampleRate == audioSettings.sampleRate &&
                                nextCfg.bufferSize == audioSettings.bufferSize &&
                                nextCfg.outputPairIndex == audioSettings.outputPairIndex;
        audioSettings = nextCfg;
        if (audioSettings.bufferSize == 0)
            audioSettings.bufferSize = 256u;
        if (audioSettings.sampleRate == 0)
            audioSettings.sampleRate = 48000u;
        if (driverChanged) {
            audioSettings.deviceId.clear();
            audioSettings.outputPairIndex = 0;
            audioOutScroll = audioInScroll = 0;
        }
        shell.audioSampleRate = audioSettings.sampleRate;
        if (!audioSettings.driver.empty())
            shell.audioDriverName = audioSettings.driver;
        if (!interactive || (sameStream && audioStarted))
            return;
        if (window())
            audioEngine.setOwnerWindow(window()->nativeHandle());
        const bool wasStarted = audioStarted;
        if (audioEngine.reconfigureAudio(audioSettings, change)) {
            audioStarted = true;
            shell.outputOffline = false;
            refreshAudioDeviceList();
            const auto& st = cachedAudioStatus;
            shell.audioSampleRate = st.sampleRate > 0 ? st.sampleRate : audioSettings.sampleRate;
            if (!st.driverName.empty()) {
                audioSettings.driver = st.driverName;
                shell.audioDriverName = st.driverName;
            }
            audioSettings.deviceId = st.deviceId;
            audioSettings.sampleRate = shell.audioSampleRate;
            audioSettings.bufferSize = st.bufferSize > 0 ? st.bufferSize : audioSettings.bufferSize;
            audioSettings.outputPairIndex = st.outputPairIndex;
            if (!wasStarted) {
                audioEngine.syncTopology(kit.spec, board, controls);
                audioEngine.setAudition(audition);
                audioEngine.setOutputGainDb(audioSettings.outputGainDb);
                audioEngine.setLimiterEnabled(audioSettings.limiterEnabled);
                syncAudioSessionAndPatch();
                syncAudioTransport(true);
            }
            if (!st.error.empty()) {
                flash(st.error, 4);
            } else {
                const string devName = st.deviceName.empty() ? "System Default" : st.deviceName;
                flash("Audio: " + st.driverName + " · " + devName + " (" +
                      std::to_string(shell.audioSampleRate) + " Hz, " +
                      std::to_string(audioSettings.bufferSize) + " smp)");
            }
        } else {
            holdForOutput(shell.session.cursor);
            if (driverChanged && showAudioSettings) {
                audioDropdown = AudioDropdown::Device;
                audioDropdownScroll = 0;
            } else if (!cachedAudioStatus.error.empty())
                flash("Audio unavailable: " + cachedAudioStatus.error, 5);
        }
    }
    void flash(string msg, double duration = 2) {
        notice = std::move(msg);
        noticeUntil = now() + duration;
    }
    void beginBoardNameEdit() {
        stage.dismiss();
        shell.menu = -1;
        shell.outputPopupOpen = false;
        boardNameDraft = shell.console.displayName;
        boardNameEditing = true;
        selectBoardName = true;
        tipUntil = 0;
        requestKeyboardFocus();
        redraw();
    }
    void finishBoardNameEdit(bool save) {
        if (!boardNameEditing)
            return;
        if (save) {
            string name = boardNameDraft;
            while (!name.empty() && std::isspace(static_cast<unsigned char>(name.front())))
                name.erase(name.begin());
            while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back())))
                name.pop_back();
            if (name.empty())
                name = kDefaultBoardName;
            const string previousName = shell.console.displayName;
            if (!renameDevice(shell.console, std::move(name), {}))
                flash("That device name is already in use");
            else if (previousName != shell.console.displayName) {
                updateSessionTitle();
                flash("Console renamed to " + shell.console.displayName);
            }
        }
        boardNameEditing = false;
        boardNameDraft.clear();
        redraw();
    }
    uint64_t currentSessionFingerprint() const {
        return computeSessionStateFingerprint(kit.spec, controls, paint.names, audition,
                                              shell.session, stage.registry, stage.bay,
                                              stage.layout, stage.live, shell.console.displayName,
                                              shell.console.id);
    }
    bool isSessionDirty() const { return currentSessionFingerprint() != savedSessionFingerprint; }
    void updateSessionTitle() {
        shell.sessionDirty = isSessionDirty();
        if (currentSessionPath && !currentSessionPath->empty()) {
            string stem = pathToUtf8(currentSessionPath->stem());
            shell.sessionTitle = stem.empty() ? pathToUtf8(currentSessionPath->filename()) : stem;
        } else if (shell.session.demo) {
            shell.sessionTitle = "Night Session";
        } else {
            shell.sessionTitle = "Untitled";
        }
        setTitle(string("ConsoleLab — ") + shell.displaySessionTitle());
    }
    void markSessionClean() {
        savedSessionFingerprint = currentSessionFingerprint();
        updateSessionTitle();
    }
    void syncRecentMenu() { shell.recentSessions = recentSessions.entries; }
    bool firstLegacyOpen() {
        if (legacyNoticeSeen)
            return false;
        legacyNoticeSeen = true;
        if (legacyNoticeConfigPath.empty())
            legacyNoticeConfigPath = platform::userConfigDirectory() / "processing-v2.seen";
        std::error_code ec;
        if (fs::is_regular_file(legacyNoticeConfigPath, ec))
            return false;
        // A read-only settings directory must never prevent opening a lesson.
        fs::create_directories(legacyNoticeConfigPath.parent_path(), ec);
        std::ofstream(legacyNoticeConfigPath) << "2\n";
        return true;
    }
    void loadRecentSessions() {
        if (recentConfigPath.empty())
            recentConfigPath = platform::userConfigDirectory() / "recent_sessions.json";
        recentSessions.load(recentConfigPath);
        syncRecentMenu();
    }
    void recordRecentSession(const fs::path& file) {
        recentSessions.add(file);
        if (!recentConfigPath.empty())
            recentSessions.save(recentConfigPath);
        syncRecentMenu();
    }
    void clearRecentSessions() {
        recentSessions.clear();
        if (!recentConfigPath.empty())
            recentSessions.save(recentConfigPath);
        syncRecentMenu();
        flash("Recent sessions cleared");
    }
    bool saveSession(bool saveAs) {
        if (sessionLoadJob.valid()) {
            flash("Please wait for session loading to finish");
            return false;
        }
        fs::path dest;
        if (!saveAs && currentSessionPath && !currentSessionPath->empty()) {
            dest = *currentSessionPath;
        } else {
            void* owner = window() ? window()->nativeHandle() : nullptr;
            fs::path suggested = currentSessionPath ? currentSessionPath->filename()
                                                    : fs::path("Untitled.clsession");
            auto chosen = saveSessionDialogFn ? saveSessionDialogFn(suggested, owner)
                                              : platform::saveSessionFileDialog(suggested, owner);
            if (!chosen || chosen->empty())
                return false;
            dest = *chosen;
        }
        if (dest.extension() != kSessionExtension)
            dest.replace_extension(kSessionExtension);
        try {
            const SessionDocument doc = captureSessionDocument(
                kit.spec, controls, paint.names, audition, shell.session, stage.registry,
                stage.bay, stage.layout, stage.live, cam, view, dest, shell.console.displayName,
                shell.console.id);
            writeSessionFile(dest, doc);
            currentSessionPath = dest;
            recordRecentSession(dest);
            markSessionClean();
            flash("Saved " + pathToUtf8(dest.filename()));
            return true;
        } catch (const std::exception& e) {
            flash("Save failed: " + string(e.what()), 5);
            return false;
        }
    }
    void choosePackage(ui::Action action) {
        using A = ui::Action;
        if (packageJob.valid() || sessionLoadJob.valid() || tracks.job.valid()) {
            flash("Wait for the current file operation to finish");
            return;
        }
        void* owner = window() ? window()->nativeHandle() : nullptr;
        const auto stem = currentSessionPath ? currentSessionPath->stem()
                                             : fs::path(shell.session.demo ? "Night Session" : "Untitled");
        std::optional<fs::path> chosen;
        if (action == A::SaveBundle)
            chosen = browseFolderDialogFn ? browseFolderDialogFn(owner)
                                          : platform::openFolderDialog(owner, "Choose where to save the bundle");
        else if (archiveDialogFn)
            chosen = archiveDialogFn(action);
        else if (action == A::ExportArchive) {
            auto suggested = stem;
            suggested += ".zip";
            chosen = platform::saveSessionArchiveDialog(suggested, owner);
        } else
            chosen = platform::openSessionArchiveDialog(owner);
        if (!chosen || chosen->empty())
            return;
        if (action == A::ImportArchive) {
            requestSessionTransition(PendingSessionAction::ImportArchive, *chosen);
            return;
        }
        const auto destination = action == A::SaveBundle ? *chosen / stem : *chosen;
        try {
            // Snapshot the actual loaded paths. Export never redirects future saves.
            for (const auto& track : shell.session.tracks)
                for (const auto& clip : track.clips)
                    if (clip.offline)
                        throw std::runtime_error("Relink offline audio on " + track.name + " first");
            auto doc = captureSessionDocument(kit.spec, controls, paint.names, audition, shell.session,
                                              stage.registry, stage.bay, stage.layout, stage.live,
                                              cam, view, {}, shell.console.displayName, shell.console.id);
            packageAction = action;
            packageJob = std::async(std::launch::async, [doc = std::move(doc), destination, action] {
                if (action == A::SaveBundle)
                    return saveSessionBundle(doc, {}, destination);
                exportSessionArchive(doc, {}, destination);
                return destination;
            });
            flash(action == A::SaveBundle ? "Collecting audio…" : "Exporting session archive…", 30);
        } catch (const std::exception& e) {
            flash("Cannot collect audio: " + string(e.what()), 5);
        }
    }
    void pollPackage() {
        if (!packageJob.valid() ||
            packageJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            const auto file = packageJob.get();
            if (packageAction == ui::Action::ImportArchive) {
                if (loadingFingerprint != currentSessionFingerprint() || tracks.job.valid()) {
                    recordRecentSession(file);
                    flash("Session changed during import. Open the imported copy from Recent.", 6);
                } else {
                    openSessionFile(file);
                }
            } else if (packageAction == ui::Action::SaveBundle) {
                recordRecentSession(file);
                flash("Saved bundle in " + pathToUtf8(file.parent_path().filename()), 4);
            } else {
                flash("Exported " + pathToUtf8(file.filename()), 4);
            }
        } catch (const std::exception& e) {
            flash("Session " + string(packageAction == ui::Action::ImportArchive ? "import" : "export") +
                      " failed: " + e.what(), 6);
        }
        packageAction = ui::Action::None;
    }
    void resetWorkspaceToSession(Session nextSession, int nextLive) {
        tracks.cancelImport();
        shell.console = nextDeviceIdentity("mixing-console", "Mixing Console", {});
        try {
            Kit fresh = readKit(root);
            if (fresh.spec.inputs != kit.spec.inputs || fresh.spec.counts != kit.spec.counts ||
                fresh.spec.aux != kit.spec.aux) {
                apply(std::move(fresh), false);
            }
        } catch (...) {
        }
        tempo = {};
        controls = board.defaults();
        paint.meterHold = {};
        paint.names.clear();
        shell.session = std::move(nextSession);
        stage.live = std::clamp(nextLive, 0, 64);
        pendingLive = stage.live;
        stage.resetPatch();
        stage.bay.cables.clear();
        stage.selection.clear();
        stage.registry = {};
        stage.layout = {};
        stage.layout.init(board.w);
        stage.sync(shell.session, board, kit.theme.wood);
        setAudition({AuditionBus::Main, AuditionLegs::Stereo});
        preset(5, true);
        tracks.resetView();
        tracks.status.clear();
        shell.loadedAudioBytes = 0;
        lastLoadedBytesRev = shell.session.revision;
        shell.outPeakL = shell.outPeakR = 0.f;
        shell.limiting = false;
        shell.limHoldUntil = 0;
        clearOutputClip();
        currentSessionPath.reset();
        syncAudioControls();
        syncAudioSessionAndPatch();
        syncAudioTransport(true);
        markSessionClean();
    }
    void applyNewEmptySession() { resetWorkspaceToSession(Session::empty(), 0); }
    void applyExampleSession() { resetWorkspaceToSession(Session::example(), 10); }
    void startSessionDecode(SessionDocument doc, fs::path file,
                            std::map<string, fs::path> resolvedMedia, bool relinkedAny) {
        if (resolvedMedia.empty()) {
            LoadedSessionJob immediate;
            immediate.doc = std::move(doc);
            immediate.file = std::move(file);
            immediate.relinkedAny = relinkedAny;
            commitLoadedSession(std::move(immediate));
            return;
        }
        const unsigned targetRate = shell.audioSampleRate > 0 ? shell.audioSampleRate : 48000u;
        flash("Loading session…", 10);
        loadingFingerprint = currentSessionFingerprint();
        sessionLoadJob = std::async(
            std::launch::async, [doc = std::move(doc), file = std::move(file),
                                 resolvedMedia = std::move(resolvedMedia), targetRate,
                                 relinkedAny]() mutable {
                LoadedSessionJob job;
                job.doc = std::move(doc);
                job.file = std::move(file);
                job.relinkedAny = relinkedAny;
                size_t budgetUsed = 0;
                for (const auto& [key, path] : resolvedMedia) {
                    try {
                        auto decoded = audio::decodeAudioFile(path, targetRate, budgetUsed);
                        if (decoded.audio)
                            budgetUsed += decoded.audio->memoryBytes();
                        job.decoded.emplace(key, std::move(decoded));
                    } catch (const std::exception& e) {
                        ++job.failed;
                        const string msg = e.what();
                        if (msg.find("budget") != string::npos)
                            job.budgetExceeded = true;
                        if (job.error.empty())
                            job.error = msg;
                    }
                }
                return job;
            });
    }
    void commitLoadedSession(LoadedSessionJob job) {
        tracks.cancelImport();
        const auto& doc = job.doc;
        // Apply topology if different from current desk.
        try {
            Kit next = kit;
            next.spec.inputs = doc.inputs;
            next.spec.counts = doc.counts;
            next.spec.aux = doc.aux;
            next.spec.validate();
            if (next.spec.inputs != kit.spec.inputs || next.spec.counts != kit.spec.counts ||
                next.spec.aux != kit.spec.aux) {
                apply(std::move(next), false);
            }
        } catch (const std::exception& e) {
            flash("Session topology invalid: " + string(e.what()), 5);
            return;
        }

        tempo.restart(now());
        Values freshVals = board.defaults();
        paint.meterHold = {};
        restore(freshVals, doc.controls);
        freshVals["fx.select"] = kit.spec.snap(freshVals["fx.select"]);
        const auto& effect = kit.spec.effects[kit.spec.program(freshVals["fx.select"])];
        if (effect.acceptsTap() && !doc.controls.contains("fx.time"))
            freshVals["fx.time"] = .001f * std::lerp(effect.tapMinMs, effect.tapMaxMs,
                                                      freshVals["fx.value"]);
        freshVals["fx.tap"] = 0.f;
        controls = std::move(freshVals);

        shell.console.id = doc.boardId.empty() ? kDefaultBoardId : doc.boardId;
        shell.console.displayName = doc.boardName.empty() ? kDefaultBoardName : doc.boardName;
        paint.names = doc.scribbleNames;
        setAudition(doc.audition);

        // Rebuild Session & Tracks.
        Session nextSess = doc.demo ? Session::example() : Session::empty();
        int offlineClips = 0;
        if (doc.demo) {
            std::map<TrackId, Track> exampleById;
            for (auto& tr : nextSess.tracks)
                exampleById.emplace(tr.id, std::move(tr));
            nextSess.tracks.clear();
            for (const auto& trRec : doc.tracks) {
                auto exIt = exampleById.find(trRec.id);
                if (exIt != exampleById.end()) {
                    Track tr = std::move(exIt->second);
                    tr.name = trRec.name;
                    tr.gain = trRec.gain;
                    tr.on = trRec.on;
                    tr.color = trRec.color % trackColors;
                    if (trRec.clips.size() == tr.clips.size()) {
                        for (size_t ci = 0; ci < tr.clips.size(); ++ci) {
                            tr.clips[ci].start = trRec.clips[ci].start;
                            tr.clips[ci].length = trRec.clips[ci].length;
                            tr.clips[ci].sourceOffset = trRec.clips[ci].sourceOffset;
                            tr.clips[ci].sourceDuration = trRec.clips[ci].sourceDuration;
                        }
                    }
                    nextSess.tracks.push_back(std::move(tr));
                }
            }
            if (nextSess.tracks.empty() && !doc.tracks.empty())
                nextSess = Session::example();
        } else {
            nextSess.tracks.reserve(doc.tracks.size());
            for (const auto& trRec : doc.tracks) {
                Track tr;
                tr.id = trRec.id;
                tr.name = trRec.name;
                tr.gain = trRec.gain;
                tr.on = trRec.on;
                tr.color = trRec.color % trackColors;
                tr.channels = trRec.channels;
                tr.clips.reserve(trRec.clips.size());
                for (const auto& cr : trRec.clips) {
                    Clip cl;
                    cl.start = cr.start;
                    cl.length = cr.length;
                    cl.sourceOffset = cr.sourceOffset;
                    cl.sourceDuration = cr.sourceDuration;
                    const string key = clipMediaKey(cr);
                    auto decIt = job.decoded.find(key);
                    if (decIt != job.decoded.end() && !decIt->second.track.clips.empty()) {
                        const auto& srcClip = decIt->second.track.clips.front();
                        cl.traces = srcClip.traces;
                        cl.audio = decIt->second.audio;
                        cl.sourcePath = decIt->second.audio ? decIt->second.audio->sourcePath
                                                            : srcClip.sourcePath;
                        cl.offline = false;
                        if (srcClip.sourceDuration > 0.0) {
                            cl.sourceDuration = srcClip.sourceDuration;
                            if (cl.length <= 0.0)
                                cl.length = std::max(0.0, cl.sourceDuration - cl.sourceOffset);
                        }
                    } else {
                        cl.offline = true;
                        cl.audio.reset();
                        cl.traces.clear();
                        if (!cr.absolutePath.empty())
                            cl.sourcePath = utf8ToPath(cr.absolutePath);
                        else if (!cr.relativePath.empty())
                            cl.sourcePath = job.file.parent_path() / utf8ToPath(cr.relativePath);
                        ++offlineClips;
                    }
                    tr.clips.push_back(std::move(cl));
                }
                nextSess.tracks.push_back(std::move(tr));
            }
        }
        nextSess.nextId = std::max<TrackId>(1, doc.nextId);
        nextSess.bpm = doc.bpm;
        nextSess.beats = doc.beats;
        nextSess.bars = doc.bars;
        nextSess.cycling = doc.cycling;
        nextSess.playing = false;
        nextSess.paused = false;
        nextSess.revision = 1;
        const double dur = nextSess.duration();
        if (dur > 0.0) {
            nextSess.setLoop(doc.loopIn, doc.loopOut > doc.loopIn ? doc.loopOut : dur);
            nextSess.cursor = std::clamp(doc.cursor, 0.0, dur);
        } else {
            nextSess.loopIn = 0.0;
            nextSess.loopOut = 0.0;
            nextSess.cursor = 0.0;
        }
        shell.session = std::move(nextSess);

        // Restore Source Cloud & WorkspaceLayout.
        stage.live = std::clamp(doc.liveCount, 0, 64);
        pendingLive = stage.live;
        stage.resetPatch();
        stage.bay.cables.clear();
        stage.selection.clear();
        stage.registry = {};
        stage.registry.sync(shell.session, stage.live);
        for (const auto& [sid, meta] : doc.sourceMeta) {
            if (auto it = stage.registry.sources.find(sid); it != stage.registry.sources.end()) {
                it->second.properties = meta.properties;
                it->second.icon = meta.icon;
                it->second.hidden = meta.hidden;
            }
        }

        stage.layout = {};
        stage.layout.init(board.w);
        stage.layout.desk = doc.deskPos;
        if (doc.cloudRect.w > 0.0f && doc.cloudRect.h > 0.0f) {
            stage.layout.cloud = doc.cloudRect;
            stage.layout.columns = std::max(1, doc.cloudColumns);
            stage.layout.automatic = doc.cloudAutomatic;
            if (!doc.cloudAutomatic)
                stage.layout.positions = doc.cloudPositions;
        }
        stage.layout.sync(stage.registry);

        for (const auto& cable : doc.cables)
            stage.bay.connect(cable, stage.registry, board, true);
        stage.bay.reconcile(stage.registry, board);
        stage.layout.enforceClearance(board, kit.theme.wood, stage.bay);

        // Restore camera.
        view = doc.cameraView;
        if (doc.camera.z >= 0.15f && doc.camera.z <= 17.f &&
            (doc.camera.x != 0.f || doc.camera.y != 0.f || doc.cameraView == 0)) {
            cam = target = doc.camera;
        } else {
            preset(view ? view : 5, true);
        }

        tracks.resetView();
        tracks.status.clear();
        shell.loadedAudioBytes = ui::sessionAudioBytes(shell.session);
        lastLoadedBytesRev = shell.session.revision;
        shell.outPeakL = shell.outPeakR = 0.f;
        shell.limiting = false;
        shell.limHoldUntil = 0;
        clearOutputClip();

        if (audioStarted) {
            audioEngine.syncTopology(kit.spec, board, controls);
            audioEngine.setAudition(audition);
        }
        syncAudioSessionAndPatch();
        syncAudioTransport(true);

        currentSessionPath = job.file;
        recordRecentSession(job.file);
        if (job.relinkedAny) {
            savedSessionFingerprint = currentSessionFingerprint() ^ 1ull;
            updateSessionTitle();
        } else {
            markSessionClean();
        }

        string msg = "Opened " + pathToUtf8(job.file.stem());
        const bool explainProcessing = doc.loadedFromLegacy && firstLegacyOpen();
        if (explainProcessing)
            msg = "Saved EQ, compression and effects are now audible. This session may sound different.";
        if (offlineClips > 0)
            msg += " (" + std::to_string(offlineClips) +
                   (offlineClips == 1 ? " clip offline)" : " clips offline)");
        else if (job.relinkedAny)
            msg += " (relinked — press Ctrl+S to save)";
        flash(msg, explainProcessing ? 7.0 : offlineClips > 0 || job.relinkedAny ? 4.5 : 2.5);
    }
    void pollSessionLoad() {
        if (!sessionLoadJob.valid() ||
            sessionLoadJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto loaded = sessionLoadJob.get();
        if (loadingFingerprint != currentSessionFingerprint() || tracks.job.valid()) {
            recordRecentSession(loaded.file);
            flash("Session changed during loading. Reopen from Recent when ready.", 6);
            return;
        }
        commitLoadedSession(std::move(loaded));
    }
    void openSessionFile(const fs::path& file, bool fromRecent = false) {
        if (sessionLoadJob.valid()) {
            flash("Please wait for session loading to finish");
            return;
        }
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) {
            if (fromRecent) {
                recentSessions.remove(file);
                if (!recentConfigPath.empty())
                    recentSessions.save(recentConfigPath);
                syncRecentMenu();
                flash("Session file not found — removed from Recent", 4);
            } else {
                flash("Session file not found: " + pathToUtf8(file.filename()), 4);
            }
            return;
        }
        SessionDocument doc;
        try {
            doc = readSessionFile(file);
            Spec checkSpec = kit.spec;
            checkSpec.inputs = doc.inputs;
            checkSpec.counts = doc.counts;
            checkSpec.aux = doc.aux;
            checkSpec.validate();
        } catch (const std::exception& e) {
            flash("Cannot open session: " + string(e.what()), 5);
            return;
        }
        MediaResolution media = resolveSessionMedia(doc, file);
        if (!media.missing.empty()) {
            pendingLoadDoc = std::move(doc);
            pendingLoadFile = file;
            pendingMedia = std::move(media);
            pendingMediaRelinked = false;
            missingMediaScroll = 0;
            missingMediaModal = true;
            setup = confirm = showAudioSettings = help = replaceExample = unsavedModal = false;
            shell.menu = -1;
            shell.outputPopupOpen = false;
            buttons.clear();
            redraw();
            return;
        }
        startSessionDecode(std::move(doc), file, std::move(media.resolved), false);
    }
    void requestSessionTransition(PendingSessionAction act, fs::path recentPath = {}) {
        shell.menu = -1;
        shell.recentSubmenuOpen = false;
        shell.outputPopupOpen = false;
        if (packageJob.valid() || sessionLoadJob.valid()) {
            flash("Wait for the current file operation to finish");
            return;
        }
        if (isSessionDirty()) {
            unsavedModal = true;
            pendingAction = act;
            pendingRecentPath = std::move(recentPath);
            setup = confirm = showAudioSettings = help = replaceExample = missingMediaModal = false;
            buttons.clear();
            redraw();
            return;
        }
        executePendingTransition(act, std::move(recentPath));
    }
    void executePendingTransition(PendingSessionAction act, fs::path recentPath) {
        switch (act) {
        case PendingSessionAction::New:
            applyNewEmptySession();
            flash("New session");
            break;
        case PendingSessionAction::Open: {
            void* owner = window() ? window()->nativeHandle() : nullptr;
            auto chosen = openSessionDialogFn ? openSessionDialogFn(owner)
                                              : platform::openSessionFileDialog(owner);
            if (chosen && !chosen->empty())
                openSessionFile(*chosen, false);
            break;
        }
        case PendingSessionAction::OpenRecent:
            openSessionFile(recentPath, true);
            break;
        case PendingSessionAction::OpenFile:
            openSessionFile(recentPath);
            break;
        case PendingSessionAction::ImportArchive:
            try {
                loadingFingerprint = currentSessionFingerprint();
                packageAction = ui::Action::ImportArchive;
                packageJob = std::async(std::launch::async, importSessionArchive, recentPath);
                flash("Importing session archive…", 30);
            } catch (const std::exception& e) {
                flash("Cannot import archive: " + string(e.what()), 5);
            }
            break;
        case PendingSessionAction::LoadExample:
            applyExampleSession();
            flash("Loaded Night Session example");
            break;
        case PendingSessionAction::Exit:
            forceClosing = true;
            close();
            break;
        case PendingSessionAction::None:
            break;
        }
    }
    void apply(Kit next, bool force) {
        auto layout = compose(next.spec, next.theme);
        auto values = layout.defaults();
        restore(values, controls);
        values["fx.select"] = next.spec.snap(values["fx.select"]);
        paint.load(next, force);
        values["fx.tap"] = 0;
        kit = std::move(next);
        setAudition(audition);
        if (stage.popup == ui::Stage::Popup::Audition)
            stage.dismiss();
        if (stage.held)
            stage.finish(false, board);
        board = std::move(layout);
        paint.meterHold = {};
        stage.bay.reconcile(stage.registry, board);
        stage.layout.enforceClearance(board, kit.theme.wood, stage.bay);
        controls = std::move(values);
        selected = std::min(selected, int(board.strips.size()) - 1);
        linked = dragged = -1;
        linkCursor = false;
        panning = false;
        tipUntil = 0;
        if (audioStarted)
            audioEngine.syncTopology(kit.spec, board, controls);
        syncAudioSessionAndPatch();
    }
    Spec fileSpec;
    void reload(bool force) {
        dirtyAt = 0;
        try {
            Kit next = readKit(root);
            auto disk = next.spec;
            if (disk.inputs == fileSpec.inputs && disk.counts == fileSpec.counts &&
                disk.aux == fileSpec.aux && kit.spec.aux >= disk.minAux && kit.spec.aux <= disk.maxAux) {
                next.spec.inputs = kit.spec.inputs;
                next.spec.counts = kit.spec.counts;
                next.spec.aux = kit.spec.aux;
            }
            auto wordmark = loadWordmark("AM2442.svg");
            auto fxBrand = loadWordmark("kessler-vogt.svg");
            apply(std::move(next), force);
            paint.wordmark = wordmark;
            paint.fxBrand = fxBrand;
            fileSpec = disk;
            watch();
            flash("Studio reloaded");
        } catch (const std::exception& e) {
            flash("Reload skipped  /  " + string(e.what()), 6);
        }
    }
    void tick() {
        double t = now();
        const double dt = previousTick > 0 ? std::clamp(t - previousTick, 0.0, 0.1) : 0.016;
        if (workspace) {
            pollPackage();
            pollSessionLoad();
            tracks.poll();
            if (stage.sync(shell.session, board, kit.theme.wood) && (view == 5 || view == 6))
                preset(view);
            if (shell.sessionDirty != isSessionDirty())
                updateSessionTitle();
            shell.phase = t;
            if (shell.session.revision != lastLoadedBytesRev) {
                shell.loadedAudioBytes = ui::sessionAudioBytes(shell.session);
                lastLoadedBytesRev = shell.session.revision;
            }
            syncAudioSessionIfChanged();
            bool audioRunning = false;
            if (audioStarted) {
                if (const auto at = audioEngine.pollOutputLoss())
                    holdForOutput(*at);
                else if (audioEngine.consumeBackendResetRequest())
                    reconfigureAudio(audioSettings, true);
            }
            if (audioStarted) {
                auto tel = audioEngine.pollTelemetry();
                auto status = audioEngine.status();
                if (!status.error.empty() && status.error != cachedAudioStatus.error)
                    flash(status.error, 6);
                cachedAudioStatus = std::move(status);
                const auto& st = cachedAudioStatus;
                audioRunning = st.running;
                shell.audioSampleRate = st.sampleRate > 0 ? st.sampleRate : 48000u;
                if (!st.driverName.empty())
                    shell.audioDriverName = st.driverName;
                if (!shell.session.demo && audioRunning) {
                    const double sr =
                        double(shell.audioSampleRate > 0 ? shell.audioSampleRate : 48000u);
                    const double telCursor = double(tel.playheadFrame) / sr;
                    if (t >= ignoreTransportTelUntil ||
                        (tel.playing == shell.session.playing &&
                         (!expectTransportSeek ||
                          std::abs(telCursor - expectedTransportSeekSec) < 0.08))) {
                        ignoreTransportTelUntil = 0;
                        if (tracks.active.action != ui::Action::Seek)
                            shell.session.cursor = telCursor;
                        shell.session.playing = tel.playing;
                    }
                }
                if (audioRunning && (!shell.session.demo || audioEngine.testToneEnabled() ||
                                     shell.outPeakL > 0.f || shell.outPeakR > 0.f)) {
                    const float dtF = float(dt);
                    const float decay = std::exp(-2.8f * dtF);
                    shell.outPeakL = tel.outPeakL >= shell.outPeakL
                                         ? tel.outPeakL
                                         : std::max(tel.outPeakL, shell.outPeakL * decay);
                    shell.outPeakR = tel.outPeakR >= shell.outPeakR
                                         ? tel.outPeakR
                                         : std::max(tel.outPeakR, shell.outPeakR * decay);
                    if (shell.outPeakL < 1e-4f)
                        shell.outPeakL = 0.f;
                    if (shell.outPeakR < 1e-4f)
                        shell.outPeakR = 0.f;
                    if (tel.limitingActive)
                        shell.limHoldUntil = t + 0.15;
                    shell.limiting = tel.limitingActive;
                    shell.clipped = tel.outputClipped;
                }
            }
            if (previousTick > 0) {
                if (shell.session.demo || !interactive)
                    shell.session.advance(dt);
                shell.transportView.tick(dt);
            }
            previousTick = t;
            if (tracks.isShowing()) {
                const bool tracksBusy = shell.session.playing || lastTracksPlaying ||
                                        shell.session.cursor != lastTracksRedrawCursor ||
                                        tracks.job.valid() || tracks.fileDragActive ||
                                        tracks.active.action != ui::Action::None;
                if (tracksBusy) {
                    tracks.redraw();
                    lastTracksRedrawCursor = shell.session.cursor;
                    lastTracksPlaying = shell.session.playing;
                }
            }
        }
        if (t > checkAt) {
            checkAt = t + .25;
            for (auto& [path, stamp] : watched) {
                std::error_code ec;
                auto value = fs::last_write_time(path, ec);
                if (value != stamp) {
                    stamp = value;
                    dirtyAt = t + .32;
                }
            }
        }
        if (dirtyAt && t >= dirtyAt && !setup && !confirm && !showAudioSettings && dragged < 0 &&
            !receivesTextInput())
            reload(false);
        navigate(float(dt));
        redraw();
    }
    void begin() {
        interactive = true;
        loadRecentSessions();
        fileSpec = kit.spec;
        watch();
        if (window())
            audioEngine.setOwnerWindow(window()->nativeHandle());
        audioEngine.setAudition(audition);
        audioEngine.setOutputGainDb(audioSettings.outputGainDb);
        audioEngine.setLimiterEnabled(audioSettings.limiterEnabled);
        audioStarted = audioEngine.start(kit.spec, board, controls, audioSettings.deviceId,
                                         audioSettings.bufferSize);
        shell.outputOffline = !audioStarted;
        {
            cachedAudioStatus = audioEngine.status();
            const auto& st = cachedAudioStatus;
            shell.audioSampleRate = st.sampleRate > 0 ? st.sampleRate : 48000u;
            if (!st.driverName.empty()) {
                shell.audioDriverName = st.driverName;
                audioSettings.driver = st.driverName;
            }
            audioSettings.sampleRate = shell.audioSampleRate;
            if (st.bufferSize > 0)
                audioSettings.bufferSize = st.bufferSize;
            audioSettings.deviceId = st.deviceId;
            audioSettings.outputPairIndex = st.outputPairIndex;
            if (!audioStarted)
                flash("Audio unavailable: " +
                          (st.error.empty() ? string("device error") : st.error),
                      5);
            else if (!st.error.empty())
                flash(st.error, 4);
        }
        syncAudioSessionAndPatch();
        syncAudioTransport(true);
        timer.onTimerCallback() = [this] { tick(); };
        timer.startTimer(16);
    }
    float dragSetting = 0;
    TapTempo tempo;
    void adjust(const Item& item, float v) {
        if (item.id == "fx.select") {
            v = kit.spec.snap(v);
            if (v != controls.at(item.id))
                tempo.restart(now());
        }
        if (item.isSend() && std::abs(v - sendUnity) < .007f)
            v = sendUnity;
        controls.at(item.id) = v;
        syncAudioControl(item.id, v);
    }
    void describe(const Item& it, Point) {
        if (it.id == "fx.select" || it.id == "fx.value" || it.id == "fx.tap") {
            tip.clear();
            tipUntil = 0;
            return;
        }
        noticeUntil = 0;
        auto sep = it.id.find('.');
        string name = it.id.starts_with("ch") ? "CH " + it.id.substr(2, sep - 2) + "   " : "";
        if (it.id.starts_with("room."))
            name = "CTRL ROOM   ";
        if (it.id.starts_with("phones."))
            name = "PHONES   ";
        for (int i = 0; i < int(kit.spec.groups.size()); ++i)
            if (it.type == Part::Button && it.id.starts_with("sub" + kit.spec.groups[i] + "."))
                name = "SUB " + groupPair(i) + "   ";
        auto label = it.label;
        if (it.id == "meter.hold")
            label = "Hold peaks (3 sec)";
        if (label == "BAL" && controls.at(it.id.substr(0, sep) + ".mic"))
            label = "PAN";
        if (label.empty())
            label = it.id == "phones" ? "PHONES" : it.id.substr(0, sep);
        tip = name + label + "    " + readout(it, controls.at(it.id), kit.spec, controls);
        tipUntil = now() + .9;
    }
    void finishName(bool save) {
        if (save && !paint.editing.empty())
            paint.names[paint.editing] = paint.draft;
        paint.editing.clear();
        redraw();
    }
    bool receivesTextInput() override { return boardNameEditing || !paint.editing.empty(); }
    void textInput(const string& str) override {
        if (!receivesTextInput())
            return;
        if (boardNameEditing) {
            if (selectBoardName && !str.empty()) {
                boardNameDraft.clear();
                selectBoardName = false;
            }
            auto charCount = [&]() {
                size_t count = 0;
                for (unsigned char ch : boardNameDraft)
                    if ((ch & 192) != 128)
                        ++count;
                return count;
            };
            for (unsigned char ch : str) {
                if (ch < 32 || ch == 127)
                    continue;
                if ((ch & 192) != 128 && charCount() >= 48)
                    break;
                boardNameDraft += char(ch);
            }
            redraw();
            return;
        }
        auto currentLineChars = [&]() {
            size_t nl = paint.draft.rfind('\n');
            size_t from = nl == string::npos ? 0 : nl + 1;
            size_t n = 0;
            for (size_t i = from; i < paint.draft.size(); ++i)
                if ((static_cast<unsigned char>(paint.draft[i]) & 192) != 128)
                    ++n;
            return n;
        };
        for (unsigned char ch : str) {
            if (ch < 32 || ch == 127)
                continue;
            if ((ch & 192) != 128 && currentLineChars() >= 12)
                break;
            paint.draft += char(ch);
        }
        redraw();
    }
    void mouseDown(const Mouse& e) override {
        finishName(true);
        finishBoardNameEdit(true);
        requestKeyboardFocus();
        auto p = e.position;
        last = p;
        stage.mouse = p;
        if (fxGuide && e.isLeftButton() && !space) {
            if (!guideRect.contains(p.x, p.y) || guideClose().contains(p.x, p.y))
                fxGuide = false;
            updateCursor();
            redraw();
            return;
        }
        if (setup || confirm || showAudioSettings || unsavedModal || missingMediaModal) {
            if (e.isLeftButton()) {
                bool hitAny = false;
                for (auto it = buttons.rbegin(); it != buttons.rend(); ++it)
                    if (it->first.contains(p.x, p.y)) {
                        hitAny = true;
                        choose(it->second);
                        break;
                    }
                if (showAudioSettings && !hitAny && audioDropdown != AudioDropdown::None)
                    audioDropdown = AudioDropdown::None;
                redraw();
            }
            return;
        }
        if (workspace) {
            if (replaceExample) {
                if (e.isLeftButton()) {
                    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
                        if (it->first.contains(p.x, p.y)) {
                            choose(it->second);
                            redraw();
                            return;
                        }
                    }
                }
                return;
            }
            if (help) {
                help = false;
                return;
            }
            if (stage.popup != ui::Stage::Popup::None) {
                stage.down(e, world(p), board, kit.theme.wood);
                if (stage.renameBoardCommand) {
                    stage.renameBoardCommand = false;
                    beginBoardNameEdit();
                    return;
                }
                if (stage.command) {
                    auto [action, up] = *stage.command;
                    stage.command.reset();
                    if (action == GroupSet::Reset || action == GroupSet::Disconnect) {
                        confirm = true;
                        clearConnections = action == GroupSet::Disconnect;
                        buttons.clear();
                    } else if (action == GroupSet::InheritNames) {
                        int updated = 0;
                        for (const auto& strip : board.strips) {
                            string inherited = resolveStripInheritedName(strip, stage.bay,
                                                                         stage.registry, controls);
                            if (!inherited.empty()) {
                                paint.names[strip.id] = std::move(inherited);
                                ++updated;
                            }
                        }
                        flash(updated ? "Inherited source names (" + std::to_string(updated) + ")"
                                      : "No patched sources to inherit");
                    } else {
                        setGroup(board, controls, action, up);
                        syncAudioControls();
                        flash(action == GroupSet::Pan      ? "Pan and balance centered"
                              : action == GroupSet::Eq     ? "EQ flattened"
                              : action == GroupSet::Listen ? "PFL and AFL cleared"
                              : up                         ? "Levels set to unity"
                                                           : "Levels set to −∞");
                    }
                }
                if (stage.auditionCommand) {
                    auto nextAudition = *stage.auditionCommand;
                    stage.auditionCommand.reset();
                    setAudition(nextAudition);
                    flash(audition.bus == AuditionBus::None
                              ? "Auditioning off"
                              : "Auditioning " + ui::auditionLabel(audition, board));
                }
                if (stage.colorCommand) {
                    auto [targets, col] = std::move(*stage.colorCommand);
                    stage.colorCommand.reset();
                    bool changed = false;
                    for (SourceId sid : targets) {
                        if (!sid.live() && shell.session.setTrackColor(sid.track, col))
                            changed = true;
                    }
                    if (changed) {
                        stage.sync(shell.session, board, kit.theme.wood);
                        if (tracks.isShowing())
                            tracks.redraw();
                    }
                }
                if (stage.hiddenChanged) {
                    stage.hiddenChanged = false;
                    syncAudioSessionAndPatch();
                    if (tracks.isShowing())
                        tracks.redraw();
                }
                syncAudioSessionIfChanged();
                if (stage.popup == ui::Stage::Popup::None && (view == 5 || view == 6))
                    preset(view);
                redraw();
                return;
            }
            if (e.isLeftButton() && !stage.held && shell.menu < 0 && !shell.outputPopupOpen &&
                boardNameTabScreen().contains(p.x, p.y)) {
                beginBoardNameEdit();
                return;
            }
            if (e.shouldTriggerPopup()) {
                if (shell.meterRect.contains(p.x, p.y) || shell.outButtonRect.contains(p.x, p.y)) {
                    shell.openOutputPopup();
                    tipUntil = 0;
                    redraw();
                    return;
                }
                if (shell.outputPopupOpen) {
                    shell.outputPopupOpen = false;
                    redraw();
                    return;
                }
            }
            if (e.isLeftButton()) {
                const bool wasOutputPopup = shell.outputPopupOpen;
                auto hit = shell.click(p);
                if (wasOutputPopup &&
                    (hit.action == ui::Action::None || hit.action == ui::Action::Surface)) {
                    redraw();
                    return;
                }
                if (hit.action == ui::Action::OutputVolume && e.repeatClickCount() >= 2) {
                    shell.draggingOutput = false;
                    setOutputGainDb(0.f);
                    flash("Output volume 0.0 dB");
                    redraw();
                    return;
                }
                if (hit.action != ui::Action::None) {
                    tipUntil = 0;
                    command(hit);
                    return;
                }
            }
        }
        if (e.isMiddleButton() || (space && e.isLeftButton())) {
            spaceMoved = true;
            panning = true;
            updateCursor();
            view = 0;
            target = cam;
            return;
        }
        auto at = world(p);
        if (workspace && (e.isLeftButton() || e.shouldTriggerPopup()) &&
            shell.panel.find(p).action == ui::Action::None && stage.down(e, at, board, kit.theme.wood)) {
            updateCursor();
            tipUntil = 0;
            target = cam;
            return;
        }
        if (workspace && shell.panel.find(p).action == ui::Action::None) {
            if (auto outId = stage.outputPort(at, board); !outId.empty()) {
                if (e.isLeftButton() && (e.isMainModifier() || e.isCtrlDown())) {
                    if (e.repeatClickCount() >= 2 && isStereoOutputSocket(outId)) {
                        setAudition(auditionFromSocket(outId, true));
                        flash("Auditioning " + ui::auditionLabel(audition, board));
                    } else {
                        auto t = auditionFromSocket(outId, false);
                        if (audition == t) {
                            setAudition({AuditionBus::None, AuditionLegs::Stereo});
                            flash("Auditioning off");
                        } else {
                            setAudition(t);
                            flash("Auditioning " + ui::auditionLabel(audition, board));
                        }
                    }
                    tipUntil = 0;
                    target = cam;
                    redraw();
                    return;
                }
                if (e.shouldTriggerPopup()) {
                    stage.openAuditionMenu(outId, p, audition);
                    updateCursor();
                    tipUntil = 0;
                    target = cam;
                    redraw();
                    return;
                }
            }
        }
        if (!e.isLeftButton())
            return;
        float x = at.x - (workspace ? stage.layout.desk.x : 0),
              y = at.y - (workspace ? stage.layout.desk.y : 0);
        masterBank = x >= board.master;
        if (workspace && board.fxHelp.contains(x, y)) {
            fxGuide = true;
            target = cam;
            tipUntil = noticeUntil = 0;
            redraw();
            return;
        }
        if (x >= 0 && !masterBank && !board.strips.empty())
            selected = std::clamp(int(x / board.pitch), 0, int(board.strips.size()) - 1);
        for (auto& item : board.items)
            if (item.type == Part::Tape && item.box.contains(x, y)) {
                masterBank = false;
                selected = std::clamp(int(x / board.pitch), 0, int(board.strips.size()) - 1);
                paint.editing = item.id;
                paint.draft = paint.names[item.id];
                tipUntil = 0;
                return;
            }
        const auto pair = board.linkAt(x, y, controls, cam.z);
        if (pair.left >= 0) {
            target = cam;
            if (e.repeatClickCount() == 2) {
                const auto& left = board.items[pair.left];
                const auto& right = board.items[pair.right];
                adjust(left, left.reset);
                adjust(right, right.reset);
                describe(left, p);
                tip += "   /   " + right.label + "   " + readout(right, right.reset, kit.spec, controls);
                if (workspace)
                    updateCursor();
                redraw();
                return;
            }
            dragged = pair.left;
            linked = pair.right;
            dragSetting = controls.at(board.items[dragged].id);
            linkOffset = controls.at(board.items[linked].id) - dragSetting;
            if (workspace)
                updateCursor();
            return;
        }
        int i = board.hit(x, y);
        if (i < 0)
            return;
        target = cam;
        auto& it = board.items[i];
        auto vIt = controls.find(it.id);
        if (vIt == controls.end())
            return;
        auto& v = vIt->second;
        if (it.id == "fx.tap") {
            const auto& program = kit.spec.effects[kit.spec.program(controls.at("fx.select"))];
            if (!program.acceptsTap())
                return;
            tempo.tap(now());
            auto& seconds = controls.at("fx.time");
            seconds = tempo.tappedTime(program, seconds);
            syncAudioControl("fx.time", seconds);
            v = 1;
        } else if (it.type == Part::Button) {
            v = 1 - v;
            syncAudioControl(it.id, v);
        } else if (e.repeatClickCount() == 2) {
            float resetPos = it.reset;
            if (it.id.ends_with(".gain")) {
                auto dot = it.id.rfind('.');
                if (dot != string::npos) {
                    auto micIt = controls.find(it.id.substr(0, dot) + ".mic");
                    if (micIt != controls.end() && micIt->second < 0.5f)
                        resetPos = lineGainUnityPos;
                }
            }
            adjust(it, resetPos);
        } else {
            dragged = i;
            if (it.type != Part::Pot && !e.isShiftDown()) {
                float pos = clamp(1 - (y - it.box.y) / it.box.h);
                if (std::abs(pos - v) * it.box.h > (it.type == Part::Fader ? 11.5f : geqCapHeight / 2)) {
                    v = pos;
                    syncAudioControl(it.id, v);
                }
            }
            dragSetting = v;
        }
        describe(it, p);
        redraw();
    }
    void mouseDrag(const Mouse& e) override {
        auto p = e.position;
        if (workspace)
            stage.mouse = p;
        if (workspace && stage.move(world(p), p.x, board, kit.theme.wood, cam.z)) {
            if (stage.drag == ui::Stage::Drag::Resize || stage.drag == ui::Stage::Drag::Cloud ||
                stage.drag == ui::Stage::Drag::Desk)
                view = 0;
            stage.mouse = p;
            updateCursor();
            redraw();
            return;
        }
        if (shell.draggingOutput) {
            shell.drag(p.x);
            setOutputGainDb(shell.outGainDb);
            tip = "OUT  " + shell.outputGainLabel();
            tipUntil = now() + 0.9;
            redraw();
            return;
        }
        float dy = last.y - p.y;
        if (panning) {
            target.x += (last.x - p.x) / target.z;
            target.y += dy / target.z;
            if (!workspace || !shell.smoothNavigation)
                cam = target;
        } else if (dragged >= 0) {
            auto& it = board.items[dragged];
            float travel = it.type == Part::Pot ? 165.f : it.box.h * cam.z;
            dragSetting = clamp(dragSetting + dy * (e.isShiftDown() ? .15f : 1.f) / travel);
            if (linked >= 0) {
                dragSetting = std::clamp(dragSetting, std::max(0.f, -linkOffset),
                                         std::min(1.f, 1.f - linkOffset));
                adjust(board.items[linked], clamp(dragSetting + linkOffset));
            }
            adjust(it, dragSetting);
            describe(it, p);
            if (linked >= 0)
                tip += "   /   " + board.items[linked].label + "   " +
                       readout(board.items[linked], controls.at(board.items[linked].id), kit.spec, controls);
        }
        last = p;
        redraw();
    }
    void mouseUp(const Mouse& e) override {
        if (workspace && !setup && !confirm && !showAudioSettings && !replaceExample &&
            !unsavedModal && !missingMediaModal)
            stage.release(world(e.position), board);
        syncAudioSessionIfChanged();
        shell.panel.held = {};
        shell.draggingOutput = false;
        if (auto tapIt = controls.find("fx.tap"); tapIt != controls.end())
            tapIt->second = 0;
        panning = false;
        linked = dragged = -1;
        if (workspace)
            updateCursor();
    }
    void focusChanged(bool focus, bool) override {
        if (!focus) {
            if (boardNameEditing)
                finishBoardNameEdit(true);
            if (stage.held)
                stage.finish(false, board);
            stage.dismiss();
            setCursorStyle(visage::MouseCursor::Arrow);
            shell.menu = -1;
            shell.outputPopupOpen = false;
            shell.draggingOutput = false;
            shell.panel.held = {};
            if (auto tapIt = controls.find("fx.tap"); tapIt != controls.end())
                tapIt->second = 0;
            panning = space = false;
            navigating.fill(false);
            linked = dragged = -1;
            linkCursor = false;
        }
    }
    bool mouseWheel(const Mouse& e) override {
        int delta = e.wheel_delta_y < 0 ? 1 : (e.wheel_delta_y > 0 ? -1 : 0);
        if (missingMediaModal) {
            if (missingMediaListRect.contains(e.position.x, e.position.y)) {
                int maxScroll = std::max(0, int(pendingMedia.missing.size()) - 5);
                missingMediaScroll = std::clamp(missingMediaScroll + delta, 0, maxScroll);
                redraw();
            }
            return true;
        }
        if (unsavedModal)
            return true;
        if (showAudioSettings) {
            if (audioDropdown != AudioDropdown::None) {
                if (audioDropdownRect.contains(e.position.x, e.position.y)) {
                    deviceFocus = -1;
                    int maxScroll = std::max(0, audioDropdownTotal - 6);
                    audioDropdownScroll = std::clamp(audioDropdownScroll + delta, 0, maxScroll);
                }
                redraw();
                return true;
            }
            const auto& st = cachedAudioStatus;
            if (audioOutListRect.contains(e.position.x, e.position.y)) {
                int maxScroll = std::max(0, int(st.outputPairs.size()) - 3);
                audioOutScroll = std::clamp(audioOutScroll + delta, 0, maxScroll);
            }
            redraw();
            return true;
        }
        if (stage.popup == ui::Stage::Popup::Hidden) {
            stage.scrollPopup(delta);
            redraw();
            return true;
        }
        if (stage.popup != ui::Stage::Popup::None || stage.drag != ui::Stage::Drag::None)
            return true;
        if (setup || confirm || help || replaceExample || shell.menu >= 0 || shell.outputPopupOpen ||
            dragged >= 0 || panning)
            return false;
        stage.mouse = e.position;
        zoomAtPointer(std::pow(1.145f, std::clamp(e.wheel_delta_y, -6.f, 6.f)));
        return true;
    }
    bool keyRelease(const visage::KeyEvent& e) override {
        for (size_t i = 0; i < navigationKeys.size(); ++i)
            if (navigationKeys[i] == e.keyCode() && navigating[i]) {
                navigating[i] = false;
                return true;
            }
        if (e.keyCode() != Key::Space)
            return false;
        if (workspace && space && !spaceMoved) {
            double prev = shell.session.cursor;
            shell.transport(ui::Action::Play);
            syncAudioTransport(shell.session.cursor != prev);
        }
        space = false;
        if (workspace)
            updateCursor();
        return true;
    }
    bool keyPress(const visage::KeyEvent& e) override {
        if (fxGuide && e.keyCode() == Key::Escape) {
            fxGuide = false;
            updateCursor();
            redraw();
            return true;
        }
        if (boardNameEditing) {
            if (e.keyCode() == Key::Escape) {
                finishBoardNameEdit(false);
                return true;
            }
            if (e.keyCode() == Key::Return || e.keyCode() == Key::KPEnter) {
                finishBoardNameEdit(true);
                return true;
            }
            if (e.keyCode() == Key::Backspace && !boardNameDraft.empty()) {
                if (selectBoardName) {
                    boardNameDraft.clear();
                    selectBoardName = false;
                    redraw();
                    return true;
                }
                size_t i = boardNameDraft.size() - 1;
                while (i && (static_cast<unsigned char>(boardNameDraft[i]) & 192) == 128)
                    --i;
                boardNameDraft.resize(i);
                redraw();
                return true;
            }
            return receivesTextInput();
        }
        if (receivesTextInput()) {
            if (e.keyCode() == Key::Escape)
                finishName(false);
            else if (e.keyCode() == Key::Return || e.keyCode() == Key::KPEnter) {
                if (e.isShiftDown() && paint.draft.find('\n') == string::npos)
                    paint.draft += '\n';
                else
                    finishName(true);
            } else if (e.keyCode() == Key::Backspace && !paint.draft.empty()) {
                size_t i = paint.draft.size() - 1;
                while (i && (static_cast<unsigned char>(paint.draft[i]) & 192) == 128)
                    --i;
                paint.draft.resize(i);
            }
            return e.keyCode() == Key::Escape || e.keyCode() == Key::Return ||
                   e.keyCode() == Key::KPEnter || e.keyCode() == Key::Backspace;
        }
        if (space && e.isCtrlDown())
            spaceMoved = true;
        if (e.isRepeat())
            return true;
        Key k = e.keyCode();
        if (unsavedModal) {
            if (k == Key::Escape)
                choose("unsaved:cancel");
            else if (k == Key::Return || k == Key::KPEnter)
                choose("unsaved:save");
            return true;
        }
        if (missingMediaModal) {
            if (k == Key::Escape)
                choose("missing:cancel");
            else if (k == Key::Return || k == Key::KPEnter)
                choose("missing:continue");
            return true;
        }
        if (showAudioSettings) {
            if (k == Key::Escape) {
                if (audioDropdown != AudioDropdown::None)
                    audioDropdown = AudioDropdown::None;
                else
                    closeAudioSettings();
            } else if (k == Key::Up || k == Key::Down || k == Key::Return || k == Key::KPEnter) {
                const bool enter = k == Key::Return || k == Key::KPEnter;
                if (audioDropdown == AudioDropdown::None) {
                    if (enter && !shell.outputOffline) {
                        closeAudioSettings();
                        return true;
                    }
                    choose("audio:open:device");
                }
                if (audioDropdown == AudioDropdown::Device) {
                    const int first = audioSettings.driver == "ASIO" ? 0 : 1;
                    const int count = int(cachedAudioDevices.size()) + first;
                    if (enter && deviceFocus >= 0 && deviceFocus < count) {
                        const string id = deviceFocus < first
                                              ? "" : cachedAudioDevices[size_t(deviceFocus - first)].id;
                        choose("audio:dev:" + id);
                    } else if (count > 0) {
                        deviceFocus = deviceFocus < 0
                                          ? (k == Key::Up ? count - 1 : 0)
                                          : std::clamp(deviceFocus + (k == Key::Up ? -1 : 1), 0, count - 1);
                        audioDropdownScroll = std::clamp(audioDropdownScroll,
                                                         std::max(0, deviceFocus - 5), deviceFocus);
                    }
                }
                redraw();
            }
            return true;
        }
        if (workspace) {
            if (stage.popup == ui::Stage::Popup::Confirm) {
                if (k == Key::Escape || k == Key::Return) {
                    stage.finish(k == Key::Return, board);
                    syncAudioSessionAndPatch();
                }
                return true;
            }
            if (stage.held && k == Key::Escape) {
                stage.finish(false, board);
                updateCursor();
                return true;
            }
            if (stage.popup == ui::Stage::Popup::Set && k == Key::Escape) {
                stage.popup = ui::Stage::Popup::Console;
                return true;
            }
            if (stage.popup == ui::Stage::Popup::Icons && k == Key::Escape) {
                stage.popup = ui::Stage::Popup::Properties;
                return true;
            }
            if (stage.popup != ui::Stage::Popup::None) {
                if (k == Key::Escape) {
                    stage.dismiss();
                    return true;
                }
                if (stage.popup == ui::Stage::Popup::Properties && k == Key::Space) {
                    // Allow transport auditioning while editing source properties.
                } else {
                    return true;
                }
            }
            if (k == Key::Escape && (shell.menu >= 0 || shell.outputPopupOpen)) {
                shell.menu = -1;
                shell.recentSubmenuOpen = false;
                shell.outputPopupOpen = false;
                return true;
            }
            if (help || replaceExample) {
                if (k == Key::Return && replaceExample)
                    applyExampleSession();
                if (k == Key::Return || k == Key::Escape || k == Key::F1)
                    help = replaceExample = false;
                return true;
            }
            if (!setup && !confirm) {
                if (k == Key::F1) {
                    help = true;
                    return true;
                }
                if (k == Key::F3) {
                    command({{}, ui::Action::Tracks});
                    return true;
                }
                if (k == Key::N && e.isMainModifier()) {
                    command({{}, ui::Action::NewSession});
                    return true;
                }
                if (k == Key::O && e.isMainModifier()) {
                    command({{}, ui::Action::OpenSession});
                    return true;
                }
                if (k == Key::S && e.isMainModifier()) {
                    command({{}, e.isShiftDown() ? ui::Action::SaveSessionAs : ui::Action::SaveSession});
                    return true;
                }
                if (k == Key::I && e.isMainModifier()) {
                    command({{}, ui::Action::Import});
                    return true;
                }
                if (k == Key::Home) {
                    bool ok = shell.transport(ui::Action::Home);
                    syncAudioTransport(true);
                    return ok;
                }
                if (k == Key::K) {
                    bool ok = shell.transport(ui::Action::Stop);
                    syncAudioTransport(false);
                    return ok;
                }
                if (k == Key::L) {
                    double prev = shell.session.cursor;
                    bool ok = shell.transport(ui::Action::Loop);
                    syncAudioTransport(shell.session.cursor != prev);
                    return ok;
                }
            }
        }

        if (k == Key::Escape && (setup || confirm)) {
            choose("cancel");
            return true;
        }
        if (k == Key::Return && (setup || confirm)) {
            choose("accept");
            return true;
        }
        if (k == Key::F2 && !confirm) {
            pending = kit.spec;
            pendingValues = showValues;
            pendingLive = stage.live;
            setup = !setup;
            buttons.clear();
            linked = dragged = -1;
            linkCursor = false;
            tipUntil = 0;
            return true;
        }
        if (setup || confirm)
            return true;
        if (workspace && !e.isMainModifier() && !e.isCtrlDown() && !e.isAltDown() &&
            dragged < 0 && !panning && stage.drag == ui::Stage::Drag::None && !stage.held) {
            if (k == Key::Grave || k == Key::Number1) {
                preset(k == Key::Grave ? 5 : 1);
                return true;
            }
            if (k == Key::Number2 || k == Key::Number3) {
                target = cam;
                const float pixels = k == Key::Number2 ? 75.f : 150.f;
                zoomAtPointer(pixels / board.pitch / cam.z);
                return true;
            }
            for (size_t i = 0; i < navigationKeys.size(); ++i)
                if (navigationKeys[i] == k) {
                    navigating[i] = true;
                    return true;
                }
        }
        if (k == Key::Space) {
            spaceMoved = e.isCtrlDown() || e.isMainModifier();
            space = true;
            if (workspace)
                updateCursor();
            return true;
        }
        if (k == Key::F11 || (k == Key::Escape && fullscreen)) {
            fullscreen = !fullscreen;
            changeFullscreen(*this, fullscreen);
        } else if (k == Key::F5)
            reload(true);
        else if (k == Key::R) {
            confirm = true;
            linked = dragged = -1;
            linkCursor = false;
            buttons.clear();
            tipUntil = 0;
        } else if (k == Key::T) {
            showValues = !showValues;
            flash(showValues ? "Readouts on" : "Readouts off");
        } else if ((workspace && k == Key::Number6) ||
                   (!workspace && k >= Key::Number1 && k <= Key::Number4))
            preset(1 + int(k) - int(Key::Number1));
        else
            return false;
        return true;
    }
    void choose(const string& action) {
        if (action == "unsaved:cancel") {
            unsavedModal = false;
            pendingAction = PendingSessionAction::None;
            pendingRecentPath.clear();
            return;
        }
        if (action == "unsaved:dontsave") {
            auto act = pendingAction;
            auto recent = std::move(pendingRecentPath);
            unsavedModal = false;
            pendingAction = PendingSessionAction::None;
            executePendingTransition(act, std::move(recent));
            return;
        }
        if (action == "unsaved:save") {
            auto act = pendingAction;
            auto recent = std::move(pendingRecentPath);
            unsavedModal = false;
            pendingAction = PendingSessionAction::None;
            if (saveSession(false))
                executePendingTransition(act, std::move(recent));
            return;
        }
        if (action == "missing:cancel") {
            missingMediaModal = false;
            pendingLoadDoc = {};
            pendingLoadFile.clear();
            pendingMedia = {};
            pendingMediaRelinked = false;
            return;
        }
        if (action == "missing:folder") {
            void* owner = window() ? window()->nativeHandle() : nullptr;
            auto folder = browseFolderDialogFn ? browseFolderDialogFn(owner)
                                               : platform::openFolderDialog(owner);
            if (folder && !folder->empty()) {
                int matched = matchMissingMediaInFolder(pendingMedia.missing, *folder);
                if (matched > 0) {
                    pendingMediaRelinked = true;
                    flash("Matched " + std::to_string(matched) +
                          (matched == 1 ? " audio file" : " audio files"));
                } else {
                    flash("No matching audio files found in folder", 3);
                }
            }
            return;
        }
        if (action.starts_with("missing:locate:")) {
            const size_t idx = size_t(std::stoul(action.substr(15)));
            if (idx < pendingMedia.missing.size()) {
                void* owner = window() ? window()->nativeHandle() : nullptr;
                const auto& item = pendingMedia.missing[idx];
                auto chosen = locateAudioDialogFn
                                  ? locateAudioDialogFn(item.displayName, owner)
                                  : platform::openSingleAudioFileDialog(item.displayName, owner);
                if (chosen && !chosen->empty()) {
                    pendingMedia.missing[idx].relinkedPath = *chosen;
                    pendingMediaRelinked = true;
                }
            }
            return;
        }
        if (action == "missing:continue") {
            auto resolved = std::move(pendingMedia.resolved);
            for (const auto& item : pendingMedia.missing) {
                if (!item.relinkedPath.empty())
                    resolved[item.key] = item.relinkedPath;
            }
            auto doc = std::move(pendingLoadDoc);
            auto file = std::move(pendingLoadFile);
            bool relinked = pendingMediaRelinked;
            missingMediaModal = false;
            pendingMedia = {};
            pendingMediaRelinked = false;
            startSessionDecode(std::move(doc), std::move(file), std::move(resolved), relinked);
            return;
        }
        if (action == "example:cancel") {
            replaceExample = false;
            return;
        }
        if (action == "example:load") {
            applyExampleSession();
            replaceExample = false;
            return;
        }
        if (action == "audio:close") {
            closeAudioSettings();
            return;
        }
        if (action == "audio:open:driver") {
            audioDropdown =
                audioDropdown == AudioDropdown::Driver ? AudioDropdown::None : AudioDropdown::Driver;
            audioDropdownScroll = 0;
            return;
        }
        if (action == "audio:open:device") {
            if (audioDropdown != AudioDropdown::Device)
                refreshAudioDeviceList();
            audioDropdown =
                audioDropdown == AudioDropdown::Device ? AudioDropdown::None : AudioDropdown::Device;
            audioDropdownScroll = 0;
            if (audioDropdown == AudioDropdown::Device && !audioSettings.deviceId.empty()) {
                const bool isAsio = audioSettings.driver == "ASIO";
                const int offset = isAsio ? 0 : 1;
                for (int idx = 0; idx < int(cachedAudioDevices.size()); ++idx) {
                    if (cachedAudioDevices[size_t(idx)].id == audioSettings.deviceId) {
                        audioDropdownScroll = std::max(0, idx + offset - 2);
                        break;
                    }
                }
            }
            return;
        }
        if (action == "audio:open:buf") {
            audioDropdown =
                audioDropdown == AudioDropdown::Buffer ? AudioDropdown::None : AudioDropdown::Buffer;
            audioDropdownScroll = 0;
            return;
        }
        if (action == "audio:open:rate") {
            audioDropdown =
                audioDropdown == AudioDropdown::Rate ? AudioDropdown::None : AudioDropdown::Rate;
            audioDropdownScroll = 0;
            return;
        }
        if (action == "audio:xruns") {
            audioEngine.resetXruns();
            flash("Underrun counter reset");
            return;
        }
        if (action == "audio:limiter") {
            setLimiterEnabled(!audioSettings.limiterEnabled);
            return;
        }
        if (action == "audio:panel") {
            void* owner = window() ? window()->nativeHandle() : nullptr;
            if (!audioEngine.openControlPanel(owner))
                flash("Driver control panel unavailable");
            return;
        }
        if (action == "audio:testtone") {
            if (!shell.outputOffline)
                audioEngine.setTestTone(!audioEngine.testToneEnabled());
            return;
        }
        if (action.starts_with("audio:driver:")) {
            audioDropdown = AudioDropdown::None;
            auto next = audioSettings;
            next.driver = action.substr(13);
            reconfigureAudio(next);
            return;
        }
        if (action.starts_with("audio:dev:")) {
            audioDropdown = AudioDropdown::None;
            auto next = audioSettings;
            next.deviceId = action.substr(10);
            reconfigureAudio(next, false, audio::AudioEngine::Change::SelectDevice);
            return;
        }
        if (action.starts_with("audio:buf:")) {
            audioDropdown = AudioDropdown::None;
            auto next = audioSettings;
            next.bufferSize = static_cast<unsigned>(std::stoul(action.substr(10)));
            reconfigureAudio(next);
            return;
        }
        if (action.starts_with("audio:rate:")) {
            audioDropdown = AudioDropdown::None;
            auto next = audioSettings;
            next.sampleRate = static_cast<unsigned>(std::stoul(action.substr(11)));
            reconfigureAudio(next);
            return;
        }
        if (action.starts_with("audio:outpair:")) {
            auto next = audioSettings;
            next.outputPairIndex = std::stoi(action.substr(14));
            reconfigureAudio(next);
            return;
        }
        if (action.starts_with("audio:in:")) {
            const int ch = std::stoi(action.substr(9));
            auto& v = audioSettings.enabledInputs;
            auto it = std::find(v.begin(), v.end(), ch);
            if (it == v.end())
                v.push_back(ch);
            else
                v.erase(it);
            return;
        }
        if (action == "cancel") {
            clearConnections = setup = confirm = false;
            return;
        }
        if (action == "accept") {
            if (confirm && clearConnections) {
                stage.resetPatch();
                stage.bay.cables.clear();
                clearConnections = confirm = false;
                syncAudioSessionAndPatch();
                flash("All connections cleared");
            } else if (confirm) {
                tempo = {};
                controls = board.defaults(true);
                for (const auto& item : board.items)
                    if (item.type == Part::Fader)
                        if (auto it = controls.find(item.id); it != controls.end())
                            it->second = 0.f;
                confirm = false;
                syncAudioControls();
                flash("Board zeroed");
            } else if (setup) {
                auto next = kit;
                next.spec = pending;
                try {
                    apply(std::move(next), false);
                } catch (const std::exception& e) {
                    flash(e.what(), 5);
                    return;
                }
                setup = false;
                showValues = pendingValues;
                if (workspace) {
                    stage.live = pendingLive;
                    stage.sync(shell.session, board, kit.theme.wood);
                    syncAudioSessionAndPatch();
                }
                preset(workspace ? 5 : 1, true);
            }
            return;
        }
        if (action == "live+")
            pendingLive = std::min(64, pendingLive + 1);
        if (action == "live-")
            pendingLive = std::max(0, pendingLive - 1);
        if (action == "tips")
            pendingValues = !pendingValues;
        if (action.starts_with("preset")) {
            pending.inputs = std::stoi(action.substr(6));
            pending.counts = pending.presets.at(pending.inputs);
        }
        auto& n = pending.counts;
        if (action == "aux+")
            pending.aux = std::min(pending.aux + 1, pending.maxAux);
        if (action == "aux-")
            pending.aux = std::max(pending.aux - 1, pending.minAux);
        for (int i = 1; i < int(n.size()); ++i) {
            if (action == num(i) + "+" && n[0] >= 2) {
                n[0] -= 2;
                n[i]++;
            }
            if (action == num(i) + "-" && n[i] > 0) {
                n[0] += 2;
                n[i]--;
            }
        }
    }
    void overlays(Canvas& c) {
        constexpr unsigned ink = 0xfffaf5ed, dim = 0xffbdc2ca, honey = 0xffffbf66, base = 0xff191b1e;
        float cx = width() / 2.f, cy = height() / 2.f;
        auto text = [&](const string& str, float x, float y, float w, float fs, unsigned color) {
            paint.label(c, str, x, y, w, fs, color);
        };
        auto box = [&](float x, float y, float w, float h, unsigned color) {
            c.setColor(color);
            c.roundedRectangle(x - w / 2, y - h / 2, w, h, 5.f);
        };
        if (unsavedModal) {
            c.setColor(0x99040507);
            c.fill(0, 0, width(), height());
            buttons.clear();
            const float mw = 468.f, mh = 204.f;
            const float mx = std::round(cx - mw * .5f);
            const float my = std::round(cy - mh * .5f);
            c.setColor(0xff1e2024);
            c.roundedRectangle(mx, my, mw, mh, 8.f);
            c.setColor(0xff3d424b);
            c.roundedRectangleBorder(mx, my, mw, mh, 8.f, 1.f);
            text("Save changes to \"" + shell.sessionTitle + "\"?", cx, my + 44.f, mw - 40.f, 20.f,
                 ink);
            text("Your unsaved changes will be lost if you don't save them.", cx, my + 86.f,
                 mw - 48.f, 14.5f, dim);
            auto btn = [&](const string& id, const string& lbl, float bx, float bw, unsigned bg,
                           unsigned fg) {
                Rect r{bx, my + mh - 54.f, bw, 32.f};
                const bool hov = r.contains(stage.mouse.x, stage.mouse.y);
                c.setColor(hov ? (bg == honey ? 0xffffd188 : 0xff494e56) : bg);
                c.roundedRectangle(r.x, r.y, r.w, r.h, 5.f);
                text(lbl, r.x + r.w * .5f, r.y + r.h * .5f, r.w - 8.f, 14.5f, fg);
                buttons.emplace_back(r, id);
            };
            btn("unsaved:dontsave", "Don't Save", mx + 22.f, 128.f, 0xff3b2628, 0xffffb8b2);
            btn("unsaved:cancel", "Cancel", mx + mw - 246.f, 102.f, 0xff343840, ink);
            btn("unsaved:save", "Save", mx + mw - 134.f, 112.f, honey, base);
        } else if (missingMediaModal) {
            c.setColor(0x99040507);
            c.fill(0, 0, width(), height());
            buttons.clear();
            const float mw = std::min(620.f, float(width()) - 40.f);
            const float mh = std::min(410.f, float(height()) - 64.f);
            const float mx = std::round(cx - mw * .5f);
            const float my = std::round(std::clamp(cy - mh * .5f, 38.f, std::max(38.f, height() - mh - 8.f)));
            c.setColor(0xff1e2024);
            c.roundedRectangle(mx, my, mw, mh, 8.f);
            c.setColor(0xff15171a);
            c.roundedRectangle(mx, my, mw, 36.f, 8.f);
            c.rectangle(mx, my + 28.f, mw, 8.f);
            c.setColor(0xff3d424b);
            c.roundedRectangleBorder(mx, my, mw, mh, 8.f, 1.f);
            paint.label(c, "Missing Audio Files", mx + 18.f + (mw - 60.f) * .5f, my + 18.f,
                        mw - 60.f, 16.f, ink, false, true);
            size_t unresolvedCount = 0;
            for (const auto& item : pendingMedia.missing)
                if (item.relinkedPath.empty())
                    ++unresolvedCount;
            string subText =
                unresolvedCount == 0
                    ? "All missing files located — click Continue to load session."
                    : (std::to_string(unresolvedCount) +
                       (unresolvedCount == 1 ? " audio file could not be found."
                                             : " audio files could not be found.") +
                       " Locate them or load offline.");
            paint.label(c, subText, mx + 18.f + (mw - 36.f) * .5f, my + 54.f, mw - 36.f, 13.f,
                        unresolvedCount == 0 ? 0xff7be89b : 0xffc6ccd4, false, true);

            const float listTop = my + 74.f;
            const float listH = std::max(100.f, mh - 142.f);
            missingMediaListRect = {mx + 18.f, listTop, mw - 36.f, listH};
            c.setColor(0xff121417);
            c.roundedRectangle(missingMediaListRect.x, missingMediaListRect.y,
                               missingMediaListRect.w, missingMediaListRect.h, 5.f);
            c.setColor(0xff2f343c);
            c.roundedRectangleBorder(missingMediaListRect.x, missingMediaListRect.y,
                                     missingMediaListRect.w, missingMediaListRect.h, 5.f, 1.f);

            const float rowH = 44.f;
            const int visRows = std::max(1, int(listH / rowH));
            const int total = int(pendingMedia.missing.size());
            const int maxScroll = std::max(0, total - visRows);
            missingMediaScroll = std::clamp(missingMediaScroll, 0, maxScroll);
            const float rowW = total > visRows ? missingMediaListRect.w - 10.f : missingMediaListRect.w - 2.f;

            for (int r = 0; r < std::min(visRows, total - missingMediaScroll); ++r) {
                const size_t idx = size_t(missingMediaScroll + r);
                const auto& item = pendingMedia.missing[idx];
                Rect row{missingMediaListRect.x + 1.f, missingMediaListRect.y + 1.f + float(r) * rowH,
                         rowW, rowH};
                c.setColor(r % 2 == 1 ? 0xff191c21 : 0xff14161a);
                c.rectangle(row.x, row.y, row.w, row.h);
                const bool located = !item.relinkedPath.empty();
                paint.label(c, item.displayName, row.x + 12.f + (row.w - 122.f) * .5f,
                            row.y + 14.f, row.w - 122.f, 13.5f, located ? 0xff7be89b : ink, false,
                            true);
                string detail = located ? ("Linked → " + pathToUtf8(item.relinkedPath))
                                       : item.expectedPath;
                paint.label(c, detail, row.x + 12.f + (row.w - 122.f) * .5f, row.y + 31.f,
                            row.w - 122.f, 11.5f, located ? 0xff5eb37a : 0xff8a929c, false, true);
                Rect locBtn{row.x + row.w - 96.f, row.y + 9.f, 84.f, 26.f};
                const bool hov = locBtn.contains(stage.mouse.x, stage.mouse.y);
                c.setColor(hov ? 0xff3b424c : 0xff2b3038);
                c.roundedRectangle(locBtn.x, locBtn.y, locBtn.w, locBtn.h, 4.f);
                c.setColor(0xff4c535f);
                c.roundedRectangleBorder(locBtn.x, locBtn.y, locBtn.w, locBtn.h, 4.f, 1.f);
                text(located ? "Change…" : "Locate…", locBtn.x + locBtn.w * .5f,
                     locBtn.y + locBtn.h * .5f, locBtn.w - 6.f, 12.5f, ink);
                buttons.emplace_back(locBtn, "missing:locate:" + std::to_string(idx));
            }
            if (total > visRows) {
                float trackH = missingMediaListRect.h - 8.f;
                float thumbH = std::max(18.f, trackH * float(visRows) / float(total));
                float thumbY = missingMediaListRect.y + 4.f +
                               (maxScroll > 0 ? (trackH - thumbH) * float(missingMediaScroll) /
                                                    float(maxScroll)
                                              : 0.f);
                c.setColor(0xff525862);
                c.roundedRectangle(missingMediaListRect.x + missingMediaListRect.w - 6.f, thumbY,
                                   3.5f, thumbH, 1.5f);
            }

            const float btnY = my + mh - 48.f;
            auto footBtn = [&](const string& id, const string& lbl, float bx, float bw, unsigned bg,
                               unsigned fg) {
                Rect r{bx, btnY, bw, 32.f};
                const bool hov = r.contains(stage.mouse.x, stage.mouse.y);
                c.setColor(hov ? (bg == honey ? 0xffffd188 : 0xff464c56) : bg);
                c.roundedRectangle(r.x, r.y, r.w, r.h, 5.f);
                text(lbl, r.x + r.w * .5f, r.y + r.h * .5f, r.w - 8.f, 14.f, fg);
                buttons.emplace_back(r, id);
            };
            footBtn("missing:folder", "Search Folder…", mx + 18.f, 142.f, 0xff2b3847, 0xff8ad8ff);
            footBtn("missing:cancel", "Cancel", mx + mw - 270.f, 102.f, 0xff343840, ink);
            footBtn("missing:continue", unresolvedCount == 0 ? "Continue" : "Load Offline",
                    mx + mw - 158.f, 140.f, honey, base);
        } else if (showAudioSettings) {
            c.setColor(0x99040507);
            c.fill(0, 0, width(), height());
            buttons.clear();
            const auto& st = cachedAudioStatus;
            const float mw = 468.f, mh = 466.f;
            const float mx = std::round(cx - mw * .5f);
            const float my = std::round(std::clamp(cy - mh * .5f, 38.f, std::max(38.f, height() - mh - 6.f)));
            const float labelX = mx + 20.f;
            const float labelW = 112.f;
            const float ctrlX = mx + 138.f;
            const float ctrlW = mw - 158.f;

            // Modal surface + top title bar.
            c.setColor(0xff1e2024);
            c.roundedRectangle(mx, my, mw, mh, 7.f);
            c.setColor(0xff15171a);
            c.roundedRectangle(mx, my, mw, 32.f, 7.f);
            c.rectangle(mx, my + 24.f, mw, 8.f);
            c.setColor(0xff383c44);
            c.roundedRectangleBorder(mx, my, mw, mh, 7.f, 1.f);
            c.setColor(0xff2a2e35);
            c.rectangle(mx + 1.f, my + 32.f, mw - 2.f, 1.f);

            // Title bar speaker icon + title + close X.
            c.setColor(0xffd2d6dc);
            c.roundedRectangleBorder(mx + 16.f, my + 9.f, 11.f, 14.f, 2.f, 1.2f);
            c.circle(mx + 19.5f, my + 17.5f, 4.f);
            paint.label(c, "Audio Settings", mx + 34.f + 120.f, my + 16.f, 240.f, 15.5f, ink, false,
                        true);
            Rect closeBtn{mx + mw - 30.f, my + 4.f, 24.f, 24.f};
            if (closeBtn.contains(stage.mouse.x, stage.mouse.y)) {
                c.setColor(0xff2e3239);
                c.roundedRectangle(closeBtn.x, closeBtn.y, closeBtn.w, closeBtn.h, 4.f);
            }
            paint.label(c, "×", closeBtn.x + closeBtn.w * .5f, closeBtn.y + closeBtn.h * .5f, 20.f,
                        18.f, dim);
            buttons.emplace_back(closeBtn, "audio:close");

            paint.label(c, shell.outputOffline ? "Select an output device, then press Play in the transport."
                                               : "Adjust the audio settings to your setup.",
                        labelX + (mw - 40.f) * .5f, my + 46.f, mw - 40.f, 12.5f,
                        shell.outputOffline ? honey : 0xff9fa6b0, false, true);

            auto formatLatency = [](unsigned bs, unsigned sr) -> string {
                unsigned rate = sr > 0 ? sr : 48000u;
                char buf[48];
                std::snprintf(buf, sizeof(buf), "%u samples (%.1f ms)", bs,
                              (double(bs) * 1000.0) / double(rate));
                return buf;
            };

            auto drawCombo = [&](float ry, const string& lbl, const string& value, const string& id,
                                 bool open) -> Rect {
                paint.label(c, lbl, labelX + labelW * .5f, ry + 13.f, labelW, 13.f, 0xffcfd4dc,
                            false, true);
                Rect r{ctrlX, ry, ctrlW, 26.f};
                const bool hov = r.contains(stage.mouse.x, stage.mouse.y);
                c.setColor(open ? 0xff1c222a : hov ? 0xff191c20 : 0xff121417);
                c.roundedRectangle(r.x, r.y, r.w, r.h, 4.f);
                c.setColor(open ? 0xff00aeff : 0xff343840);
                c.roundedRectangleBorder(r.x, r.y, r.w, r.h, 4.f, 1.f);
                // Up/down selector chevrons on the left (matching reference screenshot).
                float ax = r.x + 11.f, ay = r.y + 13.f;
                c.setColor(0xffc8ced6);
                c.triangle(ax - 3.5f, ay - 2.f, ax + 3.5f, ay - 2.f, ax, ay - 5.5f);
                c.triangle(ax - 3.5f, ay + 2.f, ax + 3.5f, ay + 2.f, ax, ay + 5.5f);
                paint.label(c, value, r.x + 24.f + (r.w - 30.f) * .5f, r.y + 13.f, r.w - 30.f,
                            13.5f, ink, false, true);
                buttons.emplace_back(r, id);
                return r;
            };

            const string activeDriver =
                !audioSettings.driver.empty()
                    ? audioSettings.driver
                    : (!st.driverName.empty() ? st.driverName : string("WASAPI"));
            const bool isAsio = (activeDriver == "ASIO");

            string activeDevLabel = isAsio ? "No ASIO device" : "System Default";
            if (!audioSettings.deviceId.empty()) {
                for (const auto& d : cachedAudioDevices)
                    if (d.id == audioSettings.deviceId) {
                        activeDevLabel = d.name;
                        break;
                    }
                if ((activeDevLabel == "System Default" || activeDevLabel == "No ASIO device") &&
                    !st.deviceName.empty())
                    activeDevLabel = st.deviceName;
            } else if (!st.deviceName.empty() && st.running) {
                activeDevLabel = st.deviceName;
            } else if (isAsio && !cachedAudioDevices.empty()) {
                activeDevLabel = cachedAudioDevices.front().name;
            }

            if (shell.outputOffline)
                activeDevLabel = "Choose a device…";
            const unsigned activeSr =
                audioSettings.sampleRate > 0 ? audioSettings.sampleRate
                                             : (st.sampleRate > 0 ? st.sampleRate : 48000u);
            const unsigned activeBuf =
                audioSettings.bufferSize > 0 ? audioSettings.bufferSize
                                             : (st.bufferSize > 0 ? st.bufferSize : 256u);

            const Rect driverRect = drawCombo(my + 62.f, "Audio Driver", activeDriver,
                                              "audio:open:driver",
                                              audioDropdown == AudioDropdown::Driver);
            const Rect deviceRect = drawCombo(my + 94.f, "Audio Device", activeDevLabel,
                                              "audio:open:device",
                                              audioDropdown == AudioDropdown::Device);

            // Output channels scrollable checklist (stereo pairs).
            paint.label(c, "Output channels", labelX + labelW * .5f, my + 140.f, labelW, 13.f,
                        0xffcfd4dc, false, true);
            audioOutListRect = {ctrlX, my + 128.f, ctrlW, 74.f};
            c.setColor(0xff121417);
            c.roundedRectangle(audioOutListRect.x, audioOutListRect.y, audioOutListRect.w,
                               audioOutListRect.h, 4.f);
            c.setColor(0xff2e3239);
            c.roundedRectangleBorder(audioOutListRect.x, audioOutListRect.y, audioOutListRect.w,
                                     audioOutListRect.h, 4.f, 1.f);
            std::vector<audio::ChannelPairInfo> outPairs = st.outputPairs;
            if (outPairs.empty())
                outPairs.push_back({0, "Output 1 + 2"});
            const int outTotal = int(outPairs.size());
            const int outMaxScroll = std::max(0, outTotal - 3);
            audioOutScroll = std::clamp(audioOutScroll, 0, outMaxScroll);
            const float outRowW = outTotal > 3 ? audioOutListRect.w - 10.f : audioOutListRect.w - 2.f;
            for (int rIdx = 0; rIdx < std::min(3, outTotal - audioOutScroll); ++rIdx) {
                const auto& pair = outPairs[size_t(audioOutScroll + rIdx)];
                Rect row{audioOutListRect.x + 1.f, audioOutListRect.y + 1.f + float(rIdx) * 24.f,
                         outRowW, 24.f};
                const bool checked = (audioSettings.outputPairIndex == pair.index);
                const bool hov = row.contains(stage.mouse.x, stage.mouse.y);
                c.setColor(hov ? 0xff272b33 : (rIdx % 2 == 1 ? 0xff1c1f24 : 0xff15171b));
                c.rectangle(row.x, row.y, row.w, row.h);
                Rect cb{row.x + 10.f, row.y + 5.f, 14.f, 14.f};
                c.setColor(checked ? 0xff0d2230 : 0xff181b1f);
                c.roundedRectangle(cb.x, cb.y, cb.w, cb.h, 7.f);
                c.setColor(checked ? 0xff4fd2ff : 0xff4c515b);
                c.roundedRectangleBorder(cb.x, cb.y, cb.w, cb.h, 7.f, 1.2f);
                if (checked) {
                    c.setColor(0xff00b8ff);
                    c.circle(cb.x + 3.5f, cb.y + 3.5f, 7.f);
                }
                paint.label(c, pair.name, row.x + 32.f + (row.w - 38.f) * .5f, row.y + 12.f,
                            row.w - 38.f, 13.f, checked ? ink : 0xffcfd4dc, false, true);
                buttons.emplace_back(row, "audio:outpair:" + std::to_string(pair.index));
            }
            if (outTotal > 3) {
                float trackH = audioOutListRect.h - 8.f;
                float thumbH = std::max(16.f, trackH * 3.f / float(outTotal));
                float thumbY = audioOutListRect.y + 4.f +
                               (outMaxScroll > 0 ? (trackH - thumbH) * float(audioOutScroll) /
                                                       float(outMaxScroll)
                                                 : 0.f);
                c.setColor(0xff525862);
                c.roundedRectangle(audioOutListRect.x + audioOutListRect.w - 6.f, thumbY, 3.5f,
                                   thumbH, 1.5f);
            }

            // Input channels info box (playback-only build — hardware inputs are not yet captured).
            paint.label(c, "Input channels", labelX + labelW * .5f, my + 222.f, labelW, 13.f,
                        0xff8c939e, false, true);
            audioInListRect = {ctrlX, my + 210.f, ctrlW, 74.f};
            c.setColor(0xff121417);
            c.roundedRectangle(audioInListRect.x, audioInListRect.y, audioInListRect.w,
                               audioInListRect.h, 4.f);
            c.setColor(0xff252930);
            c.roundedRectangleBorder(audioInListRect.x, audioInListRect.y, audioInListRect.w,
                                     audioInListRect.h, 4.f, 1.f);
            paint.label(c, "Playback-only build",
                        audioInListRect.x + audioInListRect.w * .5f,
                        audioInListRect.y + audioInListRect.h * .5f - 9.f, audioInListRect.w - 16.f,
                        12.5f, 0xff8a919c);
            paint.label(c, "Hardware input routing coming in a future release",
                        audioInListRect.x + audioInListRect.w * .5f,
                        audioInListRect.y + audioInListRect.h * .5f + 9.f, audioInListRect.w - 16.f,
                        11.5f, 0xff666d78);

            const Rect bufRect = drawCombo(my + 292.f, "Buffer size",
                                           formatLatency(activeBuf, activeSr), "audio:open:buf",
                                           audioDropdown == AudioDropdown::Buffer);
            const Rect rateRect = drawCombo(my + 324.f, "Sample rate",
                                            std::to_string(activeSr) + " Hz", "audio:open:rate",
                                            audioDropdown == AudioDropdown::Rate);

            // Show Control Panel button (active only when driver supports it and device is open).
            const bool canPanel = st.supportsControlPanel && st.running;
            Rect panelBtn{ctrlX, my + 356.f, ctrlW, 26.f};
            const bool panelHov = canPanel && panelBtn.contains(stage.mouse.x, stage.mouse.y);
            c.setColor(canPanel ? (panelHov ? 0xff282c33 : 0xff181b1f) : 0xff16181b);
            c.roundedRectangle(panelBtn.x, panelBtn.y, panelBtn.w, panelBtn.h, 4.f);
            c.setColor(canPanel ? 0xff3b4049 : 0xff25282e);
            c.roundedRectangleBorder(panelBtn.x, panelBtn.y, panelBtn.w, panelBtn.h, 4.f, 1.f);
            paint.label(c, "Show Control Panel", panelBtn.x + panelBtn.w * .5f, panelBtn.y + 13.f,
                        panelBtn.w - 16.f, 13.5f, canPanel ? ink : 0xff626872);
            if (canPanel)
                buttons.emplace_back(panelBtn, "audio:panel");

            // Test Audio row: label + speaker icon + Play / Stop button.
            paint.label(c, "Test Audio", labelX + 38.f, my + 401.f, 76.f, 13.f, 0xffcfd4dc, false,
                        true);
            {
                const float sx = labelX + 86.f, sy = my + 401.f;
                const bool toneOn = audioEngine.testToneEnabled();
                c.setColor(toneOn ? 0xff4fd2ff : 0xffcfd4dc);
                c.rectangle(sx - 5.5f, sy - 2.2f, 3.2f, 4.4f);
                c.triangle(sx - 2.6f, sy - 2.2f, sx - 2.6f, sy + 2.2f, sx + 1.8f, sy - 4.8f);
                c.triangle(sx - 2.6f, sy + 2.2f, sx + 1.8f, sy - 4.8f, sx + 1.8f, sy + 4.8f);
                c.segment(sx + 4.f, sy - 2.5f, sx + 5.2f, sy, 1.3f, true);
                c.segment(sx + 5.2f, sy, sx + 4.f, sy + 2.5f, 1.3f, true);
                c.segment(sx + 6.4f, sy - 4.2f, sx + 7.8f, sy, 1.3f, true);
                c.segment(sx + 7.8f, sy, sx + 6.4f, sy + 4.2f, 1.3f, true);
            }
            const bool toneOn = audioEngine.testToneEnabled();
            Rect testBtn{ctrlX + 44.f, my + 388.f, 140.f, 26.f};
            const bool testHov = !shell.outputOffline && testBtn.contains(stage.mouse.x, stage.mouse.y);
            c.setColor(toneOn ? 0xff226688 : (testHov ? 0xff3d424a : 0xff2e3239));
            c.roundedRectangle(testBtn.x, testBtn.y, testBtn.w, testBtn.h, 4.f);
            c.setColor(toneOn ? 0xff4fd2ff : 0xff484d56);
            c.roundedRectangleBorder(testBtn.x, testBtn.y, testBtn.w, testBtn.h, 4.f, 1.f);
            paint.label(c, toneOn ? "Stop" : "Play", testBtn.x + testBtn.w * .5f, testBtn.y + 13.f,
                        testBtn.w - 12.f, 13.5f, shell.outputOffline ? dim : ink);
            if (!shell.outputOffline)
                buttons.emplace_back(testBtn, "audio:testtone");

            // Footer divider + Safety Limiter toggle + status/xruns + blue OK button.
            c.setColor(0xff2c3037);
            c.rectangle(mx + 14.f, my + 422.f, mw - 28.f, 1.f);

            Rect limBtn{mx + 18.f, my + 431.f, 126.f, 26.f};
            c.setColor(audioSettings.limiterEnabled ? 0xff3b2d18 : 0xff23262b);
            c.roundedRectangle(limBtn.x, limBtn.y, limBtn.w, limBtn.h, 4.f);
            c.setColor(audioSettings.limiterEnabled ? honey : 0xff3d4149);
            c.roundedRectangleBorder(limBtn.x, limBtn.y, limBtn.w, limBtn.h, 4.f, 1.f);
            paint.label(c, audioSettings.limiterEnabled ? "Limiter: ON" : "Limiter: OFF",
                        limBtn.x + limBtn.w * .5f, limBtn.y + 13.f, limBtn.w - 8.f, 12.5f,
                        audioSettings.limiterEnabled ? honey : dim);
            buttons.emplace_back(limBtn, "audio:limiter");

            const string stateTxt =
                (shell.outputOffline ? "Offline" : st.running ? "Running" : "Ready") +
                string(" · ") + std::to_string(st.xrunCount) + " xruns";
            paint.label(c, stateTxt, mx + 152.f + 98.f, my + 444.f, 194.f, 12.f,
                        st.running ? 0xff8dc4e6 : 0xff8a919c, false, true);
            if (st.xrunCount > 0) {
                Rect xrBtn{mx + 152.f, my + 432.f, 180.f, 24.f};
                buttons.emplace_back(xrBtn, "audio:xruns");
            }

            Rect okBtn{mx + mw - 114.f, my + 430.f, 96.f, 28.f};
            const bool okHov = okBtn.contains(stage.mouse.x, stage.mouse.y);
            c.setColor(visage::Brush::vertical(
                visage::Color(okHov ? 0xff24c6ff : 0xff0cb8ff),
                visage::Color(okHov ? 0xff099ce0 : 0xff0092d6)));
            c.roundedRectangle(okBtn.x, okBtn.y, okBtn.w, okBtn.h, 5.f);
            paint.label(c, "OK", okBtn.x + okBtn.w * .5f, okBtn.y + 14.f, okBtn.w, 14.f, 0xffffffff);
            buttons.emplace_back(okBtn, "audio:close");

            // Render active dropdown menu on top so its clicks take priority.
            audioDropdownRect = {};
            audioDropdownTotal = 0;
            auto drawDropdownList = [&](Rect anchor, const std::vector<std::pair<string, string>>& items,
                                        const string& selectedId) {
                if (items.empty())
                    return;
                const float itemH = 26.f;
                const int total = int(items.size());
                const int maxVis = std::min(total, 6);
                const int maxScroll = std::max(0, total - maxVis);
                audioDropdownScroll = std::clamp(audioDropdownScroll, 0, maxScroll);
                audioDropdownTotal = total;
                const bool scrollable = maxScroll > 0;
                const float popH = float(maxVis) * itemH + 6.f;
                const float popY = (anchor.y + anchor.h + 2.f + popH <= height() - 6.f)
                                       ? (anchor.y + anchor.h + 2.f)
                                       : std::max(38.f, anchor.y - popH - 2.f);
                Rect pop{anchor.x, popY, anchor.w, popH};
                audioDropdownRect = pop;
                c.setColor(0xff14161a);
                c.roundedRectangle(pop.x, pop.y, pop.w, pop.h, 5.f);
                c.setColor(0xff4a515d);
                c.roundedRectangleBorder(pop.x, pop.y, pop.w, pop.h, 5.f, 1.f);
                const float rowW = scrollable ? (pop.w - 14.f) : (pop.w - 6.f);
                for (int idx = 0; idx < maxVis; ++idx) {
                    const int itemIdx = audioDropdownScroll + idx;
                    const auto& [actionId, labelText] = items[size_t(itemIdx)];
                    Rect row{pop.x + 3.f, pop.y + 3.f + float(idx) * itemH, rowW, itemH};
                    const bool enabled = !actionId.empty();
                    const bool sel = enabled && (actionId == selectedId);
                    const bool focused = audioDropdown == AudioDropdown::Device && deviceFocus == itemIdx;
                    const bool hov = enabled && (focused || row.contains(stage.mouse.x, stage.mouse.y));
                    if (sel || hov) {
                        c.setColor(focused ? 0xff205675 : sel ? 0xff1d4460 : 0xff2b3038);
                        c.roundedRectangle(row.x, row.y, row.w, row.h, 3.f);
                    }
                    paint.label(c, labelText, row.x + 10.f + (row.w - 16.f) * .5f,
                                row.y + itemH * .5f, row.w - 16.f, 13.f,
                                !enabled ? 0xff78808a : (sel ? 0xff7ce0ff : ink), false, true);
                    if (enabled)
                        buttons.emplace_back(row, actionId);
                }
                if (scrollable) {
                    const float trackX = pop.x + pop.w - 8.f;
                    const float trackY = pop.y + 4.f;
                    const float trackH = pop.h - 8.f;
                    c.setColor(0xff23272e);
                    c.roundedRectangle(trackX, trackY, 4.f, trackH, 2.f);
                    const float thumbH = std::max(18.f, trackH * float(maxVis) / float(total));
                    const float t = maxScroll > 0 ? float(audioDropdownScroll) / float(maxScroll) : 0.f;
                    c.setColor(0xff6b7380);
                    c.roundedRectangle(trackX, trackY + (trackH - thumbH) * t, 4.f, thumbH, 2.f);
                }
            };

            if (audioDropdown == AudioDropdown::Driver) {
                std::vector<std::pair<string, string>> items;
                for (const auto& drv : cachedAudioDrivers)
                    items.emplace_back("audio:driver:" + drv, drv);
                drawDropdownList(driverRect, items, "audio:driver:" + activeDriver);
            } else if (audioDropdown == AudioDropdown::Device) {
                std::vector<std::pair<string, string>> items;
                if (!isAsio)
                    items.emplace_back("audio:dev:", "System Default");
                for (const auto& d : cachedAudioDevices)
                    items.emplace_back("audio:dev:" + d.id, d.name);
                if (items.empty())
                    items.emplace_back("", "No ASIO drivers installed");
                drawDropdownList(deviceRect, items, shell.outputOffline ? "" : "audio:dev:" + audioSettings.deviceId);
            } else if (audioDropdown == AudioDropdown::Buffer) {
                std::vector<unsigned> sizes = st.supportedBufferSizes;
                if (sizes.empty())
                    sizes = {64u, 128u, 256u, 512u, 1024u};
                std::vector<std::pair<string, string>> items;
                for (unsigned bs : sizes)
                    items.emplace_back("audio:buf:" + std::to_string(bs),
                                       formatLatency(bs, activeSr));
                drawDropdownList(bufRect, items, "audio:buf:" + std::to_string(activeBuf));
            } else if (audioDropdown == AudioDropdown::Rate) {
                std::vector<unsigned> rates = st.supportedSampleRates;
                if (rates.empty())
                    rates = {44100u, 48000u, 88200u, 96000u};
                std::vector<std::pair<string, string>> items;
                for (unsigned r : rates)
                    items.emplace_back("audio:rate:" + std::to_string(r),
                                       std::to_string(r) + " Hz");
                drawDropdownList(rateRect, items, "audio:rate:" + std::to_string(activeSr));
            }
        } else if (setup || confirm) {
            c.setColor(0x99040507);
            c.fill(0, 0, width(), height());
            buttons.clear();
            auto button = [&](string id, string label, float x, float y, float w, bool on = false) {
                box(x, y, w, 32, on ? honey : 0xff3a3e44);
                text(label, x, y, w, 15, on ? base : ink);
                buttons.emplace_back(Rect{x - w / 2, y - 16, w, 32}, id);
            };
            float h = confirm ? 200.f : 480.f, y = cy - h / 2;
            box(cx, cy, 564, h, base);
            text(clearConnections ? "Clear all connections?"
                 : confirm        ? "Reset the board?"
                                  : "Console setup",
                 cx, y + 36, 510, 24, ink);
            if (confirm) {
                text(clearConnections ? "Disconnect all cables and keep the current controls."
                                      : "Lower all faders and reset controls. Keep all cables.",
                     cx, cy - 9, 510, 16, dim);
            } else {
                int j = 0;
                for (auto& [n, counts] : pending.presets) {
                    button("preset" + num(n), num(n) + " in", cx - 196 + j++ * 98.f, y + 87, 87,
                           n == pending.inputs);
                }
                auto row = [&](string label, string id, int count, float pos) {
                    text(label, cx - 101, y + pos, 246, 17, ink);
                    text(num(count), cx + 139, y + pos, 60, 18, honey);
                    if (!id.empty()) {
                        button(id + "-", "−", cx + 77, y + pos, 38);
                        button(id + "+", "+", cx + 201, y + pos, 38);
                    }
                };
                row("Mono channels", "", pending.counts[0], 142);
                row("Stereo-capable pairs", "1", pending.counts[1], 195);

                row("Aux sends + fixed FX", "aux", pending.aux, 248);
                if (workspace)
                    row("Simulated live inputs", "live", pendingLive, 298);
                else
                    text("Each stereo pair uses two inputs.", cx, y + 307, 520, 14, dim);
                button("tips", pendingValues ? "Readouts on" : "Readouts off", cx, y + 347, 172,
                       pendingValues);
                text("1–4  Views      T  Readouts      R  Zero      F5  Reload      F11  Fullscreen", cx,
                     y + 392, 548, 14, dim);
            }
            button("cancel", "Cancel", cx - 90, y + h - 42, 154);
            button("accept",
                   clearConnections ? "Disconnect all"
                   : confirm        ? "Reset board"
                                    : "Apply",
                   cx + 90, y + h - 42, 154, true);
        } else {
            if (!stage.feedback.empty()) {
                flash(stage.feedback, 2.6);
                stage.feedback.clear();
            }
            string message;
            double remaining = 0;
            bool lit = false;
            if (now() < noticeUntil && !stage.held) {
                message = notice;
                remaining = noticeUntil - now();
                lit = true;
            } else if (showValues && !tip.empty() && (tipUntil > now() || dragged >= 0)) {
                message = tip;
                remaining = dragged >= 0 ? 1. : tipUntil - now();
            }
            if (workspace && !stage.trace.empty() && (stage.held || (showValues && hoverUntil > now())) &&
                stage.popup == ui::Stage::Popup::None && !panning) {
                message = stage.trace;
                remaining = stage.held ? 1. : hoverUntil - now();
            }
            if (!message.empty() && stage.popup == ui::Stage::Popup::None) {
                float a = clamp(float(remaining) * 4);
                auto fade = [&](unsigned color) {
                    return (color & 0xffffffu) | (unsigned(a * (color >> 24)) << 24);
                };
                // Keep the bottom edge fixed, even as the transport expands and collapses.
                const float left = 12.f;
                const float available = width() - (workspace ? shell.barWidth(float(width())) + 38 : 24);
                if (available < 60)
                    return;
                auto firstLine = visage::String::convertToUtf32(message);
                int size = available < 260 ? 13 : 15;
                auto measure = [&](const std::u32string& line) { return paint.labelWidth(c, line, size); };
                const float span = std::min(available, std::clamp(measure(firstLine) + 30, 160.f, 655.f));
                const float room = span - 26;
                auto fit = [&](const std::u32string& line, float limit) {
                    size_t lo = 0, hi = line.size();
                    while (lo < hi) {
                        const size_t mid = (lo + hi + 1) / 2;
                        if (measure(line.substr(0, mid)) <= limit)
                            lo = mid;
                        else
                            hi = mid - 1;
                    }
                    return lo;
                };
                std::u32string second;
                if (measure(firstLine) > room) {
                    firstLine.erase(std::unique(firstLine.begin(), firstLine.end(),
                        [](char32_t a1, char32_t b1) { return a1 == U' ' && b1 == U' '; }), firstLine.end());
                    const auto divider = firstLine.find(U" / ");
                    for (; size >= 11; --size) {
                        size_t split = fit(firstLine, room);
                        const auto spaceAt = firstLine.rfind(U' ', split);
                        if (divider < split && measure(firstLine.substr(divider + 3)) <= room)
                            split = divider;
                        else if (split < firstLine.size() && spaceAt != string::npos && spaceAt > split / 2)
                            split = spaceAt;
                        second = firstLine.substr(split);
                        if (second.starts_with(U" / "))
                            second.erase(0, 3);
                        second.erase(0, second.find_first_not_of(U' '));
                        if (measure(second) <= room || size == 11) {
                            firstLine.resize(split);
                            break;
                        }
                    }
                    if (measure(second) > room)
                        second = second.substr(0, fit(second, room - measure(U"…"))) + U"…";
                }
                const float h = second.empty() ? 34.f : 50.f;
                const float y = height() - 20 - h * .5f;
                box(left + span * .5f, y + 2, span + 2, h + 2, fade(0x77000000));
                box(left + span * .5f, y, span, h, fade(0xf11b1f23));
                c.setColor(fade(lit ? honey : 0xff99b3ca));
                c.roundedRectangle(left + 8, y - 8, 3, 16, 1.5f);
                auto line = [&](const std::u32string& value, float cy) {
                    paint.label(c, visage::String::convertToUtf8(value), left + span * .5f + 4,
                                cy, room, float(size), fade(ink), false, true);
                };
                line(firstLine, second.empty() ? y : y - 8);
                if (!second.empty())
                    line(second, y + 8);
            }
        }
    }
    Rect guideClose() const { return {guideRect.x + guideRect.w - 38, guideRect.y + 3, 34, 32}; }
    void drawEffectsGuide(Canvas& c) {
        static constexpr std::array descriptions{
            "A compact space with smooth reflections", "Long, spacious concert ambience",
            "A dense, even tail for voices", "Short reflections that add body to drums",
            "A lively room with a bright tail", "A springy, resonant splash",
            "A soft tail with less high end", "A room that cuts off after a set time",
            "One quick repeat, timed with VALUE", "Repeats get darker as they fade",
            "Offset left and right echoes", "Repeats alternate between speakers",
            "Slightly delayed voices widen the sound", "A short delay sweeps through comb tones",
            "Gentle movement in a spacious tail", "Repeating echoes feed a smooth plate"};
        const auto& programs = kit.spec.effects;
        const int selectedFx = kit.spec.program(controls.at("fx.select"));
        const float row = std::min(25.f, (height() - 226.f) / float(programs.size()));
        const float w = 562, h = 78 + row * programs.size();
        const auto b = board.fxHelp;
        const float ax = width() * .5f + (stage.layout.desk.x + b.x - cam.x) * cam.z;
        const float ay = height() * .5f + (stage.layout.desk.y + b.y + b.h * .5f - cam.y) * cam.z;
        const float x = std::clamp(ax > w + 24 ? ax - w - 10 : ax + b.w * cam.z + 10, 10.f,
                                   width() - w - 10.f);
        const float y = std::clamp(ay - 38, 42.f, std::max(42.f, height() - h - 96));
        guideRect = {x, y, w, h};
        c.setColor(0x66000000);
        c.roundedRectangle(x - 3, y, w + 6, h + 7, 12);
        c.setColor(0xfa22262b);
        c.roundedRectangle(x, y, w, h, 9);
        c.setColor(0x667f8b9a);
        c.roundedRectangleBorder(x, y, w, h, 9, 1);
        auto label = [&](const string& str, float left, float cy, float span, float size, unsigned ink) {
            paint.label(c, str, x + left + span / 2, y + cy, span, size, ink, false, true, true);
        };
        constexpr unsigned white = 0xfff4efe5, amber = 0xffffb36b, gray = 0xffb2bbc5;
        label("Stereo effects", 15, 19, 184, 19, white);
        const auto& effect = programs[selectedFx];
        label(kit.spec.parameter(controls.at("fx.select"), controls.at("fx.value")) +
                  (effect.acceptsTap() ? "    /    " + std::to_string(int(std::round(
                      effect.delayMs(controls.at("fx.time"))))) + " ms" : ""), 219, 19, 280, 14, amber);
        paint.label(c, "×", guideClose().x + 17, y + 19, 26, 24, white);
        label("PROGRAM", 15, 43, 128, 12, gray);
        label("SOUND", 156, 43, 242, 12, gray);
        label("VALUE", 414, 43, 91, 12, gray);
        label("TAP", 515, 43, 36, 12, gray);
        for (int i = 0; i < int(programs.size()); ++i) {
            const auto& fx = programs[i];
            const float cy = 54 + (i + .5f) * row;
            c.setColor(i == selectedFx ? 0xff543c2e : (i % 2 ? 0x09ffffff : 0x00000000));
            c.roundedRectangle(x + 7, y + cy - row / 2, w - 14, row, 3);
            label((i < 9 ? "0" : "") + std::to_string(i + 1) + "   " + fx.name, 15, cy, 136,
                  14, i == selectedFx ? amber : white);
            label(i < int(descriptions.size()) ? descriptions[i] : fx.name, 156, cy, 250, 14, gray);
            label(fx.parameter + " (" + fx.unit + ")", 414, cy, 96, 14, white);
            label(fx.acceptsTap() ? "Yes" : "–", 515, cy, 36, 13, fx.acceptsTap() ? amber : gray);
        }
        label("Tap button adjusts effect speed. Tap twice or more on the marked programs.",
              15, h - 12, w - 30, 13, gray);
    }
    void drawBoardNameTab(Canvas& c) {
        if (!workspace)
            return;
        const Rect r = boardNameTabScreen();
        // The square top edge meets the underside of the case. Only the two
        // exposed corners are round, matching the tab at the other end.
        const float radius = 6.f * cam.z;
        const bool hover = r.contains(stage.mouse.x, stage.mouse.y);
        // Clip the hidden corners so the translucent face is painted only once.
        c.saveState();
        c.trimClampBounds(r.x, r.y, r.w, r.h + 2);
        c.setColor(0x48000000);
        c.roundedRectangle(r.x, r.y - radius, r.w, r.h + radius + 2, radius);
        c.setColor(boardNameEditing || hover ? 0xfafdf0d5 : 0xd9fff1d3);
        c.roundedRectangle(r.x, r.y - radius, r.w, r.h + radius, radius);
        c.restoreState();
        if (boardNameEditing && selectBoardName) {
            c.setColor(0x805986ab);
            c.roundedRectangle(r.x + 4, r.y + 2, r.w - 8, r.h - 4, 3);
        }
        const string label = boardNameEditing ? boardNameDraft + (selectBoardName ? "" : " |") : shell.console.displayName;
        paint.label(c, label, r.x + r.w * .5f, r.y + r.h * .5f, r.w - 12.f * cam.z,
                    12.f * cam.z, 0xff101010, false, false, true);
    }
    void draw(Canvas& c) override {
        if (workspace && stage.sync(shell.session, board, kit.theme.wood) && (view == 5 || view == 6))
            preset(view);
        auto time = fixedTime ? 1.25 : now();
        std::vector<Feed> sources;
        Snapshot s;
        if (audioStarted && !shell.session.demo) {
            auto levels = audioEngine.toSourceLevels();
            if (workspace) {
                const auto simLevels = stage.registry.levels(shell.session, time);
                for (const auto& [id, _] : stage.registry.sources) {
                    if (id.live()) {
                        auto simIt = simLevels.find(id);
                        levels.try_emplace(id, simIt != simLevels.end() ? simIt->second : 0.f);
                    } else {
                        levels.try_emplace(id, 0.f);
                    }
                }
                stage.updateLamps(levels, kit.theme, fixedTime ? -1 : time);
            }
            shell.sourceLevels = std::move(levels);
            s = audioEngine.toUiSnapshot(kit.spec, board, tempo, time);
        } else {
            if (workspace) {
                auto levels = stage.registry.levels(shell.session, time);
                stage.updateLamps(levels, kit.theme, fixedTime ? -1 : time);
                sources = stage.bay.feeds(stage.registry, levels, board, controls);
                shell.sourceLevels = std::move(levels);
            }
            s = simulate(kit.spec, board, controls, time, tempo, sources);
        }
        paint.workspace = workspace;
        paint.grid = shell.grid;
        Camera local = cam;
        if (workspace) {
            local.x -= stage.layout.desk.x;
            local.y -= stage.layout.desk.y;
        }
        paint.draw(c, float(width()), float(height()), local, kit, board, controls, s,
                   fixedTime ? -1 : now());
        if (workspace) {
            c.batchInDrawOrder(true);
            stage.hardware(c, paint, board, cam, float(width()), float(height()), kit.theme.wood);
            stage.draw(c, paint, cam, float(width()), float(height()));
            stage.wires(c, paint, board, controls, cam, float(width()), float(height()), kit.theme.wood);
            const bool monitor = audition.bus == AuditionBus::Room || audition.bus == AuditionBus::Phones;
            const string source = monitor ? s.monitor.label(board)
                                  : audition.bus == AuditionBus::Main ? "MAIN"
                                  : audition.bus == AuditionBus::Fx ? "FX SEND" : shell.auditionLabel;
            paint.drawAuditionOverlay(c, float(width()), float(height()), shell.console.displayName,
                                      shell.auditionLabel, source, audition);
            drawBoardNameTab(c);
            if (fxGuide)
                drawEffectsGuide(c);
            shell.draw(c, paint, float(width()), float(height()), tracks.isShowing(), showValues);
            stage.drawMenu(c, paint, float(width()), float(height()));
            c.batchInDrawOrder(false);
        }
        overlays(c);
        if (linkCursor && workspace) {
            const float x = stage.mouse.x, y = stage.mouse.y;
            c.batchInDrawOrder(true);
            for (float edge : {1.5f, 0.f}) {
                c.setColor(edge ? 0xff101114 : 0xfffff3d6);
                for (float side : {-1.f, 1.f}) {
                    c.roundedRectangleBorder(x + side * 5 - 7 - edge, y - 4 - edge,
                                             14 + 2 * edge, 8 + 2 * edge, 4 + edge, 2 + 2 * edge);
                    c.triangle(x - 5 - edge, y + side * (8 - edge), x + 5 + edge, y + side * (8 - edge),
                               x, y + side * (14 + edge));
                }
            }
            c.batchInDrawOrder(false);
        }
        if (help || replaceExample) {
            float x = width() / 2.f, y = height() / 2.f;
            c.setColor(0x86000000);
            c.fill(0, 34, width(), height() - 34);
            c.setColor(shell.dark ? 0xff292929 : 0xfff4f4f4);
            c.roundedRectangle(x - 241, y - 159, 482, 318, 10);
            unsigned ink = shell.dark ? 0xfffafafa : 0xff202020;
            paint.label(c, replaceExample ? "Load Night Session?" : "Keyboard shortcuts", x, y - 112, 400,
                        23, ink);
            if (replaceExample) {
                buttons.clear();
                paint.label(c, "This replaces the current arrangement.", x, y - 38, 420, 17, ink);
                paint.label(c, "Your source files stay unchanged.", x, y - 10, 420, 16, ink);
                auto modalBtn = [&](const string& id, const string& lbl, float bx, float by, float bw,
                                    bool primary) {
                    Rect r{bx - bw * .5f, by - 18.f, bw, 36.f};
                    const bool hov = r.contains(stage.mouse.x, stage.mouse.y);
                    c.setColor(primary ? (hov ? 0xffffcb7c : 0xffffbf66)
                                       : (shell.dark ? (hov ? 0xff4c5058 : 0xff3a3e44)
                                                     : (hov ? 0xffc6cbd2 : 0xffd8dce2)));
                    c.roundedRectangle(r.x, r.y, r.w, r.h, 6.f);
                    paint.label(c, lbl, bx, by, bw - 12.f, 15.f,
                                primary ? 0xff191b1e : ink);
                    buttons.emplace_back(r, id);
                };
                modalBtn("example:cancel", "Cancel", x - 90.f, y + 92.f, 154.f, false);
                modalBtn("example:load", "Load example", x + 90.f, y + 92.f, 154.f, true);
            } else {
                int i = 0;
                for (auto line :
                     {"`  Fit all    1  Console    2  250%    3  500%    6  Sources    F2  Setup    F3  Tracks",
                      "Ctrl + N  New     Ctrl + O  Open     Ctrl + S  Save     Ctrl + Shift + S  Save As",
                      "WASD or Space + drag   Pan     Q / E   Zoom     Space   Play / pause",
                      "K   Stop      /      L   Loop      /      Home   Return to start",
                      "Ctrl + I   Import audio      /      F11   Fullscreen",
                      "T   Readouts      /      R   Zero board      /      F5   Reload"}) {
                    paint.label(c, line, x, y - 66 + 31.f * i++, 430, 16, ink);
                }
                paint.label(c, "Click anywhere to close", x, y + 129, 400, 14, ink);
            }
        }
    }
    void review(const fs::path& path, bool highResolution = false) {
        fs::create_directories(path);
        fixedTime = true;
        setWindowless(highResolution ? 3840 : 1920, highResolution ? 2160 : 1080);
        preset(5, true);
        auto shot = [&](visage::ApplicationWindow& app, string name) {
            app.redraw();
            app.drawWindow();
            app.takeScreenshot().save((path / (name + ".png")).string());
        };
        const bool startupClean =
            shell.session.tracks.empty() && !shell.session.demo && stage.live == 0 &&
            shell.sessionTitle == "Untitled" && !shell.sessionDirty &&
            controls.at("ch1.level") == unity && controls.at("main.level") == unity &&
            controls.at("aux1.level") == sendUnity && controls.at("fx.level") == sendUnity &&
            !controls.at("ch1.main") && !controls.at("return.main") && !controls.at("subA.main") &&
            !controls.at("subB.main");
        if (!highResolution)
            shot(*this, "default-empty");
        applyExampleSession();
        shell.session.cursor = 42.385;
        shell.session.play();
        if (highResolution) {
            tracks.setWindowless(1920, 1080);
            for (bool dark : {false, true}) {
                shell.dark = dark;
                shot(*this, dark ? "dark-workspace-4k" : "workspace-4k");
                shot(tracks, dark ? "dark-tracks-hd" : "tracks-hd");
            }
            return;
        }
        preset(6, true);
        shot(*this, "sources");
        for (unsigned i = 0; i < 8; ++i)
            stage.registry.sources.at({0, i}).icon = Icon(i + 1);
        shot(*this, "instruments");
        for (unsigned i = 0; i < 8; ++i)
            stage.registry.sources.at({0, i}).icon = Icon::Auto;
        preset(5, true);
        shot(*this, "desk");
        for (unsigned i = 0; i < shell.session.tracks.size(); ++i) {
            if (shell.session.tracks[i].channels == 2) {
                auto strip = std::find_if(board.strips.begin(), board.strips.end(),
                                          [](const Strip& c) { return c.stereo; });
                if (strip != board.strips.end()) {
                    stage.bay.connect({{shell.session.tracks[i].id, 0}, strip->id + ".line"},
                                      stage.registry, board);
                    stage.bay.connect({{shell.session.tracks[i].id, 1}, strip->id + ".right"},
                                      stage.registry, board);
                }
                continue;
            }
            stage.bay.connect({{shell.session.tracks[i].id, 0}, "ch" + std::to_string(i + 1) + ".line"},
                              stage.registry, board);
            controls["ch" + std::to_string(i + 1) + ".mic"] = 0;
        }
        stage.registry.sources.at({0, 1}).properties = presets[1];
        for (unsigned i = 0; i < 4; ++i)
            stage.bay.connect({{0, i}, "ch" + std::to_string(i + 6) + ".xlr"}, stage.registry, board);
        controls["ch7.phantom"] = 1;
        target.frame({-35, stage.layout.cloud.y - 10, 645, 365}, float(width()), float(height()) - 130);
        cam = target;
        shot(*this, "patch");
        auto p = stage.layout.positions.at({0, 1});
        stage.mouse = {width() / 2.f +
                           (stage.layout.cloud.x + p.x + WorkspaceLayout::socketOffset.x - cam.x) * cam.z,
                       height() / 2.f +
                           (stage.layout.cloud.y + p.y + WorkspaceLayout::socketOffset.y - cam.y) *
                               cam.z};
        hoverUntil = now() + 3;
        shot(*this, "trace");
        stage.mouse = {-1, -1};
        hoverUntil = 0;
        auto initialCloud = stage.layout.cloud;
        stage.layout.cloud.x = -stage.layout.cloud.w - 76;
        stage.layout.cloud.y = 110;
        preset(5, true);
        shot(*this, "side");
        stage.layout.cloud = initialCloud;
        stage.bay.cables.clear();
        controls = board.defaults();
        stage.registry.sources.at({0, 1}).properties = presets[0];
        preset(5, true);
        using A = ui::Action;
        std::ofstream report(path / "workspace-checks.txt");
        auto check = [&](bool ok, const string& msg) {
            report << (ok ? "PASS " : "FAIL ") << msg << std::endl;
            if (!ok)
                throw std::runtime_error(msg);
        };
        {
            auto key = [&](Key k) { keyPress(visage::KeyEvent(k, 0, true)); };
            auto releaseKey = [&](Key k) { keyRelease(visage::KeyEvent(k, 0, false)); };
            stage.mouse = {419.f, 317.f};
            const auto anchor = world(stage.mouse);
            const float initialZoom = cam.z;
            key(Key::Number3);
            navigate(.016f);
            check(cam.z > initialZoom && cam.z < target.z && std::abs(target.z * board.pitch - 150.f) < .001f &&
                      std::abs(world(stage.mouse).x - anchor.x) < .001f &&
                      std::abs(world(stage.mouse).y - anchor.y) < .001f,
                  "Zoom presets ease around the pointer");
            command({{}, A::SmoothNavigation});
            // A maximized 1080p window with 48 logical pixels used by the taskbar.
            setWindowless(1920, 1032);
            key(Key::Number1);
            const auto tab = boardNameTabScreen();
            const auto grip = WorkspaceLayout::grabTab(board.w);
            const float gripTop = height() * .5f + (stage.layout.desk.y + grip.y - cam.y) * cam.z;
            check(view == 1 && std::abs(cam.x - stage.layout.desk.x - board.w * .5f) < .001f &&
                      gripTop > 40.f && tab.y + tab.h < height() - 90.f &&
                      cam.z * board.pitch > 40.f && cam.z * board.pitch < 50.f,
                  "1 fits the console and both tabs clear of the title and transport at 1080p");
            shot(*this, "fit-console");
            setWindowless(1920, 1080);
            for (Key k : {Key::Number2, Key::Number3}) {
                const auto point = world(stage.mouse);
                key(k);
                const float pixels = k == Key::Number2 ? 75.f : 150.f;
                check(std::abs(cam.z * board.pitch - pixels) < .001f &&
                          std::abs(world(stage.mouse).x - point.x) < .001f &&
                          std::abs(world(stage.mouse).y - point.y) < .001f,
                      "Pointer-centered preset at " + std::to_string(int(pixels)) + " pixels per strip");
                const float before = cam.x;
                key(Key::D);
                navigate(.1f);
                releaseKey(Key::D);
                check(std::abs((cam.x - before) * cam.z - 62.f) < .01f && cam.x == target.x,
                      "D moves the same screen distance with easing off");
            }
            const auto closeup = cam;
            for (Key k : {Key::Number4, Key::Number5}) {
                key(k);
                check(cam.z == closeup.z && cam.x == closeup.x && cam.y == closeup.y,
                      "Retired shortcut leaves the camera unchanged");
            }
            key(Key::Q);
            navigate(.1f);
            releaseKey(Key::Q);
            check(cam.z < closeup.z, "Hold Q to zoom out");
            key(Key::E);
            navigate(.1f);
            releaseKey(Key::E);
            check(std::abs(cam.z - closeup.z) < .001f, "Hold E to zoom in");
            key(Key::Grave);
            check(view == 5 && cam.z == initialZoom, "Backtick fits all devices");
            command({{}, A::SmoothNavigation});
        }
        auto click = [&](ui::Panel& panel, A action, int index = -1, float drag = 0) {
            bool main = &panel == &shell.panel;
            auto it = std::find_if(panel.zones.rbegin(), panel.zones.rend(),
                                   [&](const auto& z) { return z.action == action && z.index == index; });
            if (it == panel.zones.rend())
                throw std::runtime_error("Missing workspace hit region");
            auto r = it->box;
            Mouse e;
            e.button_id = visage::kMouseButtonLeft;
            e.position = {r.x + r.w / 2, r.y + r.h / 2};
            if (main) {
                mouseDown(e);
                if (drag) {
                    e.position.x += drag;
                    mouseDrag(e);
                }
                mouseUp(e);
            } else {
                tracks.mouseDown(e);
                if (drag) {
                    e.position.x += drag;
                    tracks.mouseDrag(e);
                }
                tracks.mouseUp(e);
            }
        };
        auto repaint = [](auto& app) {
            app.redraw();
            app.drawWindow();
        };
        auto& s = shell.session;
        click(shell.panel, A::Collapse);
        shell.transportView.tick(.2);
        shell.outPeakL = 0.72f;
        shell.outPeakR = 0.48f;
        repaint(*this);
        shot(*this, "mini");
        check(std::none_of(shell.panel.zones.begin(), shell.panel.zones.end(),
                           [](const auto& z) { return z.action == A::Seek; }),
              "No seek target in collapsed transport");
        check(std::abs(shell.meterRect.w - 20.f - 61.f * .64f) <= .5f && shell.outButtonRect.w > 0,
              "Collapsed transport shortens the 61-unit level bars by a further 20 percent");
        shell.outPeakL = shell.outPeakR = 0.f;
        click(shell.panel, A::Pause);
        check(s.paused && !s.playing, "Pause on compact deck");
        click(shell.panel, A::Play);
        check(shell.transportView.minimized && shell.transportView.amount == 1 && s.playing,
              "Collapse keeps playback");
        click(shell.panel, A::Collapse);
        shell.transportView.tick(.2);
        repaint(*this);
        {
            const float expanded = shell.barRect.w;
            const auto animation = shell.transportView;
            bool smooth = true;
            for (int step = 1; step <= 10; ++step) {
                shell.transportView.amount = float(step) / 10.f;
                const float expected = std::lerp(expanded, 464.f, shell.transportView.amount);
                smooth &= std::abs(shell.barWidth(float(width())) - expected) <= .5f;
            }
            shell.transportView = animation;
            check(smooth, "Transport collapse interpolates between the two measured widths");
        }
        click(shell.panel, A::Menu, 2);
        check(shell.menu == 2, "Open View menu");
        shot(*this, "menu");
        click(shell.panel, A::Theme);
        check(shell.dark && shell.menu < 0, "Shared dark mode");
        repaint(*this);
        tracks.setWindowless(1030, 530);
        repaint(tracks);
        click(tracks.panel, A::Stop);
        check(!s.playing && s.cursor == 42.385, "Stop from Tracks");
        shot(tracks, "dark-tracks");
        shot(*this, "dark-desk");
        {
            const auto& zones = tracks.panel.zones;
            auto trim = std::find_if(zones.begin(), zones.end(), [](const auto& z) {
                return z.action == A::TrimLeft && z.index == 0;
            });
            check(trim != zones.end() && trim->box.w >= 10.f &&
                      tracks.panel.find({trim->box.x + 9, trim->box.y + 15}).action == A::TrimLeft,
                  "Wide clip edge has an accessible trim target");
            tracks.keyPress(visage::KeyEvent(Key::Down, 0, true));
            tracks.keyPress(visage::KeyEvent(Key::Down, visage::kModifierShift, true));
            check(tracks.selectedTracks == std::set<int>{0, 1} && s.cursor == 42.385,
                  "Keyboard range selection preserves the transport");
            tracks.keyPress(visage::KeyEvent(Key::Up, 0, true));
            tracks.keyPress(visage::KeyEvent(Key::Return, 0, true));
            check(tracks.editing == 0 && tracks.selectedTracks.size() == 1,
                  "Enter renames the keyboard-selected track");
            tracks.keyPress(visage::KeyEvent(Key::Escape, 0, true));
            tracks.selectedTracks.clear();
            tracks.selected = tracks.selectionAnchor = -1;
        }
        click(shell.panel, A::Play);
        check(s.playing, "Play from desk");
        shell.dark = false;
        shot(tracks, "tracks");
        click(tracks.panel, A::Pause);
        check(s.paused && !s.playing && s.cursor == 42.385, "Dedicated pause holds position");
        click(shell.panel, A::Play);
        click(tracks.panel, A::Loop);
        check(s.cycling && s.playing && !s.paused, "Loop on while playing");
        shot(tracks, "loop");
        double loopLength = s.loopOut - s.loopIn;
        click(tracks.panel, A::Brace, -1, 30);
        check(s.loopIn > 24 && std::abs(s.loopOut - s.loopIn - loopLength) < .00001,
              "Move loop without resizing");
        repaint(tracks);
        click(tracks.panel, A::Start, -1, -30);
        check(s.loopIn < 22 && s.loopOut > 54, "Resize from left locator");
        click(tracks.panel, A::Loop);
        s.setLoop(20, 50);
        Mouse wheel;
        wheel.position = {550, 130};
        wheel.wheel_delta_y = 1;
        auto pivot = tracks.seconds(wheel.position.x);
        tracks.mouseWheel(wheel);
        check(tracks.zoom > 1 && std::abs(pivot - tracks.seconds(wheel.position.x)) < .0001,
              "Ruler wheel preserves pointer time");
        wheel.position.y = 300;
        wheel.modifiers = visage::kModifierRegCtrl;
        float before = tracks.laneHeight;
        tracks.mouseWheel(wheel);
        check(tracks.laneHeight > before && tracks.scroll > 0, "Zoom track height around pointer");
        wheel.modifiers = visage::kModifierRegCtrl | visage::kModifierShift;
        tracks.mouseWheel(wheel);
        check(tracks.zoom > 1.5 && std::abs(pivot - tracks.seconds(wheel.position.x)) < .0001,
              "Horizontal modifier wheel");
        double oldOffset = tracks.offset;
        wheel.modifiers = visage::kModifierShift;
        tracks.mouseWheel(wheel);
        check(tracks.offset < oldOffset, "Scroll timeline");
        shot(tracks, "zoom");
        check(std::none_of(tracks.panel.zones.begin(), tracks.panel.zones.end(), [](const auto& z) {
                  return z.action == A::TrimLeft && z.index == 0;
              }) || tracks.offset == 0., "Viewport edge cannot trim a hidden clip start");
        click(tracks.panel, A::Fit);
        check(tracks.zoom == 1 && tracks.scroll == 0 && tracks.heightScale == 0, "Fit resets both axes");
        click(tracks.panel, A::Next);
        check(!s.playing && s.cursor == s.duration(), "Go to end");
        click(tracks.panel, A::Home);
        check(s.cursor == 0, "Return to start");
        click(tracks.panel, A::Play);
        repaint(tracks);
        check(std::none_of(shell.panel.zones.begin(), shell.panel.zones.end(),
                           [](const auto& z) { return z.action == A::Seek; }),
              "Transport bar has no track seeker");
        click(tracks.panel, A::TrackOn, 0);
        click(tracks.panel, A::Gain, 1, -16);
        check(!s.tracks[0].on && s.tracks[1].on && s.tracks[1].gain < -12, "Track ON toggle and gain");
        {
            // Alt+Click ON button = Solo On (turns only track 1 ON and all others OFF).
            auto onIt = std::find_if(tracks.panel.zones.begin(), tracks.panel.zones.end(),
                                     [](const auto& z) { return z.action == A::TrackOn && z.index == 1; });
            check(onIt != tracks.panel.zones.end(), "Track ON zone present");
            Mouse altOn;
            altOn.button_id = visage::kMouseButtonLeft;
            altOn.modifiers = visage::kModifierAlt;
            altOn.position = {onIt->box.x + onIt->box.w * .5f, onIt->box.y + onIt->box.h * .5f};
            tracks.mouseDown(altOn);
            tracks.mouseUp(altOn);
            check(!s.tracks[0].on && s.tracks[1].on && !s.tracks[2].on && !s.tracks[3].on &&
                      !s.tracks[4].on,
                  "Alt+Click ON solos track ON and turns all others OFF");
            repaint(tracks);
            // Tracks macro menu: All Tracks On.
            click(tracks.panel, A::TracksMenu);
            repaint(tracks);
            shot(tracks, "tracks-macro-menu");
            click(tracks.panel, A::MacroAllOn);
            check(std::all_of(s.tracks.begin(), s.tracks.end(), [](const Track& tr) { return tr.on; }),
                  "Tracks menu All Tracks On restores every track");
            repaint(tracks);
        }
        repaint(tracks);
        click(tracks.panel, A::Tempo);
        repaint(tracks);
        click(tracks.panel, A::Assign, 1);
        check(s.bpm == 97, "Display tempo menu");
        repaint(tracks);
        check(tracks.popup.action == A::Tempo, "Tempo menu stays open after +/- 1 BPM nudge");
        tracks.keyPress(visage::KeyEvent(Key::Escape, 0, true));
        repaint(tracks);
        click(tracks.panel, A::Meter);
        repaint(tracks);
        click(tracks.panel, A::Assign, 1);
        check(s.beats == 3, "Display meter menu");
        repaint(tracks);
        click(tracks.panel, A::End, -1, 30);
        check(s.cycling && s.loopOut > 50, "Loop handle");
        click(tracks.panel, A::Ruler);
        repaint(tracks);
        click(tracks.panel, A::Assign, 1);
        check(!s.bars, "Seconds ruler");
        repaint(tracks);
        click(tracks.panel, A::Zoom, 1);
        check(tracks.zoom == 2, "Zoom timeline");
        {
            bool dialogCalled = false;
            tracks.fileDialogFn = [&](void*) {
                dialogCalled = true;
                return std::vector<fs::path>{};
            };
            click(tracks.panel, A::Import);
            tracks.fileDialogFn = nullptr;
            check(dialogCalled, "Import invokes native OS file picker");
            check(!receivesDragDropFiles() && tracks.receivesDragDropFiles(),
                  "Explorer drag-and-drop accepted only in Tracks window");

            tracks.dragFilesEnter({"C:/stems/guitar.wav", "C:/stems/keys.flac"});
            tracks.dragFilesMove(560.f, 235.f, {"C:/stems/guitar.wav", "C:/stems/keys.flac"});
            repaint(tracks);
            check(tracks.fileDragActive && tracks.fileDragCount == 2,
                  "Tracks shows Studio One drop guide while dragging files");
            shot(tracks, "tracks-drop-preview");
            tracks.dragFilesExit();
            repaint(tracks);
            check(!tracks.fileDragActive, "Tracks clears drop guide on drag exit");

            // Drop a real WAV at a specific timeline coordinate and verify exact clip timestamp.
            const fs::path dropWav = path / "drop-clip.wav";
            {
                std::ofstream out(dropWav, std::ios::binary);
                const uint32_t sr = 48000, frames = 24000, dataBytes = frames * 2;
                const uint32_t riffSize = 36 + dataBytes, fmtSize = 16, byteRate = sr * 2;
                const uint16_t pcm = 1, ch = 1, align = 2, bps = 16;
                out.write("RIFF", 4);
                out.write(reinterpret_cast<const char*>(&riffSize), 4);
                out.write("WAVEfmt ", 8);
                out.write(reinterpret_cast<const char*>(&fmtSize), 4);
                out.write(reinterpret_cast<const char*>(&pcm), 2);
                out.write(reinterpret_cast<const char*>(&ch), 2);
                out.write(reinterpret_cast<const char*>(&sr), 4);
                out.write(reinterpret_cast<const char*>(&byteRate), 4);
                out.write(reinterpret_cast<const char*>(&align), 2);
                out.write(reinterpret_cast<const char*>(&bps), 2);
                out.write("data", 4);
                out.write(reinterpret_cast<const char*>(&dataBytes), 4);
                std::vector<int16_t> samples(frames, 8000);
                out.write(reinterpret_cast<const char*>(samples.data()),
                          std::streamsize(samples.size() * sizeof(int16_t)));
            }
            const auto savedSession = s;
            const double expectedSec = tracks.seconds(560.f);
            tracks.dropFilesAt(560.f, 235.f, {dropWav.string()});
            for (int w = 0; w < 200 && tracks.job.valid(); ++w) {
                tracks.poll();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            check(!tracks.job.valid() && !s.demo && s.tracks.size() == 1 &&
                      s.tracks[0].clips.size() == 1 &&
                      std::abs(s.tracks[0].clips[0].start - expectedSec) < 0.01,
                  "Studio One drop places audio clip at exact timeline drop timestamp");
            std::error_code ec;
            fs::remove(dropWav, ec);
            s = savedSession;
            tracks.resetView();
            repaint(tracks);
        }
        click(tracks.panel, A::Fit);
        s.setLoop(0, s.duration());
        repaint(tracks);
        click(tracks.panel, A::Brace, -1, 90);
        check(s.loopIn > 0 && s.loopOut < s.duration() && s.loopOut > s.loopIn,
              "Replace full-length loop by dragging");
        repaint(tracks);
        tracks.keyPress(visage::KeyEvent(Key::L, visage::kModifierShift, true));
        check(std::abs(tracks.offset - s.loopIn) < .001 &&
                  std::abs(tracks.timelineLength() / tracks.zoom - (s.loopOut - s.loopIn)) < .001,
              "Zoom to loop");
        click(tracks.panel, A::Fit);
        repaint(tracks);
        // Waveform Zoom vertical slider popover (0% bottom -> 300% top, double-click resets to 0%).
        {
            click(tracks.panel, A::WaveZoom);
            repaint(tracks);
            check(tracks.popup.action == A::WaveZoom, "Waveform zoom button opens vertical slider");
            Mouse wzDrag;
            wzDrag.button_id = visage::kMouseButtonLeft;
            wzDrag.position = {tracks.waveZoomSliderRect.x + tracks.waveZoomSliderRect.w * .5f,
                               tracks.waveZoomSliderRect.y + 6.f};
            tracks.mouseDown(wzDrag);
            tracks.mouseUp(wzDrag);
            repaint(tracks);
            check(tracks.waveformZoom > 0.98f && tracks.waveformZoomScale() > 3.9f,
                  "Waveform zoom top sets 300% vertical stretch");
            shot(tracks, "tracks-wavezoom");
            wzDrag.repeat_click_count = 2;
            tracks.mouseDown(wzDrag);
            tracks.mouseUp(wzDrag);
            check(tracks.waveformZoom == 0.f && tracks.waveformZoomScale() == 1.f,
                  "Double-clicking waveform zoom slider resets to 0%");
            tracks.keyPress(visage::KeyEvent(Key::Escape, 0, true));
            repaint(tracks);
        }
        // Moving full-length clip freely right past previous arrangement end + cross-track clip drag indication.
        {
            const auto savedClips0 = s.tracks[0].clips;
            const auto savedClips1 = s.tracks[1].clips;
            auto findClip = [&](int trIdx, int clIdx) {
                auto it = std::find_if(tracks.panel.zones.begin(), tracks.panel.zones.end(),
                                       [&](const auto& z) {
                                           return z.action == A::Move && z.index == trIdx &&
                                                  z.clip == clIdx;
                                       });
                check(it != tracks.panel.zones.end(), "Clip hit zone present");
                return it->box;
            };
            // Move Drums full-length clip (0..120s) right past 120s!
            const double prevDur = s.duration();
            Rect c0 = findClip(0, 0);
            Mouse mv;
            mv.button_id = visage::kMouseButtonLeft;
            mv.position = {c0.x + c0.w * .5f, c0.y + c0.h * .5f};
            tracks.mouseDown(mv);
            mv.position.x += 60.f;
            tracks.mouseDrag(mv);
            tracks.mouseUp(mv);
            check(s.tracks[0].clips[0].start > 1.0 && s.duration() > prevDur + 1.0,
                  "Full-length clip moves freely right past original arrangement end");
            s.tracks[0].clips = savedClips0;
            repaint(tracks);

            // Drag Bass clip 1 vertically onto Drums lane (past 120s) to test cross-track visual indicator.
            Rect c1 = findClip(1, 1);
            mv.position = {c1.x + c1.w * .5f, c1.y + c1.h * .5f};
            tracks.mouseDown(mv);
            mv.position.x += 180.f;
            mv.position.y -= tracks.laneHeight;
            tracks.mouseDrag(mv);
            repaint(tracks);
            check(tracks.dragClipTargetTrack == 0, "Cross-track clip drag highlights destination lane");
            shot(tracks, "tracks-clip-drag");
            tracks.mouseUp(mv);
            s.tracks[0].clips = savedClips0;
            s.tracks[1].clips = savedClips1;
            repaint(tracks);
        }
        {
            bool timelineFired = false;
            bool timelineSeek = false;
            auto savedTransportCb = shell.onTransportChanged;
            shell.onTransportChanged = [&](bool playing, double seekSec, bool doSeek) {
                timelineFired = true;
                timelineSeek = doSeek;
                if (savedTransportCb)
                    savedTransportCb(playing, seekSec, doSeek);
            };
            click(tracks.panel, A::Timeline);
            shell.onTransportChanged = std::move(savedTransportCb);
            check(timelineFired && timelineSeek,
                  "Clicking Tracks timeline ruler fires onTransportChanged(true)");
            repaint(tracks);
        }
        Mouse drag;
        drag.button_id = visage::kMouseButtonLeft;
        drag.position = {520, 130};
        double timeAtPointer = tracks.seconds(drag.position.x);
        tracks.mouseDown(drag);
        drag.position.y -= 100;
        tracks.mouseDrag(drag);
        tracks.mouseUp(drag);
        check(tracks.zoom == 2 && std::abs(tracks.seconds(drag.position.x) - timeAtPointer) < .001,
              "Vertical ruler drag zoom");
        constexpr int frames = 90;
        auto startTime = now();
        for (int i = 0; i < frames; ++i) {
            tracks.scale(i < frames / 2 ? 1.055 : 1. / 1.055, 550);
            s.advance(1. / 60);
            repaint(tracks);
        }
        tracks.takeScreenshot();
        report << "Tracks zoom and play " << frames / (now() - startTime) << " fps incl. final readback"
               << std::endl;
        {
            // Exercise the same window and hit regions that a teacher uses.
            tracks.resetView();
            repaint(tracks);
            auto headerClick = [&](int index, bool menu) {
                auto it = std::find_if(tracks.panel.zones.begin(), tracks.panel.zones.end(),
                                       [&](auto& z) { return z.action == A::Name && z.index == index; });
                if (it == tracks.panel.zones.end())
                    throw std::runtime_error("No visible track name");
                auto box = it->box;
                Mouse e;
                e.button_id = menu ? visage::kMouseButtonRight : visage::kMouseButtonLeft;
                e.repeat_click_count = menu ? 1 : 2;
                e.position = {box.x + 23, box.y + 10};
                tracks.mouseDown(e);
                tracks.mouseUp(e);
                repaint(tracks);
            };
            s.setAllOn(true);
            s.bars = true;
            repaint(tracks);
            // Vertical drag-to-reorder tracks (Drums 0 -> 2, then back 2 -> 0) preserving TrackId.
            {
                const TrackId orig0 = s.tracks[0].id;
                auto findName = [&](int idx) {
                    auto it = std::find_if(tracks.panel.zones.begin(), tracks.panel.zones.end(),
                                           [&](const auto& z) { return z.action == A::Name && z.index == idx; });
                    check(it != tracks.panel.zones.end(), "Visible track name for reorder");
                    return it->box;
                };
                Rect b0 = findName(0), b2 = findName(2);
                Mouse re;
                re.button_id = visage::kMouseButtonLeft;
                re.position = {b0.x + 12, b0.y + 10};
                tracks.mouseDown(re);
                re.position.y = b2.y + tracks.laneHeight * 0.7f;
                tracks.mouseDrag(re);
                tracks.mouseUp(re);
                repaint(tracks);
                check(s.tracks[2].id == orig0, "Vertical drag reorders tracks preserving TrackId");
                // Reorder back to original position 0.
                b2 = findName(2);
                b0 = findName(0);
                re.position = {b2.x + 12, b2.y + 10};
                tracks.mouseDown(re);
                re.position.y = b0.y - tracks.laneHeight * 0.25f;
                tracks.mouseDrag(re);
                tracks.mouseUp(re);
                repaint(tracks);
                check(s.tracks[0].id == orig0, "Vertical drag restores track order");
            }
            // Multi-select tracks 0..3 via Shift+Click and batch-edit Source Properties to Condenser Mic.
            {
                auto findName = [&](int idx) {
                    auto it = std::find_if(tracks.panel.zones.begin(), tracks.panel.zones.end(),
                                           [&](const auto& z) { return z.action == A::Name && z.index == idx; });
                    check(it != tracks.panel.zones.end(), "Visible track name for multi-select");
                    return it->box;
                };
                Mouse sel;
                sel.button_id = visage::kMouseButtonLeft;
                Rect r0 = findName(0), r3 = findName(3);
                sel.position = {r0.x + 12, r0.y + 10};
                tracks.mouseDown(sel);
                tracks.mouseUp(sel);
                sel.modifiers = visage::kModifierShift;
                sel.position = {r3.x + 12, r3.y + 10};
                tracks.mouseDown(sel);
                tracks.mouseUp(sel);
                repaint(tracks);
                check(tracks.selectedTracks.size() == 4, "Shift+Click selects 4 tracks");
                // Right-click track 1 (keeps all 4 selected) -> Source properties...
                Mouse ctx;
                ctx.button_id = visage::kMouseButtonRight;
                ctx.position = {r0.x + 20, r0.y + 10};
                tracks.mouseDown(ctx);
                tracks.mouseUp(ctx);
                repaint(tracks);
                click(tracks.panel, A::SourceProps);
                repaint(tracks);
                check(tracks.sourceOverlay == ui::Tracks::SourceOverlay::Properties &&
                          tracks.sourceTargets.size() == 5,
                      "Batch Source Properties opens for all 4 tracks (5 channels incl. stereo Keys)");
                shot(tracks, "tracks-batch-props");
                auto condBtn = std::find_if(tracks.sourceControls.begin(), tracks.sourceControls.end(),
                                            [](const auto& ctrl) {
                                                return ctrl.field == ui::Stage::Field::Preset &&
                                                       ctrl.value == 1;
                                            });
                check(condBtn != tracks.sourceControls.end(), "Condenser preset button in Tracks popup");
                Mouse pickCond;
                pickCond.button_id = visage::kMouseButtonLeft;
                pickCond.position = {condBtn->box.x + condBtn->box.w * .5f,
                                     condBtn->box.y + condBtn->box.h * .5f};
                tracks.mouseDown(pickCond);
                tracks.mouseUp(pickCond);
                repaint(tracks);
                for (SourceId sid : tracks.sourceTargets) {
                    const auto& pr = stage.registry.sources.at(sid).properties;
                    check(pr.condenser && pr.requiresPhantom && pr.connector == Connector::Xlr,
                          "One-click batch Condenser Mic updates all selected tracks & stereo sides");
                }
                // Restore balanced line preset for remaining checks and close overlay.
                auto lineBtn = std::find_if(tracks.sourceControls.begin(), tracks.sourceControls.end(),
                                            [](const auto& ctrl) {
                                                return ctrl.field == ui::Stage::Field::Preset &&
                                                       ctrl.value == 2;
                                            });
                check(lineBtn != tracks.sourceControls.end(), "Balanced line preset button");
                pickCond.position = {lineBtn->box.x + lineBtn->box.w * .5f,
                                     lineBtn->box.y + lineBtn->box.h * .5f};
                tracks.mouseDown(pickCond);
                tracks.mouseUp(pickCond);
                tracks.keyPress(visage::KeyEvent(Key::Escape, 0, true));
                repaint(tracks);
                check(tracks.sourceOverlay == ui::Tracks::SourceOverlay::None,
                      "Escape closes Tracks Source Properties overlay");
                tracks.selectedTracks.clear();
                tracks.selected = -1;
                repaint(tracks);
            }
            headerClick(0, true);
            shot(tracks, "track-menu");
            click(tracks.panel, A::Color, 7);
            repaint(tracks);
            headerClick(0, false);
            check(tracks.receivesTextInput() && tracks.selectAll, "Double click rename and select");
            tracks.textInput("Café");
            tracks.keyPress(visage::KeyEvent(Key::Tab, 0, true));
            check(s.tracks.front().name == "Café" && tracks.editing == 1 && tracks.selectAll,
                  "UTF-8 rename and next row");
            tracks.textInput("Bass DI");
            tracks.keyPress(visage::KeyEvent(Key::Tab, visage::kModifierShift, true));
            tracks.textInput("Cancel");
            tracks.keyPress(visage::KeyEvent(Key::Escape, 0, true));
            check(s.tracks[1].name == "Bass DI" && s.tracks[0].name == "Café", "Previous row and cancel");
            repaint(*this);
            using Field = ui::Stage::Field;
            SourceId first{s.tracks[0].id, 0};
            auto& registry = stage.registry.sources;
            check(registry.at(first).name == "Café" && registry.at(first).color == 7,
                  "Track and tag agree");
            auto& layout = stage.layout;
            auto screen = [&](float x, float y) {
                return Point{width() / 2.f + (x - cam.x) * cam.z, height() / 2.f + (y - cam.y) * cam.z};
            };
            auto gesture = [&](Point startPoint, bool right = false, float dx = 0, float dy = 0) {
                Mouse e;
                e.position = startPoint;
                e.button_id = right ? visage::kMouseButtonRight : visage::kMouseButtonLeft;
                mouseDown(e);
                if (dx || dy) {
                    e.position.x += dx * cam.z;
                    e.position.y += dy * cam.z;
                    mouseDrag(e);
                }
                mouseUp(e);
                repaint(*this);
            };
            auto field = [&](Field f, int v = 0) {
                auto it =
                    std::find_if(stage.controls.begin(), stage.controls.end(),
                                 [&](const auto& item) { return item.field == f && item.value == v; });
                if (it == stage.controls.end())
                    throw std::runtime_error("Missing source control " + std::to_string(int(f)));
                auto box = it->box;
                gesture({box.x + box.w / 2, box.y + box.h / 2});
            };
            auto pos = [&](SourceId id) {
                auto p = layout.positions.at(id);
                return screen(layout.cloud.x + p.x + WorkspaceLayout::socketOffset.x,
                              layout.cloud.y + p.y + WorkspaceLayout::socketOffset.y);
            };
            preset(6, true);
            repaint(*this);
            gesture(pos(first), true);
            check(stage.popup == ui::Stage::Popup::Properties, "Source properties");
            field(Field::Preset, 1);
            check(registry.at(first).properties.condenser &&
                      registry.at(first).properties.connector == Connector::Xlr &&
                      registry.at(first).properties.requiresPhantom,
                  "Condenser preset");
            shot(*this, "properties");
            field(Field::Pick);
            shot(*this, "icon-picker");
            field(Field::IconChoice, int(Icon::Acoustic));
            check(registry.at(first).illustration() == Icon::Acoustic &&
                      registry.at(first).properties.condenser,
                  "Independent icon selector");
            field(Field::Pick);
            field(Field::IconChoice, 0);
            check(registry.at(first).illustration() == Icon::Condenser, "Restore automatic icon");
            field(Field::Mic, 0);
            check(!registry.at(first).properties.requiresPhantom, "Dynamic mic clears +48V requirement");
            field(Field::Signal, 3);
            field(Field::Connector, 2);
            field(Field::Phantom, 1);
            check(registry.at(first).properties.requiresPhantom, "Manual +48V toggle for custom source");
            field(Field::Phantom, 0);
            field(Field::Level);
            field(Field::Step, 1);
            auto& props = registry.at(first).properties;
            check(!props.balanced && !props.condenser && !props.requiresPhantom &&
                      props.signal == Signal::Custom && props.dbu == -27,
                  "Individual source settings");
            // Change playback source color from Source Cloud -> linked Track color updates automatically.
            field(Field::ColorChoice, 4);
            check(s.tracks[0].color == 4 && registry.at(first).color == 4,
                  "Changing playback source color from Source Cloud updates linked track color");
            field(Field::ColorChoice, 7);
            field(Field::Close);
            // Hide & disable a live source, verify Hidden (1) drawer appears and restores it cleanly.
            {
                SourceId liveHide{0, 2};
                gesture(pos(liveHide), true);
                check(stage.popup == ui::Stage::Popup::Properties, "Open live source properties");
                field(Field::HideSource);
                check(stage.registry.sources.at(liveHide).hidden && stage.registry.hiddenCount() == 1 &&
                          !layout.positions.contains(liveHide),
                      "Hide & disable removes source from cloud and increments hiddenCount");
                auto hBtn = screen(layout.cloud.x + layout.cloud.w - 150.f, layout.cloud.y + 12.f);
                gesture(hBtn);
                check(stage.popup == ui::Stage::Popup::Hidden, "Hidden (N) button opens hidden drawer");
                shot(*this, "cloud-hidden-drawer");
                field(Field::ShowSource, 0);
                check(!stage.registry.sources.at(liveHide).hidden && stage.registry.hiddenCount() == 0 &&
                          layout.positions.contains(liveHide),
                      "Show button in Hidden drawer restores source to Source Cloud");
            }
            float oldX = layout.positions.at(first).x;
            gesture(pos(first), false, 440, 0);
            check(std::abs(layout.positions.at(first).x - oldX - 440) < .01f,
                  "Move one source at cloud zoom");
            for (int i : {0, 2, 1}) {
                gesture(screen(layout.cloud.x + layout.cloud.w - 60, layout.cloud.y + 12));
                field(Field::Order, i);
                check(stage.popup == ui::Stage::Popup::None, "Arrange " + std::to_string(i));
            }
            preset(5, true);
            repaint(*this);
            auto initial = layout.cloud;
            float localX = layout.positions.at(first).x;
            gesture(screen(initial.x + 80, initial.y + 12), false, -64, 6);
            check(std::abs(layout.cloud.x - initial.x + 64) < .01f &&
                      layout.positions.at(first).x == localX && !layout.desk.x,
                  "Cloud drag preserves internal layout");
            gesture(screen(-kit.theme.wood / 2, board.h / 2), false, 48, 7);
            check(std::abs(layout.desk.x - 48) < .01f && std::abs(layout.desk.y - 7) < .01f,
                  "Wooden cheek drag");
            auto mute = std::find_if(board.items.begin(), board.items.end(),
                                     [](const Item& i) { return i.id == "ch1.mute"; });
            if (mute == board.items.end())
                throw std::runtime_error("Missing mute");
            float wasMuted = controls.at(mute->id);
            auto b = mute->box;
            gesture(screen(layout.desk.x + b.x + b.w / 2, layout.desk.y + b.y + b.h / 2));
            check(controls.at(mute->id) != wasMuted, "Moved console hit alignment");
            gesture(screen(layout.desk.x + board.w * .5f, layout.desk.y - 19), false, 8, 4);
            check(std::abs(layout.desk.x - 56) < .01f, "Grab tab");
            bool playing = s.playing;
            keyPress(visage::KeyEvent(Key::Space, visage::kModifierRegCtrl, true));
            keyRelease(visage::KeyEvent(Key::Space, 0, false));
            check(s.playing == playing, "Ctrl Space does not start playback");
            float x0 = cam.x;
            keyPress(visage::KeyEvent(Key::Space, visage::kModifierRegCtrl, true));
            gesture(pos(first), false, 11, 0);
            keyRelease(visage::KeyEvent(Key::Space, 0, false));
            check(std::abs(target.x - x0 + 11) < .01f && cam.x == x0 && s.playing == playing,
                  "Ctrl Space pans over sources");
            preset(5, true);
            auto jack = [&](string key) {
                for (auto& item : board.items)
                    if (item.id == key)
                        return screen(layout.desk.x + item.box.x + item.box.w * .5f,
                                      layout.desk.y + item.box.y + item.box.h * .5f);
                throw std::runtime_error("Missing test socket");
            };
            check(stage.bay.cables.empty(), "Workspace starts unpatched");
            {
                const auto pair = board.linkedFaders.front();
                const auto& a = board.items[pair.left];
                const auto& b2 = board.items[pair.right];
                const float oldL = controls.at(a.id), oldR = controls.at(b2.id);
                controls[a.id] = .4f;
                controls[b2.id] = .55f;
                const float cx = layout.desk.x + (a.box.x + a.box.w + b2.box.x) * .5f;
                const float cy = layout.desk.y + a.box.y + .525f * a.box.h;
                cam = target = {cx, cy, 4.5f};
                Mouse move;
                move.position = screen(cx, cy);
                mouseMove(move);
                check(linkCursor, "Link cursor in the gap between split subgroup faders");
                shot(*this, "linked-faders");
                move.position.x += kit.theme.subFaderGap * .5f * cam.z + .5f;
                mouseMove(move);
                check(linkCursor, "Link target includes a narrow margin beyond the visible gap");
                gesture(move.position, false, 0, -.2f * a.box.h);
                check(std::abs(controls[a.id] - .6f) < .001f &&
                          std::abs(controls[b2.id] - .75f) < .001f && linked < 0,
                      "Paired drag preserves the split and releases together");
                gesture(screen(cx, cy - .2f * a.box.h), false, 0, -a.box.h);
                check(std::abs(controls[a.id] - .85f) < .001f && controls[b2.id] == 1.f,
                      "Paired drag stops when the first fader reaches its limit");
                Mouse resetPair;
                resetPair.button_id = visage::kMouseButtonLeft;
                resetPair.position = screen(cx, layout.desk.y + a.box.y + .075f * a.box.h);
                resetPair.repeat_click_count = 2;
                mouseDown(resetPair);
                check(controls.at(a.id) == unity && controls.at(b2.id) == unity &&
                          dragged < 0 && linked < 0,
                      "Double-clicking the link resets both split faders to 0 dB without dragging");
                mouseUp(resetPair);
                tipUntil = 0;
                controls[a.id] = oldL;
                controls[b2.id] = oldR;
                preset(5, true);
                updateCursor();
            }
            {
                const auto sel = controls["fx.select"];
                controls["fx.select"] = .6f;
                preset(4, true);
                repaint(*this);
                gesture(jack("fx.help"));
                check(fxGuide, "Effects manual opens on the question mark");
                shot(*this, "fx-help");
                keyPress(visage::KeyEvent(Key::Escape, 0, true));
                check(!fxGuide, "Escape closes the effects manual");
                controls["fx.select"] = sel;
                preset(5, true);
                repaint(*this);
            }
            SourceId one{0, 0}, two{0, 1};
            gesture(pos(one));
            gesture(jack("ch1.xlr"));
            check(stage.bay.at("ch1.xlr") == one, "Click source then input");
            check(stage.trace.find("CH 1") != string::npos, "Trace hovered cable");
            gesture(jack("ch1.xlr"));
            gesture(jack("ch2.xlr"));
            check(stage.bay.at("ch2.xlr") == one && stage.bay.cables.size() == 1, "Reposition plug");
            gesture(pos(one));
            gesture(pos(two));
            check(stage.bay.at("ch2.xlr") == two, "Reposition source");
            gesture(pos(one));
            gesture(jack("ch2.xlr"));
            check(stage.popup == ui::Stage::Popup::Confirm && stage.bay.at("ch2.xlr") == two,
                  "Occupied input prompts");
            keyPress(visage::KeyEvent(Key::Escape, 0, true));
            check(stage.bay.at("ch2.xlr") == two && !stage.held, "Keep occupied patch on cancel");
            gesture(jack("ch2.xlr"));
            gesture(jack("ch1.line"));
            check(stage.popup == ui::Stage::Popup::Confirm && !stage.warning.empty(),
                  "Mismatched input prompts");
            shot(*this, "confirm");
            keyPress(visage::KeyEvent(Key::Escape, 0, true));
            check(stage.bay.at("ch2.xlr") == two, "Restore original on Escape");
            gesture(jack("ch1.line"));
            gesture(pos(one));
            gesture({stage.accept.x + 15, stage.accept.y + 10});
            check(stage.bay.at("ch1.line") == one, "Reverse patch and accept warning");
            gesture(pos(one));
            gesture({40, 250});
            check(!stage.bay.cables.contains(one), "Click away disconnects");
            {
                auto& pTwo = stage.registry.sources.at(two).properties;
                pTwo = presets[4];
                pTwo.connector = Connector::Xlr;
                pTwo.balanced = true;
                pTwo.requiresPhantom = true;
                controls["ch2.mic"] = 1;
                controls["ch2.phantom"] = 0;
                stage.mouse = pos(two);
                hoverUntil = now() + 3;
                repaint(*this);
                check(stage.trace.find("+48V off") != string::npos,
                      "Trace warns when requiresPhantom has +48V off");
                pTwo.balanced = false;
                repaint(*this);
                check(stage.trace.find("+48V needs balanced XLR") != string::npos,
                      "Trace warns when requiresPhantom is unbalanced");
                pTwo = presets[0];
                stage.mouse = {-1, -1};
                hoverUntil = 0;
            }
            auto options = [&] {
                auto tab = WorkspaceLayout::optionsTab(board.w, board.h);
                gesture(screen(layout.desk.x + tab.x + tab.w / 2, layout.desk.y + tab.y + tab.h / 2));
                check(stage.popup == ui::Stage::Popup::Console, "Open console options");
            };
            noticeUntil = tipUntil = 0;
            {
                const auto tab = boardNameTabScreen();
                const auto beforeRename = currentSessionFingerprint();
                stage.mouse = screen(layout.desk.x + board.pitch * .5f,
                                     layout.desk.y + board.tape.y + board.tape.h * .5f);
                check(updateCursor() == visage::MouseCursor::IBeam, "Text cursor on editable strip tape");
                stage.mouse = {tab.x + tab.w * .5f, tab.y + tab.h * .5f};
                check(updateCursor() == visage::MouseCursor::IBeam, "Text cursor on console name tab");
                gesture(stage.mouse);
                check(boardNameEditing, "Name tab starts a rename");
                textInput("FOH");
                keyPress(visage::KeyEvent(Key::Return, 0, true));
                check(shell.console.displayName == "FOH" && beforeRename != currentSessionFingerprint(),
                      "Name change updates the session");
                options();
                field(Field::RenameBoard);
                check(boardNameEditing, "Options edits the same console name");
                textInput("Café");
                shot(*this, "console-rename");
                keyPress(visage::KeyEvent(Key::Escape, 0, true));
                check(shell.console.displayName == "FOH", "Escape cancels a rename");
                options();
                field(Field::RenameBoard);
                keyPress(visage::KeyEvent(Key::Backspace, 0, true));
                keyPress(visage::KeyEvent(Key::Return, 0, true));
                check(shell.console.displayName == kDefaultBoardName && beforeRename == currentSessionFingerprint(),
                      "Empty name restores the numbered default");
                noticeUntil = tipUntil = 0;
            }
            options();
            shot(*this, "options");
            field(Field::Group, 2 * int(GroupSet::InheritNames));
            check(paint.names.at("ch2") == "Live 2" && !paint.names.contains("ch3"),
                  "Inherit source names populates patched scribble strips and leaves unpatched unchanged");
            {
                // Capture a zoomed scribble-strip view showing 2-line wrapping, FOH abbreviation, and stereo merge.
                auto savedNames = paint.names;
                paint.names["ch1"] = formatScribbleStripName("Acoustic Guitar");
                paint.names["ch2"] = formatScribbleStripName("Background Vocals 1");
                paint.names["ch3"] = formatScribbleStripName("Keys");
                paint.names["ch4"] = formatScribbleStripName("Overhead Left Condenser");
                auto savedCam = cam;
                cam.frame({layout.desk.x - 4, layout.desk.y + board.bed - 26, board.pitch * 4.5f, 84},
                          float(width()), float(height()));
                target = cam;
                shot(*this, "scribble-2line-closeup");
                cam = target = savedCam;
                paint.names = std::move(savedNames);
            }
            shot(*this, "inherit-names");
            options();
            field(Field::Set, 1);
            shot(*this, "levels");
            field(Field::Group, int(GroupSet::Inputs) * 2 + 1);
            check(controls.at("ch1.level") == unity, "Input faders at unity");
            options();
            field(Field::Group, 2 * int(GroupSet::Disconnect));
            choose("cancel");
            check(!stage.bay.cables.empty(), "Cancel disconnection");
            options();
            field(Field::Group, 2 * int(GroupSet::Reset));
            choose("accept");
            check(controls.at("ch1.level") == 0 && !stage.bay.cables.empty(), "Reset preserves patch");
            controls.at("ch1.level") = unity;
            options();
            field(Field::Group, 2 * int(GroupSet::Disconnect));
            choose("accept");
            check(stage.bay.cables.empty() && controls.at("ch1.level") == unity,
                  "Disconnect preserves faders");
            auto r = layout.cloud;
            gesture(screen(r.x + 2, r.y + 28), false, 158, 50);
            check(stage.selection.size() == 2, "Marquee select two sources");
            auto second = *stage.selection.rbegin();
            // Batch-edit selected sources in Source Cloud via right-click.
            gesture(pos(first), true);
            check(stage.popup == ui::Stage::Popup::Properties && stage.propertyTargets.size() == 2,
                  "Source Cloud multi-select right-click opens batch Source Properties");
            shot(*this, "cloud-batch-props");
            field(Field::Preset, 1);
            check(registry.at(first).properties.condenser && registry.at(second).properties.condenser &&
                      registry.at(first).properties.requiresPhantom &&
                      registry.at(second).properties.requiresPhantom,
                  "Source Cloud batch edit applies Condenser mic to all selected sources at once");
            field(Field::Preset, 2);
            field(Field::Close);
            auto otherX = layout.positions.at(second).x;
            auto dragOrigin = layout.positions.at(first);
            gesture(pos(first), false, 14, 0);
            check(std::abs(layout.positions.at(second).x - otherX - 14) < .01f && second != first,
                  "Move selection together");
            check(layout.positions.at(first).x > dragOrigin.x + 13 &&
                      layout.positions.at(first).x < dragOrigin.x + 15 && !layout.automatic,
                  "Group drag switches to manual");
            gesture(screen(r.x + r.w - 3, r.y + r.h - 3), false, 70, 30);
            check(layout.cloud.w > r.w + 69 && layout.cloud.h > r.h + 29, "Cloud resize");
            layout.arrange(stage.registry, Arrangement::Type);
            stage.selection.clear();
            headerClick(0, true);
            click(tracks.panel, A::Delete);
            repaint(*this);
            check(!registry.contains(first) && registry.size() == 15, "Remove source with track");
            keyPress(visage::KeyEvent(Key::F2, 0, true));
            choose("live+");
            choose("accept");
            check(stage.live == 11 && registry.size() == 16, "Change live count");
            Track stereo;
            stereo.name = "Piano";
            stereo.channels = 2;
            s.append({stereo});
            repaint(*this);
            SourceId left{s.tracks.front().id, 0}, right{left.track, 1};
            float beforeX = layout.positions.at(left).x;
            gesture(pos(right), false, 112, 0);
            check(layout.positions.at(left).x == beforeX &&
                      layout.positions.at(right).x > beforeX + 100 && registry.size() == 13,
                  "Independent stereo track connectors");
            {
                auto modClick = [&](Point pt, int mods, int repeats = 1, bool right = false) {
                    Mouse e;
                    e.position = pt;
                    e.button_id = right ? visage::kMouseButtonRight : visage::kMouseButtonLeft;
                    e.modifiers = mods;
                    e.repeat_click_count = repeats;
                    mouseDown(e);
                    mouseUp(e);
                    repaint(*this);
                };
                preset(5, true);
                repaint(*this);
                check(audition == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
                          paint.audition == audition,
                      "Default audition is MAIN L/R");
                modClick(jack("phones.jack"), visage::kModifierRegCtrl, 1);
                check(audition == AuditionTarget{AuditionBus::Phones, AuditionLegs::Stereo} &&
                          notice == "Auditioning PHONES",
                      "Ctrl+Click selects PHONES");
                shot(*this, "audition-phones");
                modClick(jack("phones.jack"), visage::kModifierRegCtrl, 2);
                check(audition == AuditionTarget{AuditionBus::None, AuditionLegs::Stereo} &&
                          notice == "Auditioning off",
                      "Double-Click on non-stereo PHONES toggles off without mono leg");
                cam.frame({layout.desk.x + board.master - 8, layout.desk.y - 8,
                           board.w - board.master + 95, 118},
                          float(width()), float(height()));
                target = cam;
                repaint(*this);
                modClick(jack("main.l"), visage::kModifierRegCtrl, 1);
                check(audition == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
                          notice == "Auditioning MAIN L/R",
                      "Ctrl+Click selects MAIN L/R");
                const auto transportStatus = shell.audioInfoLine();
                Mouse mv;
                mv.position = jack("main.l");
                mouseMove(mv);
                check(tip.find("MAIN L") != string::npos &&
                          tip.find("Ctrl+Click to audition") != string::npos &&
                          tip.find("Ctrl+Double-Click for mono leg") != string::npos,
                      "Output socket hover tip");
                modClick(jack("main.l"), visage::kModifierRegCtrl, 1);
                check(audition == AuditionTarget{AuditionBus::None, AuditionLegs::Stereo} &&
                          paint.audition == audition && notice == "Auditioning off",
                      "Ctrl+Click toggles active audition off");
                modClick(jack("subA.l"), visage::kModifierRegCtrl, 1);
                check(audition == AuditionTarget{AuditionBus::SubA, AuditionLegs::Stereo} &&
                          paint.audition == audition && notice == "Auditioning SUB 1-2",
                      "Ctrl+Click selects stereo subgroup pair");
                check(transportStatus == shell.audioInfoLine() &&
                          transportStatus.find("MAIN") == string::npos,
                      "Transport status stays independent of the auditioned output");
                modClick(jack("main.r"), visage::kModifierRegCtrl, 2);
                check(audition == AuditionTarget{AuditionBus::Main, AuditionLegs::RightOnly} &&
                          paint.audition == audition && notice == "Auditioning MAIN R (Mono)",
                      "Ctrl+Double-Click selects right mono leg");
                modClick(jack("main.l"), visage::kModifierRegCtrl, 1);
                noticeUntil = tipUntil = 0;
                modClick(jack("main.r"), 0, 1, true);
                check(stage.popup == ui::Stage::Popup::Audition && stage.auditionSocket == "main.r",
                      "Right-click opens output audition menu");
                shot(*this, "audition-menu");
                shot(*this, "audition-jacks");
                field(Field::AuditionChoice, 1);
                shot(*this, "audition-mono");
                check(audition == AuditionTarget{AuditionBus::Main, AuditionLegs::LeftOnly} &&
                          stage.popup == ui::Stage::Popup::None &&
                          notice == "Auditioning MAIN L (Mono)",
                      "Audition menu selects left mono leg");
                setAudition({AuditionBus::Room, AuditionLegs::Stereo});
                const float previousPfl = controls.at("ch3.pfl");
                controls.at("ch3.pfl") = 1;
                noticeUntil = tipUntil = 0;
                shot(*this, "audition-pfl");
                controls.at("ch3.pfl") = previousPfl;
                modClick(jack("aux4.out"), 0, 1, true);
                check(stage.popup == ui::Stage::Popup::Audition, "Open non-stereo audition menu");
                field(Field::AuditionChoice, 0);
                check(audition == AuditionTarget{AuditionBus::Aux4, AuditionLegs::Stereo} &&
                          notice == "Auditioning AUX 4",
                      "Audition menu selects AUX 4");
                keyPress(visage::KeyEvent(Key::F2, 0, true));
                choose("aux-");
                choose("aux-");
                choose("accept");
                check(audition == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
                          paint.audition == audition,
                      "Topology change reconciles removed audition bus");
                keyPress(visage::KeyEvent(Key::F2, 0, true));
                choose("aux+");
                choose("aux+");
                choose("accept");
                setAudition({AuditionBus::Main, AuditionLegs::Stereo});
                noticeUntil = tipUntil = 0;
            }
            {
                preset(5, true);
                repaint(*this);
                auto assertTransportLayout = [&](const string& tag) {
                    check(shell.meterRect.w > 120.f && shell.outButtonRect.w > 0,
                          tag + ": Unified meter and output button bounds present");
                    check(std::none_of(shell.panel.zones.begin(), shell.panel.zones.end(),
                                       [](const auto& z) { return z.action == A::Seek; }),
                          tag + ": No track seeker in transport bar");
                    check(shell.barRect.x >= 0 && shell.barRect.x + shell.barRect.w <= width(),
                          tag + ": Transport bar fits window");
                    auto findZone = [&](A act) -> const ui::Hit* {
                        for (const auto& z : shell.panel.zones)
                            if (z.action == act)
                                return &z;
                        return nullptr;
                    };
                    const auto* tracksBtn = findZone(A::Tracks);
                    const auto* collapseBtn = findZone(A::Collapse);
                    const auto* stopBtn = findZone(A::Stop);
                    const auto* outBtn = findZone(A::OutputPopup);
                    check(tracksBtn && collapseBtn && stopBtn && outBtn,
                          tag + ": Transport controls present");
                    check(stopBtn->box.x + stopBtn->box.w <= shell.displayRect.x &&
                              shell.displayRect.x + shell.displayRect.w <= outBtn->box.x &&
                              outBtn->box.x + outBtn->box.w <= tracksBtn->box.x &&
                              tracksBtn->box.x + tracksBtn->box.w <= collapseBtn->box.x &&
                              collapseBtn->box.x + collapseBtn->box.w <= width(),
                          tag + ": Display, Output button, Tracks, and Collapse non-overlapping");
                };
                assertTransportLayout("1080p");
                check(std::abs(shell.meterRect.w - 56.f - 161.f * .64f) <= .5f,
                      "Full transport shortens the 161-unit level bars by a further 20 percent");
                shell.phase = 1.25;
                shell.outPeakL = 0.90f;
                shell.outPeakR = 0.56f;
                shell.limiting = true;
                shell.limHoldUntil = shell.phase + 0.15;
                shell.clipped = true;
                click(shell.panel, A::OutputPopup);
                repaint(*this);
                check(shell.outputPopupOpen && shell.outputPopupRect.w > 0 &&
                          shell.outSliderRect.w > 0,
                      "Output volume button opens volume popover");
                shot(*this, "transport-output");
                click(shell.panel, A::OutputVolume, -1, 88.f);
                repaint(*this);
                check(shell.outGainDb > 0.f && audioSettings.outputGainDb == shell.outGainDb,
                      "Output volume popover drag increases gain");
                click(shell.panel, A::OutputVolume, -1, -48.f);
                repaint(*this);
                check(shell.outGainDb < 0.f && audioSettings.outputGainDb == shell.outGainDb,
                      "Output volume popover drag decreases gain");
                {
                    auto sliderBox = shell.outSliderRect;
                    Mouse dbl;
                    dbl.button_id = visage::kMouseButtonLeft;
                    dbl.repeat_click_count = 2;
                    dbl.position = {sliderBox.x + sliderBox.w * 0.5f,
                                    sliderBox.y + sliderBox.h * 0.5f};
                    mouseDown(dbl);
                    mouseUp(dbl);
                    repaint(*this);
                }
                check(std::abs(shell.outGainDb) < 0.001f && audioSettings.outputGainDb == 0.f,
                      "Output volume double-click resets to 0 dB");
                click(shell.panel, A::ToggleLimiter);
                repaint(*this);
                check(!shell.limiterEnabled && !audioSettings.limiterEnabled &&
                          !shell.isLimitingActive(),
                      "Output popover toggles limiter off");
                click(shell.panel, A::ToggleLimiter);
                repaint(*this);
                check(shell.limiterEnabled && audioSettings.limiterEnabled &&
                          !shell.isLimitingActive(),
                      "Output popover toggles limiter back on");
                click(shell.panel, A::ClearClip);
                repaint(*this);
                check(!shell.clipped, "Output popover clears clipped");
                click(shell.panel, A::OutputPopup);
                repaint(*this);
                check(!shell.outputPopupOpen, "Clicking output button again closes popover");
                shell.clipped = true;
                repaint(*this);
                click(shell.panel, A::ClearClip);
                repaint(*this);
                check(!shell.clipped, "Clicking CLIP LED on unified meter clears clipped");
                {
                    Mouse rc;
                    rc.button_id = visage::kMouseButtonRight;
                    rc.position = {shell.meterRect.x + shell.meterRect.w * 0.5f,
                                   shell.meterRect.y + shell.meterRect.h * 0.5f};
                    mouseDown(rc);
                    mouseUp(rc);
                    repaint(*this);
                }
                check(shell.outputPopupOpen, "Right-clicking unified meter opens output popover");
                click(shell.panel, A::OutputVolume, -1, 88.f);
                repaint(*this);
                check(shell.outGainDb > 0.f, "Adjust output gain before menu reset");
                click(shell.panel, A::ResetOutputVolume);
                repaint(*this);
                check(std::abs(shell.outGainDb) < 0.001f, "Output popover resets volume to 0 dB");
                click(shell.panel, A::AudioSettings);
                repaint(*this);
                check(showAudioSettings && !shell.outputPopupOpen,
                      "Output popover opens Audio Settings modal");
                shot(*this, "audio-settings");
                auto clickModalBtn = [&](const string& id) {
                    auto it = std::find_if(buttons.rbegin(), buttons.rend(),
                                           [&](const auto& pair) { return pair.second == id; });
                    if (it == buttons.rend())
                        throw std::runtime_error("Missing Audio Settings button " + id);
                    Mouse e;
                    e.button_id = visage::kMouseButtonLeft;
                    e.position = {it->first.x + it->first.w * 0.5f, it->first.y + it->first.h * 0.5f};
                    mouseDown(e);
                    mouseUp(e);
                    repaint(*this);
                };
                clickModalBtn("audio:open:buf");
                check(audioDropdown == AudioDropdown::Buffer, "Buffer dropdown opens");
                clickModalBtn("audio:buf:512");
                check(audioSettings.bufferSize == 512 && audioDropdown == AudioDropdown::None,
                      "Audio Settings changes buffer size via dropdown");
                clickModalBtn("audio:open:rate");
                check(audioDropdown == AudioDropdown::Rate, "Sample rate dropdown opens");
                clickModalBtn("audio:rate:44100");
                check(audioSettings.sampleRate == 44100 && shell.audioSampleRate == 44100,
                      "Audio Settings changes sample rate via dropdown");
                clickModalBtn("audio:open:rate");
                clickModalBtn("audio:rate:48000");
                clickModalBtn("audio:testtone");
                check(audioEngine.testToneEnabled(), "Test Audio Play starts test tone");
                clickModalBtn("audio:limiter");
                check(!audioSettings.limiterEnabled && !shell.limiterEnabled,
                      "Audio Settings toggles Safety Limiter");
                clickModalBtn("audio:limiter");
                clickModalBtn("audio:open:buf");
                clickModalBtn("audio:buf:256");
                // Regression FE-02: Audio Settings dropdown must scroll when >6 devices exist (e.g. Yamaha ASIO).
                {
                    auto savedDevices = cachedAudioDevices;
                    auto savedDevId = audioSettings.deviceId;
                    auto savedDriver = audioSettings.driver;
                    audioSettings.driver = "ASIO";
                    audioSettings.deviceId.clear();
                    cachedAudioDevices = {
                        {"asio-0", "ASIO4ALL v2", false},
                        {"asio-1", "Audient USB Audio ASIO", false},
                        {"asio-2", "Behringer USB ASIO", false},
                        {"asio-3", "FL Studio ASIO", false},
                        {"asio-4", "Focusrite USB ASIO", false},
                        {"asio-5", "Generic Low Latency ASIO", false},
                        {"asio-6", "MOTU M Series ASIO", false},
                        {"asio-7", "Realtek ASIO", false},
                        {"asio-8", "SSL USB ASIO", false},
                        {"yamaha-asio", "Yamaha Steinberg USB ASIO", false},
                    };
                    audioDropdown = AudioDropdown::Device;
                    audioDropdownScroll = 0;
                    repaint(*this);
                    check(audioDropdownTotal == 10 && audioDropdownRect.h > 0.f,
                          "Audio Device dropdown reports all 10 ASIO devices");
                    const bool initiallyVisible = std::any_of(
                        buttons.begin(), buttons.end(),
                        [](const auto& b) { return b.second == "audio:dev:yamaha-asio"; });
                    check(!initiallyVisible,
                          "10th device (Yamaha Steinberg USB ASIO) starts below 6-row fold");
                    for (int step = 0; step < 5; ++step) {
                        Mouse wh;
                        wh.position = {audioDropdownRect.x + audioDropdownRect.w * .5f,
                                       audioDropdownRect.y + audioDropdownRect.h * .5f};
                        wh.wheel_delta_y = -1.f;
                        mouseWheel(wh);
                        repaint(*this);
                    }
                    check(audioDropdownScroll == 4,
                          "Mouse wheel scrolls Audio Device dropdown to bottom (offset 4)");
                    shot(*this, "audio-settings-asio-scroll");
                    clickModalBtn("audio:dev:yamaha-asio");
                    check(audioSettings.deviceId == "yamaha-asio" &&
                              audioDropdown == AudioDropdown::None,
                          "Scrolling Audio Device dropdown allows selecting Yamaha Steinberg USB ASIO");
                    cachedAudioDevices = std::move(savedDevices);
                    audioSettings.deviceId = savedDevId;
                    audioSettings.driver = savedDriver;
                    repaint(*this);
                }
                keyPress(visage::KeyEvent(Key::Escape, 0, true));
                repaint(*this);
                check(!showAudioSettings && !audioEngine.testToneEnabled(),
                      "Escape closes Audio Settings modal and stops Test Audio");
                check(!audioEngine.status().running,
                      "Headless review never opens OS audio device");
                {
                    const bool wasDemo = s.demo, wasPlaying = s.playing, wasPaused = s.paused;
                    const double heldCursor = s.cursor;
                    s.demo = false;
                    s.playing = true;
                    holdForOutput(83.);
                    tracks.keyPress(visage::KeyEvent(Key::Space, 0, true));
                    repaint(*this);
                    check(showAudioSettings && !s.playing && s.paused && s.cursor == 83.,
                          "Offline Tracks playback opens Audio Settings at the held cursor");
                    check(std::none_of(buttons.begin(), buttons.end(), [](const auto& b) {
                              return b.second == "audio:testtone";
                          }), "Offline output cannot start a test tone");
                    shot(*this, "audio-offline");
                    keyPress(visage::KeyEvent(Key::Down, 0, true));
                    repaint(*this);
                    check(audioDropdown == AudioDropdown::Device && deviceFocus == 0 && !s.playing,
                          "Keyboard opens output choices without starting playback");
                    keyPress(visage::KeyEvent(Key::Escape, 0, true));
                    check(showAudioSettings && shell.outputOffline && !s.playing,
                          "Cancelling output selection stays offline");
                    closeAudioSettings();
                    ui::Shell demoShell;
                    demoShell.outputOffline = true;
                    demoShell.session = Session::example();
                    demoShell.transport(A::Play);
                    check(demoShell.session.playing, "Silent demo remains available offline");
                    s.demo = wasDemo;
                    s.playing = wasPlaying;
                    s.paused = wasPaused;
                    s.cursor = heldCursor;
                    shell.outputOffline = false;
                    noticeUntil = 0;
                }
                // Regression HIGH-05: Reset board zeroes faders while preserving aux/fx master sendUnity.
                {
                    controls["ch1.level"] = unity;
                    controls["main.level"] = unity;
                    controls["aux1.level"] = 0.2f;
                    controls["fx.level"] = 0.2f;
                    keyPress(visage::KeyEvent(Key::R, 0, true));
                    check(confirm && !clearConnections, "R opens Reset board confirmation");
                    keyPress(visage::KeyEvent(Key::Return, 0, true));
                    check(!confirm && controls.at("ch1.level") == 0.f &&
                              controls.at("main.level") == 0.f &&
                              std::abs(controls.at("aux1.level") - sendUnity) < 1e-4f &&
                              std::abs(controls.at("fx.level") - sendUnity) < 1e-4f,
                          "Reset board zeroes faders while keeping AUX/FX masters at sendUnity");
                    controls = board.defaults();
                }
                // Regression FE-03: Source Properties popup fits inside short 760x400 Tracks window.
                {
                    tracks.setWindowless(760, 400);
                    tracks.selectedTracks = {0};
                    tracks.selected = 0;
                    tracks.openSourcePropertiesForSelected({200.f, 120.f});
                    repaint(tracks);
                    check(tracks.sourceOverlay == ui::Tracks::SourceOverlay::Properties &&
                              tracks.sourceMenuRect.y >= 34.f &&
                              tracks.sourceMenuRect.y + tracks.sourceMenuRect.h <= 400.f,
                          "Source Properties popup compacts cleanly to fit 760x400 Tracks window");
                    tracks.sourceOverlay = ui::Tracks::SourceOverlay::None;
                    tracks.setWindowless(1440, 860);
                }
                // Regression FE-05: Hidden (N) drawer scrolls cleanly when >9 sources are hidden.
                {
                    int hiddenNow = 0;
                    for (auto& [_, src] : stage.registry.sources) {
                        if (hiddenNow < 12) {
                            src.hidden = true;
                            ++hiddenNow;
                        }
                    }
                    stage.layout.sync(stage.registry);
                    stage.popup = ui::Stage::Popup::Hidden;
                    stage.hiddenScroll = 0;
                    stage.menuPoint = {400.f, 200.f};
                    repaint(*this);
                    Mouse wh;
                    wh.position = {stage.menu.x + stage.menu.w * .5f,
                                   stage.menu.y + stage.menu.h * .5f};
                    wh.wheel_delta_y = -1.f;
                    mouseWheel(wh);
                    mouseWheel(wh);
                    repaint(*this);
                    check(stage.hiddenScroll == 2,
                          "Mouse wheel scrolls Hidden (12) drawer cleanly");
                    for (auto& [_, src] : stage.registry.sources)
                        src.hidden = false;
                    stage.dismiss();
                    stage.layout.sync(stage.registry);
                    repaint(*this);
                }
                shell.outPeakL = shell.outPeakR = 0.f;
                shell.limiting = false;
                shell.limHoldUntil = 0;
                shell.clipped = false;
                noticeUntil = tipUntil = 0;
            }
            for (int j = 0; j < stage.live && j < int(board.strips.size()); ++j)
                stage.bay.connect({{0, unsigned(j)}, board.strips[j].id + ".xlr"}, stage.registry, board,
                                  true);
            constexpr int stageFrames = 60;
            preset(5, true);
            fixedTime = false;
            double stageStart = now();
            for (int i = 0; i < stageFrames; ++i) {
                stage.mouse = pos(left);
                repaint(*this);
            }
            takeScreenshot();
            report << "Workspace with cloud and 11 cables " << stageFrames / (now() - stageStart)
                   << " fps incl. final readback" << std::endl;
            fixedTime = true;
            setWindowless(720, 520);
            preset(5, true);
            shell.outPeakL = 0.85f;
            shell.outPeakR = 0.45f;
            shell.limiting = true;
            shell.limHoldUntil = 9999.0;
            shell.clipped = true;
            repaint(*this);
            check(shell.meterRect.w > 120.f && shell.outButtonRect.w > 0 &&
                      shell.barRect.x >= 0 && shell.barRect.x + shell.barRect.w <= width(),
                  "Unified transport fits minimum window");
            check(std::abs(shell.meterRect.w - 56.f - 153.f * .64f) <= .5f,
                  "Minimum window shortens the 153-unit level bars by a further 20 percent");
            {
                auto findZone = [&](A act) -> const ui::Hit* {
                    for (const auto& z : shell.panel.zones)
                        if (z.action == act)
                            return &z;
                    return nullptr;
                };
                const auto* tracksBtn = findZone(A::Tracks);
                const auto* collapseBtn = findZone(A::Collapse);
                const auto* stopBtn = findZone(A::Stop);
                const auto* outBtn = findZone(A::OutputPopup);
                check(tracksBtn && collapseBtn && stopBtn && outBtn &&
                          stopBtn->box.x + stopBtn->box.w <= shell.displayRect.x &&
                          shell.displayRect.x + shell.displayRect.w <= outBtn->box.x &&
                          outBtn->box.x + outBtn->box.w <= tracksBtn->box.x &&
                          tracksBtn->box.x + tracksBtn->box.w <= collapseBtn->box.x &&
                          collapseBtn->box.x + collapseBtn->box.w <= width(),
                      "Transport controls non-overlapping at 720x520");
            }
            shot(*this, "small-transport");
            flash("SUB 1 L at −3 dB   /   SUB 2 R at −6 dB");
            shot(*this, "small-readout");
            noticeUntil = 0;
            command({{}, A::AudioSettings});
            repaint(*this);
            for (const auto& [box, _] : buttons)
                check(box.x >= 0 && box.x + box.w <= width() && box.y >= 34 &&
                          box.y + box.h <= height(),
                      "Audio Settings buttons fit minimum window");
            keyPress(visage::KeyEvent(Key::Escape, 0, true));
            repaint(*this);
            check(!showAudioSettings, "Escape closes Audio Settings at 720x520");
            shell.outPeakL = shell.outPeakR = 0.f;
            shell.limiting = false;
            shell.limHoldUntil = 0;
            shell.clipped = false;
            options();
            field(Field::Set, 1);
            check(stage.menu.y >= 34 && stage.menu.x >= 0 && stage.menu.y + stage.menu.h <= height() &&
                      stage.menu.x + stage.menu.w <= width(),
                  "Options fit minimum window");
            shot(*this, "small-options");
            keyPress(visage::KeyEvent(Key::Escape, 0, true));
            check(stage.popup == ui::Stage::Popup::Console, "Escape returns from Set");
            stage.dismiss();
            setWindowless(1920, 1080);

            // Milestone 1: default empty startup verification, .clsession save/load, Recent menu,
            // Unsaved Changes modal, Missing Audio Files relink/offline modal, and system-setting isolation.
            {
                check(startupClean,
                      "App launches empty (0 tracks, 0 live, unity faders/aux masters, all routing OFF)");
                const fs::path m1Dir = path / "m1_session_test";
                std::error_code ec;
                fs::remove_all(m1Dir, ec);
                fs::create_directories(m1Dir / "stems", ec);
                fs::create_directories(m1Dir / "moved", ec);
                recentConfigPath = m1Dir / "recent_sessions.json";
                legacyNoticeConfigPath = m1Dir / "processing-v2.seen";
                recentSessions.clear();
                syncRecentMenu();

                const fs::path stemWav = m1Dir / "stems" / "lead_vocal.wav";
                {
                    std::ofstream out(stemWav, std::ios::binary);
                    const uint32_t sr = 48000, wavFrames = 24000, dataBytes = wavFrames * 2;
                    const uint32_t riffSize = 36 + dataBytes, fmtSize = 16, byteRate = sr * 2;
                    const uint16_t pcm = 1, ch = 1, align = 2, bps = 16;
                    out.write("RIFF", 4);
                    out.write(reinterpret_cast<const char*>(&riffSize), 4);
                    out.write("WAVEfmt ", 8);
                    out.write(reinterpret_cast<const char*>(&fmtSize), 4);
                    out.write(reinterpret_cast<const char*>(&pcm), 2);
                    out.write(reinterpret_cast<const char*>(&ch), 2);
                    out.write(reinterpret_cast<const char*>(&sr), 4);
                    out.write(reinterpret_cast<const char*>(&byteRate), 4);
                    out.write(reinterpret_cast<const char*>(&align), 2);
                    out.write(reinterpret_cast<const char*>(&bps), 2);
                    out.write("data", 4);
                    out.write(reinterpret_cast<const char*>(&dataBytes), 4);
                    std::vector<int16_t> samples(wavFrames, 12000);
                    out.write(reinterpret_cast<const char*>(samples.data()),
                              std::streamsize(samples.size() * sizeof(int16_t)));
                }

                applyNewEmptySession();
                tracks.loadWaves({stemWav}, 1.5, -1);
                for (int w = 0; w < 200 && tracks.job.valid(); ++w) {
                    tracks.poll();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                stage.sync(shell.session, board, kit.theme.wood);
                check(!shell.session.tracks.empty() && shell.session.tracks[0].clips.size() == 1 &&
                          shell.session.tracks[0].clips[0].sourcePath == stemWav,
                      "Imported clip preserves sourcePath for .clsession");
                const TrackId vocalTid = shell.session.tracks[0].id;
                shell.console.displayName = "Studio FOH";
                controls.at("meter.hold") = 1.f;
                controls["ch1.mid"] = .7f;
                controls["ch1.gain"] = 0.44f;
                controls["ch1.main"] = 1.0f;
                controls["ch1.mic"] = 0.0f;
                paint.names["ch1"] = "Lead\nVox";
                setAudition({AuditionBus::Room, AuditionLegs::Stereo});
                stage.bay.connect({{vocalTid, 0}, "ch1.line"}, stage.registry, board, true);
                updateSessionTitle();
                check(shell.sessionDirty, "Session marks dirty after edits");

                const fs::path savedFile = m1Dir / "classroom_mix.clsession";
                saveSessionDialogFn = [&](const fs::path&, void*) {
                    return std::optional<fs::path>(savedFile);
                };
                command({{}, A::SaveSession});
                saveSessionDialogFn = nullptr;
                repaint(*this);
                check(fs::exists(savedFile) && !shell.sessionDirty &&
                          shell.sessionTitle == "classroom_mix" && recentSessions.entries.size() == 1,
                      "Save writes .clsession, clears dirty flag, updates title and Recent list");

                click(shell.panel, A::Menu, 0);
                repaint(*this);
                shell.move({shell.recentTriggerRect.x + 12.f, shell.recentTriggerRect.y + 12.f});
                repaint(*this);
                check(shell.menu == 0 && shell.recentSubmenuOpen && shell.recentMenuRect.w > 0,
                      "File -> Open recent flyout submenu opens with saved session");
                const auto trigger = shell.recentTriggerRect, flyout = shell.recentMenuRect;
                for (float x = trigger.x + 12; x <= flyout.x + 20; x += 1)
                    shell.move({x, trigger.y + 12});
                shell.move({flyout.x + 24, flyout.y + 12});
                check(shell.recentSubmenuOpen, "Pointer crosses into the Open recent flyout");
                shot(*this, "file-menu");
                keyPress(visage::KeyEvent(Key::Escape, 0, true));
                repaint(*this);

                controls["ch1.gain"] = 0.77f;
                updateSessionTitle();
                check(shell.sessionDirty, "Control edit triggers dirty indicator");
                check(!onCloseRequested().callback() && unsavedModal &&
                          pendingAction == PendingSessionAction::Exit,
                      "Dirty OS window close is intercepted by Unsaved Changes modal");
                choose("unsaved:cancel");
                repaint(*this);
                command({{}, A::NewSession});
                repaint(*this);
                check(unsavedModal, "New Session opens Unsaved Changes modal when dirty");
                shot(*this, "unsaved-modal");
                choose("unsaved:cancel");
                repaint(*this);
                check(!unsavedModal && std::abs(controls.at("ch1.gain") - 0.77f) < 1e-5f,
                      "Unsaved Changes Cancel keeps current edits");
                command({{}, A::NewSession});
                repaint(*this);
                choose("unsaved:dontsave");
                repaint(*this);
                check(!unsavedModal && shell.session.tracks.empty() && stage.live == 0 &&
                          controls.at("meter.hold") == 0.f &&
                          !shell.sessionDirty && shell.sessionTitle == "Untitled" &&
                          controls.at("ch1.level") == unity && !controls.at("ch1.main"),
                      "Unsaved Changes Don't Save resets to clean empty default board");

                shell.dark = true;
                shell.grid = false;
                audioSettings.bufferSize = 512;
                command({{}, A::OpenRecentItem, 0});
                for (int w = 0; w < 200 && sessionLoadJob.valid(); ++w) {
                    pollSessionLoad();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                repaint(*this);
                check(shell.dark && !shell.grid && audioSettings.bufferSize == 512,
                      "Loading .clsession never overwrites system settings (dark, grid, audio)");
                check(shell.console.displayName == "Studio FOH" &&
                          controls.at("meter.hold") == 1.f &&
                          shell.session.tracks.size() == 1 && !shell.session.tracks[0].clips[0].offline &&
                          std::abs(controls.at("ch1.gain") - 0.44f) < 1e-5f &&
                          controls.at("ch1.main") == 1.0f && paint.names.at("ch1") == "Lead\nVox" &&
                          audition == AuditionTarget{AuditionBus::Room, AuditionLegs::Stereo} &&
                          stage.bay.at("ch1.line") == SourceId{vocalTid, 0},
                      "Opening .clsession from Recent restores mix, scribble, audition, tracks, and cables");
                shell.dark = false;
                shell.grid = true;
                audioSettings.bufferSize = 256;

                const auto legacyPath = m1Dir / "older.clsession";
                auto oldSession = serializeSessionDocument(readSessionFile(savedFile));
                oldSession["version"] = 1;
                oldSession["console"].erase("boardName");
                oldSession["console"].erase("boardId");
                oldSession["console"]["controls"].erase("meter.hold");
                std::ofstream(legacyPath, std::ios::binary) << oldSession.dump();
                for (int pass = 0; pass < 2; ++pass) {
                    legacyNoticeSeen = false;
                    openSessionFile(legacyPath, false);
                    for (int w = 0; w < 200 && sessionLoadJob.valid(); ++w) {
                        pollSessionLoad();
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                    check(shell.console.displayName == kDefaultBoardName && controls.at("ch1.mid") == .7f &&
                              controls.at("meter.hold") == 0.f &&
                              (notice.find("now audible") != string::npos) == (pass == 0),
                          "Legacy controls load with one local notice across repeated opens");
                }

                const fs::path movedWav = m1Dir / "moved" / "lead_vocal.wav";
                fs::rename(stemWav, movedWav, ec);
                openSessionFile(savedFile, false);
                repaint(*this);
                check(missingMediaModal && pendingMedia.missing.size() == 1,
                      "Missing WAV triggers Missing Audio Files modal");
                shot(*this, "missing-media");
                choose("missing:continue");
                for (int w = 0; w < 200 && sessionLoadJob.valid(); ++w) {
                    pollSessionLoad();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                repaint(*this);
                repaint(tracks);
                check(!missingMediaModal && shell.session.tracks.size() == 1 &&
                          shell.session.tracks[0].clips[0].offline &&
                          stage.bay.at("ch1.line") == SourceId{vocalTid, 0},
                      "Load Offline keeps tracks, clip placement, and patch cables intact");
                shot(tracks, "tracks-offline");
                const auto archive = m1Dir / "portable.zip";
                archiveDialogFn = [&](A) { return std::optional<fs::path>(archive); };
                command({{}, A::ExportArchive});
                check(!packageJob.valid() && !fs::exists(archive) && notice.find("offline") != string::npos,
                      "Offline stems cannot produce an incomplete session archive");

                openSessionFile(savedFile, false);
                repaint(*this);
                browseFolderDialogFn = [&](void*) {
                    return std::optional<fs::path>(m1Dir / "moved");
                };
                choose("missing:folder");
                browseFolderDialogFn = nullptr;
                repaint(*this);
                check(!pendingMedia.missing[0].relinkedPath.empty(),
                      "Search Folder auto-matches moved WAV file");
                choose("missing:continue");
                for (int w = 0; w < 200 && sessionLoadJob.valid(); ++w) {
                    pollSessionLoad();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                repaint(*this);
                check(!shell.session.tracks[0].clips[0].offline &&
                          shell.session.tracks[0].clips[0].audio != nullptr && shell.sessionDirty,
                      "Relinked session decodes audio cleanly and marks dirty to save updated paths");

                auto chooseFileAction = [&](A action) {
                    repaint(*this);
                    click(shell.panel, A::Menu, 0);
                    repaint(*this);
                    click(shell.panel, action);
                    repaint(*this);
                };
                auto finishFiles = [&] {
                    for (int i = 0; i < 500 && (packageJob.valid() || sessionLoadJob.valid()); ++i) {
                        pollPackage();
                        pollSessionLoad();
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                    repaint(*this);
                };
                browseFolderDialogFn = [&](void*) { return std::optional<fs::path>(m1Dir); };
                const auto originalPath = currentSessionPath;
                chooseFileAction(A::SaveBundle);
                finishFiles();
                browseFolderDialogFn = nullptr;
                const auto bundled = m1Dir / "classroom_mix" / "classroom_mix.clsession";
                check(fs::is_regular_file(bundled) && currentSessionPath == originalPath &&
                          isSessionDirty() && resolveSessionMedia(readSessionFile(bundled), bundled).missing.empty(),
                      "Collect Audio saves a separate bundle and leaves the working edits unsaved");
                chooseFileAction(A::ExportArchive);
                finishFiles();
                check(fs::is_regular_file(archive) && currentSessionPath == originalPath && isSessionDirty(),
                      "Export Archive keeps the working document and dirty indicator");
                fs::copy_file(archive, path / "ConsoleLab-roundtrip.zip", fs::copy_options::skip_existing);
                fs::remove(movedWav);
                chooseFileAction(A::ImportArchive);
                check(unsavedModal && pendingAction == PendingSessionAction::ImportArchive,
                      "Import Archive protects unsaved edits before extraction");
                choose("unsaved:cancel");
                check(!packageJob.valid() && !fs::exists(m1Dir / "portable") && isSessionDirty(),
                      "Cancelling Import Archive leaves the disk and desk unchanged");
                chooseFileAction(A::ImportArchive);
                choose("unsaved:dontsave");
                finishFiles();
                const auto imported = m1Dir / "portable" / "portable.clsession";
                check(currentSessionPath == imported && !isSessionDirty() && !missingMediaModal &&
                          !recentSessions.entries.empty() && fs::equivalent(recentSessions.entries.front().path, imported) &&
                          shell.session.tracks.size() == 1 && shell.session.tracks[0].clips.size() == 1 &&
                          shell.session.tracks[0].clips[0].audio &&
                          fs::equivalent(shell.session.tracks[0].clips[0].sourcePath,
                                         imported.parent_path() / "Audio" / "lead_vocal.wav") &&
                          stage.bay.at("ch1.line") == SourceId{vocalTid, 0} && paint.names.at("ch1") == "Lead\nVox",
                      "Import Archive extracts, opens, decodes and remembers the portable lesson without originals");
                shot(*this, "archive-opened");
                archiveDialogFn = nullptr;
                recentConfigPath.clear();
                recentSessions.clear();
                syncRecentMenu();
                fs::remove_all(m1Dir, ec);
                noticeUntil = tipUntil = 0;
            }
        }
    }
    void verify(const fs::path& path) {
        fs::create_directories(path);
        std::ofstream report(path / "checks.txt");
        auto expect = [&](bool pass, const string& message) {
            report << (pass ? "PASS " : "FAIL ") << message << std::endl;
            if (!pass)
                throw std::runtime_error(message);
        };
        auto press = [&](Key k) { keyPress(visage::KeyEvent(k, 0, true)); };
        setWindowless(1920, 1080);
        preset(1, true);
        auto click = [&](string id, float move = 0, int repeats = 1, bool fine = false) {
            auto it = std::find_if(board.items.begin(), board.items.end(), [&](auto& i) {
                return i.id == id && (i.active() || i.type == Part::Tape);
            });
            if (it == board.items.end())
                throw std::runtime_error(id);
            auto b = it->box;
            Mouse e;
            e.button_id = visage::kMouseButtonLeft;
            e.repeat_click_count = repeats;
            e.position = {width() * .5f + (b.x + b.w / 2 - cam.x) * cam.z,
                          height() * .5f + (b.y + b.h / 2 - cam.y) * cam.z};
            if (fine)
                e.modifiers = visage::kModifierShift;
            mouseDown(e);
            e.position.y -= move;
            mouseDrag(e);
            mouseUp(e);
        };
        for (int i = 1; i <= 4; i++) {
            preset(i, true);
            expect(cam.z > 0 && std::isfinite(cam.z), "View " + num(i));
        }
        preset(1, true);
        Mouse wheel;
        wheel.position = {400, 307};
        wheel.wheel_delta_y = 1;
        mouseWheel(wheel);
        expect(target.z > cam.z, "Wheel zoom");
        preset(1, true);
        press(Key::Space);
        Mouse pan;
        pan.button_id = visage::kMouseButtonLeft;
        pan.position = {200, 300};
        mouseDown(pan);
        pan.position.x += 50;
        mouseDrag(pan);
        mouseUp(pan);
        keyRelease(visage::KeyEvent(Key::Space, 0, false));
        expect(view == 0 && !panning && !space && cam.x < board.w / 2, "Space pan");
        preset(1, true);
        click("meter.hold");
        expect(controls.at("meter.hold") == 1.f, "Peak hold latches on below the stereo meter");
        click("meter.hold");
        expect(controls.at("meter.hold") == 0.f, "Peak hold releases on the second click");
        click("ch1.gain", 30);
        float gain = controls.at("ch1.gain");
        click("ch1.gain", 30, 1, true);
        expect(gain > .15f && controls.at("ch1.gain") > gain && controls.at("ch1.gain") < gain + .04f,
               "Knob and fine drag");
        click("ch1.gain", 0, 2);
        expect(!controls.at("ch1.gain"), "Double click reset");
        click("ch1.level", kit.theme.travel * .2f * cam.z);
        expect(std::abs(controls.at("ch1.level") - .7f) < .001f, "Fader follows travel");
        click("ch1.subA");
        click("ch1.subB");
        click("ch1.pfl");
        click("ch1.mute");
        expect(controls.at("ch1.subA") && controls.at("ch1.subB") && controls.at("ch1.pfl") &&
                   controls.at("ch1.mute"),
               "Simultaneous independent switches");
        click("ch1");
        textInput("Voice");
        press(Key::Return);
        click("ch1");
        textInput(" ABC");
        press(Key::Escape);
        expect(paint.names.at("ch1") == "Voice", "Tape commit and cancel");
        click("ch2");
        textInput("Keys");
        press(Key::Return);
        click(board.strips.back().id);
        textInput("Tracks");
        press(Key::Return);
        expect(paint.names.at("ch1") == "Voice" && paint.names.at("ch2") == "Keys" &&
                   paint.names.at(board.strips.back().id) == "Tracks",
               "Separate names on shared tape");
        Mouse output;
        output.button_id = visage::kMouseButtonLeft;
        output.position = {width() * .5f + (board.master + kit.theme.returnLane / 2 - cam.x) * cam.z,
                           height() * .5f + (board.tape.y + board.tape.h / 2 - cam.y) * cam.z};
        mouseDown(output);
        mouseUp(output);
        expect(!receivesTextInput(), "Printed master legend is not editable");
        click("aux2.afl");
        expect(controls.at("aux2.afl") && simulate(kit.spec, board, controls, 0).listening,
               "PFL overrides AFL");
        click("fx.value", 20);
        expect(tip.empty(), "No FX parameter readout");
        float position = controls.at("fx.value");
        click("fx.select", 24);
        expect(tip.empty(), "No FX program tooltip");
        expect(controls.at("fx.select") == kit.spec.snap(24.f / 165) &&
                   controls.at("fx.value") == position,
               "Program detents leave VALUE stationary");
        click("fx.value", -10);
        float changed = controls.at("fx.value");
        click("fx.select", 0, 2);
        expect(changed != position && controls.at("fx.value") == changed,
               "Shared VALUE after reset of SELECT");
        click("fx.tap");
        expect(!tempo.lamp(kit.spec, controls, now()) && !controls.at("fx.tap") && controls.at("fx.value") == changed &&
                   controls.at("fx.select") == 0 && tip.empty(),
               "Reverb ignores TAP");
        click("fx.select", 99);
        expect(tempo.lamp(kit.spec, controls, now()) == 1.f, "Selecting an echo starts TAP before any tap");
        tempo.tap(now() - .5);
        click("fx.tap");
        expect(tempo.lamp(kit.spec, controls, now()) && !controls.at("fx.tap") && controls.at("fx.value") == changed &&
                   std::abs(controls.at("fx.time") - .5f) < .04f,
               "Momentary TAP changes echo time independently of the knob");
        click("ch1.aux1", (sendUnity - controls.at("ch1.aux1")) * 165);
        expect(controls.at("ch1.aux1") == sendUnity, "Drag to AUX unity mark");
        click("ch1.aux1", 18, 1, true);
        expect(controls.at("ch1.aux1") > sendUnity, "Fine drag leaves unity mark");
        click("aux1.level", -18);
        click("aux1.level", 0, 2);
        expect(controls.at("aux1.level") == sendUnity, "Send master resets to 0 dB");
        expect(!controls.at("return.main"), "FX return starts unassigned");
        click("return.main");
        click("return.subA");
        click("return.subB");
        expect(controls.at("return.subA") && controls.at("return.subB") && controls.at("return.main"),
               "Independent FX assignments");
        click("subA.left.level", -kit.theme.travel * .12f * cam.z);
        click("subB.right.level", kit.theme.travel * .12f * cam.z);
        expect(std::abs(controls.at("subA.left.level") - .38f) < .001f &&
                   std::abs(controls.at("subB.right.level") - .62f) < .001f &&
                   controls.at("subA.right.level") == unity && controls.at("subB.left.level") == unity,
               "Independent subgroup drags");
        click("subA.left.level", 0, 2);
        click("subB.right.level", 0, 2);
        expect(controls.at("subA.left.level") == unity && controls.at("subB.right.level") == unity,
               "Subgroup unity reset");
        click("geq.main");
        expect(!controls.at("geq.main"), "GEQ AUX 1/2 raised");
        expect(!controls.at("ch1.main"), "Input strip starts unassigned");
        click("ch1.main");
        click("ch1.pad");
        click("ch1.polarity");
        expect(controls.at("ch1.pad") && controls.at("ch1.polarity") && controls.at("ch1.main"),
               "PAD and polarity independent of assignments");
        click("room.mute");
        expect(controls.at("room.mute") && !controls.contains("phones.mute"), "Room mute only");
        click("room.mute");
        click("room.dim");
        click("room.mono");
        expect(controls.at("room.dim") && controls.at("room.mono") && !controls.at("phones.mono"),
               "Control room switches");
        click("phones.mono");
        click("room.mono");
        expect(controls.at("phones.mono") && !controls.at("room.mono"), "Independent phones mono");
        click("ch1.phantom");
        click("ch1.cut");
        click("ch1.insertBypass");
        expect(controls.at("ch1.phantom") && controls.at("ch1.cut") && controls.at("ch1.insertBypass"),
               "Preamp controls");
        press(Key::F2);
        choose("preset32");
        choose("aux+");
        choose("aux+");
        choose("1+");
        choose("accept");
        expect(kit.spec.inputs == 32 && kit.spec.aux == 4 && controls.at("ch1.pfl") &&
                   paint.names.at("ch1") == "Voice",
               "Live configuration preserves stable strips");
        auto old = controls;
        auto oldCam = cam;
        fileSpec = readKit(root).spec;
        reload(false);
        expect(controls == old && cam.x == oldCam.x && cam.z == oldCam.z,
               "Live reload preserves view and values");
        redraw();
        drawWindow();
        reload(true);
        redraw();
        drawWindow();
        expect(controls == old && paint.retired.empty(), "Full artwork reload");
        auto bad = kit;
        bad.art.at("fx").path = root / "missing-sprite.png";
        try {
            apply(std::move(bad), false);
        } catch (const std::exception&) {
        }
        expect(controls == old && fs::exists(kit.art.at("fx").path),
               "Broken asset preserves current desk");
        press(Key::R);
        press(Key::Escape);
        expect(controls == old, "Reset canceled");
        press(Key::R);
        press(Key::Return);
        expect(!controls.at("ch1.level") && !controls.at("ch1.mute"), "Reset confirmed");
        press(Key::F2);
        choose("preset32");
        choose("accept");
        for (int pass : {0, 1, 2}) {
            if (pass == 2) {
                auto stress = kit;
                stress.spec.inputs = stress.spec.presets.rbegin()->first;
                stress.spec.aux = stress.spec.maxAux;
                stress.spec.counts = {stress.spec.inputs, 0};
                apply(std::move(stress), false);
            }
            if (pass == 1) {
                apply(readKit(root), false);
            }
            controls = board.defaults();
            paint.names.clear();
            tipUntil = noticeUntil = 0;
            preset(1, true);
            redraw();
            drawWindow();
            takeScreenshot();
            for (int mode = 0; mode < 3; ++mode) {
                const int frames = 150;
                std::vector<double> times;
                auto t = now();
                for (int i = 0; i < frames; i++) {
                    auto before = now();
                    if (mode == 1) {
                        preset(1, true);
                        cam.z *= 1 + 2.5f * (1 - std::cos(i * .042f));
                        cam.x += 50.f * std::sin(i * .042f);
                    }
                    if (mode == 2) {
                        preset(1, true);
                        controls.at("ch1.gain") = float(i % 64) / 63.f;
                        controls.at("ch2.level") = .5f + .5f * std::sin(i * .09f);
                    }
                    redraw();
                    drawWindow();
                    times.push_back((now() - before) * 1000);
                }
                takeScreenshot();
                double dt = now() - t;
                std::sort(times.begin(), times.end());
                report << kit.spec.inputs << " inputs  " << board.strips.size() << " strips  "
                       << kit.spec.aux << " aux  "
                       << (mode == 0   ? "meter"
                           : mode == 1 ? "zoom"
                                       : "drag")
                       << "  " << frames / dt << " fps incl. final readback, p95 CPU submit "
                       << times[frames * 95 / 100] << " ms" << std::endl;
            }
        }
    }
    void capture(const fs::path& path, bool fullResolution = false) {
        fs::create_directories(path);
        fixedTime = true;
        if (fullResolution) {
            setWindowless(4096, 3168);
            preset(1, true);
            redraw();
            drawWindow();
            takeScreenshot().save((path / "ConsoleLab-AM2442-4K.png").string());
            return;
        }
        setWindowless(1920, 1080);
        for (int i = 1; i <= 4; ++i) {
            preset(i, true);
            redraw();
            drawWindow();
            takeScreenshot().save((path / ("view" + num(i) + ".png")).string());
        }
        for (int i = 5; i <= 31; ++i) {
            float masterWidth = board.w - board.master;
            auto meterView = [&] {
                cam.frame({board.master - 2, kit.theme.jacks - 3, masterWidth + 4,
                           board.processor.y - kit.theme.jacks + 6}, 1920, 1080);
            };
            if (i == 5)
                cam = {2 * board.pitch, kit.theme.jacks + kit.theme.row * 3.8f, 1920 / (board.pitch * 4)};
            if (i == 6)
                cam.frame({board.master - 2 * board.pitch, board.firstSend - 20,
                           board.w - board.master + 2 * board.pitch + 4,
                           (kit.spec.aux + 1) * kit.theme.row + 15},
                          1920, 1080);
            if (i == 7) {
                masterBank = false;
                paint.names = {{"ch1", "Kick"}, {"ch2", "Snare"}, {"ch3", "Bass"}, {"ch4", "Guitar"}};
                controls["ch1.pfl"] = 1;
                controls["ch2.mute"] = 1;
                preset(3, true);
            }
            if (i == 9) {
                setup = false;
                cam = {2 * board.pitch, 36, 1920 / (board.pitch * 4)};
            }
            if (i == 10) {
                controls["ch1.phantom"] = 1;
                controls["ch3.pad"] = 1;
                controls["ch2.cut"] = 1;
                controls["ch3.insertBypass"] = 1;
                cam = {2 * board.pitch, kit.theme.jacks + 36, 1920 / (board.pitch * 4)};
            }
            if (i == 11) {
                controls["geq0"] = 0;
                controls["geq6"] = 1;
                meterView();
            }
            if (i == 12)
                cam = {3.8f * board.pitch, board.firstSend - 65, 6.8f};
            if (i == 13) {
                controls["ch1.pfl"] = 0;
                controls["aux1.afl"] = 1;
                controls["room.dim"] = 1;
                controls["phones.mono"] = 1;
                tempo.tap(.25);
                tempo.tap(.75);
                controls["fx.select"] = kit.spec.snap(.6f);
                controls["fx.time"] = .5f;
                cam = {board.master + masterWidth * .5f, board.firstSend - 56,
                       std::min(9.3f, 1920 / (masterWidth + 6))};
            }
            if (i == 14) {
                controls["return.subA"] = 1;
                controls["return.mute"] = 1;
                controls["subB.afl"] = 1;
                controls["aux1.afl"] = 0;
                float h = board.h - board.bed + 42;
                cam = {board.w - h * 8 / 9 + kit.theme.wood + 4,
                       board.bed + (board.h - board.bed) / 2 - 13, 1080 / h};
            }
            if (i == 17) {
                controls = board.defaults();
                controls["main.level"] = .92f;
                controls["geq.main"] = 0;
                meterView();
            }
            if (i == 18) {
                auto compact = kit;
                compact.spec.aux = compact.spec.minAux;
                apply(std::move(compact), false);
                const float y = board.processor.y - 3;
                cam.frame({board.master - 2, y, board.w - board.master + 4,
                           board.monitor.y + board.monitor.h - y + 5},
                          1920, 1080);
            }
            if (i == 16) {
                cam.frame({board.master - 4, -4, board.w - board.master + 8, kit.theme.jacks + 6},
                          float(width()), float(height()));
            }
            if (i == 15) {
                controls[board.strips.back().id + ".phantom"] = 1;
                cam = {board.master - 2.5f * board.pitch, 84, 1920 / (board.pitch * 5)};
            }
            if (i == 19) {
                controls["ch2.polarity"] = 1;
                controls["ch3.subA"] = 1;
                controls["ch4.pfl"] = 1;
                cam.frame({0, board.bed, 9 * board.pitch, board.h - board.bed}, 1920, 1080);
            }
            if (i == 20 || i == 21) {
                if (i == 20)
                    apply(readKit(root), false);
                const auto& mon = board.monitor;
                cam.frame({mon.x - 6, mon.y - 12, mon.w + 12, mon.h + 17}, 1920, 1080);
                controls.at("room.mute") = i == 20;
                controls.at("room.dim") = controls.at("phones.mono") = i == 20;
                controls.at("room.mono") = i == 21;
            }
            if (i == 22) {
                apply(readKit(root), false);
                controls = board.defaults();
                controls["return.subA"] = 1;
                controls["subB.afl"] = 1;
                const float span = board.w - board.master + 8;
                cam = {board.master - 4 + span / 2, board.bed - 18, 1920 / span};
            }
            if (i == 23) {
                controls["subB.left.level"] = .52f;
                controls["subB.right.level"] = .685f;
                controls["ch21/22.subB"] = 1;
                controls["ch19/20.subA"] = 1;
                const float height = board.h - board.bed + 50;
                cam = {board.w + kit.theme.wood + 3 - height * 8 / 9, board.h - height * .5f + 3,
                       1080 / height};
            }
            if (i == 24) {
                controls["ch1.subA"] = 1;
                controls["ch2.subB"] = 1;
                controls["ch3.main"] = 0;
                controls["ch3.subA"] = controls["ch3.subB"] = 1;
                cam = {2 * board.pitch, board.bed + kit.theme.tapeHeight + 18 + kit.theme.travel * .42f,
                       1920 / (4 * board.pitch)};
            }
            if (i == 25 || i == 26) {
                const bool first = i == 25;
                paint.names = {{"ch1", "Kick"},      {"ch2", "Snare"},    {"ch3", "Toms"},
                               {"ch4", "Guitar"},    {"ch17/18", "Keys"}, {"ch19/20", "Room"},
                               {"ch21/22", "Tracks"}};
                const float span =
                    first ? 4 * board.pitch + 12 : 3 * board.pitch + kit.theme.returnLane + 5;
                cam = {first ? 2 * board.pitch : board.master - span / 2 + kit.theme.returnLane + 2,
                       board.bed + 12, 1920 / span};
            }
            if (i == 27) {
                auto r = board.processor;
                cam.frame({r.x - 4, r.y - 5, r.w + 8, r.h + 10}, 1920, 1080);
            }
            if (i == 28) {
                const auto& r = board.monitor;
                cam.frame({board.master - 3, r.y - 12, board.w - board.master + 7, r.h + 16}, 1920, 1080);
            }
            if (i == 29 || i == 31) {
                controls.at("room.mute") = i == 29;
                controls.at("room.mono") = 0;
                const auto& m = board.monitor;
                cam.frame({m.x - 6, m.y - 10, m.w + 12, 52}, 1920, 1080);
            }
            if (i == 30) {
                const float span = board.pitch * 7 + 4;
                cam = {board.master - span / 2 + 2, 77, 1920 / span};
            }
            if (i == 8) {
                pending = kit.spec;
                setup = true;
                preset(1, true);
            }
            redraw();
            drawWindow();
            takeScreenshot().save((path / ("view" + num(i) + ".png")).string());
            if (i == 17) {
                // Follow a louder input with the regular demo envelope to expose both held LEDs.
                const auto previous = controls;
                controls.at("meter.hold") = controls.at("ch1.main") = 1.f;
                controls.at("ch1.gain") = .5f;
                controls.at("ch1.pan") = .34f;
                paint.meterHold.update(true, simulate(kit.spec, board, controls, 0, {}, {{.32f, .32f}}), 0);
                redraw();
                drawWindow();
                takeScreenshot().save((path / "peak-hold.png").string());
                controls = previous;
            }
        }
    }
};
} // namespace lab
int main(int argc, char** argv) {
    using namespace lab;
    platform::ComStaGuard comGuard;
    auto bin = platform::executableDirectory(argc > 0 ? argv[0] : nullptr);
    try {
        const auto args = platform::commandLineArguments(argc, argv);
        const string mode = args.size() > 1 ? args[1] : "";
        auto resources = bin;
#if defined(__APPLE__)
        if (fs::exists(bin.parent_path() / "Resources" / "studio"))
            resources = bin.parent_path() / "Resources";
#endif
        auto data = resources / "studio";
        if (!fs::exists(data))
            data = bin.parent_path() / "studio";
        Desk app(resources, data);
        app.workspace = !mode.starts_with("--capture") && mode != "--verify";
        if (args.size() == 3 && (mode == "--workspace-4k" || mode == "--workspace-shots"))
            app.review(utf8ToPath(args[2]), mode == "--workspace-4k");
        else if (args.size() == 3 && mode == "--verify")
            app.verify(utf8ToPath(args[2]));
        else if (args.size() == 3 && (mode == "--capture" || mode == "--capture-4k"))
            app.capture(utf8ToPath(args[2]), mode == "--capture-4k");
        else {
            app.begin();
            app.showMaximized();
#if defined(_WIN32)
            if (app.window())
                platform::setWindowIcon(app.window()->nativeHandle());
#elif defined(__APPLE__)
            platform::setSessionOpenHandler([&app](fs::path file) {
                if (!app.unsavedModal && !app.missingMediaModal)
                    app.requestSessionTransition(PendingSessionAction::OpenFile, std::move(file));
            });
#endif
            app.requestKeyboardFocus();
            if (args.size() == 2 && mode == "--preview")
                app.tracks.open();
            else if (args.size() == 2 && !mode.starts_with("--"))
                app.openSessionFile(utf8ToPath(mode));
            app.runEventLoop();
#if defined(__APPLE__)
            platform::setSessionOpenHandler({});
#endif
        }
    } catch (const std::exception& e) {
        std::ofstream errFile(bin / "error.txt");
        if (errFile) {
            errFile << e.what();
        } else {
            std::error_code ec;
            auto tmp = fs::temp_directory_path(ec);
            if (!ec)
                std::ofstream(tmp / "ConsoleLab-error.txt") << e.what();
        }
        return 1;
    }
    return 0;
}
