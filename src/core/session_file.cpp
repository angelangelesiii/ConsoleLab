// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_file.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>
#include <stdexcept>
#include <unordered_map>

namespace lab {
namespace {
bool sameDisplayName(const string& a, const string& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}
} // namespace

DeviceIdentity nextDeviceIdentity(const string& typeId, const string& typeName,
                                  const std::vector<DeviceIdentity>& devices) {
    for (size_t n = 1; ; ++n) {
        const auto number = std::to_string(n);
        DeviceIdentity result{typeId + "-" + number, typeName + " " + number};
        if (std::none_of(devices.begin(), devices.end(), [&](const DeviceIdentity& item) {
                return item.id == result.id || sameDisplayName(item.displayName, result.displayName);
            }))
            return result;
    }
}

bool renameDevice(DeviceIdentity& device, string name, const std::vector<DeviceIdentity>& devices) {
    const auto first = name.find_first_not_of(" \r\n\t");
    if (first == string::npos)
        return false;
    name = name.substr(first, name.find_last_not_of(" \r\n\t") - first + 1);
    for (const auto& item : devices)
        if (item.id != device.id && sameDisplayName(item.displayName, name))
            return false;
    device.displayName = std::move(name);
    return true;
}

namespace {

void requireSession(bool ok, const string& reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

string lowerAscii(string s) {
    for (char& ch : s)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

string normalizedCompareKey(const fs::path& p) {
    std::error_code ec;
    fs::path norm = fs::weakly_canonical(p, ec);
    if (ec || norm.empty())
        norm = p.lexically_normal();
    string s = pathToUtf8(norm);
#ifdef _WIN32
    s = lowerAscii(std::move(s));
#endif
    return s;
}

void writeJsonAtomic(const fs::path& file, const Json& j) {
    std::error_code ec;
    if (file.has_parent_path())
        fs::create_directories(file.parent_path(), ec);

    fs::path tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        requireSession(out.good(), "Cannot write " + pathToUtf8(file));
        const string dumped = j.dump(2);
        out.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
        out.put('\n');
        out.flush();
        requireSession(out.good(), "Failed writing " + pathToUtf8(file));
    }

    fs::rename(tmp, file, ec);
    if (ec) {
        std::error_code rmEc;
        fs::remove(file, rmEc);
        ec.clear();
        fs::rename(tmp, file, ec);
        if (ec) {
            std::error_code cleanupEc;
            fs::remove(tmp, cleanupEc);
            throw std::runtime_error("Cannot save " + pathToUtf8(file) + ": " + ec.message());
        }
    }
}

const char* signalToStr(Signal s) {
    switch (s) {
    case Signal::Microphone:
        return "mic";
    case Signal::Line:
        return "line";
    case Signal::Instrument:
        return "instrument";
    case Signal::Custom:
        return "custom";
    }
    return "line";
}

Signal signalFromStr(const string& s) {
    if (s == "mic")
        return Signal::Microphone;
    if (s == "line")
        return Signal::Line;
    if (s == "instrument")
        return Signal::Instrument;
    if (s == "custom")
        return Signal::Custom;
    return Signal::Line;
}

const char* connectorToStr(Connector c) {
    switch (c) {
    case Connector::Xlr:
        return "xlr";
    case Connector::Trs:
        return "trs";
    case Connector::Ts:
        return "ts";
    }
    return "trs";
}

Connector connectorFromStr(const string& s) {
    if (s == "xlr")
        return Connector::Xlr;
    if (s == "trs")
        return Connector::Trs;
    if (s == "ts")
        return Connector::Ts;
    return Connector::Trs;
}

const char* iconToStr(Icon i) {
    switch (i) {
    case Icon::Auto:
        return "auto";
    case Icon::Dynamic:
        return "dynamic";
    case Icon::Condenser:
        return "condenser";
    case Icon::Ribbon:
        return "ribbon";
    case Icon::Electric:
        return "electric";
    case Icon::Bass:
        return "bass";
    case Icon::Acoustic:
        return "acoustic";
    case Icon::Drums:
        return "drums";
    case Icon::Keys:
        return "keys";
    }
    return "auto";
}

Icon iconFromStr(const string& s) {
    if (s == "dynamic")
        return Icon::Dynamic;
    if (s == "condenser")
        return Icon::Condenser;
    if (s == "ribbon")
        return Icon::Ribbon;
    if (s == "electric")
        return Icon::Electric;
    if (s == "bass")
        return Icon::Bass;
    if (s == "acoustic")
        return Icon::Acoustic;
    if (s == "drums")
        return Icon::Drums;
    if (s == "keys")
        return Icon::Keys;
    return Icon::Auto;
}

const char* arrangementToStr(Arrangement a) {
    switch (a) {
    case Arrangement::Number:
        return "number";
    case Arrangement::Type:
        return "type";
    case Arrangement::Name:
        return "name";
    }
    return "type";
}

std::optional<Arrangement> arrangementFromStr(const string& s) {
    if (s == "number")
        return Arrangement::Number;
    if (s == "type")
        return Arrangement::Type;
    if (s == "name")
        return Arrangement::Name;
    return std::nullopt;
}

const char* auditionBusToStr(AuditionBus b) {
    switch (b) {
    case AuditionBus::None:
        return "none";
    case AuditionBus::Main:
        return "main";
    case AuditionBus::Room:
        return "room";
    case AuditionBus::Phones:
        return "phones";
    case AuditionBus::SubA:
        return "subA";
    case AuditionBus::SubB:
        return "subB";
    case AuditionBus::Aux1:
        return "aux1";
    case AuditionBus::Aux2:
        return "aux2";
    case AuditionBus::Aux3:
        return "aux3";
    case AuditionBus::Aux4:
        return "aux4";
    case AuditionBus::Fx:
        return "fx";
    }
    return "main";
}

AuditionBus auditionBusFromStr(const string& s) {
    if (s == "none")
        return AuditionBus::None;
    if (s == "main")
        return AuditionBus::Main;
    if (s == "room")
        return AuditionBus::Room;
    if (s == "phones")
        return AuditionBus::Phones;
    if (s == "subA")
        return AuditionBus::SubA;
    if (s == "subB")
        return AuditionBus::SubB;
    if (s == "aux1")
        return AuditionBus::Aux1;
    if (s == "aux2")
        return AuditionBus::Aux2;
    if (s == "aux3")
        return AuditionBus::Aux3;
    if (s == "aux4")
        return AuditionBus::Aux4;
    if (s == "fx")
        return AuditionBus::Fx;
    return AuditionBus::Main;
}

const char* auditionLegsToStr(AuditionLegs l) {
    switch (l) {
    case AuditionLegs::Stereo:
        return "stereo";
    case AuditionLegs::LeftOnly:
        return "left";
    case AuditionLegs::RightOnly:
        return "right";
    }
    return "stereo";
}

AuditionLegs auditionLegsFromStr(const string& s) {
    if (s == "left")
        return AuditionLegs::LeftOnly;
    if (s == "right")
        return AuditionLegs::RightOnly;
    return AuditionLegs::Stereo;
}

double finiteDouble(const Json& obj, const char* key, double fallback) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_number())
        return fallback;
    double v = it->get<double>();
    return std::isfinite(v) ? v : fallback;
}

float finiteFloat(const Json& obj, const char* key, float fallback) {
    return float(finiteDouble(obj, key, double(fallback)));
}

} // namespace

