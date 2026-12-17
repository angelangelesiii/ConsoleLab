// SPDX-License-Identifier: GPL-3.0-or-later
#include "stage.hpp"
#include <cctype>
namespace lab {
SourceId PatchBay::at(const string& input) const {
    for (const auto& [id, port] : cables)
        if (port == input)
            return id;
    return {0, ~0u};
}
static bool validInput(const Layout& l, const string& input) {
    return input.starts_with("ch") && std::any_of(l.items.begin(), l.items.end(), [&](const Item& i) {
               return i.type == Part::Socket && i.id == input;
           });
}
void PatchBay::reconcile(const SourceRegistry& registry, const Layout& l) {
    std::erase_if(cables, [&](const auto& pair) {
        return !registry.sources.contains(pair.first) || !validInput(l, pair.second);
    });
}
string inputLabel(const string& input) {
    auto n = input.substr(2, input.find('.') - 2);
    return "CH " + n +
           (input.ends_with(".xlr")       ? "  MIC"
            : input.ends_with(".right")   ? "  LINE R"
            : n.find('/') != string::npos ? "  LINE L"
                                          : "  LINE");
}
string mismatch(const Properties& p, const string& input) {
    bool mic = input.ends_with(".xlr");
    if (p.signal == Signal::Microphone && !mic)
        return p.condenser ? "LINE supplies no phantom power. This condenser will be silent."
                           : "Mic level is low for LINE. Use the XLR preamp for more gain.";
    if (p.signal == Signal::Line && mic)
        return "Line level can overload the mic preamp. Use LINE instead.";
    if (p.signal == Signal::Instrument)
        return "No high impedance input. An instrument may lose level and tone.";
    if ((p.connector == Connector::Xlr) != mic)
        return "Different connectors require an adapter. Check level and wiring.";
    if (p.signal == Signal::Microphone && p.condenser && !p.balanced)
        return "Unbalanced wiring cannot power this simulated condenser.";
    return {};
}
bool PatchBay::connect(const Cable& cable, const SourceRegistry& registry, const Layout& l,
                       bool confirmed) {
    auto [id, input] = cable;
    if (!registry.sources.contains(id) || !validInput(l, input))
        return false;
    auto prev = at(input);
    if (cables.contains(id) && cables.at(id) == input)
        return true;
    if (!confirmed && (cables.contains(id) || cables.contains(prev) ||
                       !mismatch(registry.sources.at(id).properties, input).empty()))
        return false;
    cables.erase(prev);
    cables[id] = input;
    return true;
}
std::vector<Feed> PatchBay::feeds(const SourceRegistry& registry, const Session& s, const Layout& l,
                                  const Values& v, double time) const {
    std::vector<Feed> result(l.strips.size());
    for (size_t i = 0; i < result.size(); ++i) {
        const auto& strip = l.strips[i];
        const auto& key = strip.id;
        bool mic = v.at(key + ".mic") != 0;
        auto sample = [&](SourceId id) {
            auto it = registry.sources.find(id);
            if (it == registry.sources.end())
                return 0.f;
            const auto& p = it->second.properties;
            if (p.signal == Signal::Microphone && p.condenser &&
                (!mic || !p.balanced || p.connector != Connector::Xlr || !v.at(key + ".phantom")))
                return 0.f;
            float a = 0;
            if (id.live()) {
                float phase = float(time) * (2.4f + .17f * id.channel) + id.channel * 3.4f;
                a = .4f + .24f * std::sin(phase) + .12f * std::cos(phase * 3.7f);
            } else if (it->second.number <= s.tracks.size()) {
                auto& t = s.tracks[it->second.number - 1];
                if (t.id == id.track)
                    a = s.peak(t, id.channel);
            }
            // Illustrative input references. The shared strip trim follows this stage.
            return .18f * a * std::pow(10.f, (p.dbu - (mic ? -50.f : 4.f)) / 20.f);
        };
        float left = sample(at(key + (mic ? ".xlr" : ".line")));
        auto right = at(key + ".right");
        result[i] = {left, strip.stereo && !mic && cables.contains(right) ? sample(right) : left};
    }
    return result;
}
bool SourceRegistry::sync(const Session& session, int live) {
    live = std::clamp(live, 0, 64);
    if (revision == session.revision && liveCount == live)
        return false;
    revision = session.revision;
    liveCount = live;
    std::map<SourceId, Source> updated;
    auto add = [&](SourceId id, string name, unsigned number, unsigned color) {
        auto it = sources.find(id);
        auto props = it == sources.end() ? (id.live() ? presets[0] : presets[2]) : it->second.properties;
        updated.emplace(id, Source{id, std::move(name), number, color, props});
    };
    unsigned number = 0;
    for (auto& t : session.tracks) {
        ++number;
        for (unsigned side = 0; side < t.channels; ++side) {
            string suffix;
            if (t.channels == 2)
                suffix = side ? " R" : " L";
            else if (t.channels > 2)
                suffix = " " + std::to_string(side + 1);
            add({t.id, side}, t.name + suffix, number, t.color);
        }
    }
    for (int i = 0; i < live; ++i)
        add({0, unsigned(i)}, "Live " + std::to_string(i + 1), unsigned(i + 1), 0);
    sources.swap(updated);
    return true;
}
void WorkspaceLayout::init(float deskWidth) {
    columns = std::max(2, int(deskWidth / cellWidth));
    float width = columns * cellWidth + 2 * margin;
    cloud = {(deskWidth - width) / 2, -46, width, 0};
}
void WorkspaceLayout::grow(float height) {
    if (height > cloud.h) {
        cloud.y -= height - cloud.h;
        cloud.h = height;
    }
}
Location WorkspaceLayout::cell(size_t i) const {
    return {margin + float(i % columns) * cellWidth, header + float(i / columns) * cellHeight};
}
void WorkspaceLayout::place(SourceId id, Location p) {
    automatic.reset();
    if (auto i = positions.find(id); i != positions.end())
        i->second = {std::clamp(p.x, margin, cloud.w - margin - cellWidth),
                     std::clamp(p.y, header, cloud.h - margin - cellHeight)};
}
void WorkspaceLayout::arrange(const SourceRegistry& registry, Arrangement order) {
    automatic = order;
    std::vector<const Source*> sorted;
    for (auto& [_, s] : registry.sources)
        sorted.push_back(&s);
    auto folded = [](string s) {
        for (auto& ch : s)
            ch = char(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    std::stable_sort(sorted.begin(), sorted.end(), [&](auto a, auto b) {
        if (order == Arrangement::Type && a->id.live() != b->id.live())
            return !a->id.live();
        if (order == Arrangement::Name) {
            // Sort on the parent name so both sides remain adjacent.
            auto tag = [&](auto s) {
                if (s->id.live())
                    return folded(s->name);
                auto name = registry.sources.at({s->id.track, 0}).name;
                if (registry.sources.contains({s->id.track, 1}))
                    name.resize(name.size() - 2);
                return folded(name);
            };
            if (tag(a) != tag(b))
                return tag(a) < tag(b);
        }
        if (a->number != b->number)
            return a->number < b->number;
        if (a->id.live() != b->id.live())
            return !a->id.live();
        return a->id.channel < b->id.channel;
    });
    positions.clear();
    size_t n = 0;
    bool playback = false;
    for (auto s : sorted) {
        if (order == Arrangement::Type && s->id.live() && playback && n % columns)
            n += columns - n % columns;
        playback = !s->id.live();
        if (!s->id.live() && s->id.channel == 0 && registry.sources.contains({s->id.track, 1}) &&
            (n % columns) + 1 == size_t(columns))
            ++n;
        positions[s->id] = cell(n++);
    }
    grow(cell(n ? n - 1 : 0).y + cellHeight + margin);
}
void WorkspaceLayout::resize(const SourceRegistry& registry, float width, float height) {
    auto top = cloud.y;
    cloud.w = std::max(252.f, width);
    cloud.h = std::max(header + cellHeight + margin, height);
    if (!automatic) {
        for (auto& [_, p] : positions) {
            cloud.w = std::max(cloud.w, p.x + cellWidth + margin);
            cloud.h = std::max(cloud.h, p.y + cellHeight + margin);
        }
    }
    columns = int((cloud.w - 2 * margin) / cellWidth);
    if (automatic)
        arrange(registry, *automatic);
    cloud.y = top;
}
void WorkspaceLayout::moveGroup(const std::map<SourceId, Location>& start, Location d) {
    for (auto& [_, p] : start) {
        d.x = std::clamp(d.x, margin - p.x, cloud.w - margin - cellWidth - p.x);
        d.y = std::clamp(d.y, header - p.y, cloud.h - margin - cellHeight - p.y);
    }
    for (auto& [id, p] : start)
        place(id, {p.x + d.x, p.y + d.y});
}
void WorkspaceLayout::sync(const SourceRegistry& registry) {
    if (automatic) {
        arrange(registry, *automatic);
        return;
    }
    std::erase_if(positions, [&](const auto& pair) { return !registry.sources.contains(pair.first); });
    if (positions.empty()) {
        arrange(registry, Arrangement::Type);
        return;
    }
    size_t i = 0;
    for (auto& [id, _] : registry.sources) {
        if (positions.contains(id))
            continue;
        Location p;
        do {
            p = cell(i++);
        } while (std::any_of(positions.begin(), positions.end(), [&](const auto& item) {
            return std::abs(item.second.x - p.x) < cellWidth - .01f &&
                   std::abs(item.second.y - p.y) < cellHeight - .01f;
        }));
        grow(p.y + cellHeight + margin);
        positions[id] = p;
    }
}
Rect WorkspaceLayout::bounds(Rect r) const {
    float left = std::min(r.x, cloud.x), top = std::min(r.y, cloud.y);
    return {left, top, std::max(r.x + r.w, cloud.x + cloud.w) - left,
            std::max(r.y + r.h, cloud.y + cloud.h) - top};
}
} // namespace lab