// SPDX-License-Identifier: GPL-3.0-or-later
#include "stage.hpp"
#include "track_colors.hpp"
#include <cstdio>
namespace lab::ui {
namespace {
constexpr float cw = WorkspaceLayout::cellWidth, ch = WorkspaceLayout::cellHeight;
constexpr unsigned white = 0xfff6f7f8, muted = 0xffb4bbc2;
constexpr std::array icons{"",         "iconDynamic",  "iconCondenser", "iconRibbon", "iconElectric",
                           "iconBass", "iconAcoustic", "iconDrums",     "iconKeys"};
constexpr std::array iconNames{"Automatic", "Dynamic",  "Condenser", "Ribbon", "Electric",
                               "Bass",      "Acoustic", "Drums",     "Keys"};
Rect arrangeRect(Rect cloud) {
    return {cloud.x + cloud.w - 99, cloud.y + 3, 74, 19};
}
Rect hiddenRect(Rect cloud) {
    return {cloud.x + cloud.w - 196, cloud.y + 3, 91, 19};
}
string outputPairLabel(const string& socketId) {
    if (!isStereoOutputSocket(socketId))
        return outputSocketLabel(socketId);
    const auto dot = socketId.rfind('.');
    if (dot == string::npos)
        return outputSocketLabel(socketId);
    const string stem = socketId.substr(0, dot);
    const string left = outputSocketLabel(stem + ".l");
    const string right = outputSocketLabel(stem + ".r");
    if (left.ends_with(" L") && right.ends_with(" R")) {
        const string lBase = left.substr(0, left.size() - 2);
        const string rBase = right.substr(0, right.size() - 2);
        if (lBase == rBase)
            return lBase + " L/R";
        size_t prefix = 0;
        while (prefix < lBase.size() && prefix < rBase.size() && lBase[prefix] == rBase[prefix])
            ++prefix;
        return lBase + "-" + rBase.substr(prefix);
    }
    return left + " / " + right;
}
} // namespace
string auditionLabel(AuditionTarget target, const Layout& board) {
    if (target.bus == AuditionBus::None)
        return "off";
    for (const auto& item : board.items) {
        if (item.type != Part::Socket || !socketMatchesAudition(item.id, target))
            continue;
        if (isStereoOutputSocket(item.id)) {
            if (target.legs == AuditionLegs::Stereo)
                return outputPairLabel(item.id);
            return outputSocketLabel(item.id) + " (Mono)";
        }
        return outputSocketLabel(item.id);
    }
    return "off";
}
void Stage::openAuditionMenu(string socketId, visage::Point screenPos, AuditionTarget current) {
    if (!isOutputSocket(socketId))
        return;
    auditionSocket = std::move(socketId);
    auditionCurrent = current;
    auditionCommand.reset();
    menuPoint = screenPos;
    mouse = screenPos;
    popup = Popup::Audition;
}
const char* sourceIconAsset(Icon icon) {
    const size_t idx = size_t(icon);
    return idx < icons.size() ? icons[idx] : "";
}
void applySourceProperty(SourceRegistry& registry, const std::vector<SourceId>& targets,
                         Stage::Field field, int value) {
    for (SourceId id : targets) {
        auto found = registry.sources.find(id);
        if (found == registry.sources.end())
            continue;
        auto& prop = found->second.properties;
        switch (field) {
        case Stage::Field::IconChoice:
            found->second.icon = Icon(value);
            break;
        case Stage::Field::Preset:
            if (value >= 0 && size_t(value) < presets.size())
                prop = presets.at(size_t(value));
            break;
        case Stage::Field::Signal:
            prop.signal = Signal(value);
            break;
        case Stage::Field::Link:
            prop.balanced = value == 0;
            if (prop.connector != Connector::Xlr)
                prop.connector = prop.balanced ? Connector::Trs : Connector::Ts;
            break;
        case Stage::Field::Connector:
            prop.connector = Connector(value);
            prop.balanced = prop.connector != Connector::Ts;
            break;
        case Stage::Field::Mic:
            prop.condenser = value != 0;
            prop.requiresPhantom = prop.condenser;
            break;
        case Stage::Field::Phantom:
            prop.requiresPhantom = value != 0;
            break;
        case Stage::Field::Step:
            prop.dbu = std::clamp(prop.dbu + float(value), -80.f, 24.f);
            break;
        default:
            break;
        }
    }
}
void applySourceLevel(SourceRegistry& registry, const std::vector<SourceId>& targets, float dbu) {
    const float clamped = std::clamp(std::round(dbu), -80.f, 24.f);
    for (SourceId id : targets) {
        if (auto found = registry.sources.find(id); found != registry.sources.end())
            found->second.properties.dbu = clamped;
    }
}
void drawSourcePropertiesPopup(Canvas& c, Paint& paint, const SourceRegistry& registry,
                               const std::vector<SourceId>& targets, bool iconsMode,
                               visage::Point menuPoint, visage::Point mouse, float width, float height,
                               Rect& outMenu, Rect& outLevel, std::vector<Stage::Control>& outControls,
                               bool allowHide) {
    outControls.clear();
    std::vector<const Source*> resolved;
    resolved.reserve(targets.size());
    for (SourceId id : targets) {
        if (auto it = registry.sources.find(id); it != registry.sources.end())
            resolved.push_back(&it->second);
    }
    if (resolved.empty()) {
        outMenu = {};
        outLevel = {};
        return;
    }
    const Source& primary = *resolved.front();
    const bool batch = resolved.size() > 1;
    std::vector<const Source*> playbackTargets;
    for (const Source* s : resolved)
        if (!s->id.live())
            playbackTargets.push_back(s);
    const bool hasPlayback = !playbackTargets.empty();
    auto allSame = [&](auto getter) {
        const auto firstVal = getter(*resolved.front());
        for (size_t i = 1; i < resolved.size(); ++i)
            if (getter(*resolved[i]) != firstVal)
                return false;
        return true;
    };
    const float w = 366.f;
    const float footerStart = hasPlayback ? 454.f : 410.f;
    const float baseH = iconsMode ? 394.f : (allowHide ? footerStart + 46.f : footerStart + 24.f);
    const float availH = std::max(240.f, height - 48.f);
    const float sy = baseH > availH ? std::clamp(availH / baseH, 0.70f, 1.0f) : 1.0f;
    const float h = std::round(baseH * sy);
    auto Y = [&](float dy) { return dy * sy; };
    const float btnH = sy < 0.999f ? std::max(20.f, std::round(28.f * sy)) : 28.f;
    const float fontScale = sy < 0.999f ? (0.55f + 0.45f * sy) : 1.0f;
    float menuAnchor = menuPoint.x;
    menuAnchor += menuAnchor + w + 84 < width ? 76.f : -w - 76.f;
    const float x = std::clamp(menuAnchor, 8.f, std::max(8.f, width - w - 8.f));
    const float y = std::clamp(menuPoint.y, 40.f, std::max(40.f, height - h - 8.f));
    outMenu = {x, y, w, h};
    auto fill = [&](Rect box, unsigned col, float radius = 0) {
        c.setColor(col);
        c.roundedRectangle(box.x, box.y, box.w, box.h, radius);
    };
    auto label = [&](const string& text, float dx, float dy, float span, float size, unsigned color,
                     bool left = false) {
        paint.label(c, text, x + dx, y + Y(dy), span, size * fontScale, color, false, left);
    };
    auto button = [&](Stage::Field field, int value, string text, float dx, float dy, float span,
                      bool on = false, bool warn = false) {
        Rect r{x + dx, y + Y(dy), span, btnH};
        outControls.push_back({r, field, value});
        fill({r.x, r.y + 1, r.w, r.h}, 0x6cffffff, 4);
        fill(r, 0xff0b0c0f, 4);
        c.setColor(visage::Brush::vertical(
            visage::Color(on ? 0xff7395ad : warn ? 0xff5a3330 : 0xff56585b),
            visage::Color(on ? 0xffb9dbf7 : warn ? 0xff3b201e : 0xff303135)));
        c.roundedRectangle(r.x + 1, r.y + (on ? 3 : 1), r.w - 2, r.h - 4, 3);
        c.setColor(on ? 0x57000000 : warn ? 0x66ff9988 : 0x36ffffff);
        c.roundedRectangleBorder(r.x + 2, r.y + (on ? 3 : 1), r.w - 4, r.h - 5, 3, 1);
        if (r.contains(mouse.x, mouse.y))
            fill({r.x + 1, r.y + 2, r.w - 2, r.h - 4}, 0x1affffff, 3);
        paint.label(c, text, r.x + span / 2, r.y + btnH * 0.5f + (on ? 1.f : -1.f), span - 6,
                    (span < 90 ? 13.f : 14.f) * fontScale,
                    on ? 0xff061627 : warn ? 0xffffc0b5 : white, false, false);
    };
    for (int i = 1; i <= 4; ++i) {
        const float sp = float(i) * 2.f;
        fill({x - sp, y + 4 - sp, w + 2 * sp, h + 2 * sp}, 0x1c000000, 8.f + sp);
    }
    c.setColor(visage::Brush::vertical(visage::Color(0xff303236), visage::Color(0xff1c1e21)));
    c.roundedRectangle(outMenu.x, outMenu.y, outMenu.w, outMenu.h, 8);
    c.setColor(0xff62666b);
    c.roundedRectangleBorder(x, y, w, h, 8, 1);
    if (iconsMode) {
        const bool sameIcon = allSame([](const Source& s) { return s.icon; });
        label(batch ? ("Source icon (" + std::to_string(resolved.size()) + ")") : "Source icon",
              116, 29, 196, 20, white, true);
        button(Stage::Field::IconChoice, 0, "Automatic", 218, 15, 102,
               sameIcon && primary.icon == Icon::Auto);
        button(Stage::Field::Close, 0, "×", 325, 15, 28);
        fill({x + 14, y + Y(58), w - 28, 1}, 0x32ffffff);
        for (int i = 1; i < int(icons.size()); ++i) {
            float xx = 13 + 86.f * ((i - 1) % 4), yy = 76 + 132.f * ((i - 1) / 4);
            Rect r{x + xx, y + Y(yy), 81, std::round(121.f * sy)};
            bool chosen = sameIcon && int(primary.icon) == i;
            outControls.push_back({r, Stage::Field::IconChoice, i});
            fill(r, chosen ? 0xff405972 : r.contains(mouse.x, mouse.y) ? 0xff40464e : 0xff1b1e22, 6);
            c.setColor(chosen ? 0xff9ad6ff : 0x30ffffff);
            c.roundedRectangleBorder(r.x, r.y, r.w, r.h, 6, 1);
            paint.sprite(c, icons[i], r.x + 40.5f, r.y + 48.f * sy, 1.58f * sy);
            label(iconNames[i], xx + 40.5f, yy + 100, 72, 14, white);
        }
        label("Icons only change how a source looks.", 183, 362, 320, 14, muted);
        return;
    }
    const auto& p = primary.properties;
    const bool sameSignal = allSame([](const Source& s) { return s.properties.signal; });
    const bool sameConn = allSame([](const Source& s) { return s.properties.connector; });
    const bool sameBal = allSame([](const Source& s) { return s.properties.balanced; });
    const bool sameCond = allSame([](const Source& s) { return s.properties.condenser; });
    const bool samePhantom = allSame([](const Source& s) { return s.properties.requiresPhantom; });
    const bool sameDbu = allSame([](const Source& s) { return int(std::round(s.properties.dbu)); });
    const bool anyMic = std::any_of(resolved.begin(), resolved.end(), [](const Source* s) {
        return s->properties.signal == Signal::Microphone;
    });
    const char* asset = p.connector == Connector::Xlr  ? "sourceXlr"
                        : p.connector == Connector::Ts ? "sourceTS"
                                                       : "sourceTRS";
    paint.sprite(c, asset, x + 36, y + Y(31), 1.15f * sy);
    label(batch ? (std::to_string(resolved.size()) + " sources") : primary.name, 148, 22, 164, 19,
          white, true);
    label(batch ? "BATCH EDIT · ALL SELECTED"
                : (primary.id.live() ? "SIMULATED LIVE INPUT" : "PLAYBACK SOURCE"),
          148, 42, 164, 11.5f, batch ? 0xff94d8ff : muted, true);
    button(Stage::Field::Pick, 0, "Icon…", 244, 12, 70);
    button(Stage::Field::Close, 0, "×", 322, 12, 30);
    auto caption = [&](string str, float dy) { label(str, 181, dy, 330, 13, muted, true); };
    caption("Preset", 67);
    const char* names[] = {"Dynamic mic", "Condenser mic", "Instrument", "Balanced line",
                           "Unbalanced line"};
    constexpr int profile[] = {0, 1, 4, 2, 3};
    for (int i = 0; i < 3; ++i)
        button(Stage::Field::Preset, profile[i], names[i], 15 + 113.f * i, 80, 109);
    for (int i = 3; i < 5; ++i)
        button(Stage::Field::Preset, profile[i], names[i], 15 + 170.f * (i - 3), 113, 165);
    caption("Signal type", 159);
    for (int i = 0; i < 4; ++i)
        button(Stage::Field::Signal, i, std::array{"Mic", "Line", "Instrument", "Custom"}[i],
               15 + 85.f * i, 172, 81, sameSignal && i == int(p.signal));
    caption("Output connector", 217);
    for (int i = 0; i < 3; ++i)
        button(Stage::Field::Connector, i, std::array{"XLR male", "1/4\" TRS", "1/4\" TS"}[i],
               15 + 113.f * i, 229, 109, sameConn && i == int(p.connector));
    for (int i = 0; i < 2; ++i)
        button(Stage::Field::Link, i, i ? "Unbalanced" : "Balanced", 15 + 85.f * i, 265, 81,
               sameBal && p.balanced == (i == 0));
    if (anyMic)
        for (int i = 0; i < 2; ++i)
            button(Stage::Field::Mic, i, i ? "Condenser" : "Dynamic", 185 + 85.f * i, 265, 81,
                   sameSignal && sameCond && p.condenser == (i == 1));
    label("+48V phantom power", 98, 320, 164, 13, muted, true);
    for (int i = 0; i < 2; ++i)
        button(Stage::Field::Phantom, i, i ? "Required" : "Off", 185 + 85.f * i, 306, 81,
               samePhantom && p.requiresPhantom == (i == 1));
    char levelText[32];
    if (sameDbu)
        std::snprintf(levelText, sizeof(levelText), "%+.0f dBu", double(p.dbu));
    else
        std::snprintf(levelText, sizeof(levelText), "Mixed");
    caption("Nominal output", 356);
    label(levelText, 302, 356, 90, 17, sameDbu ? 0xffa6daff : 0xffffcf86);
    button(Stage::Field::Step, -1, "−", 15, 373, 32);
    button(Stage::Field::Step, 1, "+", 319, 373, 32);
    outLevel = {x + 62, y + Y(373), 242, btnH};
    outControls.push_back({outLevel, Stage::Field::Level, 0});
    fill({outLevel.x, outLevel.y + btnH * 0.43f, outLevel.w, 5.f * sy}, 0xff0b0d0e, 2);
    float tip = outLevel.x + outLevel.w * (p.dbu + 80) / 104;
    for (int i = 0; i <= 13; ++i)
        fill({outLevel.x + i * outLevel.w / 13, outLevel.y + btnH * 0.21f, 1, 3}, muted);
    const float knobH = std::max(16.f, std::round(22.f * sy));
    const float knobY = outLevel.y + (btnH - knobH) * 0.5f;
    fill({tip - 7, knobY, 14, knobH}, 0xff101114, 2);
    c.setColor(visage::Brush::vertical(visage::Color(0xffe8e8e8), visage::Color(0xff909090)));
    c.roundedRectangle(tip - 6, knobY + 1, 12, knobH - 3, 2);
    fill({tip - 1, knobY + 2, 2, knobH - 6}, 0xff242427);
    if (hasPlayback) {
        caption("Track color", 415);
        const unsigned curCol = playbackTargets.front()->color;
        const bool sameColor = std::all_of(playbackTargets.begin(), playbackTargets.end(),
                                           [&](const Source* s) { return s->color == curCol; });
        const float swH = std::max(14.f, std::round(19.f * sy));
        for (int j = 0; j < int(trackColors); ++j) {
            Rect sw{x + 15.f + j * 21.f, y + Y(427.f), 19.f, swH};
            c.setColor(visage::Brush::vertical(visage::Color(light[j]), visage::Color(deep[j])));
            c.roundedRectangle(sw.x, sw.y, sw.w, sw.h, 3.f);
            if (sw.contains(mouse.x, mouse.y) || (sameColor && int(curCol) == j)) {
                c.setColor(white);
                c.roundedRectangleBorder(sw.x, sw.y, sw.w, sw.h, 3.f, 1.4f);
            }
            if (sameColor && int(curCol) == j) {
                c.setColor(white);
                c.circle(sw.x + 6.5f, sw.y + (swH - 6.f) * 0.5f, 6.f);
            }
            outControls.push_back({sw, Stage::Field::ColorChoice, j});
        }
    }
    if (allowHide) {
        fill({x + 14, y + Y(footerStart), w - 28, 1}, 0x2cffffff);
        button(Stage::Field::HideSource, 0,
               batch ? ("Hide & disable " + std::to_string(resolved.size()) + " sources")
                     : "Hide & disable source",
               15, footerStart + 9.f, w - 30, false, true);
    } else {
        label("Controls input level and +48V gating", 183, footerStart + 10.f, 312, 12, muted);
    }
}
bool Stage::sync(const Session& s, const Layout& board, float wood) {
    collisionWood = wood;
    if (!registry.sync(s, live))
        return false;
    layout.sync(registry);
    std::erase_if(brightness, [&](const auto& pair) { return !registry.sources.contains(pair.first); });
    std::erase_if(selection, [&](SourceId id) {
        auto it = registry.sources.find(id);
        return it == registry.sources.end() || it->second.hidden;
    });
    std::erase_if(propertyTargets, [&](SourceId id) { return !registry.sources.contains(id); });
    bay.reconcile(registry, board);
    layout.enforceClearance(board, wood, bay);
    if (held)
        finish(false, board);
    if (drag == Drag::Source || drag == Drag::Marquee)
        drag = Drag::None;
    if ((propertyTargets.empty() && !registry.sources.contains(active)) &&
        (popup == Popup::Properties || popup == Popup::Icons || drag == Drag::Source))
        dismiss();
    return true;
}
bool Stage::down(const visage::MouseEvent& e, Location p, const Layout& board, float wood) {
    collisionWood = wood;
    renameBoardCommand = false;
    mouse = e.position;
    cursor = p;
    if (popup == Popup::Confirm) {
        if (accept.contains(mouse.x, mouse.y))
            finish(true, board);
        else if (cancel.contains(mouse.x, mouse.y))
            finish(false, board);
        return true;
    }
    if (popup != Popup::None) {
        if (!menu.contains(mouse.x, mouse.y)) {
            dismiss();
            return true;
        }
        for (auto control : controls) {
            if (!control.box.contains(mouse.x, mouse.y))
                continue;
            int v = control.value;
            if (control.field == Field::Set) {
                popup = v ? Popup::Set : Popup::Console;
                return true;
            }
            if (control.field == Field::Group) {
                command = std::pair{GroupSet(v / 2), bool(v % 2)};
                dismiss();
                return true;
            }
            if (control.field == Field::RenameBoard) {
                renameBoardCommand = true;
                dismiss();
                return true;
            }
            if (control.field == Field::AuditionChoice) {
                const auto base = auditionFromSocket(auditionSocket, false);
                if (v == 0)
                    auditionCommand = base;
                else if (v == 1)
                    auditionCommand = AuditionTarget{base.bus, AuditionLegs::LeftOnly};
                else if (v == 2)
                    auditionCommand = AuditionTarget{base.bus, AuditionLegs::RightOnly};
                else
                    auditionCommand = AuditionTarget{AuditionBus::None, AuditionLegs::Stereo};
                dismiss();
                return true;
            }
            if (control.field == Field::Order) {
                layout.arrange(registry, Arrangement(v));
                layout.enforceClearance(board, wood, bay);
                dismiss();
                return true;
            }
            if (control.field == Field::Close) {
                dismiss();
                return true;
            }
            if (control.field == Field::ShowSource) {
                if (v >= 0 && size_t(v) < hiddenList.size()) {
                    const SourceId sid = hiddenList[size_t(v)];
                    if (auto it = registry.sources.find(sid); it != registry.sources.end()) {
                        it->second.hidden = false;
                        feedback = "Restored " + it->second.name;
                    }
                    layout.sync(registry);
                    layout.enforceClearance(board, wood, bay);
                    hiddenChanged = true;
                    if (registry.hiddenCount() == 0)
                        dismiss();
                }
                return true;
            }
            if (control.field == Field::ShowAll) {
                for (auto& [_, src] : registry.sources)
                    src.hidden = false;
                layout.sync(registry);
                layout.enforceClearance(board, wood, bay);
                hiddenChanged = true;
                feedback = "Restored all hidden sources";
                dismiss();
                return true;
            }
            if (propertyTargets.empty() && registry.sources.contains(active))
                propertyTargets = {active};
            if (propertyTargets.empty()) {
                dismiss();
                return true;
            }
            if (control.field == Field::Pick) {
                popup = Popup::Icons;
            } else if (control.field == Field::IconChoice) {
                applySourceProperty(registry, propertyTargets, control.field, v);
                popup = Popup::Properties;
            } else if (control.field == Field::ColorChoice) {
                colorCommand = std::pair{propertyTargets, unsigned(v)};
                for (SourceId sid : propertyTargets) {
                    if (!sid.live()) {
                        for (auto& [k, src] : registry.sources)
                            if (k.track == sid.track)
                                src.color = unsigned(v) % trackColors;
                    }
                }
            } else if (control.field == Field::HideSource) {
                int countHidden = 0;
                string lastName;
                for (SourceId sid : propertyTargets) {
                    if (auto it = registry.sources.find(sid); it != registry.sources.end()) {
                        it->second.hidden = true;
                        lastName = it->second.name;
                        ++countHidden;
                    }
                    selection.erase(sid);
                }
                bay.reconcile(registry, board);
                layout.sync(registry);
                layout.enforceClearance(board, wood, bay);
                hiddenChanged = true;
                if (countHidden > 0)
                    feedback = countHidden == 1
                                   ? ("Hidden & disabled " + lastName)
                                   : ("Hidden & disabled " + std::to_string(countHidden) + " sources");
                dismiss();
            } else if (control.field == Field::Level) {
                drag = Drag::Level;
                move(p, mouse.x, board, wood);
            } else {
                applySourceProperty(registry, propertyTargets, control.field, v);
            }
            return true;
        }
        return true;
    }
    auto r = layout.cloud;
    auto id = socket(p);
    auto input = port(p, board);
    if (held) {
        if (e.shouldTriggerPopup()) {
            finish(false, board);
            return true;
        }
        if (handle(p, board, wood) || WorkspaceLayout::optionsTab(board.w, board.h)
                                          .contains(p.x - layout.desk.x, p.y - layout.desk.y) ||
            WorkspaceLayout::boardNameTab(board.h)
                .contains(p.x - layout.desk.x, p.y - layout.desk.y))
            return true;
        if (id || !input.empty())
            patch(id.value_or(SourceId{}), input, board);
        else if (!r.contains(p.x, p.y) &&
                 !Rect{layout.desk.x - wood, layout.desk.y, board.w + wood * 2, board.h}.contains(p.x,
                                                                                                  p.y)) {
            feedback = original ? "Cable disconnected" : "Patch cancelled";
            resetPatch();
        } else if (r.contains(p.x, p.y) && p.y >= r.y + WorkspaceLayout::header) {
            bool blank = true;
            for (auto& [_, pos] : layout.positions)
                if (Rect{r.x + pos.x, r.y + pos.y, cw, ch}.contains(p.x, p.y))
                    blank = false;
            if (blank) {
                feedback = original ? "Cable disconnected" : "Patch cancelled";
                resetPatch();
            }
        } else
            feedback = "Choose a source connector or a channel MIC or LINE input";
        return true;
    }
    if (r.contains(p.x, p.y)) {
        anchor = p;
        if (p.x > r.x + r.w - 8 || p.y > r.y + r.h - 8) {
            drag = Drag::Resize;
            grip = {p.x - r.x - r.w, p.y - r.y - r.h};
            bool corner = p.x > r.x + r.w - 17 && p.y > r.y + r.h - 17;
            resizeX = corner || p.x > r.x + r.w - 8;
            resizeY = corner || p.y > r.y + r.h - 8;
        } else if (arrangeRect(r).contains(p.x, p.y)) {
            menuPoint = mouse;
            popup = Popup::Arrange;
        } else if (registry.hiddenCount() > 0 && hiddenRect(r).contains(p.x, p.y)) {
            menuPoint = mouse;
            hiddenScroll = 0;
            popup = Popup::Hidden;
        } else if (p.y < r.y + WorkspaceLayout::header) {
            drag = Drag::Cloud;
            grip = {p.x - r.x, p.y - r.y};
        } else {
            bool add = e.isMainModifier() || e.isShiftDown();
            for (auto i = layout.positions.rbegin(); i != layout.positions.rend(); ++i) {
                auto pos = i->second;
                Rect hit{r.x + pos.x + 3, r.y + pos.y + 1, cw - 6, ch - 4};
                if (!hit.contains(p.x, p.y))
                    continue;
                active = i->first;
                if (e.shouldTriggerPopup()) {
                    propertyTargets.clear();
                    if (selection.contains(active) && selection.size() > 1) {
                        for (SourceId sid : selection)
                            if (registry.sources.contains(sid))
                                propertyTargets.push_back(sid);
                    } else {
                        selection.clear();
                        selection.insert(active);
                        propertyTargets.push_back(active);
                    }
                    menuPoint = mouse;
                    popup = Popup::Properties;
                    return true;
                }
                if (add && selection.erase(active))
                    return true;
                if (!add && !selection.contains(active))
                    selection.clear();
                selection.insert(active);
                connectorClick = id == active && !add;
                moved = false;
                origins.clear();
                for (auto key : selection)
                    if (auto posIt = layout.positions.find(key); posIt != layout.positions.end())
                        origins[key] = posIt->second;
                drag = Drag::Source;
                return true;
            }
            if (!add)
                selection.clear();
            initial = selection;
            drag = Drag::Marquee;
            marquee = {p.x, p.y, 0, 0};
        }
        return true;
    }
    if (!e.shouldTriggerPopup() && !input.empty()) {
        patch({}, input, board);
        return true;
    }
    if (WorkspaceLayout::optionsTab(board.w, board.h)
            .contains(p.x - layout.desk.x, p.y - layout.desk.y)) {
        popup = Popup::Console;
        menuPoint = mouse;
        return true;
    }
    if (handle(p, board, wood)) {
        grip = {p.x - layout.desk.x, p.y - layout.desk.y};
        drag = Drag::Desk;
        return true;
    }
    return false;
}
void Stage::release(Location p, const Layout& board) {
    if (drag == Drag::Source && !moved && connectorClick && socket(p) == active)
        patch(active, {}, board);
    if (drag == Drag::Cloud || drag == Drag::Desk || drag == Drag::Resize)
        layout.enforceClearance(board, collisionWood, bay);
    drag = Drag::None;
}
bool Stage::move(Location p, float sx, const Layout& board, float wood, float zoom) {
    cursor = p;
    switch (drag) {
    case Drag::Desk: {
        const Location target{p.x - grip.x, p.y - grip.y};
        layout.moveDesk({target.x - layout.desk.x, target.y - layout.desk.y}, board, wood, bay);
        break;
    }
    case Drag::Cloud: {
        const Location target{p.x - grip.x, p.y - grip.y};
        layout.moveCloud({target.x - layout.cloud.x, target.y - layout.cloud.y}, board, wood, bay);
        break;
    }
    case Drag::Source:
        moved = moved || std::hypot(p.x - anchor.x, p.y - anchor.y) * zoom >= 4;
        if (moved) {
            layout.moveGroup(origins, {p.x - anchor.x, p.y - anchor.y});
            layout.enforceClearance(board, wood, bay);
        }
        break;
    case Drag::Resize:
        layout.resize(registry, resizeX ? p.x - layout.cloud.x - grip.x : layout.cloud.w,
                      resizeY ? p.y - layout.cloud.y - grip.y : layout.cloud.h, board, wood, bay);
        break;
    case Drag::Marquee: {
        auto r = layout.cloud;
        p.x = std::clamp(p.x, r.x, r.x + r.w);
        p.y = std::clamp(p.y, r.y + WorkspaceLayout::header, r.y + r.h);
        marquee = {std::min(anchor.x, p.x), std::min(anchor.y, p.y), std::abs(p.x - anchor.x),
                   std::abs(p.y - anchor.y)};
        selection = initial;
        for (auto& [id, pos] : layout.positions) {
            float x = r.x + pos.x, y = r.y + pos.y;
            if (x + cw - 4 > marquee.x && x + 4 < marquee.x + marquee.w && y + ch - 4 > marquee.y &&
                y + 2 < marquee.y + marquee.h)
                selection.insert(id);
        }
        break;
    }
    case Drag::Level:
        if (!propertyTargets.empty())
            applySourceLevel(registry, propertyTargets,
                             -80.f + 104.f * clamp((sx - level.x) / std::max(1.f, level.w)));
        else if (auto i = registry.sources.find(active); i != registry.sources.end())
            i->second.properties.dbu =
                std::round(-80 + 104 * clamp((sx - level.x) / std::max(1.f, level.w)));
        break;
    default:
        return false;
    }
    return true;
}
void Stage::scrollPopup(int delta) {
    if (popup != Popup::Hidden || hiddenList.empty())
        return;
    hiddenScroll = std::max(0, hiddenScroll + delta);
}
void Stage::updateLamps(const SourceLevels& levels, const Theme& theme, double time) {
    float elapsed = time < 0 || lastLight < 0 ? 9999.f : std::max(0.f, float((time - lastLight) * 1000));
    lastLight = time;
    for (auto& [id, peak] : levels) {
        auto& lamps = brightness[id];
        int lit = sourceSegments(peak);
        for (int i = 0; i < int(lamps.size()); ++i)
            lamps[i] = approach(lamps[i], i < lit ? 1.f : 0.f, elapsed, theme.ledRise, theme.ledFall);
    }
}
void Stage::draw(Canvas& c, Paint& paint, const Camera& cam, float width, float height) {
    auto r = layout.cloud;
    float z = cam.z;
    auto x = [&](float px) { return (r.x + px - cam.x) * z + width / 2; };
    auto y = [&](float py) { return (r.y + py - cam.y) * z + height / 2; };
    if (x(0) > width || x(r.w) < 0 || y(0) > height || y(r.h) < 34)
        return;
    auto label = [&](const string& text, float px, float py, float span, float size, unsigned color,
                     bool left = false) {
        paint.label(c, text, x(px), y(py), span * z, size * z, color, false, left);
    };
    auto fill = [&](float px, float py, float w, float h, unsigned color, float radius = 0) {
        c.setColor(color);
        if (radius)
            c.roundedRectangle(x(px), y(py), w * z, h * z, radius * z);
        else
            c.rectangle(x(px), y(py), w * z, h * z);
    };
    auto circle = [&](float px, float py, float d, unsigned col) {
        c.setColor(col);
        c.circle(x(px - d / 2), y(py - d / 2), d * z);
    };
    Paint::glass(c, {x(0), y(0), r.w * z, r.h * z}, z, 10);
    fill(9, 24, r.w - 18, .8f, 0x55ffffff);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j)
            circle(13 + 4.f * j, 9 + 4.f * i, 1.8f, muted);
    label("SOURCE CLOUD", 80, 12.5f, 111, 13, white, true);
    size_t visiblePlayback = 0, visibleLive = 0, hiddenN = 0;
    for (const auto& [_, src] : registry.sources) {
        if (src.hidden)
            ++hiddenN;
        else if (src.id.live())
            ++visibleLive;
        else
            ++visiblePlayback;
    }
    if (r.w >= (hiddenN > 0 ? 520.f : 437.f))
        label(std::to_string(visiblePlayback) + " playback     /     " + std::to_string(visibleLive) +
                  " simulated live",
              239, 12.5f, 179, 11, muted, true);
    if (hiddenN > 0) {
        auto hr = hiddenRect(r);
        bool hOver = Rect{x(hr.x - r.x), y(3), hr.w * z, hr.h * z}.contains(mouse.x, mouse.y) ||
                     popup == Popup::Hidden;
        fill(r.w - 196, 3, 91, 19, hOver ? 0x55ffb85c : 0x2cffa94d, 4);
        c.setColor(hOver ? 0xffffcb7c : 0x88ffb85c);
        c.roundedRectangleBorder(x(r.w - 196), y(3), 91 * z, 19 * z, 4 * z, 1.f * z);
        label("Hidden (" + std::to_string(hiddenN) + ")", r.w - 150.5f, 12.5f, 84, 11.5f, 0xffffd89c);
    }
    auto order = arrangeRect(r);
    bool over = Rect{x(order.x - r.x), y(3), order.w * z, order.h * z}.contains(mouse.x, mouse.y);
    fill(r.w - 99, 3, 74, 19, over ? 0x44ffffff : 0x18ffffff, 4);
    label("Arrange", r.w - 68, 12.5f, 55, 12, white);
    c.setColor(white);
    c.triangle(x(r.w - 40), y(11), x(r.w - 33), y(11), x(r.w - 36.5f), y(15));
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j)
            circle(r.w - 16 + 4.f * j, 9 + 4.f * i, 1.8f, muted);
    if (registry.sources.empty())
        label("Import audio (Ctrl+I) or add simulated inputs in F2", r.w / 2, 54, r.w - 50, 14, muted);
    else if (layout.positions.empty())
        label("All sources hidden — open Hidden to restore them", r.w / 2, 54, r.w - 50, 14, muted);
    auto source = [&](const Source& s, Location pos) {
        float cx = pos.x + WorkspaceLayout::socketOffset.x, cy = pos.y + WorkspaceLayout::socketOffset.y;
        if (x(pos.x) > width || x(pos.x + cw) < 0 || y(pos.y) > height || y(pos.y + ch) < 34)
            return;
        bool liveInput = s.id.live();
        unsigned tag = liveInput ? 0xffc44743 : light[s.color],
                 ink = liveInput ? white : darkInk[s.color];
        auto conn = s.properties.connector;
        bool xlr = conn == Connector::Xlr;
        bool highlight = Rect{x(pos.x), y(pos.y), cw * z, ch * z}.contains(mouse.x, mouse.y) ||
                         (s.id == active && (drag == Drag::Source || popup == Popup::Properties));
        if (selection.contains(s.id)) {
            fill(pos.x + 1, pos.y, cw - 2, ch - 1, 0x3680bdf2, 6);
            c.setColor(0xcca3dafc);
            c.roundedRectangleBorder(x(pos.x + 1), y(pos.y), (cw - 2) * z, (ch - 1) * z, 6 * z, 1.2f * z);
        }
        auto icon = s.illustration();
        if (icon != Icon::Auto)
            paint.sprite(c, icons[int(icon)], x(pos.x + 29), y(pos.y + 24), z * 1.05f);
        const float mx = pos.x + cw - 14, my = pos.y + 12;
        fill(mx - 6.8f, my - 2.8f, 13.6f, 28.5f, 0xff121517, 2.3f);
        fill(mx - 5.8f, my - 1.8f, 11.6f, 26.5f, 0xff05080a, 1.5f);
        static const std::array<float, 5> emptyLamps{};
        const auto lampIt = brightness.find(s.id);
        const auto& lamps = lampIt != brightness.end() ? lampIt->second : emptyLamps;
        for (int i = 0; i < int(lamps.size()); ++i) {
            float yy = my + 21.5f - i * 4.95f;
            float glow = lamps[i];
            if (glow < .999f)
                paint.sprite(c, "meterOff", x(mx), y(yy), .8f * z);
            if (glow > .001f) {
                const char* lit = i == 4 ? "meterRed" : i == 3 ? "meterAmber" : "meterGreen";
                unsigned tint = i == 4 ? 0xff2917 : i == 3 ? 0xffad16 : 0x56f768;
                fill(mx - 6.4f, yy - 2.7f, 12.8f, 5.4f, (unsigned(45 * glow) << 24) | tint, 2.5f);
                paint.sprite(c, lit, x(mx), y(yy), .8f * z, 0, 0xffffff | (unsigned(255 * glow) << 24));
            }
        }
        if (highlight)
            circle(cx, cy, xlr ? 37.f : 29.f, tag);
        for (int k = 1; k <= 4; ++k)
            circle(cx, cy + 1.4f, (xlr ? 33.f : 23.f) + k, 0x24000000);
        const char* asset = xlr ? "sourceXlr" : conn == Connector::Ts ? "sourceTS" : "sourceTRS";
        paint.sprite(c, asset, x(cx), y(cy), z);
        if (!xlr)
            label(conn == Connector::Ts ? "TS" : "TRS", cx + 11, pos.y + 9, 17, 8, muted);
        float ty = pos.y + ch - 19;
        fill(pos.x + 6, ty + 1.4f, cw - 12, 15, 0x80000000, 3);
        fill(pos.x + 6, ty, cw - 12, 15, tag, 3);
        fill(pos.x + 8, ty, cw - 16, .8f, 0x48ffffff);
        if (liveInput)
            circle(pos.x + 12, ty + 7.5f, 5, ink);
        else {
            c.setColor(ink);
            c.triangle(x(pos.x + 10), y(ty + 4), x(pos.x + 10), y(ty + 11), x(pos.x + 15.5f),
                       y(ty + 7.5f));
        }
        if (liveInput) {
            label("LIVE", pos.x + 36, ty + 7.5f, 34, 10.5f, ink);
            fill(pos.x + 56, ty + 3, .7f, 9, 0x66ffffff);
            label(std::to_string(s.number), pos.x + 69, ty + 7.5f, 19, 11, ink);
        } else {
            label(std::to_string(s.number), pos.x + 21, ty + 7.5f, 13, 10, ink);
            fill(pos.x + 29, ty + 3, .7f, 9, 0x44000000);
            auto name = visage::String::convertToUtf32(s.name);
            if (name.size() > 8)
                name = name.substr(0, 5) + U"…" + name.substr(name.size() - 2);
            label(visage::String::convertToUtf8(name), pos.x + 57, ty + 7.5f, 49, 11.4f, ink, true);
        }
    };
    for (auto& [id, s] : registry.sources) {
        if (s.hidden || (drag == Drag::Source && id == active))
            continue;
        if (auto posIt = layout.positions.find(id); posIt != layout.positions.end())
            source(s, posIt->second);
    }
    if (drag == Drag::Source) {
        auto srcIt = registry.sources.find(active);
        auto posIt = layout.positions.find(active);
        if (srcIt != registry.sources.end() && !srcIt->second.hidden && posIt != layout.positions.end())
            source(srcIt->second, posIt->second);
    }
    if (drag == Drag::Marquee) {
        fill(marquee.x - r.x, marquee.y - r.y, marquee.w, marquee.h, 0x3978bfff);
        c.setColor(0xffa1cff9);
        c.roundedRectangleBorder(x(marquee.x - r.x), y(marquee.y - r.y), marquee.w * z, marquee.h * z, 1,
                                 1);
    }
    c.setColor(muted);
    for (float i : {5.f, 9.f, 13.f})
        c.segment(x(r.w - i), y(r.h - 4), x(r.w - 4), y(r.h - i), 1.2f * z, true);
}
void Stage::drawMenu(Canvas& c, Paint& paint, float width, float height) {
    controls.clear();
    if (popup == Popup::None)
        return;
    if (popup == Popup::Confirm) {
        float x = width * .5f, y = height * .5f;
        c.setColor(0x78000000);
        c.rectangle(0, 34, width, height - 34);
        c.setColor(0xff191c20);
        c.roundedRectangle(x - 268, y - 104, 536, 208, 11);
        c.setColor(0xff454c53);
        c.roundedRectangleBorder(x - 268, y - 104, 536, 208, 11, 1);
        auto row = [&](string text, float offset, float size, unsigned color) {
            paint.label(c, text, x, y + offset, 486, size, color, false, true);
        };
        row("Confirm patch", -73, 21, white);
        if (!proposal)
            return;
        auto propSrc = registry.sources.find(proposal->source);
        const string propName = propSrc != registry.sources.end() ? propSrc->second.name : string("Source");
        row(propName + "    →    " + inputLabel(proposal->input), -40, 16, white);
        auto old = bay.at(proposal->input);
        if (bay.cables.contains(old)) {
            auto oldSrc = registry.sources.find(old);
            const string oldName = oldSrc != registry.sources.end() ? oldSrc->second.name : string("previous source");
            row("Replaces " + oldName + " on this input.", -12, 15, 0xffffbe70);
        } else if (auto cabIt = bay.cables.find(proposal->source); cabIt != bay.cables.end())
            row("Disconnects this source from " + inputLabel(cabIt->second) + ".", -12, 15, 0xffffbe70);
        row(warning, 14, 15, 0xffffbe70);
        cancel = {x - 23, y + 47, 113, 36};
        accept = {x + 100, y + 47, 144, 36};
        for (auto b : {cancel, accept}) {
            bool ok = b.x == accept.x;
            c.setColor(ok ? 0xffffb661 : 0xff353b42);
            c.roundedRectangle(b.x, b.y, b.w, b.h, 6);
            paint.label(c, ok ? "Connect" : "Cancel", b.x + b.w / 2, b.y + 18, b.w, 16,
                        ok ? 0xff201912 : white);
        }
        return;
    }
    if (popup == Popup::Properties || popup == Popup::Icons) {
        std::vector<SourceId> targets = propertyTargets;
        if (targets.empty() && registry.sources.contains(active))
            targets.push_back(active);
        drawSourcePropertiesPopup(c, paint, registry, targets, popup == Popup::Icons, menuPoint,
                                  mouse, width, height, menu, level, controls, true);
        return;
    }
    const bool hiddenDrawer = popup == Popup::Hidden;
    if (hiddenDrawer) {
        hiddenList.clear();
        for (const auto& [id, src] : registry.sources)
            if (src.hidden)
                hiddenList.push_back(id);
        if (hiddenList.empty()) {
            dismiss();
            return;
        }
        const int maxVisible = std::max(3, std::min(9, int(std::max(140.f, height - 150.f) / 34.f)));
        const int visibleRows = std::min(int(hiddenList.size()), maxVisible);
        const int maxScroll = std::max(0, int(hiddenList.size()) - visibleRows);
        hiddenScroll = std::clamp(hiddenScroll, 0, maxScroll);
        const bool scrollable = maxScroll > 0;
        const float dw = scrollable ? 316.f : 304.f;
        const float dh = 52.f + float(visibleRows) * 34.f + 44.f;
        const float dx = std::clamp(menuPoint.x - dw * 0.5f, 8.f, std::max(8.f, width - dw - 8.f));
        const float dy = std::clamp(menuPoint.y + 12.f, 40.f, std::max(40.f, height - dh - 8.f));
        menu = {dx, dy, dw, dh};
        auto fill = [&](Rect box, unsigned col, float radius = 0) {
            c.setColor(col);
            c.roundedRectangle(box.x, box.y, box.w, box.h, radius);
        };
        for (int i = 1; i <= 4; ++i) {
            const float sp = float(i) * 2.f;
            fill({dx - sp, dy + 4 - sp, dw + 2 * sp, dh + 2 * sp}, 0x1c000000, 8.f + sp);
        }
        c.setColor(visage::Brush::vertical(visage::Color(0xff303236), visage::Color(0xff1c1e21)));
        c.roundedRectangle(dx, dy, dw, dh, 8);
        c.setColor(0xff62666b);
        c.roundedRectangleBorder(dx, dy, dw, dh, 8, 1);
        paint.label(c, "HIDDEN SOURCES (" + std::to_string(hiddenList.size()) + ")",
                    dx + 122.f, dy + 22.f, 210.f, 13.f, 0xffffd89c, false, true);
        Rect closeR{dx + dw - 34.f, dy + 9.f, 24.f, 24.f};
        controls.push_back({closeR, Field::Close, 0});
        fill(closeR, closeR.contains(mouse.x, mouse.y) ? 0xff494e56 : 0xff2b2e33, 4);
        paint.label(c, "×", closeR.x + 12.f, closeR.y + 12.f, 20.f, 15.f, white);
        fill({dx + 12.f, dy + 42.f, dw - 24.f, 1.f}, 0x34ffffff);
        const float rowW = scrollable ? (dw - 32.f) : (dw - 20.f);
        for (int k = 0; k < visibleRows; ++k) {
            const int idx = hiddenScroll + k;
            auto srcIt = registry.sources.find(hiddenList[size_t(idx)]);
            if (srcIt == registry.sources.end())
                continue;
            const auto& src = srcIt->second;
            const float ry = dy + 48.f + float(k) * 34.f;
            Rect row{dx + 10.f, ry, rowW, 30.f};
            if (row.contains(mouse.x, mouse.y))
                fill(row, 0x22ffffff, 4);
            const unsigned swatch = src.id.live() ? 0xffc44743 : light[src.color % trackColors];
            fill({row.x + 6.f, row.y + 8.f, 12.f, 14.f}, swatch, 3.f);
            paint.label(c, src.name, row.x + 26.f + 68.f, row.y + 15.f, 136.f, 14.f, white, false,
                        true);
            paint.label(c, src.id.live() ? "LIVE" : "TRACK", row.x + 186.f, row.y + 15.f, 44.f,
                        10.5f, muted);
            Rect showBtn{row.x + row.w - 60.f, row.y + 3.f, 56.f, 24.f};
            controls.push_back({showBtn, Field::ShowSource, idx});
            const bool hov = showBtn.contains(mouse.x, mouse.y);
            fill(showBtn, hov ? 0xff366789 : 0xff27475e, 4.f);
            c.setColor(hov ? 0xff8ad8ff : 0xff4d88ad);
            c.roundedRectangleBorder(showBtn.x, showBtn.y, showBtn.w, showBtn.h, 4.f, 1.f);
            paint.label(c, "Show", showBtn.x + showBtn.w * .5f, showBtn.y + 12.f, showBtn.w - 6.f,
                        12.5f, 0xffe4f5ff);
        }
        if (scrollable) {
            const float trackX = dx + dw - 14.f;
            const float trackY = dy + 48.f;
            const float trackH = float(visibleRows) * 34.f - 4.f;
            fill({trackX, trackY, 5.f, trackH}, 0x28ffffff, 2.5f);
            const float frac = float(visibleRows) / float(hiddenList.size());
            const float thumbH = std::max(22.f, trackH * frac);
            const float t = maxScroll > 0 ? float(hiddenScroll) / float(maxScroll) : 0.f;
            fill({trackX, trackY + (trackH - thumbH) * t, 5.f, thumbH}, 0x90ffffff, 2.5f);
        }
        const float footY = dy + 52.f + float(visibleRows) * 34.f;
        fill({dx + 12.f, footY, dw - 24.f, 1.f}, 0x34ffffff);
        Rect allBtn{dx + 12.f, footY + 8.f, dw - 24.f, 28.f};
        controls.push_back({allBtn, Field::ShowAll, 0});
        const bool allHov = allBtn.contains(mouse.x, mouse.y);
        c.setColor(visage::Brush::vertical(visage::Color(allHov ? 0xff3c7ea6 : 0xff2b5e7f),
                                           visage::Color(allHov ? 0xff255473 : 0xff1c3f57)));
        c.roundedRectangle(allBtn.x, allBtn.y, allBtn.w, allBtn.h, 4.f);
        c.setColor(0xff76c8f2);
        c.roundedRectangleBorder(allBtn.x, allBtn.y, allBtn.w, allBtn.h, 4.f, 1.f);
        paint.label(c, "Show all (" + std::to_string(hiddenList.size()) + ")",
                    allBtn.x + allBtn.w * .5f, allBtn.y + 14.f, allBtn.w - 10.f, 13.5f, white);
        return;
    }
    const bool order = popup == Popup::Arrange;
    const bool auditionPopup = popup == Popup::Audition;
    const bool stereoAudition = auditionPopup && isStereoOutputSocket(auditionSocket);
    float w = order ? 181.f : auditionPopup ? 280.f : 366.f;
    float h = order ? 115.f : auditionPopup ? (stereoAudition ? 192.f : 130.f) : 305.f;
    const bool desk = popup == Popup::Console || popup == Popup::Set;
    if (desk) {
        w = popup == Popup::Set ? 334.f : 252.f;
        h = popup == Popup::Set ? 344.f : 338.f;
    }
    // Open beside the source or output jack, leaving the connector visible as its properties change.
    float menuAnchor = menuPoint.x;
    if (desk)
        menuAnchor = menuPoint.x - w + 49.f;
    else if (!order)
        menuAnchor += menuAnchor + w + 84 < width ? 76 : -w - 76;
    float x = std::clamp(menuAnchor, 8.f, std::max(8.f, width - w - 8));
    float y = std::clamp(menuPoint.y - (desk ? h + 14 : 0.f), 40.f, std::max(40.f, height - h - 8));
    menu = {x, y, w, h};
    auto fill = [&](Rect box, unsigned col, float radius = 0) {
        c.setColor(col);
        c.roundedRectangle(box.x, box.y, box.w, box.h, radius);
    };
    auto label = [&](const string& text, float dx, float dy, float span, float size, unsigned color,
                     bool left = false) {
        paint.label(c, text, x + dx, y + dy, span, size, color, false, left);
    };
    auto button = [&](Field field, int value, string text, float dx, float dy, float span,
                      bool on = false) {
        Rect r{x + dx, y + dy, span, 28};
        controls.push_back({r, field, value});
        fill({r.x, r.y + 1, r.w, r.h}, 0x6cffffff, 4);
        fill(r, 0xff0b0c0f, 4);
        c.setColor(visage::Brush::vertical(visage::Color(on ? 0xff7395ad : 0xff56585b),
                                           visage::Color(on ? 0xffb9dbf7 : 0xff303135)));
        c.roundedRectangle(r.x + 1, r.y + (on ? 3 : 1), r.w - 2, r.h - 4, 3);
        c.setColor(on ? 0x57000000 : 0x36ffffff);
        c.roundedRectangleBorder(r.x + 2, r.y + (on ? 3 : 1), r.w - 4, r.h - 5, 3, 1);
        if (r.contains(mouse.x, mouse.y))
            fill({r.x + 1, r.y + 2, r.w - 2, r.h - 4}, 0x1affffff, 3);
        label(text, dx + span / 2, dy + (on ? 15 : 13), span - 6, span < 90 ? 13.f : 14.f,
              on ? 0xff061627 : white);
    };
    for (int i = 1; i <= 4; ++i) {
        const float sp = float(i) * 2.f;
        fill({x - sp, y + 4 - sp, w + 2 * sp, h + 2 * sp}, 0x1c000000, 8.f + sp);
    }
    c.setColor(visage::Brush::vertical(visage::Color(0xff303236), visage::Color(0xff1c1e21)));
    c.roundedRectangle(menu.x, menu.y, menu.w, menu.h, 8);
    c.setColor(0xff62666b);
    c.roundedRectangleBorder(x, y, w, h, 8, 1);
    if (desk) {
        auto entry = [&](Field field, int value, string text, float py, bool warn = false) {
            Rect r{x + 8, y + py, w - 16, 31};
            controls.push_back({r, field, value});
            if (r.contains(mouse.x, mouse.y))
                fill(r, 0xff444a51, 4);
            label(text, w / 2, py + 15, w - 42, 16, warn ? 0xffffb075 : white, true);
        };
        if (popup == Popup::Console) {
            label("CONSOLE", w / 2, 21, w - 42, 13, muted, true);
            fill({x + 14, y + 40, w - 28, 1}, 0x34ffffff);
            entry(Field::Set, 1, "Set levels", 46);
            label("›", w - 25, 60, 20, 24, white);
            entry(Field::Group, 2 * int(GroupSet::Pan), "Center pan and balance", 78);
            entry(Field::Group, 2 * int(GroupSet::Eq), "Flatten channel EQ and GEQ", 110);
            entry(Field::Group, 2 * int(GroupSet::Listen), "Clear PFL and AFL", 142);
            entry(Field::Group, 2 * int(GroupSet::InheritNames), "Inherit source names", 174);
            fill({x + 14, y + 214, w - 28, 1}, 0x34ffffff);
            entry(Field::Group, 2 * int(GroupSet::Reset), "Reset board…", 223, true);
            entry(Field::Group, 2 * int(GroupSet::Disconnect), "Clear all connections…", 255, true);
            fill({x + 14, y + 286, w - 28, 1}, 0x34ffffff);
            entry(Field::RenameBoard, 0, "Rename console…", 292);
        } else {
            entry(Field::Set, 0, "‹    Set levels", 7);
            label("UNITY", 215, 53, 62, 12, muted);
            label("DOWN", 288, 53, 62, 12, muted);
            constexpr std::array names{
                "All faders",       "Input faders", "Subgroup faders", "FX return, subs, main",
                "All AUX controls", "AUX sends",    "AUX masters",     "FX sends"};
            static_assert(names.size() == int(GroupSet::Pan));
            for (int i = 0; i < int(names.size()); ++i) {
                float top = 68 + 33.f * i;
                label(names[i], 98, top + 14, 161, 15, white, true);
                button(Field::Group, i * 2 + 1, "0 dB", 182, top, 66);
                button(Field::Group, i * 2, "−∞", 255, top, 66);
            }
        }
        return;
    }
    if (auditionPopup) {
        const auto base = auditionFromSocket(auditionSocket, false);
        label("OUTPUT AUDITION", w / 2, 21, w - 42, 13, muted, true);
        fill({x + 14, y + 40, w - 28, 1}, 0x34ffffff);
        auto entry = [&](int value, const string& text, float py, bool activeChoice,
                         bool stopItem = false) {
            Rect r{x + 8, y + py, w - 16, 31};
            controls.push_back({r, Field::AuditionChoice, value});
            if (activeChoice)
                fill(r, 0xff283b4a, 4);
            if (r.contains(mouse.x, mouse.y))
                fill(r, activeChoice ? 0xff324a5c : 0xff444a51, 4);
            if (activeChoice) {
                c.setColor(0xff8ae8ff);
                c.circle(r.x + 8, r.y + 11.5f, 7);
            }
            label(text, w / 2 + 10, py + 15, w - 48, 15,
                  activeChoice ? 0xffb8f2ff : stopItem ? 0xffffb075 : white, true);
        };
        if (stereoAudition) {
            const auto dot = auditionSocket.rfind('.');
            const string stem = dot == string::npos ? auditionSocket : auditionSocket.substr(0, dot);
            const string pair = outputPairLabel(auditionSocket);
            const string leftName = outputSocketLabel(stem + ".l");
            const string rightName = outputSocketLabel(stem + ".r");
            entry(0, "Audition " + pair + " (Stereo)", 46,
                  auditionCurrent == AuditionTarget{base.bus, AuditionLegs::Stereo});
            entry(1, "Audition " + leftName + " (Mono)", 77,
                  auditionCurrent == AuditionTarget{base.bus, AuditionLegs::LeftOnly});
            entry(2, "Audition " + rightName + " (Mono)", 108,
                  auditionCurrent == AuditionTarget{base.bus, AuditionLegs::RightOnly});
            fill({x + 14, y + 145, w - 28, 1}, 0x34ffffff);
            entry(3, "Stop auditioning", 152, auditionCurrent.bus == AuditionBus::None, true);
        } else {
            entry(0, "Audition " + outputSocketLabel(auditionSocket), 46,
                  auditionCurrent.bus == base.bus);
            fill({x + 14, y + 83, w - 28, 1}, 0x34ffffff);
            entry(3, "Stop auditioning", 90, auditionCurrent.bus == AuditionBus::None, true);
        }
        return;
    }
    if (order) {
        for (int i = 0; i < 3; ++i)
            button(Field::Order, i, std::array{"By number", "By type", "By name"}[i], 10, 10 + 33.f * i,
                   w - 20);
        return;
    }
}
} // namespace lab::ui
