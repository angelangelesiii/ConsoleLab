// SPDX-License-Identifier: GPL-3.0-or-later
#include "stage.hpp"
#include "track_colors.hpp"
namespace lab::ui {
namespace {
constexpr SourceId loose{0, ~0u};
constexpr float dx = WorkspaceLayout::socketOffset.x, dy = WorkspaceLayout::socketOffset.y;
Location center(Rect r) {
    return {r.x + r.w / 2, r.y + r.h / 2};
}
float distance(Location a, Location b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}
Location mix(Location a, Location b, float t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t)};
}
float gap(Location p, Location a, Location b) {
    float x = b.x - a.x, y = b.y - a.y;
    float t = clamp(((p.x - a.x) * x + (p.y - a.y) * y) / std::max(.001f, x * x + y * y));
    return distance(p, mix(a, b, t));
}
struct Lead {
    std::vector<Location> path;
    unsigned color;
    bool bigStart, bigEnd;
    string label;
    float nearPoint(Location p) const {
        float d = 1e6f;
        for (size_t i = 1; i < path.size(); ++i)
            d = std::min(d, gap(p, path[i - 1], path[i]));
        return d;
    }
    void curve(Location a, Location b, Location end, int steps = 12) {
        auto start = path.back();
        const float inv = 1.f / float(steps);
        for (int i = 1; i <= steps; ++i) {
            float t = float(i) * inv;
            auto m = mix(a, b, t);
            path.push_back(mix(mix(mix(start, a, t), m, t), mix(m, mix(b, end, t), t), t));
        }
    }
};
// Lead leaves the socket via the rear rail. Offset phone leads clear the XLR above.
Lead route(Location source, Location jack, Rect desk, Rect cloud, float pitch, bool bigStart, bool bigEnd,
           bool right, bool snapped, unsigned color, string label, int steps) {
    Lead line{{source}, color, bigStart, bigEnd, std::move(label)};
    float side = source.x < desk.x + desk.w * .5f ? -1.f : 1.f;
    float lane = std::fmod(std::abs(jack.x - desk.x) * .179f, 13.f);
    float back = desk.y - 36 - lane;
    float portX = jack.x + (bigEnd ? 0.f : pitch * .415f * (right ? 1.f : -1.f));
    float exitX = source.x - dx + WorkspaceLayout::cellWidth - 1.6f;
    if (!snapped || !cloud.contains(source.x, source.y)) {
        line.curve({source.x, source.y - 31}, {jack.x, jack.y - 40}, jack, steps);
        return line;
    }
    // Keep the cable in the gutters beside the source tags until it clears the cloud.
    bool around = source.y >= desk.y - 5;
    // Route out just below the meter, inside the gap above the name tag.
    exitX += bigStart ? 3.2f : 0.f;
    line.curve({source.x + 11, source.y + 18}, {exitX, source.y + 3}, {exitX, source.y + 22}, steps);
    if (around) {
        float sideX = (side < 0 ? desk.x : desk.x + desk.w) + side * (24 + lane);
        float low = std::max(cloud.y + cloud.h + 12 + lane, source.y + 35);
        float bend = std::min(32.f, std::abs(sideX - exitX) * .38f);
        float sign = sideX > exitX ? 1.f : -1.f;
        line.path.push_back({exitX, low - 20});
        line.curve({exitX, low + 7}, {exitX + sign * bend, low}, {std::lerp(exitX, sideX, .5f), low}, steps);
        line.curve({sideX - sign * bend, low}, {sideX, low + 5}, {sideX, low - 24}, steps);
        line.curve({sideX + side * 14, low - 55}, {sideX, back + 48}, {sideX, back + 19}, steps);
        line.curve({sideX, back}, {sideX - side * 10, back}, {sideX - side * 22, back}, steps);
        line.curve({std::lerp(sideX, portX, .58f), back + 6}, {portX, back - 14}, {portX, desk.y + 3}, steps);
    } else {
        float bend = std::min(24.f, std::abs(portX - exitX) * .35f);
        float sign = portX > exitX ? 1.f : -1.f;
        float entry = std::max(source.y + 22, back - 22);
        line.path.push_back({exitX, entry});
        if (std::abs(portX - exitX) < 54) {
            line.curve({exitX, back + 10}, {portX, back - 14}, {portX, desk.y + 3}, steps);
        } else {
            line.curve({exitX, back + 4}, {exitX + sign * bend, back + 1},
                       {std::lerp(exitX, portX, .5f), back + 2}, steps);
            line.curve({portX - sign * bend, back + 3}, {portX, back - 5}, {portX, desk.y + 3}, steps);
        }
    }
    if (!bigEnd) {
        line.path.push_back({portX, jack.y - 11});
        line.curve({portX, jack.y - 3}, {jack.x, jack.y - 6}, jack, steps);
    } else
        line.path.push_back(jack);
    return line;
}
template <typename Pred>
string findDeskSocket(Location p, const WorkspaceLayout& layout, const Layout& l, Pred&& pred) {
    if (layout.cloud.contains(p.x, p.y))
        return {};
    p.x -= layout.desk.x;
    p.y -= layout.desk.y;
    for (const auto& item : l.items)
        if (item.type == Part::Socket && pred(item.id) &&
            distance(p, center(item.box)) <= std::max(9.f, item.box.w * .5f))
            return item.id;
    return {};
}
} // namespace
bool Stage::handle(Location p, const Layout& l, float wood) const {
    float x = p.x - layout.desk.x, y = p.y - layout.desk.y;
    return WorkspaceLayout::grabTab(l.w).contains(x, y) ||
           (y >= 0 && y <= l.h && ((x < 0 && x >= -wood) || (x > l.w && x <= l.w + wood)));
}
std::optional<SourceId> Stage::socket(Location p) const {
    auto r = layout.cloud;
    if (r.contains(p.x, p.y))
        for (auto i = layout.positions.rbegin(); i != layout.positions.rend(); ++i) {
            auto a = i->second;
            auto srcIt = registry.sources.find(i->first);
            if (srcIt == registry.sources.end())
                continue;
            if (distance(p, {r.x + a.x + dx, r.y + a.y + dy}) <
                (srcIt->second.properties.connector == Connector::Xlr ? 17.f : 13.f))
                return i->first;
        }
    return {};
}
string Stage::port(Location p, const Layout& l) const {
    return findDeskSocket(p, layout, l, [](const string& id) { return id.starts_with("ch"); });
}
string Stage::outputPort(Location p, const Layout& l) const {
    return findDeskSocket(p, layout, l, [](const string& id) { return isOutputSocket(id); });
}
void Stage::finish(bool connect, const Layout& l) {
    if (connect && proposal && bay.connect(*proposal, registry, l, true)) {
        feedback = registry.sources.at(proposal->source).name + "   →   " + inputLabel(proposal->input);
    } else {
        if (original)
            bay.connect(*original, registry, l, true);
        feedback = original ? "Original patch restored" : "Patch cancelled";
    }
    layout.enforceClearance(l, collisionWood, bay);
    resetPatch();
}
void Stage::patch(SourceId id, string input, const Layout& l) {
    if (!held) {
        if (input.empty()) {
            if (auto i = bay.cables.find(id); i != bay.cables.end()) {
                original = Cable{id, i->second};
                held = Cable{loose, i->second};
            } else
                held = Cable{id, {}};
        } else {
            auto from = bay.at(input);
            if (bay.cables.contains(from)) {
                original = Cable{from, input};
                held = Cable{from, {}};
            } else
                held = Cable{loose, input};
        }
        if (original)
            bay.cables.erase(original->source);
        return;
    }
    if (held->input.empty() == input.empty()) {
        feedback = held->input.empty() ? "Choose a channel MIC or LINE socket"
                                       : "Choose a Source Cloud connector";
        return;
    }
    proposal = held->input.empty() ? Cable{held->source, input} : Cable{id, held->input};
    if (proposal == original) {
        finish(false, l);
        return;
    }
    warning = mismatch(registry.sources.at(proposal->source).properties, proposal->input);
    if (!warning.empty() || bay.cables.contains(proposal->source) ||
        bay.cables.contains(bay.at(proposal->input)))
        popup = Popup::Confirm;
    else
        finish(true, l);
}
void Stage::hardware(Canvas& c, Paint& paint, const Layout& l, const Camera& cam, float w, float h,
                     float wood) {
    float z = cam.z;
    auto x = [&](float mm) { return (layout.desk.x + mm - cam.x) * z + w * .5f; };
    auto y = [&](float mm) { return (layout.desk.y + mm - cam.y) * z + h * .5f; };
    for (float cx : {-wood * .5f, l.w + wood * .5f})
        for (float t : {.23f, .5f, .77f})
            for (int j = -1; j <= 1; ++j)
                paint.sprite(c, "grip", x(cx), y(l.h * t + j * 22), z);
}
void Stage::wires(Canvas& c, Paint& paint, const Layout& l, const Values& controlsState,
                  const Camera& cam, float w, float h, float wood) {
    float z = cam.z;
    auto x = [&](float mm) { return (mm - cam.x) * z + w * .5f; };
    auto y = [&](float mm) { return (mm - cam.y) * z + h * .5f; };
    cursor = {cam.x + (mouse.x - w * .5f) / z, cam.y + (mouse.y - h * .5f) / z};
    auto r = layout.cloud;
    Rect desk{layout.desk.x - wood, layout.desk.y, l.w + 2 * wood, l.h};
    const int curveSteps = z < 1.2f ? 10 : 16;
    std::vector<Lead> leads;
    leads.reserve(bay.cables.size() + 1);
    auto add = [&](SourceId id, const string& portId) {
        Location a = cursor, b = cursor;
        auto srcIt = registry.sources.find(id);
        auto posIt = layout.positions.find(id);
        bool source = srcIt != registry.sources.end() && posIt != layout.positions.end();
        bool input = !portId.empty();
        bool first = true, last = portId.ends_with(".xlr");
        unsigned color = 0xffb8bdc2;
        string label;
        if (source) {
            const auto& s = srcIt->second;
            auto pos = posIt->second;
            a = {r.x + pos.x + dx, r.y + pos.y + dy};
            color = id.live() ? 0xffc44743 : light[s.color % trackColors];
            first = s.properties.connector == Connector::Xlr;
            label = s.name;
        } else
            first = last;
        if (!source && original) {
            if (auto oldIt = registry.sources.find(original->source); oldIt != registry.sources.end()) {
                const auto& old = oldIt->second;
                color = old.id.live() ? 0xffc44743 : light[old.color % trackColors];
                first = old.properties.connector == Connector::Xlr;
            }
        }
        if (input) {
            for (auto& item : l.items)
                if (item.id == portId) {
                    auto p = center(item.box);
                    b = {p.x + layout.desk.x, p.y + layout.desk.y};
                    break;
                }
            label += "    →    " + inputLabel(portId);
            if (source && bay.cables.contains(id)) {
                auto key = portId.substr(0, portId.find('.'));
                const auto& p = srcIt->second.properties;
                auto micIt = controlsState.find(key + ".mic");
                const bool micOn = micIt != controlsState.end() && micIt->second != 0.f;
                auto phIt = controlsState.find(key + ".phantom");
                const bool phOn = phIt != controlsState.end() && phIt->second != 0.f;
                if (micOn != last)
                    label += last ? "    /    Select MIC" : "    /    Select LINE";
                else if (last && p.requiresPhantom) {
                    if (!p.balanced || p.connector != Connector::Xlr)
                        label += "    /    +48V needs balanced XLR";
                    else if (!phOn)
                        label += "    /    +48V off";
                }
            }
        } else
            last = first;
        leads.push_back(route(a, b, desk, r, l.pitch, first, last, portId.ends_with(".right"), input,
                              color, label, curveSteps));
    };
    for (auto& [id, input] : bay.cables)
        add(id, input);
    int hot = -1;
    float nearest = std::max(4.f, 6.f / z);
    trace.clear();
    if (held) {
        auto preview = proposal.value_or(*held);
        if (preview.input.empty())
            preview.input = port(cursor, l);
        if (preview.source == loose)
            preview.source = socket(cursor).value_or(loose);
        add(preview.source, preview.input);
        hot = int(leads.size()) - 1;
        trace = held->input.empty() ? "Choose MIC or LINE" : "Choose a source";
        trace += "     /     Esc restores     /     Click empty space to drop";
        if (!preview.input.empty() && preview.source != loose)
            trace = leads.back().label;
    } else if (popup == Popup::None && drag == Drag::None) {
        for (int i = 0; i < int(leads.size()); ++i) {
            float d = leads[i].nearPoint(cursor);
            if (d <= nearest) {
                nearest = d;
                hot = i;
            }
        }
        if (hot >= 0) {
            trace = leads[hot].label;
            std::swap(leads[hot], leads.back());
            hot = int(leads.size()) - 1;
        }
    }
    for (int k = 0; k < int(leads.size()); ++k) {
        auto& lead = leads[k];
        auto& path = lead.path;
        auto stroke = [&](float weight, float offset, unsigned col) {
            c.setColor(col);
            for (size_t i = 1; i < path.size(); ++i) {
                auto a = path[i - 1], b = path[i];
                c.segment(x(a.x + offset), y(a.y + offset), x(b.x + offset), y(b.y + offset), weight * z,
                          true);
            }
        };
        // Opaque nested strokes avoid dark seams where round segment ends overlap.
        auto shade = [&](float amount) {
            unsigned rgb = 0xff000000;
            for (unsigned shift : {0u, 8u, 16u}) {
                float v = float((lead.color >> shift) & 255u);
                rgb |= unsigned(amount < 0 ? v * (1 + amount) : std::lerp(v, 255.f, amount)) << shift;
            }
            return rgb;
        };
        stroke(6.6f, 1.6f, 0x23000000);
        if (k == hot) {
            stroke(13, 0, (lead.color & 0xffffffu) | 0x20000000);
            stroke(9, 0, (lead.color & 0xffffffu) | 0x4a000000);
            stroke(6.6f, 0, 0xffe1f3ff);
        }
        stroke(5.4f, 0, shade(-.81f));
        stroke(4.85f, -.13f, shade(-.45f));
        stroke(3.86f, -.42f, shade(-.14f));
        stroke(2.75f, -.69f, lead.color);
        stroke(1.f, -1.f, shade(k == hot ? .76f : .32f));
    }
    for (int k = 0; k < int(leads.size()); ++k) {
        auto& lead = leads[k];
        auto plug = [&](Location a, bool big) {
            if (k == hot) {
                float d = big ? 23.f : 16.f;
                c.setColor(0xffecf9ff);
                c.circle(x(a.x - d / 2), y(a.y - d / 2), d * z);
            }
            paint.sprite(c, big ? "plugXlr" : "plugJack", x(a.x), y(a.y), z);
            c.setColor(lead.color);
            c.circle(x(a.x - 2.65f), y(a.y - 4), 5.3f * z);
            c.setColor(0x77ffffff);
            c.circle(x(a.x - 1.95f), y(a.y - 3.3f), 2 * z);
        };
        plug(lead.path.front(), lead.bigStart);
        plug(lead.path.back(), lead.bigEnd);
    }
}
} // namespace lab::ui
