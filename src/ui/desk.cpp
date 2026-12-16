// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.hpp"
#include <fstream>
#include <chrono>
#include <visage_graphics/screenshot.h>
namespace lab {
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
    ui::Tracks tracks{shell, paint, board};
    bool workspace = true, help = false, spaceMoved = false, replaceExample = false;
    double previousTick = 0;
    visage::HitTestResult hitTest(const visage::Point& point) const override {
        if (workspace && shell.overMenu(point))
            return visage::HitTestResult::Client;
        return visage::ApplicationWindow::hitTest(point);
    }
    void mouseMove(const visage::MouseEvent& e) override { shell.move(e.position); }
    bool receivesDragDropFiles() override { return true; }
    bool receivesMultipleDragDropFiles() override { return true; }
    void dropFiles(const std::vector<string>& files) override {
        tracks.open();
        tracks.dropFiles(files);
    }
    void command(ui::Hit hit) {
        using A = ui::Action;
        if (shell.transport(hit.action))
            return;
        auto press = [&](visage::KeyCode k) { keyPress(visage::KeyEvent(k, 0, true)); };
        switch (hit.action) {
        case A::Import:
            tracks.open();
            tracks.browse(tracks.folder);
            break;
        case A::Demo:
            replaceExample = true;
            break;
        case A::Exit:
            close();
            break;
        case A::Setup:
            press(visage::KeyCode::F2);
            break;
        case A::Reset:
            press(visage::KeyCode::R);
            break;
        case A::Camera:
            preset(hit.index);
            break;
        case A::Tracks:
            if (tracks.isShowing())
                tracks.hide();
            else
                tracks.open();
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
        setTitle(boardName);
        setAcceptsKeystrokes(true);
        setMinimumDimensions(720, 520);
        kit = readKit(root);
        board = compose(kit.spec, kit.theme);
        controls = board.defaults();
        paint.wordmark = loadWordmark("AM2442.svg");
        paint.fxBrand = loadWordmark("kessler-vogt.svg");
        paint.load(kit, true);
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
        float reserved = workspace ? (which == 1 ? 122.f : 52.f) : 0.f;
        target.frame(r, float(width()), std::max(1.f, float(height()) - reserved));
        if (workspace)
            target.y += (which == 1 ? 19.f : -17.f) / target.z;
        if (which == 3 || which == 4) {
            float half = float(width()) / (2 * target.z);
            target.x =
                std::clamp(target.x, std::min(half - 5, l.w / 2), std::max(l.w - half + 8, l.w / 2));
        }
        if (jump)
            cam = target;
        view = which;
    }
    void resized() override {
        if (view && width() > 0 && height() > 0)
            preset(view, true);
    }
    visage::EventTimer timer;
    using Key = visage::KeyCode;
    using Mouse = visage::MouseEvent;
    using Point = visage::Point;
    Clock::time_point start = Clock::now();
    double now() const { return std::chrono::duration<double>(Clock::now() - start).count(); }
    double tipUntil = 0, noticeUntil = 0, checkAt = 0, dirtyAt = 0;
    string tip, notice;
    int dragged = -1;
    bool space = false, panning = false, showValues = true, fullscreen = false, fixedTime = false;
    bool setup = false, confirm = false, pendingValues = true;
    Point last{}, tipPos{};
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
    void flash(string msg, double duration = 2) {
        notice = std::move(msg);
        noticeUntil = now() + duration;
    }
    void apply(Kit next, bool force) {
        auto layout = compose(next.spec, next.theme);
        auto values = layout.defaults();
        restore(values, controls);
        values["fx.select"] = next.spec.snap(values["fx.select"]);
        paint.load(next, force);
        values["fx.tap"] = 0;
        kit = std::move(next);
        board = std::move(layout);
        controls = std::move(values);
        selected = std::min(selected, int(board.strips.size()) - 1);
        dragged = -1;
        panning = false;
        tipUntil = 0;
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
        if (workspace) {
            tracks.poll();
            if (previousTick > 0)
                shell.session.advance(t - previousTick);
            previousTick = t;
            if (tracks.isShowing())
                tracks.redraw();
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
        if (dirtyAt && t >= dirtyAt && !setup && !confirm && dragged < 0 && !receivesTextInput())
            reload(false);
        float k = .24f;
        // Interpolating the screen translation keeps the zoom anchor stationary.
        float z = std::lerp(cam.z, target.z, k);
        cam = {std::lerp(cam.x * cam.z, target.x * target.z, k) / z,
               std::lerp(cam.y * cam.z, target.y * target.z, k) / z, z};
        if (std::abs(cam.z - target.z) < .0001f && std::abs(cam.x - target.x) < .001f &&
            std::abs(cam.y - target.y) < .001f)
            cam = target;
        redraw();
    }
    void begin() {
        fileSpec = kit.spec;
        watch();
        timer.onTimerCallback() = [this] { tick(); };
        timer.startTimer(12);
    }
    float dragSetting = 0;
    TapTempo tempo;
    void adjust(const Item& item, float v) {
        if (item.id == "fx.select")
            v = kit.spec.snap(v);
        if (item.isSend() && std::abs(v - sendUnity) < .007f)
            v = sendUnity;
        controls.at(item.id) = v;
    }
    void describe(const Item& it, Point at) {
        if (it.id == "fx.select" || it.id == "fx.value" || it.id == "fx.tap") {
            tip.clear();
            tipUntil = 0;
            return;
        }
        tipPos = at;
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
    bool receivesTextInput() override { return !paint.editing.empty(); }
    void textInput(const string& str) override {
        if (!receivesTextInput())
            return;
        for (unsigned char ch : str) {
            if (ch < 32 || ch == 127)
                continue;
            if ((ch & 192) != 128 &&
                std::count_if(paint.draft.begin(), paint.draft.end(),
                              [](unsigned char b) { return (b & 192) != 128; }) >= 12)
                break;
            paint.draft += char(ch);
        }
        redraw();
    }
    void mouseDown(const Mouse& e) override {
        finishName(true);
        requestKeyboardFocus();
        auto p = e.position;
        last = p;
        if (setup || confirm) {
            if (e.isLeftButton())
                for (auto& [box, action] : buttons)
                    if (box.contains(p.x, p.y)) {
                        choose(action);
                        break;
                    }
            return;
        }
        if (workspace) {
            if (help || replaceExample) {
                help = replaceExample = false;
                return;
            }
            if (e.isLeftButton()) {
                auto hit = shell.click(p);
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
            view = 0;
            target = cam;
            return;
        }
        if (!e.isLeftButton())
            return;
        float x = (p.x - width() / 2.f) / cam.z + cam.x, y = (p.y - height() / 2.f) / cam.z + cam.y;
        masterBank = x >= board.master;
        if (x >= 0 && !masterBank)
            selected = int(x / board.pitch);
        for (auto& item : board.items)
            if (item.type == Part::Tape && item.box.contains(x, y)) {
                masterBank = false;
                selected = std::clamp(int(x / board.pitch), 0, int(board.strips.size()) - 1);
                paint.editing = item.id;
                paint.draft = paint.names[item.id];
                tipUntil = 0;
                return;
            }
        int i = board.hit(x, y);
        if (i < 0)
            return;
        target = cam;
        auto& it = board.items[i];
        auto& v = controls.at(it.id);
        if (it.id == "fx.tap") {
            tempo.tap(now());
            v = 1;
        } else if (it.type == Part::Button) {
            v = 1 - v;
        } else if (e.repeatClickCount() == 2)
            adjust(it, it.reset);
        else {
            dragged = i;
            if (it.type != Part::Pot && !e.isShiftDown()) {
                float pos = clamp(1 - (y - it.box.y) / it.box.h);
                if (std::abs(pos - v) * it.box.h > (it.type == Part::Fader ? 11.5f : geqCapHeight / 2))
                    v = pos;
            }
            dragSetting = v;
        }
        describe(it, p);
        redraw();
    }
    void mouseDrag(const Mouse& e) override {
        auto p = e.position;
        if (shell.seek) {
            shell.drag(p.x);
            return;
        }
        float dy = last.y - p.y;
        if (panning) {
            cam.x += (last.x - p.x) / cam.z;
            cam.y += dy / cam.z;
            target = cam;
        } else if (dragged >= 0) {
            auto& it = board.items[dragged];
            float travel = it.type == Part::Pot ? 165.f : it.box.h * cam.z;
            dragSetting = clamp(dragSetting + dy * (e.isShiftDown() ? .15f : 1.f) / travel);
            adjust(it, dragSetting);
            describe(it, p);
        }
        last = p;
        redraw();
    }
    void mouseUp(const Mouse&) override {
        shell.seek = false;
        controls.at("fx.tap") = 0;
        panning = false;
        dragged = -1;
    }
    void focusChanged(bool focus, bool) override {
        if (!focus) {
            shell.menu = -1;
            shell.seek = false;
            controls.at("fx.tap") = 0;
            panning = space = false;
            dragged = -1;
        }
    }
    bool mouseWheel(const Mouse& e) override {
        if (setup || confirm || help || replaceExample || shell.menu >= 0 || dragged >= 0 || panning)
            return false;
        target.zoom(e.position.x - width() / 2.f, e.position.y - height() / 2.f,
                    std::pow(1.145f, std::clamp(e.wheel_delta_y, -6.f, 6.f)));
        view = 0;
        return true;
    }
    bool keyRelease(const visage::KeyEvent& e) override {
        if (e.keyCode() != Key::Space)
            return false;
        if (workspace && space && !spaceMoved)
            shell.transport(ui::Action::Play);
        space = false;
        return true;
    }
    bool keyPress(const visage::KeyEvent& e) override {
        if (receivesTextInput()) {
            if (e.keyCode() == Key::Escape)
                finishName(false);
            else if (e.keyCode() == Key::Return || e.keyCode() == Key::KPEnter)
                finishName(true);
            else if (e.keyCode() == Key::Backspace && !paint.draft.empty()) {
                size_t i = paint.draft.size() - 1;
                while (i && (static_cast<unsigned char>(paint.draft[i]) & 192) == 128)
                    --i;
                paint.draft.resize(i);
            }
            return e.keyCode() == Key::Escape || e.keyCode() == Key::Return ||
                   e.keyCode() == Key::Backspace;
        }
        if (e.isRepeat())
            return true;
        Key k = e.keyCode();
        if (workspace) {
            if (k == Key::Escape && shell.menu >= 0) {
                shell.menu = -1;
                return true;
            }
            if (help || replaceExample) {
                if (k == Key::Return && replaceExample) {
                    shell.session = Session::example();
                    tracks.resetView();
                    tracks.status.clear();
                }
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
                if (k == Key::I && e.isMainModifier()) {
                    command({{}, ui::Action::Import});
                    return true;
                }
                if (k == Key::Home)
                    return shell.transport(ui::Action::Home);
                if (k == Key::K)
                    return shell.transport(ui::Action::Stop);
                if (k == Key::L)
                    return shell.transport(ui::Action::Loop);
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
            setup = !setup;
            buttons.clear();
            dragged = -1;
            tipUntil = 0;
            return true;
        }
        if (setup || confirm)
            return true;
        if (k == Key::Space) {
            spaceMoved = false;
            space = true;
            return true;
        }
        if (k == Key::F11 || (k == Key::Escape && fullscreen)) {
            fullscreen = !fullscreen;
            changeFullscreen(*this, fullscreen);
        } else if (k == Key::F5)
            reload(true);
        else if (k == Key::R) {
            confirm = true;
            dragged = -1;
            buttons.clear();
            tipUntil = 0;
        } else if (k == Key::T) {
            showValues = !showValues;
            flash(showValues ? "Readouts on" : "Readouts off");
        } else if (k >= Key::Number1 && k <= Key::Number4)
            preset(1 + int(k) - int(Key::Number1));
        else
            return false;
        return true;
    }
    void choose(const string& action) {
        if (action == "cancel") {
            setup = confirm = false;
            return;
        }
        if (action == "accept") {
            if (confirm) {
                tempo = {};
                controls = board.defaults(true);
                for (auto& [id, v] : controls)
                    if (id.ends_with(".level"))
                        v = 0;
                confirm = false;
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
                preset(1, true);
            }
            return;
        }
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
        if (setup || confirm) {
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
            text(confirm ? "Zero the board?" : "Console setup", cx, y + 36, 510, 24, ink);
            if (confirm) {
                text("Lower all faders and restore default control positions.", cx, cy - 9, 510, 16, dim);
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
                text("Each stereo pair uses two inputs.", cx, y + 307, 520, 14, dim);
                button("tips", pendingValues ? "Readouts on" : "Readouts off", cx, y + 347, 172,
                       pendingValues);
                text("1–4  Views      T  Readouts      R  Zero      F5  Reload      F11  Fullscreen", cx,
                     y + 392, 548, 14, dim);
            }
            button("cancel", "Cancel", cx - 90, y + h - 42, 154);
            button("accept", confirm ? "Zero board" : "Apply", cx + 90, y + h - 42, 154, true);
        } else if (showValues && !tip.empty() && (tipUntil > now() || dragged >= 0)) {
            float x = std::clamp(tipPos.x, 119.f, float(width()) - 119);
            float y = tipPos.y > 62 ? tipPos.y - 39 : tipPos.y + 39;
            box(x, y, 224, 34, 0xfa121416);
            text(tip, x, y, 214, 15, honey);
        }
        if (now() < noticeUntil) {
            box(cx, workspace ? 59.f : 26.f, 640, 36, 0xf7191b1e);
            text(notice.substr(0, 82), cx, workspace ? 59.f : 26.f, 624, 14, honey);
        }
    }
    void draw(Canvas& c) override {
        auto sources = workspace ? shell.session.levels(board.strips.size()) : std::vector<float>{};
        auto s = simulate(kit.spec, board, controls, fixedTime ? 1.25 : now(), tempo, sources);
        paint.workspace = workspace;
        paint.grid = shell.grid;
        paint.draw(c, float(width()), float(height()), cam, kit, board, controls, s,
                   fixedTime ? -1 : now());
        if (workspace) {
            c.batchInDrawOrder(true);
            shell.draw(c, paint, float(width()), float(height()), tracks.isShowing(), showValues);
            c.batchInDrawOrder(false);
        }
        overlays(c);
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
                paint.label(c, "This replaces the current arrangement.", x, y - 38, 420, 17, ink);
                paint.label(c, "Your source files stay unchanged.", x, y - 10, 420, 16, ink);
                paint.label(c, "Enter   Load example        Esc   Cancel", x, y + 99, 420, 16, ink);
            } else {
                int i = 0;
                for (auto line : {"1 – 4     Desk views      /      F2   Setup      /      F3   Tracks",
                                  "Space   Play or pause      /      Space + drag   Pan",
                                  "K   Stop      /      L   Loop      /      Home   Return to start",
                                  "Ctrl + I   Import WAV      /      F11   Fullscreen",
                                  "T   Readouts      /      R   Zero board      /      F5   Reload",
                                  "Tracks use a silent waveform and meter preview."}) {
                    paint.label(c, line, x, y - 66 + 31.f * i++, 430, 16, ink);
                }
                paint.label(c, "Click anywhere to close", x, y + 129, 400, 14, ink);
            }
        }
    }
    void review(const fs::path& path) {
        fs::create_directories(path);
        fixedTime = true;
        setWindowless(1600, 900);
        preset(1, true);
        auto shot = [&](visage::ApplicationWindow& app, string name) {
            app.redraw();
            app.drawWindow();
            app.takeScreenshot().save((path / (name + ".png")).string());
        };
        shell.session.cursor = 42;
        shell.session.play();
        shot(*this, "desk");
        using A = ui::Action;
        std::ofstream report(path / "workspace-checks.txt");
        auto check = [&](bool ok, const string& msg) {
            report << (ok ? "PASS " : "FAIL ") << msg << std::endl;
            if (!ok)
                throw std::runtime_error(msg);
        };
        auto click = [&](ui::Panel& panel, A action, int index = -1, float drag = 0) {
            bool main = &panel == &shell.panel;
            auto it = std::find_if(panel.zones.begin(), panel.zones.end(),
                                   [&](const auto& z) { return z.action == action && z.index == index; });
            if (it == panel.zones.end())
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
        click(shell.panel, A::Menu, 2);
        check(shell.menu == 2, "Open View menu");
        shot(*this, "menu");
        click(shell.panel, A::Theme);
        check(shell.dark && shell.menu < 0, "Shared dark mode");
        repaint(*this);
        tracks.setWindowless(1030, 530);
        repaint(tracks);
        click(tracks.panel, A::Stop);
        check(!s.playing && s.cursor == 42, "Stop from Tracks");
        shot(tracks, "dark-tracks");
        shot(*this, "dark-desk");
        click(shell.panel, A::Play);
        check(s.playing, "Play from desk");
        shell.dark = false;
        shot(tracks, "tracks");
        click(shell.panel, A::Seek);
        check(std::abs(s.cursor - 60) < .01, "Seek from desk");
        click(tracks.panel, A::Mute, 0);
        click(tracks.panel, A::Solo, 1);
        click(tracks.panel, A::Gain, 1, -16);
        check(s.tracks[0].mute && s.tracks[1].solo && s.tracks[1].gain < -12, "Mute solo and gain");
        click(tracks.panel, A::Route, 0);
        repaint(tracks);
        click(tracks.panel, A::Assign, 3);
        check(s.tracks[0].input == 2, "Route menu");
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
        click(tracks.panel, A::Import);
        repaint(tracks);
        check(tracks.files, "Import browser opens");
        click(tracks.panel, A::Cancel);
        check(!tracks.files, "Import cancel");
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
        click("ch1.gain", 30);
        float gain = controls.at("ch1.gain");
        click("ch1.gain", 30, 1, true);
        expect(gain > .5f && controls.at("ch1.gain") > gain && controls.at("ch1.gain") < gain + .04f,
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
        expect(tempo.lit(now()) && !controls.at("fx.tap") && controls.at("fx.value") == changed &&
                   controls.at("fx.select") == 0 && tip.empty(),
               "Momentary tap and independent tempo");
        click("ch1.aux1", (sendUnity - controls.at("ch1.aux1")) * 165);
        expect(controls.at("ch1.aux1") == sendUnity, "Drag to AUX unity mark");
        click("ch1.aux1", 18, 1, true);
        expect(controls.at("ch1.aux1") > sendUnity, "Fine drag leaves unity mark");
        click("aux1.level", -18);
        click("aux1.level", 0, 2);
        expect(controls.at("aux1.level") == sendUnity, "Send master resets to 0 dB");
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
                cam.frame({board.master - 2, kit.theme.jacks - 3, masterWidth + 4, 103}, 1920, 1080);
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
        }
    }
};
} // namespace lab
int main(int argc, char** argv) {
    using namespace lab;
    auto bin = fs::absolute(argv[0]).parent_path();
    try {
        auto data = bin / "studio";
        if (!fs::exists(data))
            data = bin.parent_path() / "studio";
        Desk app(bin, data);
        app.workspace =
            argc < 2 || (!string(argv[1]).starts_with("--capture") && string(argv[1]) != "--verify");
        if (argc == 3 && string(argv[1]) == "--workspace-shots")
            app.review(argv[2]);
        else if (argc == 3 && string(argv[1]) == "--verify")
            app.verify(argv[2]);
        else if (argc == 3 && string(argv[1]) == "--capture")
            app.capture(argv[2]);
        else if (argc == 3 && string(argv[1]) == "--capture-4k")
            app.capture(argv[2], true);
        else {
            app.begin();
            app.showMaximized();
            app.requestKeyboardFocus();
            if (argc == 2 && string(argv[1]) == "--preview")
                app.tracks.open();
            app.runEventLoop();
        }
    } catch (const std::exception& e) {
        std::ofstream(bin / "error.txt") << e.what();
        return 1;
    }
    return 0;
}