string pathToUtf8(const fs::path& p) {
    auto u8 = p.generic_u8string();
    return string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

fs::path utf8ToPath(const string& s) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

SessionDocument captureSessionDocument(const Spec& spec, const Values& controls,
                                       const std::map<string, string>& scribbleNames,
                                       AuditionTarget audition, const Session& session,
                                       const SourceRegistry& registry, const PatchBay& bay,
                                       const WorkspaceLayout& layout, int liveCount,
                                       Camera camera, int cameraView, const fs::path& sessionFile,
                                       string sessionBoardName, string boardId) {
    SessionDocument doc;
    doc.schemaVersion = kSessionSchemaVersion;
    doc.sourceSchemaVersion = kSessionSchemaVersion;
    doc.boardId = boardId.empty() ? kDefaultBoardId : std::move(boardId);
    doc.boardName = sessionBoardName.empty() ? kDefaultBoardName : std::move(sessionBoardName);
    doc.inputs = spec.inputs;
    doc.counts = spec.counts;
    doc.aux = spec.aux;
    doc.liveCount = std::clamp(liveCount, 0, 64);
    doc.controls = controls;
    for (const auto& [stripId, text] : scribbleNames) {
        if (!text.empty())
            doc.scribbleNames.emplace(stripId, text);
    }
    doc.audition = audition;

    doc.deskPos = layout.desk;
    doc.cloudRect = layout.cloud;
    doc.cloudColumns = std::max(1, layout.columns);
    doc.cloudAutomatic = layout.automatic;
    doc.cloudPositions = layout.positions;
    doc.camera = camera;
    doc.cameraView = cameraView;

    doc.demo = session.demo;
    doc.nextId = std::max<TrackId>(1, session.nextId);
    doc.cursor = std::max(0.0, session.cursor);
    doc.loopIn = std::max(0.0, session.loopIn);
    doc.loopOut = std::max(doc.loopIn, session.loopOut);
    doc.cycling = session.cycling;
    doc.bars = session.bars;
    doc.bpm = std::clamp(session.bpm, 20, 300);
    doc.beats = std::clamp(session.beats, 1, 16);

    std::error_code ec;
    fs::path sessionDir;
    if (!sessionFile.empty()) {
        fs::path absSession = fs::absolute(sessionFile, ec);
        sessionDir = (ec ? sessionFile : absSession).parent_path();
    }

    doc.tracks.reserve(session.tracks.size());
    for (const auto& tr : session.tracks) {
        TrackRecord rec;
        rec.id = tr.id;
        rec.name = tr.name;
        rec.gain = tr.gain;
        rec.on = tr.on;
        rec.color = tr.color % trackColors;
        rec.channels = std::max(1u, tr.channels);
        rec.clips.reserve(tr.clips.size());
        for (const auto& cl : tr.clips) {
            ClipRef cref;
            cref.start = std::max(0.0, cl.start);
            cref.length = std::max(0.0, cl.length);
            cref.sourceOffset = std::max(0.0, cl.sourceOffset);
            cref.sourceDuration = cl.sourceDuration > 0.0 ? cl.sourceDuration
                                                          : (cref.sourceOffset + cref.length);
            if (!cl.sourcePath.empty()) {
                ec.clear();
                fs::path absMedia = fs::weakly_canonical(cl.sourcePath, ec);
                if (ec || absMedia.empty()) {
                    ec.clear();
                    absMedia = fs::absolute(cl.sourcePath, ec);
                    if (ec || absMedia.empty())
                        absMedia = cl.sourcePath;
                }
                cref.absolutePath = pathToUtf8(absMedia);
                if (!sessionDir.empty()) {
                    ec.clear();
                    fs::path rel = fs::relative(absMedia, sessionDir, ec);
                    if (!ec && !rel.empty() && !rel.is_absolute())
                        cref.relativePath = pathToUtf8(rel);
                }
            }
            rec.clips.push_back(std::move(cref));
        }
        doc.tracks.push_back(std::move(rec));
    }

    for (const auto& [sid, src] : registry.sources) {
        doc.sourceMeta.emplace(sid, SourceMeta{src.properties, src.icon, src.hidden});
    }

    doc.cables.reserve(bay.cables.size());
    for (const auto& [sid, input] : bay.cables) {
        doc.cables.push_back(Cable{sid, input});
    }

    return doc;
}

Json serializeSessionDocument(const SessionDocument& doc) {
    Json root;
    root["format"] = kSessionFormatTag;
    root["version"] = kSessionSchemaVersion;

    Json consoleJson;
    consoleJson["boardId"] = doc.boardId.empty() ? kDefaultBoardId : doc.boardId;
    consoleJson["boardName"] = doc.boardName.empty() ? kDefaultBoardName : doc.boardName;
    consoleJson["inputs"] = doc.inputs;
    consoleJson["counts"] = Json::array({doc.counts[0], doc.counts[1]});
    consoleJson["aux"] = doc.aux;
    consoleJson["liveCount"] = doc.liveCount;
    Json controlsJson = Json::object();
    for (const auto& [id, val] : doc.controls)
        controlsJson[id] = std::isfinite(val) ? val : 0.0f;
    consoleJson["controls"] = std::move(controlsJson);

    Json namesJson = Json::object();
    for (const auto& [id, name] : doc.scribbleNames)
        if (!name.empty())
            namesJson[id] = name;
    consoleJson["scribbleNames"] = std::move(namesJson);
    consoleJson["audition"] = {
        {"bus", auditionBusToStr(doc.audition.bus)},
        {"legs", auditionLegsToStr(doc.audition.legs)},
    };
    root["console"] = std::move(consoleJson);

    Json wsJson;
    wsJson["desk"] = {{"x", doc.deskPos.x}, {"y", doc.deskPos.y}};
    wsJson["cloud"] = {
        {"x", doc.cloudRect.x},
        {"y", doc.cloudRect.y},
        {"w", doc.cloudRect.w},
        {"h", doc.cloudRect.h},
        {"columns", doc.cloudColumns},
        {"automatic", doc.cloudAutomatic ? Json(arrangementToStr(*doc.cloudAutomatic)) : Json(nullptr)},
    };
    Json posArr = Json::array();
    for (const auto& [sid, loc] : doc.cloudPositions) {
        posArr.push_back({
            {"track", sid.track},
            {"channel", sid.channel},
            {"x", loc.x},
            {"y", loc.y},
        });
    }
    wsJson["positions"] = std::move(posArr);
    wsJson["camera"] = {
        {"x", doc.camera.x},
        {"y", doc.camera.y},
        {"z", doc.camera.z},
        {"view", doc.cameraView},
    };
    root["workspace"] = std::move(wsJson);

    root["timeline"] = {
        {"demo", doc.demo},
        {"nextId", doc.nextId},
        {"cursor", doc.cursor},
        {"loopIn", doc.loopIn},
        {"loopOut", doc.loopOut},
        {"cycling", doc.cycling},
        {"bars", doc.bars},
        {"bpm", doc.bpm},
        {"beats", doc.beats},
    };

    Json tracksArr = Json::array();
    for (const auto& tr : doc.tracks) {
        Json clipsArr = Json::array();
        for (const auto& cl : tr.clips) {
            Json cj = {
                {"start", cl.start},
                {"length", cl.length},
                {"sourceOffset", cl.sourceOffset},
                {"sourceDuration", cl.sourceDuration},
            };
            if (!cl.relativePath.empty())
                cj["relativePath"] = cl.relativePath;
            if (!cl.absolutePath.empty())
                cj["absolutePath"] = cl.absolutePath;
            clipsArr.push_back(std::move(cj));
        }
        tracksArr.push_back({
            {"id", tr.id},
            {"name", tr.name},
            {"gain", tr.gain},
            {"on", tr.on},
            {"color", tr.color},
            {"channels", tr.channels},
            {"clips", std::move(clipsArr)},
        });
    }
    root["tracks"] = std::move(tracksArr);

    Json sourcesArr = Json::array();
    for (const auto& [sid, meta] : doc.sourceMeta) {
        sourcesArr.push_back({
            {"track", sid.track},
            {"channel", sid.channel},
            {"signal", signalToStr(meta.properties.signal)},
            {"connector", connectorToStr(meta.properties.connector)},
            {"balanced", meta.properties.balanced},
            {"condenser", meta.properties.condenser},
            {"dbu", meta.properties.dbu},
            {"requiresPhantom", meta.properties.requiresPhantom},
            {"icon", iconToStr(meta.icon)},
            {"hidden", meta.hidden},
        });
    }
    root["sources"] = std::move(sourcesArr);

    Json cablesArr = Json::array();
    for (const auto& cable : doc.cables) {
        cablesArr.push_back({
            {"track", cable.source.track},
            {"channel", cable.source.channel},
            {"input", cable.input},
        });
    }
    root["cables"] = std::move(cablesArr);

    return root;
}

SessionDocument deserializeSessionDocument(const Json& root) {
    requireSession(root.is_object(), "Session file root must be a JSON object");
    requireSession(root.contains("format") && root.at("format").is_string() &&
                       root.at("format").get<string>() == kSessionFormatTag,
                   "Not a valid ConsoleLab session file");
    requireSession(root.contains("version") && root.at("version").is_number_integer(),
                   "Missing or invalid session version");
    const int version = root.at("version").get<int>();
    requireSession(version >= 1 && version <= kSessionSchemaVersion,
                   "Unsupported session version " + std::to_string(version));

    SessionDocument doc;
    doc.schemaVersion = kSessionSchemaVersion;
    doc.sourceSchemaVersion = version;
    doc.loadedFromLegacy = version < kSessionSchemaVersion;

    requireSession(root.contains("console") && root.at("console").is_object(),
                   "Missing console section in session file");
    const auto& c = root.at("console");
    doc.boardId = c.value("boardId", string(kDefaultBoardId));
    if (doc.boardId.empty())
        doc.boardId = kDefaultBoardId;
    doc.boardName = c.value("boardName", string(kDefaultBoardName));
    if (doc.boardName.empty())
        doc.boardName = kDefaultBoardName;
    doc.inputs = c.value("inputs", 22);
    requireSession(c.contains("counts") && c.at("counts").is_array() && c.at("counts").size() == 2 &&
                       c.at("counts")[0].is_number_integer() && c.at("counts")[1].is_number_integer(),
                   "Invalid console strip counts");
    doc.counts = {c.at("counts")[0].get<int>(), c.at("counts")[1].get<int>()};
    doc.aux = c.value("aux", 4);
    doc.liveCount = std::clamp(c.value("liveCount", 0), 0, 64);

    if (auto it = c.find("controls"); it != c.end() && it->is_object()) {
        for (const auto& [k, v] : it->items()) {
            if (v.is_number()) {
                float f = v.get<float>();
                if (std::isfinite(f))
                    doc.controls.emplace(k, std::clamp(f, 0.0f, 1.0f));
            }
        }
    }
    if (auto it = c.find("scribbleNames"); it != c.end() && it->is_object()) {
        for (const auto& [k, v] : it->items()) {
            if (v.is_string() && !v.get<string>().empty())
                doc.scribbleNames.emplace(k, v.get<string>());
        }
    }
    if (auto it = c.find("audition"); it != c.end() && it->is_object()) {
        doc.audition.bus = auditionBusFromStr(it->value("bus", string("main")));
        doc.audition.legs = auditionLegsFromStr(it->value("legs", string("stereo")));
    }

    if (auto it = root.find("workspace"); it != root.end() && it->is_object()) {
        const auto& ws = *it;
        if (auto d = ws.find("desk"); d != ws.end() && d->is_object()) {
            doc.deskPos.x = finiteFloat(*d, "x", 0.0f);
            doc.deskPos.y = finiteFloat(*d, "y", 0.0f);
        }
        if (auto cl = ws.find("cloud"); cl != ws.end() && cl->is_object()) {
            doc.cloudRect.x = finiteFloat(*cl, "x", 0.0f);
            doc.cloudRect.y = finiteFloat(*cl, "y", 0.0f);
            doc.cloudRect.w = std::max(0.0f, finiteFloat(*cl, "w", 0.0f));
            doc.cloudRect.h = std::max(0.0f, finiteFloat(*cl, "h", 0.0f));
            doc.cloudColumns = std::max(1, cl->value("columns", 1));
            if (auto a = cl->find("automatic"); a != cl->end()) {
                if (a->is_null())
                    doc.cloudAutomatic.reset();
                else if (a->is_string())
                    doc.cloudAutomatic = arrangementFromStr(a->get<string>());
            }
        }
        if (auto pos = ws.find("positions"); pos != ws.end() && pos->is_array()) {
            for (const auto& entry : *pos) {
                if (!entry.is_object())
                    continue;
                SourceId sid{entry.value("track", TrackId(0)), entry.value("channel", 0u)};
                Location loc{finiteFloat(entry, "x", 0.0f), finiteFloat(entry, "y", 0.0f)};
                doc.cloudPositions[sid] = loc;
            }
        }
        if (auto cam = ws.find("camera"); cam != ws.end() && cam->is_object()) {
            doc.camera.x = finiteFloat(*cam, "x", 0.0f);
            doc.camera.y = finiteFloat(*cam, "y", 0.0f);
            float z = finiteFloat(*cam, "z", 1.0f);
            doc.camera.z = std::clamp(z, 0.15f, 17.0f);
            doc.cameraView = std::clamp(cam->value("view", 5), 0, 6);
        }
    }

    if (auto it = root.find("timeline"); it != root.end() && it->is_object()) {
        const auto& tl = *it;
        doc.demo = tl.value("demo", false);
        doc.nextId = std::max<TrackId>(1, tl.value("nextId", TrackId(1)));
        doc.cursor = std::max(0.0, finiteDouble(tl, "cursor", 0.0));
        doc.loopIn = std::max(0.0, finiteDouble(tl, "loopIn", 0.0));
        doc.loopOut = std::max(doc.loopIn, finiteDouble(tl, "loopOut", doc.loopIn));
        doc.cycling = tl.value("cycling", false);
        doc.bars = tl.value("bars", true);
        doc.bpm = std::clamp(tl.value("bpm", 96), 20, 300);
        doc.beats = std::clamp(tl.value("beats", 4), 1, 16);
    }

    if (auto it = root.find("tracks"); it != root.end() && it->is_array()) {
        std::set<TrackId> seenIds;
        TrackId maxId = 0;
        for (const auto& tj : *it) {
            if (!tj.is_object())
                continue;
            TrackRecord tr;
            tr.id = tj.value("id", TrackId(0));
            requireSession(tr.id != 0 && seenIds.insert(tr.id).second,
                           "Invalid or duplicate track ID in session file");
            maxId = std::max(maxId, tr.id);
            tr.name = tj.value("name", string("Track"));
            tr.gain = std::clamp(finiteFloat(tj, "gain", 0.0f), -60.0f, 12.0f);
            tr.on = tj.value("on", true);
            tr.color = tj.value("color", 0u) % trackColors;
            tr.channels = std::clamp(tj.value("channels", 1u), 1u, 64u);
            if (auto cj = tj.find("clips"); cj != tj.end() && cj->is_array()) {
                for (const auto& cl : *cj) {
                    if (!cl.is_object())
                        continue;
                    ClipRef cr;
                    cr.start = std::max(0.0, finiteDouble(cl, "start", 0.0));
                    cr.length = std::max(0.0, finiteDouble(cl, "length", 0.0));
                    cr.sourceOffset = std::max(0.0, finiteDouble(cl, "sourceOffset", 0.0));
                    cr.sourceDuration = std::max(
                        cr.sourceOffset + cr.length,
                        finiteDouble(cl, "sourceDuration", cr.sourceOffset + cr.length));
                    cr.relativePath = cl.value("relativePath", string{});
                    cr.absolutePath = cl.value("absolutePath", string{});
                    tr.clips.push_back(std::move(cr));
                }
            }
            doc.tracks.push_back(std::move(tr));
        }
        doc.nextId = std::max(doc.nextId, maxId + 1);
    }

    if (auto it = root.find("sources"); it != root.end() && it->is_array()) {
        for (const auto& sj : *it) {
            if (!sj.is_object())
                continue;
            SourceId sid{sj.value("track", TrackId(0)), sj.value("channel", 0u)};
            SourceMeta meta;
            meta.properties.signal = signalFromStr(sj.value("signal", string("line")));
            meta.properties.connector = connectorFromStr(sj.value("connector", string("trs")));
            meta.properties.balanced = sj.value("balanced", true);
            meta.properties.condenser = sj.value("condenser", false);
            meta.properties.dbu = std::clamp(finiteFloat(sj, "dbu", 4.0f), -80.0f, 24.0f);
            meta.properties.requiresPhantom = sj.value("requiresPhantom", meta.properties.condenser);
            meta.icon = iconFromStr(sj.value("icon", string("auto")));
            meta.hidden = sj.value("hidden", false);
            doc.sourceMeta[sid] = meta;
        }
    }

    if (auto it = root.find("cables"); it != root.end() && it->is_array()) {
        for (const auto& cj : *it) {
            if (!cj.is_object())
                continue;
            string input = cj.value("input", string{});
            if (input.empty())
                continue;
            doc.cables.push_back(
                Cable{{cj.value("track", TrackId(0)), cj.value("channel", 0u)}, std::move(input)});
        }
    }

    return doc;
}

void writeSessionFile(const fs::path& file, const SessionDocument& doc) {
    writeJsonAtomic(file, serializeSessionDocument(doc));
}

SessionDocument readSessionFile(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    requireSession(in.good(), "Cannot open session file: " + pathToUtf8(file));
    Json parsed;
    try {
        parsed = Json::parse(in);
    } catch (const std::exception& e) {
        throw std::runtime_error(string("Invalid session JSON: ") + e.what());
    }
    return deserializeSessionDocument(parsed);
}

string clipMediaKey(const ClipRef& clip) {
    if (!clip.relativePath.empty())
        return "rel:" + clip.relativePath;
    if (!clip.absolutePath.empty())
        return "abs:" + clip.absolutePath;
    return {};
}

MediaResolution resolveSessionMedia(const SessionDocument& doc, const fs::path& sessionFile) {
    MediaResolution res;
    std::set<string> missingKeys;

    std::error_code ec;
    fs::path sessionDir;
    if (!sessionFile.empty()) {
        fs::path absSession = fs::absolute(sessionFile, ec);
        sessionDir = (ec ? sessionFile : absSession).parent_path();
    }

    for (const auto& tr : doc.tracks) {
        for (const auto& cl : tr.clips) {
            if (cl.relativePath.empty() && cl.absolutePath.empty())
                continue;
            const string key = clipMediaKey(cl);
            if (res.resolved.contains(key) || missingKeys.contains(key))
                continue;

            fs::path found;
            if (!cl.relativePath.empty() && !sessionDir.empty()) {
                fs::path cand = sessionDir / utf8ToPath(cl.relativePath);
                ec.clear();
                if (fs::is_regular_file(cand, ec)) {
                    fs::path canon = fs::weakly_canonical(cand, ec);
                    found = (!ec && !canon.empty()) ? canon : cand;
                }
            }
            if (found.empty() && !cl.absolutePath.empty()) {
                fs::path cand = utf8ToPath(cl.absolutePath);
                ec.clear();
                if (fs::is_regular_file(cand, ec)) {
                    fs::path canon = fs::weakly_canonical(cand, ec);
                    found = (!ec && !canon.empty()) ? canon : cand;
                }
            }

            if (!found.empty()) {
                res.resolved.emplace(key, std::move(found));
            } else {
                missingKeys.insert(key);
                const string rawExpected =
                    !cl.relativePath.empty() ? cl.relativePath : cl.absolutePath;
                fs::path expectedP = utf8ToPath(rawExpected);
                string disp = pathToUtf8(expectedP.filename());
                if (disp.empty())
                    disp = rawExpected;
                res.missing.push_back(MissingMediaItem{key, std::move(disp), rawExpected, {}});
            }
        }
    }
    return res;
}

int matchMissingMediaInFolder(std::vector<MissingMediaItem>& missing, const fs::path& folder) {
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec))
        return 0;

    std::unordered_map<string, fs::path> byFilename;
    constexpr int kMaxDepth = 6;
    constexpr size_t kMaxEntries = 20000;
    size_t visited = 0;

    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    while (!ec && it != end && visited < kMaxEntries) {
        ++visited;
        if (it.depth() > kMaxDepth) {
            it.disable_recursion_pending();
        }
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && !fileEc) {
            const fs::path p = it->path();
            const string fname = lowerAscii(pathToUtf8(p.filename()));
            byFilename.try_emplace(fname, p);
        }
        it.increment(ec);
    }

    int matched = 0;
    for (auto& item : missing) {
        if (!item.relinkedPath.empty())
            continue;
        const string want = lowerAscii(item.displayName);
        if (auto found = byFilename.find(want); found != byFilename.end()) {
            item.relinkedPath = found->second;
            ++matched;
        }
    }
    return matched;
}

