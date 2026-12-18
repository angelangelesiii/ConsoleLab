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
        auto it = registry.sources.find(pair.first);
        return it == registry.sources.end() || it->second.hidden || !validInput(l, pair.second);
    });
}
string inputLabel(const string& input) {
    if (input.size() < 2)
        return input;
    const auto dot = input.find('.');
    auto n = dot == string::npos ? input.substr(2) : input.substr(2, dot - 2);
    return "CH " + n +
           (input.ends_with(".xlr")       ? "  MIC"
            : input.ends_with(".right")   ? "  LINE R"
            : n.find('/') != string::npos ? "  LINE L"
                                          : "  LINE");
}
string mismatch(const Properties& p, const string& input) {
    bool mic = input.ends_with(".xlr");
    if (p.requiresPhantom && !mic)
        return "LINE supplies no phantom power. This source requires +48V.";
    if (p.requiresPhantom && !p.balanced)
        return "Unbalanced wiring cannot carry +48V phantom power.";
    if (p.signal == Signal::Microphone && !mic)
        return "Mic level is low for LINE. Use the XLR preamp for more gain.";
    if (p.signal == Signal::Line && mic)
        return "Line level can overload the mic preamp. Use LINE instead.";
    if (p.signal == Signal::Instrument)
        return "No high impedance input. An instrument may lose level and tone.";
    if ((p.connector == Connector::Xlr) != mic)
        return "Different connectors require an adapter. Check level and wiring.";
    return {};
}
bool PatchBay::connect(const Cable& cable, const SourceRegistry& registry, const Layout& l,
                       bool confirmed) {
    auto [id, input] = cable;
    auto srcIt = registry.sources.find(id);
    if (srcIt == registry.sources.end() || srcIt->second.hidden || !validInput(l, input))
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
int sourceSegments(float level) {
    static const auto threshold = [] {
        std::array<float, sourceDb.size()> t{};
        std::transform(sourceDb.begin(), sourceDb.end(), t.begin(),
                       [](int db) { return std::pow(10.f, db / 20.f); });
        return t;
    }();
    return int(std::upper_bound(threshold.begin(), threshold.end(), level) - threshold.begin());
}
SourceLevels SourceRegistry::levels(const Session& s, double time) const {
    SourceLevels snapshot;
    for (auto& [id, source] : sources) {
        float a = 0;
        if (source.hidden) {
            snapshot.emplace(id, 0.f);
            continue;
        }
        if (id.live()) {
            float phase = float(time) * (2.4f + .17f * id.channel) + id.channel * 3.4f;
            a = .4f + .24f * std::sin(phase) + .12f * std::cos(phase * 3.7f);
        } else if (source.number > 0 && source.number <= s.tracks.size()) {
            const auto& track = s.tracks[source.number - 1];
            if (track.id == id.track)
                a = s.peak(track, id.channel);
        }
        snapshot.emplace(id, a);
    }
    return snapshot;
}
std::vector<SourceId> SourceRegistry::sourcesForTracks(const std::vector<TrackId>& trackIds) const {
    std::set<TrackId> wanted(trackIds.begin(), trackIds.end());
    std::vector<SourceId> out;
    for (const auto& [id, source] : sources) {
        (void)source;
        if (!id.live() && wanted.contains(id.track))
            out.push_back(id);
    }
    return out;
}
size_t SourceRegistry::hiddenCount() const {
    size_t n = 0;
    for (const auto& [_, s] : sources)
        if (s.hidden)
            ++n;
    return n;
}
Icon Source::illustration() const {
    if (icon != Icon::Auto)
        return icon;
    if (properties.signal == Signal::Microphone)
        return properties.condenser ? Icon::Condenser : Icon::Dynamic;
    return suggested;
}
static Icon guessIcon(string name) {
    for (char& c : name)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    for (auto [part, icon] : {std::pair{"drum", Icon::Drums},
                              {"kick", Icon::Drums},
                              {"snare", Icon::Drums},
                              {"bass", Icon::Bass},
                              {"acoustic", Icon::Acoustic},
                              {"guitar", Icon::Electric},
                              {"keys", Icon::Keys},
                              {"piano", Icon::Keys},
                              {"synth", Icon::Keys},
                              {"ribbon", Icon::Ribbon},
                              {"vocal", Icon::Dynamic},
                              {"mic", Icon::Dynamic}})
        if (name.find(part) != string::npos)
            return icon;
    return Icon::Auto;
}
std::vector<Feed> PatchBay::feeds(const SourceRegistry& registry, const SourceLevels& levels,
                                  const Layout& l, const Values& v) const {
    std::vector<Feed> result(l.strips.size());
    for (size_t i = 0; i < result.size(); ++i) {
        const auto& strip = l.strips[i];
        const auto& key = strip.id;
        const auto micIt = v.find(key + ".mic");
        bool mic = micIt != v.end() && micIt->second != 0;
        const auto phIt = v.find(key + ".phantom");
        const bool phantomOn = phIt != v.end() && phIt->second != 0;
        auto sample = [&](SourceId id) {
            auto it = registry.sources.find(id);
            if (it == registry.sources.end() || it->second.hidden)
                return 0.f;
            const auto& p = it->second.properties;
            if (p.requiresPhantom &&
                (!mic || !p.balanced || p.connector != Connector::Xlr || !phantomOn))
                return 0.f;
            auto level = levels.find(id);
            if (level == levels.end())
                return 0.f;
            float a = level->second;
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
        Icon icon = it == sources.end() ? Icon::Auto : it->second.icon;
        Icon suggested = it == sources.end() ? guessIcon(name) : it->second.suggested;
        bool hidden = it == sources.end() ? false : it->second.hidden;
        updated.emplace(id, Source{id, std::move(name), number, color, props, icon, suggested, hidden});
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
void setGroup(const Layout& board, Values& state, GroupSet group, bool unityLevel) {
    for (auto& item : board.items) {
        if (!item.active())
            continue;
        auto& id = item.id;
        bool channel = id.starts_with("ch");
        bool fader = item.type == Part::Fader;
        bool auxSend = item.type == Part::Pot && id.find(".aux") != string::npos;
        bool auxMaster = item.type == Part::Pot && id.starts_with("aux") && id.ends_with(".level");
        bool match = false;
        switch (group) {
        case GroupSet::AllFaders:
            match = fader;
            break;
        case GroupSet::Inputs:
            match = fader && channel;
            break;
        case GroupSet::Subgroups:
            match = fader && id.starts_with("sub");
            break;
        case GroupSet::Outputs:
            match = fader && !channel;
            break;
        case GroupSet::Aux:
            match = auxSend || auxMaster;
            break;
        case GroupSet::AuxSends:
            match = auxSend;
            break;
        case GroupSet::AuxMasters:
            match = auxMaster;
            break;
        case GroupSet::FxSends:
            match = channel && id.ends_with(".fx");
            break;
        case GroupSet::Pan:
            match = id.ends_with(".pan");
            break;
        case GroupSet::Eq:
            match = item.type == Part::Slider || item.skin == "eq";
            break;
        case GroupSet::Listen:
            match = id.ends_with(".pfl") || id.ends_with(".afl");
            break;
        default:
            break;
        }
        if (match) {
            if (auto it = state.find(id); it != state.end())
                it->second = group == GroupSet::Pan || group == GroupSet::Eq ? .5f
                             : unityLevel                                    ? (fader ? unity : sendUnity)
                                                                             : 0.f;
        }
    }
}

namespace {
size_t utf8Len(const string& s) {
    size_t count = 0;
    for (unsigned char b : s)
        if ((b & 0xc0u) != 0x80u)
            ++count;
    return count;
}
string utf8Truncate(const string& s, size_t maxChars) {
    size_t count = 0;
    size_t i = 0;
    while (i < s.size()) {
        if ((static_cast<unsigned char>(s[i]) & 0xc0u) != 0x80u) {
            if (count == maxChars)
                break;
            ++count;
        }
        ++i;
    }
    return s.substr(0, i);
}
bool isAsciiVowel(char c) {
    const char l = char(std::tolower(static_cast<unsigned char>(c)));
    return l == 'a' || l == 'e' || l == 'i' || l == 'o' || l == 'u';
}
// FOH Sharpie abbreviation: keep leading character, digits, and consonant skeleton; drop interior vowels.
string abbreviateWord(const string& word, size_t targetLen) {
    if (utf8Len(word) <= targetLen)
        return word;
    // Strip interior vowels first while preserving first char and trailing digits.
    string out;
    out.reserve(word.size());
    for (size_t i = 0; i < word.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(word[i]);
        if (i == 0 || ch >= 0x80u || std::isdigit(ch) || !isAsciiVowel(word[i])) {
            // Collapse doubled ASCII consonants if still too long.
            if (!out.empty() && ch < 0x80u && std::isalpha(ch) &&
                std::tolower(static_cast<unsigned char>(out.back())) == std::tolower(ch) &&
                utf8Len(word) > targetLen + 1)
                continue;
            out.push_back(word[i]);
        }
    }
    if (utf8Len(out) <= targetLen)
        return out;
    // Preserve trailing digits if present (e.g. "1", "2") when trimming further.
    size_t digitStart = out.size();
    while (digitStart > 0 && std::isdigit(static_cast<unsigned char>(out[digitStart - 1])))
        --digitStart;
    if (digitStart < out.size() && (out.size() - digitStart) < targetLen) {
        const string digits = out.substr(digitStart);
        return utf8Truncate(out.substr(0, digitStart), targetLen - digits.size()) + digits;
    }
    return utf8Truncate(out, targetLen);
}
std::vector<string> splitWords(const string& s) {
    std::vector<string> words;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
            ++i;
        size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != '\t' && s[j] != '\r')
            ++j;
        if (j > i)
            words.push_back(s.substr(i, j - i));
        i = j;
    }
    return words;
}
bool packIntoTwoLines(const std::vector<string>& words, size_t maxPerLine, string& outLine1,
                      string& outLine2) {
    if (words.empty())
        return false;
    // Try every split point [0..k) on line 1 and [k..n) on line 2, choosing the most balanced valid pair.
    bool found = false;
    size_t bestImbalance = ~size_t(0);
    for (size_t k = 1; k < words.size(); ++k) {
        string a, b;
        for (size_t i = 0; i < k; ++i) {
            if (!a.empty())
                a += ' ';
            a += words[i];
        }
        for (size_t i = k; i < words.size(); ++i) {
            if (!b.empty())
                b += ' ';
            b += words[i];
        }
        const size_t la = utf8Len(a), lb = utf8Len(b);
        if (la <= maxPerLine && lb <= maxPerLine) {
            const size_t imb = la > lb ? la - lb : lb - la;
            if (!found || imb < bestImbalance) {
                found = true;
                bestImbalance = imb;
                outLine1 = std::move(a);
                outLine2 = std::move(b);
            }
        }
    }
    return found;
}
} // namespace

string formatScribbleStripName(const string& raw, size_t maxCharsPerLine, size_t maxLines) {
    if (maxCharsPerLine == 0 || maxLines == 0)
        return {};
    // Respect explicit user newlines first.
    if (auto nl = raw.find('\n'); nl != string::npos && maxLines >= 2) {
        string l1 = formatScribbleStripName(raw.substr(0, nl), maxCharsPerLine, 1);
        string l2 = formatScribbleStripName(raw.substr(nl + 1), maxCharsPerLine, 1);
        if (l1.empty())
            return l2;
        if (l2.empty())
            return l1;
        return l1 + "\n" + l2;
    }
    auto words = splitWords(raw);
    if (words.empty())
        return {};

    // Reconstruct normalized single line.
    string single;
    for (const auto& w : words) {
        if (!single.empty())
            single += ' ';
        single += w;
    }
    if (utf8Len(single) <= maxCharsPerLine)
        return single;

    if (maxLines == 1) {
        if (words.size() == 1)
            return abbreviateWord(words[0], maxCharsPerLine);
        // Abbreviate words progressively until joined fits on 1 line.
        for (size_t target = maxCharsPerLine; target >= 3; --target) {
            string cand;
            for (const auto& w : words) {
                if (!cand.empty())
                    cand += ' ';
                cand += abbreviateWord(w, target);
            }
            if (utf8Len(cand) <= maxCharsPerLine)
                return cand;
        }
        return abbreviateWord(single, maxCharsPerLine);
    }

    // 2-line path: try clean word wrap first without modifying any words.
    string l1, l2;
    if (packIntoTwoLines(words, maxCharsPerLine, l1, l2))
        return l1 + "\n" + l2;

    if (words.size() == 1)
        return abbreviateWord(words[0], maxCharsPerLine);

    // Abbreviate long words step-by-step until balanced 2-line wrap fits.
    std::vector<string> abbr = words;
    for (auto& w : abbr)
        if (utf8Len(w) > 5)
            w = abbreviateWord(w, std::min(maxCharsPerLine, std::max<size_t>(4, utf8Len(w) - 2)));
    if (packIntoTwoLines(abbr, maxCharsPerLine, l1, l2))
        return l1 + "\n" + l2;

    for (size_t target = maxCharsPerLine; target >= 3; --target) {
        std::vector<string> shrunk;
        shrunk.reserve(words.size());
        for (const auto& w : words)
            shrunk.push_back(abbreviateWord(w, target));
        if (packIntoTwoLines(shrunk, maxCharsPerLine, l1, l2))
            return l1 + "\n" + l2;
    }

    // Final guaranteed fit: split words halfway and abbreviate each half to maxCharsPerLine.
    size_t mid = (words.size() + 1) / 2;
    string a, b;
    for (size_t i = 0; i < mid; ++i) {
        if (!a.empty())
            a += ' ';
        a += words[i];
    }
    for (size_t i = mid; i < words.size(); ++i) {
        if (!b.empty())
            b += ' ';
        b += words[i];
    }
    l1 = formatScribbleStripName(a, maxCharsPerLine, 1);
    l2 = formatScribbleStripName(b, maxCharsPerLine, 1);
    return l2.empty() ? l1 : (l1 + "\n" + l2);
}

string resolveStripInheritedName(const Strip& strip, const PatchBay& bay, const SourceRegistry& reg,
                                 const Values& controls) {
    auto itMic = controls.find(strip.id + ".mic");
    const bool isMic = (itMic == controls.end()) ? !strip.stereo : (itMic->second != 0.f);
    auto nameForSocket = [&](const string& socketId) -> std::pair<SourceId, string> {
        const SourceId sid = bay.at(socketId);
        if (!bay.cables.contains(sid))
            return {{0, ~0u}, {}};
        auto it = reg.sources.find(sid);
        if (it == reg.sources.end() || it->second.hidden)
            return {{0, ~0u}, {}};
        return {sid, it->second.name};
    };
    auto resolveStereoLine = [&]() -> string {
        auto [sidL, nameL] = nameForSocket(strip.id + ".line");
        auto [sidR, nameR] = nameForSocket(strip.id + ".right");
        if (nameL.empty() && nameR.empty())
            return {};
        if (nameR.empty())
            return formatScribbleStripName(nameL);
        if (nameL.empty())
            return formatScribbleStripName(nameR);
        // Merge matching stereo pair (e.g. "Keys L" + "Keys R" from same track -> "Keys").
        if (!sidL.live() && sidL.track == sidR.track) {
            if (nameL.size() > 2 && nameL.ends_with(" L") && nameR.size() > 2 && nameR.ends_with(" R") &&
                nameL.substr(0, nameL.size() - 2) == nameR.substr(0, nameR.size() - 2)) {
                return formatScribbleStripName(nameL.substr(0, nameL.size() - 2));
            }
        }
        return formatScribbleStripName(nameL + "\n" + nameR);
    };
    if (!strip.stereo) {
        auto [_, primary] = nameForSocket(strip.id + (isMic ? ".xlr" : ".line"));
        if (!primary.empty())
            return formatScribbleStripName(primary);
        // Fallback to the other physical jack when only one input (e.g. TRS LINE) is patched.
        auto [__, fallback] = nameForSocket(strip.id + (isMic ? ".line" : ".xlr"));
        return fallback.empty() ? string{} : formatScribbleStripName(fallback);
    }
    if (isMic) {
        auto [_, micName] = nameForSocket(strip.id + ".xlr");
        if (!micName.empty())
            return formatScribbleStripName(micName);
        return resolveStereoLine();
    }
    if (string lineName = resolveStereoLine(); !lineName.empty())
        return lineName;
    auto [_, micFallback] = nameForSocket(strip.id + ".xlr");
    return micFallback.empty() ? string{} : formatScribbleStripName(micFallback);
}
namespace {
constexpr float cableShadowReach = 6.6f * .5f + 1.6f;

Rect translate(Rect r, Location offset) {
    r.x += offset.x;
    r.y += offset.y;
    return r;
}

Rect expand(Rect r, float amount) {
    return {r.x - amount, r.y - amount, r.w + 2 * amount, r.h + 2 * amount};
}

bool overlaps(Rect a, Rect b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}

Location sweep(Rect moving, Location delta, const std::vector<Rect>& obstacles) {
    Location applied{};
    for (int iteration = 0; iteration < 4 && (std::abs(delta.x) > .0001f ||
                                              std::abs(delta.y) > .0001f);
         ++iteration) {
        float first = 1.f;
        bool hit = false, hitX = false;
        for (Rect obstacle : obstacles) {
            obstacle = expand(obstacle, WorkspaceLayout::clearance);
            float xEntry, xExit, yEntry, yExit;
            if (delta.x > 0.f) {
                xEntry = (obstacle.x - (moving.x + moving.w)) / delta.x;
                xExit = (obstacle.x + obstacle.w - moving.x) / delta.x;
            } else if (delta.x < 0.f) {
                xEntry = (obstacle.x + obstacle.w - moving.x) / delta.x;
                xExit = (obstacle.x - (moving.x + moving.w)) / delta.x;
            } else {
                if (moving.x + moving.w <= obstacle.x || moving.x >= obstacle.x + obstacle.w)
                    continue;
                xEntry = -std::numeric_limits<float>::infinity();
                xExit = std::numeric_limits<float>::infinity();
            }
            if (delta.y > 0.f) {
                yEntry = (obstacle.y - (moving.y + moving.h)) / delta.y;
                yExit = (obstacle.y + obstacle.h - moving.y) / delta.y;
            } else if (delta.y < 0.f) {
                yEntry = (obstacle.y + obstacle.h - moving.y) / delta.y;
                yExit = (obstacle.y - (moving.y + moving.h)) / delta.y;
            } else {
                if (moving.y + moving.h <= obstacle.y || moving.y >= obstacle.y + obstacle.h)
                    continue;
                yEntry = -std::numeric_limits<float>::infinity();
                yExit = std::numeric_limits<float>::infinity();
            }
            const float entry = std::max(xEntry, yEntry);
            const float exit = std::min(xExit, yExit);
            if (entry > exit || entry < 0.f || entry > first || exit < 0.f)
                continue;
            first = entry;
            hit = true;
            hitX = xEntry > yEntry;
        }
        if (!hit) {
            moving.x += delta.x;
            moving.y += delta.y;
            applied.x += delta.x;
            applied.y += delta.y;
            break;
        }
        const float distance = std::max(std::abs(delta.x), std::abs(delta.y));
        const float safeTime = std::max(0.f, first - .001f / std::max(1.f, distance));
        const Location step{delta.x * safeTime, delta.y * safeTime};
        moving.x += step.x;
        moving.y += step.y;
        applied.x += step.x;
        applied.y += step.y;
        delta.x *= 1.f - safeTime;
        delta.y *= 1.f - safeTime;
        if (hitX)
            delta.x = 0.f;
        else
            delta.y = 0.f;
    }
    return applied;
}
} // namespace

std::vector<Rect> WorkspaceLayout::clearanceObstacles(const Layout& board, float wood,
                                                       const PatchBay& bay) const {
    const Location origin{desk.x, desk.y};
    std::vector<Rect> obstacles;
    obstacles.reserve(5);

    // Include the rendered panel/rail footprint, the protruding tab glass, and the
    // Source Cloud's 1.2 mm outline. The positive clearance is measured from these bounds.
    obstacles.push_back(translate({-wood - 2.f, -10.f, board.w + 2.f * wood + 4.f,
                                   board.h + 21.f}, origin));
    auto grip = grabTab(board.w);
    grip.h += 8.f;
    obstacles.push_back(translate(grip, origin));
    auto options = optionsTab(board.w, board.h);
    options.y -= 8.f;
    options.h += 8.f;
    obstacles.push_back(translate(options, origin));
    obstacles.push_back(translate(boardNameTab(board.h), origin));

    float maxLane = 0.f;
    bool hasBackRun = false;
    for (const auto& [_, input] : bay.cables) {
        const auto socket = std::find_if(board.items.begin(), board.items.end(), [&](const Item& item) {
            return item.type == Part::Socket && item.id == input;
        });
        if (socket == board.items.end())
            continue;
        const float jackX = desk.x + socket->box.x + socket->box.w * .5f;
        const float lane = std::fmod(std::abs(jackX - (desk.x - wood)) * .179f, 13.f);
        maxLane = std::max(maxLane, lane);
        hasBackRun = true;
    }
    if (hasBackRun) {
        // route() in ui/patch.cpp uses `back = desk.y - 36 - lane`; its
        // highest back-run control is `back - 14`. Enclose every lane used by
        // this patch set and both around-the-cheek exits so the keepout remains
        // stable as sources move from one side to the other.
        const float xReach = 24.f + maxLane + cableShadowReach;
        const float yTop = desk.y - 50.f - maxLane - cableShadowReach;
        const float yBottom = desk.y + 3.f + cableShadowReach;
        obstacles.push_back({desk.x - wood - xReach, yTop,
                             board.w + 2.f * wood + 2.f * xReach, yBottom - yTop});
    }
    return obstacles;
}

bool WorkspaceLayout::clearOf(const Layout& board, float wood, const PatchBay& bay) const {
    const Rect cloudRect = cloud;
    for (const Rect obstacle : clearanceObstacles(board, wood, bay))
        if (overlaps(cloudRect, expand(obstacle, clearance)))
            return false;
    return true;
}

bool WorkspaceLayout::enforceClearance(const Layout& board, float wood, const PatchBay& bay) {
    auto obstacles = clearanceObstacles(board, wood, bay);
    for (auto& r : obstacles)
        r = expand(r, clearance);
    auto blocked = [&](Rect candidate) {
        return std::any_of(obstacles.begin(), obstacles.end(),
                           [&](Rect r) { return overlaps(candidate, r); });
    };
    if (!blocked(cloud))
        return false;

    // A nearest free position lies on at least one obstacle edge. Include
    // intersections too, so a tab can push a cloud sideways as well as up.
    std::vector<float> xs{cloud.x}, ys{cloud.y};
    constexpr float marginMm = .001f;
    for (const Rect r : obstacles) {
        xs.push_back(r.x - cloud.w - marginMm);
        xs.push_back(r.x + r.w + marginMm);
        ys.push_back(r.y - cloud.h - marginMm);
        ys.push_back(r.y + r.h + marginMm);
    }
    float bestDistance = std::numeric_limits<float>::infinity();
    Location best{cloud.x, cloud.y};
    for (float x : xs)
        for (float y : ys) {
            const float dx = x - cloud.x, dy = y - cloud.y;
            const float distance = dx * dx + dy * dy;
            if (distance < bestDistance && !blocked({x, y, cloud.w, cloud.h})) {
                bestDistance = distance;
                best = {x, y};
            }
        }
    cloud.x = best.x;
    cloud.y = best.y;
    return std::isfinite(bestDistance);
}

Location WorkspaceLayout::moveCloud(Location delta, const Layout& board, float wood,
                                    const PatchBay& bay) {
    const Location applied = sweep(cloud, delta, clearanceObstacles(board, wood, bay));
    cloud.x += applied.x;
    cloud.y += applied.y;
    return applied;
}

Location WorkspaceLayout::moveDesk(Location delta, const Layout& board, float wood,
                                   const PatchBay& bay) {
    const Location relative = sweep(cloud, {-delta.x, -delta.y},
                                    clearanceObstacles(board, wood, bay));
    const Location applied{-relative.x, -relative.y};
    desk.x += applied.x;
    desk.y += applied.y;
    return applied;
}

void WorkspaceLayout::resize(const SourceRegistry& registry, float width, float height,
                             const Layout& board, float wood, const PatchBay& bay) {
    float safeWidth = width, safeHeight = height;
    const auto obstacles = clearanceObstacles(board, wood, bay);
    for (int pass = 0; pass < 2; ++pass)
        for (Rect obstacle : obstacles) {
            obstacle = expand(obstacle, clearance);
            if (obstacle.x > cloud.x && cloud.x + safeWidth > obstacle.x &&
                cloud.y < obstacle.y + obstacle.h && cloud.y + safeHeight > obstacle.y)
                safeWidth = std::min(safeWidth, obstacle.x - cloud.x);
            if (obstacle.y > cloud.y && cloud.y + safeHeight > obstacle.y &&
                cloud.x < obstacle.x + obstacle.w && cloud.x + safeWidth > obstacle.x)
                safeHeight = std::min(safeHeight, obstacle.y - cloud.y);
        }
    resize(registry, safeWidth, safeHeight);
    enforceClearance(board, wood, bay);
}

void WorkspaceLayout::init(float deskWidth) {
    columns = std::max(2, int(std::round(deskWidth / cellWidth)));
    float width = columns * cellWidth + 2 * margin;
    cloud = {(deskWidth - width) / 2, -62, width, 0};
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
        if (!s.hidden)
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
                auto baseIt = registry.sources.find({s->id.track, 0});
                auto name = baseIt != registry.sources.end() ? baseIt->second.name : s->name;
                if (registry.sources.contains({s->id.track, 1}) && name.size() >= 2)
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
    const float bottom = cloud.y + std::max(header + cellHeight + margin, height);
    cloud.w = std::max(3 * cellWidth + 2 * margin, width);
    cloud.h = std::max(header + cellHeight + margin, height);
    if (!automatic) {
        for (auto& [_, p] : positions) {
            cloud.w = std::max(cloud.w, p.x + cellWidth + margin);
            cloud.h = std::max(cloud.h, p.y + cellHeight + margin);
        }
    }
    columns = int((cloud.w - 2 * margin) / cellWidth);
    if (automatic) {
        arrange(registry, *automatic);
        cloud.y = bottom - cloud.h;
    }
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
    std::erase_if(positions, [&](const auto& pair) {
        auto it = registry.sources.find(pair.first);
        return it == registry.sources.end() || it->second.hidden;
    });
    if (positions.empty()) {
        const bool anyVisible =
            std::any_of(registry.sources.begin(), registry.sources.end(),
                        [](const auto& pair) { return !pair.second.hidden; });
        if (!anyVisible)
            return;
        arrange(registry, Arrangement::Type);
        return;
    }
    size_t i = 0;
    for (auto& [id, src] : registry.sources) {
        if (src.hidden || positions.contains(id))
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