uint64_t computeSessionStateFingerprint(const Spec& spec, const Values& controls,
                                        const std::map<string, string>& scribbleNames,
                                        AuditionTarget audition, const Session& session,
                                        const SourceRegistry& registry, const PatchBay& bay,
                                        const WorkspaceLayout& layout, int liveCount,
                                        const string& sessionBoardName, const string& boardId) {
    uint64_t h = 14695981039346656037ull;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ull;
    };
    auto mixFloat = [&](float f) {
        if (f == 0.0f)
            f = 0.0f; // normalize -0.0f
        uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        mix(bits);
    };
    auto mixDouble = [&](double d) {
        if (d == 0.0)
            d = 0.0;
        uint64_t bits = 0;
        std::memcpy(&bits, &d, sizeof(bits));
        mix(bits);
    };
    auto mixStr = [&](const string& s) {
        mix(s.size());
        for (unsigned char ch : s)
            mix(ch);
    };

    mixStr(boardId);
    mixStr(sessionBoardName);
    mix(uint64_t(spec.inputs));
    mix(uint64_t(spec.counts[0]));
    mix(uint64_t(spec.counts[1]));
    mix(uint64_t(spec.aux));
    mix(uint64_t(std::clamp(liveCount, 0, 64)));

    mix(controls.size());
    for (const auto& [id, v] : controls) {
        mixStr(id);
        mixFloat(v);
    }

    size_t nonEmptyNames = 0;
    for (const auto& [id, name] : scribbleNames)
        if (!name.empty())
            ++nonEmptyNames;
    mix(nonEmptyNames);
    for (const auto& [id, name] : scribbleNames) {
        if (name.empty())
            continue;
        mixStr(id);
        mixStr(name);
    }

    mix(uint64_t(audition.bus));
    mix(uint64_t(audition.legs));

    mixFloat(layout.desk.x);
    mixFloat(layout.desk.y);
    mixFloat(layout.cloud.x);
    mixFloat(layout.cloud.y);
    mixFloat(layout.cloud.w);
    mixFloat(layout.cloud.h);
    mix(uint64_t(layout.columns));
    mix(layout.automatic ? uint64_t(*layout.automatic) + 1u : 0u);
    mix(layout.positions.size());
    for (const auto& [sid, loc] : layout.positions) {
        mix(sid.track);
        mix(sid.channel);
        mixFloat(loc.x);
        mixFloat(loc.y);
    }

    mix(session.demo ? 1u : 0u);
    mixDouble(session.loopIn);
    mixDouble(session.loopOut);
    mix(session.cycling ? 1u : 0u);
    mix(session.bars ? 1u : 0u);
    mix(uint64_t(session.bpm));
    mix(uint64_t(session.beats));
    mix(session.tracks.size());
    for (const auto& tr : session.tracks) {
        mix(tr.id);
        mixStr(tr.name);
        mixFloat(tr.gain);
        mix(tr.on ? 1u : 0u);
        mix(tr.color);
        mix(tr.channels);
        mix(tr.clips.size());
        for (const auto& cl : tr.clips) {
            mixDouble(cl.start);
            mixDouble(cl.length);
            mixDouble(cl.sourceOffset);
            mixDouble(cl.sourceDuration);
            mix(cl.offline ? 1u : 0u);
            mixStr(pathToUtf8(cl.sourcePath));
        }
    }

    mix(registry.sources.size());
    for (const auto& [sid, src] : registry.sources) {
        mix(sid.track);
        mix(sid.channel);
        mix(uint64_t(src.properties.signal));
        mix(uint64_t(src.properties.connector));
        mix(src.properties.balanced ? 1u : 0u);
        mix(src.properties.condenser ? 1u : 0u);
        mixFloat(src.properties.dbu);
        mix(src.properties.requiresPhantom ? 1u : 0u);
        mix(uint64_t(src.icon));
        mix(src.hidden ? 1u : 0u);
    }

    mix(bay.cables.size());
    for (const auto& [sid, input] : bay.cables) {
        mix(sid.track);
        mix(sid.channel);
        mixStr(input);
    }

    return h;
}

void RecentSessions::add(const fs::path& path) {
    if (path.empty())
        return;
    std::error_code ec;
    fs::path norm = fs::weakly_canonical(path, ec);
    if (ec || norm.empty()) {
        ec.clear();
        norm = fs::absolute(path, ec);
        if (ec || norm.empty())
            norm = path;
    }
    const string targetKey = normalizedCompareKey(norm);
    std::erase_if(entries, [&](const RecentEntry& e) {
        return normalizedCompareKey(e.path) == targetKey;
    });
    string displayName = pathToUtf8(norm.stem());
    if (displayName.empty())
        displayName = pathToUtf8(norm.filename());
    entries.insert(entries.begin(), RecentEntry{std::move(norm), std::move(displayName)});
    if (entries.size() > kMaxEntries)
        entries.resize(kMaxEntries);
}

void RecentSessions::remove(const fs::path& path) {
    if (path.empty())
        return;
    const string targetKey = normalizedCompareKey(path);
    std::erase_if(entries, [&](const RecentEntry& e) {
        return normalizedCompareKey(e.path) == targetKey;
    });
}

void RecentSessions::clear() {
    entries.clear();
}

void RecentSessions::load(const fs::path& configFile) {
    entries.clear();
    if (configFile.empty())
        return;
    std::ifstream in(configFile, std::ios::binary);
    if (!in.good())
        return;
    try {
        Json root = Json::parse(in);
        if (!root.is_object() || !root.contains("recent") || !root.at("recent").is_array())
            return;
        std::set<string> seen;
        for (const auto& item : root.at("recent")) {
            if (!item.is_object() || !item.contains("path") || !item.at("path").is_string())
                continue;
            fs::path p = utf8ToPath(item.at("path").get<string>());
            if (p.empty())
                continue;
            const string key = normalizedCompareKey(p);
            if (!seen.insert(key).second)
                continue;
            string name = item.value("name", pathToUtf8(p.stem()));
            if (name.empty())
                name = pathToUtf8(p.filename());
            entries.push_back(RecentEntry{std::move(p), std::move(name)});
            if (entries.size() >= kMaxEntries)
                break;
        }
    } catch (...) {
        entries.clear();
    }
}

void RecentSessions::save(const fs::path& configFile) const {
    if (configFile.empty())
        return;
    Json arr = Json::array();
    for (const auto& e : entries) {
        arr.push_back({
            {"path", pathToUtf8(e.path)},
            {"name", e.name},
        });
    }
    Json root = {
        {"version", 1},
        {"recent", std::move(arr)},
    };
    try {
        writeJsonAtomic(configFile, root);
    } catch (...) {
        // Non-fatal: failing to write recent list should never interrupt user work.
    }
}

} // namespace lab
