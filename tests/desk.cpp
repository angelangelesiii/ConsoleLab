// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/console.hpp"
#include "core/session_file.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include "core/stage.hpp"
using namespace lab;
void check(bool ok, const string& msg) {
    if (!ok)
        throw std::runtime_error(msg);
}
void checkMeterHold() {
    MeterHold hold;
    Snapshot s;
    auto hit = [&](double time, float left = 0.f, float right = 0.f) {
        s.monitorPeaks = {left, right};
        hold.update(true, s, time);
    };
    hit(0, .126f, .126f);
    hit(2, .126f, .01f);
    hit(2.999);
    check(hold.segment(0) == 8 && hold.segment(1) == 8, "Hold both sides for three seconds");
    hit(3);
    check(hold.segment(0) == 8 && hold.segment(1) == 7, "Only equal or higher hits restart the timer");
    hit(3.095);
    check(hold.segment(1) == 4, "Peak steps down quickly and catches up after skipped frames");
    hit(4.999);
    check(hold.segment(0) == 8 && !hold.segment(1), "Independent L/R timers");
    hit(5);
    check(hold.segment(0) == 7, "Refreshed marker releases at its new deadline");
    hit(5.01, .71f);
    hit(8);
    check(hold.segment(0) == 12, "Higher peak during fall starts a fresh three-second hold");
    hit(8.4);
    check(!hold.segment(0), "Even the highest marker falls to silence in under 400 ms");

    using Kind = MonitorSource::Kind;
    hit(9, .71f, .71f);
    s.monitor.add(Kind::Aux, 0);
    hit(9.1);
    check(!hold.segment(0) && !hold.segment(1), "AFL clears both MAIN peaks");
    hit(9.2, .71f, .71f);
    s.monitor.add(Kind::Channel, 0);
    s.monitor.add(Kind::Channel, 2);
    hit(9.3, 0, .126f);
    check(!hold.segment(0) && hold.segment(1) == 8, "PFL immediately replaces the AFL peaks");
    s.monitor.add(Kind::Aux, 1);
    hit(9.4);
    check(hold.segment(1) == 8, "A hidden AFL change leaves PFL peaks intact");
    s.monitor = {};
    s.monitor.add(Kind::Channel, 1);
    s.monitor.add(Kind::Channel, 2);
    hit(9.5);
    check(!hold.segment(1), "Changing PFL members with the same count and last strip resets hold");
    hit(9.6, .71f, .126f);
    hold.update(false, s, 9.7);
    hit(9.8);
    check(!hold.segment(0) && !hold.segment(1), "Re-enabling peak hold starts fresh");
}
void checkMaster(const Layout& board, const Spec& spec, const Theme& theme) {
    auto box = [&](const string& id) {
        for (const auto& item : board.items)
            if (item.id == id)
                return item.box;
        throw std::runtime_error("Missing " + id);
    };
    auto x = [&](const string& id) {
        auto r = box(id);
        return r.x + r.w / 2;
    };
    auto y = [&](const string& id) {
        auto r = box(id);
        return r.y + r.h / 2;
    };
    auto near = [](float a, float b) { return std::abs(a - b) < .001f; };
    const auto& mon = board.monitor;
    const auto& panel = board.processor;
    const auto meter = box("meter"), hold = box("meter.hold");
    check(hold.y > meter.y + meter.h && hold.y + hold.h < panel.y &&
              hold.w == 11 && hold.h == 7 && hold.x > meter.x,
          "Peak hold fits below the meter and clears the FX panel");
    check(std::any_of(board.items.begin(), board.items.end(), [&](const Item& item) {
              return item.type == Part::Text && item.label == "Hold peaks (3 sec)" &&
                     item.box.x > hold.x + hold.w && item.box.x + item.box.w < meter.x + meter.w &&
                     near(item.box.y + item.box.h / 2, y("meter.hold"));
          }), "Peak hold legend sits to the right of the button");
    const bool stacked = mon.h >= theme.phonesClearance + theme.monitorKeySpacing + 45;
    check(stacked ? near(x("phones"), x("room")) && y("room") + 23 <= y("phones.jack")
                  : near(y("phones"), y("room")) && near(x("phones") - x("room"), theme.monitorSpacing),
          "Monitor station alignment");
    for (const auto& id : {"phones", "room", "room.mute", "room.dim", "room.mono", "phones.mono",
                           "phones.jack", "headphones"}) {
        auto r = box(id);
        check(r.x > mon.x && r.y > mon.y && r.x + r.w < mon.x + mon.w && r.y + r.h < mon.y + mon.h,
              "Monitor part outside column");
    }
    for (const auto& id : {"display", "fx.select", "fx.value", "fx.tap", "fx.beat", "fx.brand"}) {
        auto r = box(id);
        check(r.x > panel.x && r.y > panel.y && r.x + r.w < panel.x + panel.w &&
                  r.y + r.h < panel.y + panel.h,
              "FX panel bounds");
    }
    check(panel.y + panel.h < mon.y && mon.x > box("fx.afl").x + box("fx.afl").w,
          "Monitor and effects separation");
    check(near(x("phones.jack"), x("phones")) &&
              near(y("phones") - y("phones.jack"), theme.phonesClearance) &&
              box("phones.jack").y > box("meter").y + box("meter").h,
          "Phones clearance");
    check(near((x("fx.select") + x("fx.value")) / 2, x("display")) &&
              near(x("fx.value") - x("fx.select"), theme.fxSpacing) && box("display").w == 28 &&
              box("display").h == 18 && box("display").y + box("display").h < box("fx.select").y,
          "Program display");
    check(box("display").x + box("display").w < box("fx.tap").x &&
              box("fx.beat").y + box("fx.beat").h < box("fx.tap").y && near(x("fx.tap"), x("fx.beat")),
          "Tap control clearance");
    check(x("headphones") < box("phones.jack").x && y("switch.in") < y("switch.out"),
          "Connector and routing symbols");
    for (auto id : {"room.dim", "room.mono"})
        check(near(box("room.mute").w, box(id).w) && near(box("room.mute").h, box(id).h),
              "Monitor switch size");
    check(near(x("room.dim"), x("room.mono")) &&
              near(x("room") - x("room.dim"), theme.monitorKeyOffset) &&
              near(x("room.mute"), x("room.dim")) && near(y("room.dim"), y("room")) &&
              near(y("room.dim") - y("room.mute"), theme.monitorKeySpacing) &&
              near(y("room.mono") - y("room.dim"), theme.monitorKeySpacing),
          "DIM over MONO left of CONTROL ROOM");
    check(near(x("phones") - x("phones.mono"), theme.monitorKeyOffset) &&
              near(y("phones.mono"), y("phones")) &&
              (stacked || box("phones.mono").x > box("room").x + box("room").w + 3) &&
              box("phones.mono").x + box("phones.mono").w + 3 < box("phones").x,
          "PHONES MONO left of its knob and clear of both scales");
    check(near(x("main.level"), board.w - theme.mainLane / 2), "MAIN centering");
    check(near(board.tape.x, -theme.tapeOverhang) &&
              near(board.tape.w, board.master + 2 * theme.tapeOverhang) &&
              near(board.tape.h, theme.tapeHeight),
          "Continuous input tape");
    for (const auto& strip : board.strips) {
        const auto& id = strip.id;
        const auto pad = box(id + ".pad");
        const auto gain = box(id + ".gain");
        check(near(x(id + ".pad"), x(id + ".gain")) && pad.y > theme.jacks && pad.y + pad.h + 4 < gain.y,
              "PAD clearance");
        const auto legend = box(id + ".padLabel");
        check(near(y(id + ".padLabel"), y(id + ".pad")) && legend.x > pad.x + pad.w &&
                  legend.x + legend.w < (std::floor(pad.x / board.pitch) + 1) * board.pitch &&
                  padLegend() == "−20 dB",
              "PAD attenuation legend");
        const float flip = y(id + ".polarity"), main = y(id + ".main");
        const float subA = y(id + ".subA"), subB = y(id + ".subB");
        check(near(x(id + ".polarity"), x(id + ".main")) && main - flip >= 23 &&
                  near(subA - main, subB - subA) && y(id + ".pfl") - subB >= 25,
              "Polarity and PFL separation");
    }
    check(box("wordmark").w > 100, "Master wordmark");
    for (int i = 0; i < int(spec.groups.size()); ++i) {
        const string id = "sub" + spec.groups[i];
        const string left = id + ".left.level", right = id + ".right.level";
        check(near(y(left), y(right)) && near(x(right) - x(left), faderCapWidth + theme.subFaderGap),
              "Subgroup pair alignment");
        const auto levels = board.defaults();
        const float capY = box(left).y + box(left).h * (1 - levels.at(left));
        const float center = (x(left) + x(right)) * .5f;
        for (float zoom : {1.25f, 75.f / board.pitch, 150.f / board.pitch}) {
            const float edge = std::max(3.f, theme.subFaderGap * zoom * .5f);
            for (float sign : {-1.f, 1.f}) {
                const auto hit = board.linkAt(center + sign * (edge + .5f) / zoom, capY, levels, zoom);
                check(hit.left >= 0 && board.items[hit.left].id == left &&
                          board.linkAt(center + sign * (edge + 1.f) / zoom, capY, levels, zoom).left < 0,
                      "Link margin adds less than one screen pixel per side");
            }
            check(board.linkAt(x(left), capY, levels, zoom).left < 0 &&
                      board.linkAt(x(right), capY, levels, zoom).left < 0,
                  "Both cap centers remain individually draggable");
        }
        for (const auto& item : board.items)
            if (item.type == Part::Button && item.id.ends_with("." + id))
                check(item.label == groupPair(i), "Numbered assignment");
    }
    int leftMono = 0, phantom = 0, lowLabels = 0, highLabels = 0;
    for (const auto& item : board.items) {
        if (item.type == Part::Text) {
            lowLabels += item.label == "40Hz";
            highLabels += item.label == "15kHz";
        }
        if (item.skin == "eq" || item.type == Part::Slider) {
            const bool channel = item.skin == "eq";
            check(readout(item, 0, spec, {}) == (channel ? "-18.0 dB" : "-15.0 dB") &&
                      readout(item, .5f, spec, {}) == "+0.0 dB" &&
                      readout(item, 1, spec, {}) == (channel ? "+18.0 dB" : "+15.0 dB"),
                  "Independent channel and graphic EQ scales");
        }
        if (item.label == "L (mono)")
            ++leftMono;
        if (item.type == Part::Lamp && item.id.ends_with(".phantom")) {
            ++phantom;
            auto id = item.id.substr(0, item.id.find('.'));
            auto gain = box(id + ".gain");
            check(item.box.y > gain.y + gain.h, "Phantom LED below gain");
            for (const auto& key : board.items)
                if (key.type == Part::Button && key.id == item.id)
                    check(item.box.y + item.box.h < key.box.y, "Phantom LED clearance");
        }
        if (item.isSend()) {
            check(readout(item, sendUnity, spec, {}) == "+0.0 dB", "Send readout");
            if (item.id.ends_with(".level"))
                check(item.initial == sendUnity && item.reset == sendUnity, "Master unity mark");
        }
    }
    check(lowLabels == highLabels && lowLabels == int(std::count_if(
              board.items.begin(), board.items.end(), [](const Item& item) { return item.id == "eq.lowShelf"; })),
          "Each strip labels the boost peaks at 40 Hz and 15 kHz");
    check(leftMono == spec.counts[1] && phantom == int(board.strips.size()), "Per-input markings");
    if (spec.counts[0])
        check(near(y("ch1.hi") - y("ch1.comp"), theme.compToHigh) &&
                  near(y("ch1.aux1") - y("ch1.low"), theme.lowToSend),
              "Module spacing");
    const auto& directory = board.directory;
    check(directory.x > box("fx.tap").x + box("fx.tap").w &&
              near(directory.x + directory.w, panel.x + panel.w) && near(directory.y, panel.y) &&
              near(directory.h, panel.h),
          "Program paint bounds");
    std::vector<Rect> entries;
    size_t index = 0;
    for (const auto& it : board.items) {
        if (it.skin == "number")
            check(it.label == (index < 9 ? "0" : "") + num(int(index) + 1), "Program number");
        if (it.skin != "program" && it.skin != "number")
            continue;
        if (it.skin == "program")
            check(it.label == spec.effects.at(index++).name, "Directory order");
        auto r = it.box;
        check(r.x >= directory.x && r.x + r.w <= directory.x + directory.w && r.y >= directory.y &&
                  r.y + r.h <= directory.y + directory.h,
              "Directory bounds");
        for (auto b : entries)
            check(r.x >= b.x + b.w || b.x >= r.x + r.w || r.y >= b.y + b.h || b.y >= r.y + r.h,
                  "Directory overlap");
        entries.push_back(r);
    }
    check(index == spec.effects.size() && entries.size() == 2 * index, "Directory incomplete");
}
void checkInputAndMonitoring(const Spec& spec, const Layout& board) {
    auto v = board.defaults(true);
    auto run = [&] { return simulate(spec, board, v, .83).lamps; };
    auto near = [](float a, float b) { return std::abs(a - b) < .000001f; };
    for (const auto& strip : board.strips) {
        check(!v.at(strip.id + ".pad") && !v.at(strip.id + ".polarity"), "Input defaults");
        v[strip.id + ".main"] = 0;
    }
    check(!v.at("room.mute") && !v.contains("phones.mute"), "Only control room has mute");
    auto checkRoomMute = [&] {
        auto live = run();
        v.at("room.mute") = 1;
        auto muted = run();
        check(live.at("room.l") > 0 && live.at("phones.l") > 0, "Monitor test needs signal");
        for (auto& [key, level] : live)
            if (key == "room.l" || key == "room.r" || key == "room" || key == "room.sig")
                level = 0;
        check(muted == live, "Mute only affects control room output");
        v.at("room.mute") = 0;
    };
    check(!v.at("room.dim") && !v.at("room.mono") && !v.at("phones.mono"), "Monitor defaults");
    v["ch1.main"] = 1;
    v["ch1.gain"] = .55f;
    v["ch1.pan"] = 0;
    v["room"] = v["phones"] = .5f;
    auto left = run();
    check(left.at("room.l") > 0 && left.at("room.r") == 0 && left.at("room.l") == left.at("phones.l"),
          "Stereo monitoring");
    v["ch1.pad"] = 1;
    auto pad = run();
    check(near(pad.at("ch1.sig"), .1f * left.at("ch1.sig")) &&
              near(pad.at("main.l"), .1f * left.at("main.l")),
          "PAD before gain and SIG");
    v["ch1.pad"] = 0;
    v["room.mono"] = 1;
    auto mono = run();
    check(mono.at("room.l") == left.at("room.l") * .5f && mono.at("room.r") == mono.at("room.l") &&
              mono.at("phones.r") == 0 && mono.at("R") == 0,
          "Control room mono isolation");
    v["room.dim"] = 1;
    auto dim = run();
    checkRoomMute();
    check(near(dim.at("room.l"), mono.at("room.l") * .1f) && dim.at("phones.l") == left.at("phones.l") &&
              dim.at("main.l") == left.at("main.l"),
          "DIM isolation");
    v["room.dim"] = v["room.mono"] = 0;
    v["phones.mono"] = 1;
    auto phones = run();
    check(phones.at("phones.l") == phones.at("phones.r") &&
              phones.at("phones.r") == .5f * left.at("phones.l") && phones.at("room.r") == 0,
          "Phones mono isolation");
    v["ch1.polarity"] = 1;
    auto inverted = run();
    check(inverted == phones, "An isolated polarity flip preserves every magnitude");
    v["ch1.subA"] = v["subA.afl"] = 1;
    v["subA.main"] = 0;
    v["room.dim"] = 1;
    auto afl = run();
    checkRoomMute();
    check(afl.at("R") == 0 && near(afl.at("room.l"), left.at("room.l") * .1f) &&
              afl.at("phones.r") == phones.at("phones.r"),
          "Monitor controls follow AFL");
    v["ch1.pfl"] = 1;
    auto pfl = run();
    checkRoomMute();
    check(pfl.at("R") > 0 && near(pfl.at("room.r"), .1f * pfl.at("phones.r")),
          "Monitor controls follow PFL priority");

    v["ch1.pfl"] = v["ch1.polarity"] = v["subA.afl"] = 0;
    v["ch2.main"] = v["ch2.subA"] = 1;
    v["ch2.pan"] = 0;
    v["ch1.aux3"] = v["ch2.aux3"] = v["ch1.fx"] = v["ch2.fx"] = sendUnity;
    auto sum = run();
    v["ch2.polarity"] = 1;
    auto difference = run();
    for (auto bus : {"main.l", "subA.l", "aux3.l", "fx.l"})
        check(difference.at(bus) < sum.at(bus) && difference.at(bus) >= 0,
              string("Signed summing on ") + bus);

    v["ch1.main"] = v["ch2.main"] = v["return.main"] = 0;
    v["ch21/22.main"] = 1;
    auto pair = run();
    v["ch21/22.polarity"] = 1;
    check(run() == pair, "Stereo polarity reverses both sides without a level change");
    v["ch21/22.pad"] = 1;
    auto padded = run();
    check(near(padded.at("main.l"), pair.at("main.l") * .1f) &&
              near(padded.at("main.r"), pair.at("main.r") * .1f),
          "Stereo PAD");
}

void checkPhysicalLayout(Spec spec, Theme theme) {
    for (auto [inputs, preset] : spec.presets) {
        spec.inputs = inputs;
        for (int aux = spec.minAux; aux <= spec.maxAux; ++aux) {
            spec.aux = aux;
            for (auto counts : {preset, Counts{inputs, 0}, Counts{0, inputs / 2}}) {
                spec.counts = counts;
                for (float travel : {100.f, 120.f}) {
                    theme.travel = travel;
                    auto board = compose(spec, theme);
                    checkMaster(board, spec, theme);
                    int channel = 1;
                    for (const auto& strip : board.strips) {
                        string label = num(channel) + (strip.stereo ? "/" + num(channel + 1) : "");
                        check(strip.number == label, "Automatic numbering");
                        channel += strip.stereo ? 2 : 1;
                    }
                    check(channel == inputs + 1, "Channel count");
                    int faders = 0, tapes = 0, outputs = 0, mainOutputs = 0, micInputs = 0;
                    float top = 0;
                    for (size_t i = 0; i < board.items.size(); ++i) {
                        auto& part = board.items[i];
                        auto r = part.box;
                        if (part.type == Part::Tape) {
                            const float begin = tapes ? tapes * board.pitch : board.tape.x;
                            const float end = tapes + 1 == int(board.strips.size())
                                                  ? board.master + theme.tapeOverhang
                                                  : (tapes + 1) * board.pitch;
                            check(std::abs(r.x - begin) < .001f && std::abs(r.x + r.w - end) < .001f &&
                                      part.id == board.strips.at(tapes).id,
                                  "Input writing area");
                            tapes++;
                            check(r.h == theme.tapeHeight && r.y > board.bed, "Tape dimensions");
                            check(board.hit(r.x + r.w / 2, r.y + r.h / 2) == -1,
                                  "Tape covered by control");
                        }
                        if (part.type == Part::Fader) {
                            if (!faders++)
                                top = r.y;
                            check(r.h == travel && r.y == top && r.w == 12, "Fader alignment");
                            check(r.y > board.bed + theme.tapeHeight + 11.5f, "Cap touches tape");
                            for (float y : {r.y - 11, r.y + r.h + 11})
                                check(board.hit(r.x + 6, y) == int(i), "Cap endpoint");
                        }
                        if (part.type == Part::Slider) {
                            check(geqCapWidth < geqSlotWidth && geqCapHeight / 2 < geqOverhang - .3f,
                                  "GEQ tab clearance");
                            for (float y : {r.y - geqCapHeight / 2 + .1f, r.y + r.h / 2,
                                            r.y + r.h + geqCapHeight / 2 - .1f}) {
                                check(board.hit(r.x + r.w / 2, y) == int(i), "GEQ cap hit");
                            }
                        }
                        if (part.type == Part::Socket) {
                            if (r.x >= board.master) {
                                ++outputs;
                                if (part.skin == "out")
                                    ++mainOutputs;
                            }
                            if (part.skin == "xlr")
                                ++micInputs;
                            if (part.skin == "xlr" || part.skin == "out")
                                check(r.w == 25.42f && r.h == r.w,
                                      "XLR screw and spring housing clearance");
                            check(r.x >= 0 && r.x + r.w <= board.w && r.y >= 0 &&
                                      (part.id == "phones.jack" || r.y + r.h < theme.jacks - 8),
                                  "Socket outside top bay");
                            for (size_t j = i + 1; j < board.items.size(); ++j) {
                                auto& other = board.items[j];
                                if (other.type != Part::Socket && !other.active())
                                    continue;
                                auto b = other.box;
                                check(r.x + r.w <= b.x || b.x + b.w <= r.x || r.y + r.h <= b.y ||
                                          b.y + b.h <= r.y,
                                      "Jack overlap");
                            }
                        }
                    }
                    check(micInputs == int(board.strips.size()), "One mic socket per input strip");
                    check(mainOutputs == 2 &&
                              outputs == int(spec.groups.size()) * 2 + aux + 1 + 2 + 2 + 1,
                          "Output count");
                    auto hasSocket = [&](const string& id) {
                        return std::any_of(board.items.begin(), board.items.end(), [&](const Item& item) {
                            return item.type == Part::Socket && item.id == id;
                        });
                    };
                    for (const auto& group : spec.groups)
                        check(hasSocket("sub" + group + ".l") && hasSocket("sub" + group + ".r"),
                              "Subgroup output socket IDs");
                    for (int a = 0; a < aux; ++a)
                        check(hasSocket(auxName(a) + ".out"), "Aux output socket ID");
                    check(!hasSocket(auxName(aux) + ".out") && hasSocket("fx.out") &&
                              hasSocket("main.l") && hasSocket("main.r") && hasSocket("room.l") &&
                              hasSocket("room.r") && hasSocket("phones.jack"),
                          "Master and monitor output socket IDs");
                    for (int index = 0; index <= aux; ++index) {
                        auto id = index == aux ? string("fx") : auxName(index);
                        float y = board.firstSend + index * theme.row;
                        for (auto suffix : {".level", ".mute", ".afl"}) {
                            auto found = std::find_if(board.items.begin(), board.items.end(),
                                                      [&](const Item& item) {
                                                          return item.active() && item.id == id + suffix;
                                                      });
                            check(found != board.items.end() && found->box.x >= board.master &&
                                      std::abs(found->box.y + found->box.h / 2 - y) < .001f,
                                  "Output controls off row");
                        }
                    }
                    check(tapes == int(board.strips.size()) &&
                              faders == tapes + 2 + 2 * int(spec.groups.size()),
                          "Master bank");
                }
            }
        }
    }
}

void checkTimeline(const Spec& spec, const Layout& board) {
    auto s = Session::example();
    check(!s.playing && s.duration() == 120 && s.bar() == 2.5, "Example timeline");
    check(s.tracks.size() == 5 && s.tracks[3].channels == 2 &&
              s.tracks[3].clips.front().traces.size() == 2,
          "One stereo Keys track");
    SourceRegistry reg;
    reg.sync(s, 1);
    SourceId l{s.tracks[3].id, 0}, r{l.track, 1};
    check(reg.sources.size() == 7 && reg.sources.at(l).name == "Keys L" &&
              reg.sources.at(r).name == "Keys R" && reg.sources.at(r).illustration() == Icon::Keys,
          "Six demo channels");
    auto activity = reg.levels(s, 0);
    check(activity.at(l) == 0 && activity.at({0, 0}) > 0, "Unpatched live activity when stopped");
    s.cursor = 42.385;
    s.play();
    activity = reg.levels(s, 1);
    check(activity.at(l) > 0 && activity.at(r) > 0 && activity.at(l) != activity.at(r),
          "Independent stereo envelopes");
    PatchBay monitor;
    auto stereoId = board.strips.back().id;
    if (board.strips.back().stereo) {
        check(monitor.connect({l, stereoId + ".line"}, reg, board) &&
                  monitor.connect({r, stereoId + ".right"}, reg, board),
              "Patch stereo keys");
        auto a = monitor.feeds(reg, activity, board, board.defaults()).back();
        check(std::abs(a.left / a.right - activity.at(l) / activity.at(r)) < 1e-5f,
              "Stereo separation reaches desk");
    }
    reg.sources.at(l).icon = Icon::Ribbon;
    check(reg.sources.at(l).properties.signal == Signal::Line && reg.levels(s, 1) == activity,
          "Visual only icon");
    s.tracks[3].on = false;
    check(reg.levels(s, 1).at(l) == 0 && reg.levels(s, 1).at(r) == 0, "Track OFF silences both sides");
    s.tracks[3].on = true;
    s.soloOn({0});
    check(s.tracks[0].on && !s.tracks[3].on && reg.levels(s, 1).at(r) == 0, "Track Solo On");
    s.setAllOn(true);
    check(s.tracks[3].on && reg.levels(s, 1).at(r) > 0, "All On restores playback");
    s.playing = false;
    s.cursor = 0;
    check(sourceSegments(0) == 0, "Unlit source");
    for (int i = 0; i < int(sourceDb.size()); ++i) {
        auto a = std::pow(10.f, sourceDb[i] / 20.f);
        check(sourceSegments(a) == i + 1 && sourceSegments(.999f * a) == i, "Source meter threshold");
    }
    auto batch = board.defaults();
    setGroup(board, batch, GroupSet::AllFaders, false);
    setGroup(board, batch, GroupSet::Inputs, true);
    check(batch.at("ch1.level") == unity && batch.at("main.level") == 0, "Set inputs only");
    setGroup(board, batch, GroupSet::Aux, true);
    check(batch.at("aux1.level") == sendUnity && batch.at("ch1.aux1") == sendUnity &&
              batch.at("return.aux1") == sendUnity,
          "Set all auxes at calibrated unity");
    setGroup(board, batch, GroupSet::AuxSends, false);
    check(batch.at("aux1.level") == sendUnity && batch.at("ch1.aux1") == 0, "Separate AUX masters");
    batch.at("ch1.pfl") = batch.at("aux1.afl") = 1;
    setGroup(board, batch, GroupSet::Listen);
    check(!batch.at("ch1.pfl") && !batch.at("aux1.afl"), "Clear all listens");
    batch.at("ch1.pan") = batch.at("ch1.mid") = batch.at("geq0") = 0;
    setGroup(board, batch, GroupSet::Pan);
    check(batch.at("ch1.pan") == .5f && batch.at("ch1.mid") == 0, "Center only pans");
    setGroup(board, batch, GroupSet::Eq);
    check(batch.at("ch1.mid") == .5f && batch.at("geq0") == .5f, "Flatten gain bands");
    setGroup(board, batch, GroupSet::Outputs, true);
    setGroup(board, batch, GroupSet::Subgroups, false);
    check(batch.at("return.level") == unity && batch.at("main.level") == unity &&
              batch.at("sub" + spec.groups.front() + ".left.level") == 0,
          "Subgroup scope");
    setGroup(board, batch, GroupSet::FxSends, true);
    check(batch.at("ch1.fx") == sendUnity && batch.at("ch1.aux1") == 0, "FX only");
    s.setLoop(20, 10);
    s.cycling = true;
    s.play();
    s.advance(21.5);
    check(s.cursor == 11.5, "Loop wraps with fractional remainder");
    s.cycling = false;
    s.advance(500);
    check(!s.playing && s.cursor == s.duration(), "Transport end");
    s.play();
    check(s.cursor == 0 && s.playing, "Restart at end");
    s.soloOn({0});
    SourceRegistry sources;
    sources.sync(s, 4);
    PatchBay bay;
    auto controls = board.defaults();
    auto levels = [&] { return bay.feeds(sources, sources.levels(s, 1), board, controls); };
    auto lamp = [&](string id) { return simulate(spec, board, controls, 1, {}, levels()).lamps.at(id); };
    check(lamp("ch1.sig") == 0 && lamp("ch2.sig") == 0, "No implicit routing");
    SourceId drums{s.tracks.front().id, 0}, live{0, 0}, other{0, 1};
    check(bay.connect({drums, "ch2.line"}, sources, board) && lamp("ch2.sig") == 0,
          "Inactive line socket");
    controls["ch2.mic"] = 0;
    float initial = lamp("ch2.sig");
    check(initial > 0 && lamp("ch1.sig") == 0, "Patch playback");
    s.tracks[0].gain = -6;
    check(std::abs(lamp("ch2.sig") / initial - .501187f) < .0001f, "Track level");
    s.tracks[0].on = false;
    check(lamp("ch2.sig") == 0, "Track OFF silences channel");
    s.playing = false;
    check(!bay.connect({live, "ch1.line"}, sources, board), "Mismatch needs consent");
    check(bay.connect({live, "ch2.xlr"}, sources, board) && lamp("ch2.sig") == 0, "XLR and LINE coexist");
    controls["ch2.mic"] = 1;
    float dynamic = lamp("ch2.sig");
    check(dynamic > 0, "Live independent of transport");
    sources.sources.at(live).properties.dbu -= 20;
    check(std::abs(lamp("ch2.sig") / dynamic - .1f) < .0001f, "Nominal source level");
    sources.sources.at(live).properties = presets[1];
    check(lamp("ch2.sig") == 0, "Condenser needs phantom");
    controls["ch2.phantom"] = 1;
    check(lamp("ch2.sig") > 0, "Powered condenser");
    check(!bay.connect({other, "ch2.xlr"}, sources, board) && bay.at("ch2.xlr") == live,
          "Occupied socket");
    check(bay.connect({other, "ch2.xlr"}, sources, board, true) && !bay.cables.contains(live),
          "Replacement");
    check(!bay.connect({other, "ch1.xlr"}, sources, board), "No splitter");
    check(!bay.connect({live, "phones.jack"}, sources, board, true), "Reject output");
    auto strip = board.strips.back();
    if (strip.stereo) {
        auto key = strip.id;
        controls[key + ".mic"] = 0;
        sources.sources.at(live).properties = presets[2];
        check(bay.connect({live, key + ".line"}, sources, board), "Stereo L");
        auto pair = levels().back();
        check(pair.left > 0 && pair.left == pair.right, "L normalized");
        check(bay.connect({drums, key + ".right"}, sources, board, true), "Stereo R");
        pair = levels().back();
        check(pair.left > 0 && pair.right == 0, "Silent R still breaks normalization");
    }
    sources.sync(s, 0);
    bay.reconcile(sources, board);
    check(bay.cables.size() == 1 && bay.cables.contains(drums), "Prune missing sources");
    // A mono PCM16 wave with two opposite peaks, no hardware or filesystem needed.
    string bytes("RIFF", 4);
    auto le = [&](unsigned value, int n) {
        for (int i = 0; i < n; ++i)
            bytes.push_back(char((value >> (8 * i)) & 255));
    };
    le(40, 4);
    bytes += "WAVEfmt ";
    le(16, 4);
    le(1, 2);
    le(1, 2);
    le(48000, 4);
    le(96000, 4);
    le(2, 2);
    le(16, 2);
    bytes += "data";
    le(4, 4);
    le(32767, 2);
    le(32768, 2);
    std::istringstream stream(bytes);
    auto wav = scanWave(stream, bytes.size(), "Test");
    check(wav.name == "Test" && wav.clips.at(0).at(0) == 1, "PCM peak extraction");
    const auto& mono = wav.clips.front().traces.front();
    check(mono.range(0, 1).low == -1 && mono.range(0, 1).high > .99f, "Signed PCM extrema");
    string stereo = bytes;
    stereo[22] = 2;
    stereo[32] = 4;
    stereo[28] = char(0x00);
    stereo[29] = '\xee';
    stereo[30] = 2;
    std::istringstream two(stereo);
    auto pair = scanWave(two, stereo.size(), "Pair");
    const auto& traces = pair.clips.front().traces;
    check(traces.size() == 2 && traces[0].range(0, 1).low > .99f && traces[1].range(0, 1).high == -1,
          "Separate stereo channels");
    Envelope impulse;
    impulse.bins.resize(1024, {0, 0});
    impulse.bins[459] = {-.65f, .9f};
    impulse.build();
    check(impulse.range(.02, .93).high == .9f && impulse.range(0, 459. / 1024).low == 0 &&
              impulse.range(459. / 1024, 460. / 1024).low == -.65f &&
              impulse.range(460. / 1024, 1).high == 0,
          "Retain transient inside each pixel without crossing bin boundaries");
    s.append({wav});
    check(!s.demo && !s.playing && s.tracks.size() == 1, "First import replaces demo");
    s.append({wav});
    check(s.tracks.size() == 2 && s.tracks[1].id != s.tracks[0].id, "Distinct source IDs");
    bool rejected = false;
    try {
        std::istringstream bad(bytes.substr(0, bytes.size() - 1));
        scanWave(bad, bytes.size() - 1, "Incomplete");
    } catch (const std::exception&) {
        rejected = true;
    }
    check(rejected, "Truncated input rejected");
}
void checkStage(const Layout& board, float wood) {
    check(milliseconds(59.9999) == 59999 && milliseconds(60) == 60000 &&
              milliseconds(3600.123) == 3600123,
          "Clock precision");
    Session s = Session::example();
    std::vector<Track> added(9);
    for (size_t i = 0; i < added.size(); ++i)
        added[i].name = "Stem " + std::to_string(i + 1);
    added[1].channels = 2;
    added[1].name = "Accordion";
    s.append(std::move(added));
    SourceRegistry registry;
    check(registry.sync(s, 10) && registry.sources.size() == 20, "Ten playback channels and ten live");
    SourceId l{s.tracks[1].id, 0}, r{l.track, 1};
    auto& data = registry.sources;
    check(data.at(l).name == "Accordion L" && data.at(r).name == "Accordion R", "Stereo labels");
    data.at(r).icon = Icon::Bass;
    data.at(r).properties = presets[4];
    WorkspaceLayout stage;
    stage.init(800);
    stage.sync(registry);
    auto& pos = stage.positions;
    check(pos.size() == 20 && pos.at(l).y < pos.at({0, 0}).y, "Initial type arrangement");
    auto start = stage.cloud;
    stage.resize(registry, 3 * WorkspaceLayout::cellWidth + 2 * WorkspaceLayout::margin, 50);
    check(stage.cloud.h > start.h && stage.columns == 3, "Narrow reflow");
    stage.resize(registry, start.w, start.h);
    auto left = pos.at(l);
    stage.place(r, {210, 65});
    check(pos.at(l).x == left.x && pos.at(r).x == 210, "Independent stereo movement");
    auto oldWidth = stage.cloud.w;
    stage.resize(registry, 252, 1);
    check(stage.cloud.w == oldWidth && !stage.automatic, "Manual bounds");
    auto d = pos.at(r).x - pos.at(l).x;
    stage.moveGroup({{l, pos.at(l)}, {r, pos.at(r)}}, {-400, 0});
    check(pos.at(r).x - pos.at(l).x == d, "Group clamp");
    stage.place(l, left);
    stage.place(r, {210, 65});
    s.tracks[1].name = "Acoustic";
    s.tracks[1].color = 9;
    s.tracks.erase(s.tracks.begin());
    ++s.revision;
    Track last;
    last.name = "Zen";
    s.append({last});
    registry.sync(s, 10);
    stage.sync(registry);
    check(pos.at(r).x == 210 && data.at(r).color == 9 && data.at(r).illustration() == Icon::Bass &&
              data.at(l).name == "Acoustic L" && data.at(r).properties.signal == Signal::Instrument &&
              data.at(l).properties.signal == Signal::Line,
          "Identity through rename, removal and append");
    stage.arrange(registry, Arrangement::Number);
    check(pos.at(r).x - pos.at(l).x == WorkspaceLayout::cellWidth && pos.at({0, 0}).x > pos.at(r).x,
          "Order by number and preserve pairs");
    stage.arrange(registry, Arrangement::Name);
    check(pos.at(l).x == WorkspaceLayout::margin && pos.at(l).y == WorkspaceLayout::header,
          "Order by name");
    stage.arrange(registry, Arrangement::Type);
    float oldHeight = stage.cloud.h;
    registry.sync(s, 64);
    stage.sync(registry);
    check(stage.cloud.h > oldHeight && pos.size() == 74, "Cloud grows");
    stage.place(r, {-400, 1e6f});
    check(pos.at(r).x == WorkspaceLayout::margin &&
              pos.at(r).y + WorkspaceLayout::cellHeight < stage.cloud.h,
          "Drag bounded");
    registry.sync(s, 0);
    stage.sync(registry);
    check(pos.size() == 10 && !registry.sync(s, 0), "Live inputs removed and unchanged sync skipped");

    {
        WorkspaceLayout workspace;
        workspace.init(board.w);
        workspace.desk = {};
        workspace.sync(registry);
        PatchBay emptyBay;
        check(workspace.clearOf(board, wood, emptyBay), "Default Source Cloud clears desk tabs and grips");

        const auto slid = workspace.moveCloud({32.f, 1000.f}, board, wood, emptyBay);
        check(slid.x > 31.f && slid.y < 1000.f && workspace.clearOf(board, wood, emptyBay),
              "Cloud stops at the desk edge and slides along the blocked edge");

        WorkspaceLayout side = workspace;
        side.cloud.x = side.desk.x - side.cloud.w - 40.f;
        side.cloud.y = side.desk.y + 40.f;
        check(side.clearOf(board, wood, emptyBay), "Cloud can sit beside the desk");
        const auto sideMove = side.moveCloud({4000.f, 0.f}, board, wood, emptyBay);
        check(sideMove.x < 4000.f && sideMove.x > 0.f && side.clearOf(board, wood, emptyBay),
              "Side-to-side cloud move cannot pass through the console");

        WorkspaceLayout fromBelow = workspace;
        fromBelow.cloud.x = fromBelow.desk.x;
        fromBelow.cloud.y = fromBelow.desk.y + board.h + 80.f;
        check(fromBelow.clearOf(board, wood, emptyBay), "Cloud can start below the desk");
        const auto upward = fromBelow.moveCloud({0.f, -4000.f}, board, wood, emptyBay);
        check(upward.y > -4000.f && upward.y < 0.f &&
                  fromBelow.clearOf(board, wood, emptyBay),
              "Cloud cannot pass through the console when moving upward");

        WorkspaceLayout deskMove = workspace;
        // The earlier sliding test ended at the clearance boundary. Leave a
        // known amount of travel for the reverse motion test.
        deskMove.cloud.y -= 40.f;
        const auto deskDelta = deskMove.moveDesk({0.f, -4000.f}, board, wood, emptyBay);
        check(std::abs(deskDelta.y + 40.f) < .01f &&
                  deskMove.clearOf(board, wood, emptyBay),
              "Desk stops before its tabs or grip reach the cloud");

        WorkspaceLayout resized = workspace;
        resized.resize(registry, resized.cloud.w, resized.cloud.h + 4000.f, board, wood, emptyBay);
        check(resized.clearOf(board, wood, emptyBay) && resized.cloud.h < 4000.f,
              "Cloud sizing stops at the console clearance boundary");

        WorkspaceLayout restored = workspace;
        restored.cloud.y = restored.desk.y + 25.f;
        check(restored.enforceClearance(board, wood, emptyBay) &&
                  restored.clearOf(board, wood, emptyBay),
              "Older overlapping workspace layouts are repaired on restore");

        PatchBay wiredBay;
        const SourceId wiredSource{s.tracks.front().id, 0};
        check(wiredBay.connect({wiredSource, "ch1.xlr"}, registry, board, true),
              "Connect cable for Source Cloud clearance test");
        WorkspaceLayout wired = workspace;
        wired.cloud.y = wired.desk.y - 40.f - wired.cloud.h;
        check(wired.enforceClearance(board, wood, wiredBay) &&
                  wired.clearOf(board, wood, wiredBay),
              "Cloud restores clear of the sampled cable back-run geometry");

        auto input = std::find_if(board.items.begin(), board.items.end(), [](const Item& item) {
            return item.id == "ch1.xlr";
        });
        const float lane = std::fmod(std::abs(input->box.x + input->box.w * .5f + wood) * .179f,
                                     13.f);
        const float cableTop = wired.desk.y - 50.f - lane - (6.6f * .5f + 1.6f);
        check(cableTop - (wired.cloud.y + wired.cloud.h) >= WorkspaceLayout::clearance - .01f,
              "Cable clearance includes the rendered jacket shadow and world-mm gap");

        const auto beforeArrange = wired.cloud;
        wired.arrange(registry, Arrangement::Name);
        wired.enforceClearance(board, wood, wiredBay);
        check(wired.clearOf(board, wood, wiredBay) && wired.cloud.y <= beforeArrange.y,
              "Arrange keeps the cloud outside the cable and desk keepouts");
    }
}
void checkAudioCoreContracts(const Spec& spec, const Layout& board) {
    std::vector<string> expectedSockets{"main.l", "main.r", "room.l", "room.r", "fx.out", "phones.jack"};
    for (const auto& group : spec.groups) {
        expectedSockets.push_back("sub" + group + ".l");
        expectedSockets.push_back("sub" + group + ".r");
    }
    for (int a = 0; a < spec.aux; ++a)
        expectedSockets.push_back(auxName(a) + ".out");

    for (const auto& outId : expectedSockets) {
        bool found = std::any_of(board.items.begin(), board.items.end(), [&](const Item& item) {
            return item.type == Part::Socket && item.id == outId;
        });
        check(found, "Missing output socket " + outId);
        check(isOutputSocket(outId), "Expected output socket " + outId);
        check(!outputSocketLabel(outId).empty(), "Expected label for " + outId);
    }
    check(!isOutputSocket("") && !isOutputSocket("ch1.xlr") && !isOutputSocket("ch1.line") &&
              !isOutputSocket("aux5.out") && outputSocketLabel("ch1.xlr").empty(),
          "Non-output socket classification");
    check(isStereoOutputSocket("main.l") && isStereoOutputSocket("main.r") &&
              isStereoOutputSocket("room.l") && isStereoOutputSocket("room.r") &&
              isStereoOutputSocket("subA.l") && isStereoOutputSocket("subA.r") &&
              isStereoOutputSocket("subB.l") && isStereoOutputSocket("subB.r") &&
              !isStereoOutputSocket("phones.jack") && !isStereoOutputSocket("aux1.out") &&
              !isStereoOutputSocket("fx.out") && !isStereoOutputSocket("ch1.xlr"),
          "Stereo-pair output socket classification");

    Session s = Session::example();
    SourceRegistry reg;
    reg.sync(s, 2);
    PatchBay bay;
    SourceId live{0, 0};
    for (const auto& outId : expectedSockets)
        check(!bay.connect({live, outId}, reg, board, true), "PatchBay rejects output socket " + outId);

    check(auditionFromSocket("main.l", false) == AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
              auditionFromSocket("main.l", true) ==
                  AuditionTarget{AuditionBus::Main, AuditionLegs::LeftOnly} &&
              auditionFromSocket("main.r", true) ==
                  AuditionTarget{AuditionBus::Main, AuditionLegs::RightOnly} &&
              auditionFromSocket("subB.r", true) ==
                  AuditionTarget{AuditionBus::SubB, AuditionLegs::RightOnly} &&
              auditionFromSocket("room.l", true) ==
                  AuditionTarget{AuditionBus::Room, AuditionLegs::LeftOnly} &&
              auditionFromSocket("phones.jack", true) ==
                  AuditionTarget{AuditionBus::Phones, AuditionLegs::Stereo} &&
              auditionFromSocket("aux2.out", false) ==
                  AuditionTarget{AuditionBus::Aux2, AuditionLegs::Stereo} &&
              auditionFromSocket("aux2.out", true) ==
                  AuditionTarget{AuditionBus::Aux2, AuditionLegs::Stereo} &&
              auditionFromSocket("fx.out", false) ==
                  AuditionTarget{AuditionBus::Fx, AuditionLegs::Stereo} &&
              auditionFromSocket("ch1.xlr", false) ==
                  AuditionTarget{AuditionBus::None, AuditionLegs::Stereo},
          "auditionFromSocket contracts");

    check(socketMatchesAudition("main.l", {AuditionBus::Main, AuditionLegs::Stereo}) &&
              socketMatchesAudition("main.r", {AuditionBus::Main, AuditionLegs::Stereo}) &&
              socketMatchesAudition("main.l", {AuditionBus::Main, AuditionLegs::LeftOnly}) &&
              !socketMatchesAudition("main.r", {AuditionBus::Main, AuditionLegs::LeftOnly}) &&
              socketMatchesAudition("main.r", {AuditionBus::Main, AuditionLegs::RightOnly}) &&
              socketMatchesAudition("phones.jack", {AuditionBus::Phones, AuditionLegs::Stereo}) &&
              socketMatchesAudition("aux1.out", {AuditionBus::Aux1, AuditionLegs::Stereo}) &&
              !socketMatchesAudition("main.l", {AuditionBus::None, AuditionLegs::Stereo}) &&
              !socketMatchesAudition("subA.l", {AuditionBus::Main, AuditionLegs::Stereo}),
          "socketMatchesAudition contracts");

    Spec specWith2Aux = spec;
    specWith2Aux.aux = 2;
    check(reconcileAudition({AuditionBus::Aux4, AuditionLegs::Stereo}, specWith2Aux) ==
                  AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
              reconcileAudition({AuditionBus::Aux3, AuditionLegs::Stereo}, specWith2Aux) ==
                  AuditionTarget{AuditionBus::Main, AuditionLegs::Stereo} &&
              reconcileAudition({AuditionBus::Aux2, AuditionLegs::Stereo}, specWith2Aux) ==
                  AuditionTarget{AuditionBus::Aux2, AuditionLegs::Stereo} &&
              reconcileAudition({AuditionBus::SubA, AuditionLegs::RightOnly}, specWith2Aux) ==
                  AuditionTarget{AuditionBus::SubA, AuditionLegs::RightOnly} &&
              reconcileAudition({AuditionBus::None, AuditionLegs::Stereo}, specWith2Aux) ==
                  AuditionTarget{AuditionBus::None, AuditionLegs::Stereo},
          "reconcileAudition contracts");

    check(!presets[0].requiresPhantom && presets[1].requiresPhantom && !presets[2].requiresPhantom &&
              !presets[3].requiresPhantom && !presets[4].requiresPhantom,
          "Preset requiresPhantom defaults");

    Properties di{};
    di.signal = Signal::Instrument;
    di.connector = Connector::Xlr;
    di.balanced = true;
    di.condenser = false;
    di.dbu = -20;
    di.requiresPhantom = true;
    check(!mismatch(di, "ch1.line").empty(), "mismatch warns when requiresPhantom && !mic");
    di.balanced = false;
    check(!mismatch(di, "ch1.xlr").empty(), "mismatch warns when requiresPhantom && !balanced");
    di.balanced = true;

    Properties customDi = di;
    customDi.signal = Signal::Custom;
    check(mismatch(customDi, "ch1.xlr").empty(), "Balanced XLR custom phantom source has no mismatch");
    check(!mismatch(customDi, "ch1.line").empty(), "Custom phantom source warns on LINE");
    customDi.balanced = false;
    check(!mismatch(customDi, "ch1.xlr").empty(), "Custom phantom source warns when unbalanced");

    reg.sources.at(live).properties = di;
    check(bay.connect({live, "ch1.xlr"}, reg, board, true), "Patch phantom DI to XLR");
    auto controls = board.defaults();
    controls["ch1.mic"] = 1;
    controls["ch1.phantom"] = 0;
    auto levels = reg.levels(s, 1);
    check(bay.feeds(reg, levels, board, controls).at(0).left == 0, "requiresPhantom silent with +48V off");
    controls["ch1.phantom"] = 1;
    check(bay.feeds(reg, levels, board, controls).at(0).left > 0, "requiresPhantom active with +48V on");
    reg.sources.at(live).properties.balanced = false;
    check(bay.feeds(reg, levels, board, controls).at(0).left == 0, "requiresPhantom silent when unbalanced");
    reg.sources.at(live).properties.balanced = true;
    reg.sources.at(live).properties.connector = Connector::Trs;
    check(bay.feeds(reg, levels, board, controls).at(0).left == 0,
          "requiresPhantom silent when connector != XLR");
    reg.sources.at(live).properties.connector = Connector::Xlr;
    check(bay.connect({live, "ch1.line"}, reg, board, true), "Patch phantom DI to LINE");
    controls["ch1.mic"] = 0;
    check(bay.feeds(reg, levels, board, controls).at(0).left == 0, "requiresPhantom silent when mic == 0");

    auto gainIt = std::find_if(board.items.begin(), board.items.end(),
                               [](const Item& item) { return item.id == "ch1.gain"; });
    check(gainIt != board.items.end(), "Missing ch1.gain");
    Values stateWithMic0 = board.defaults();
    stateWithMic0["ch1.mic"] = 0.f;
    Values stateWithMic1 = board.defaults();
    stateWithMic1["ch1.mic"] = 1.f;
    check(std::abs(micGainMaxDb - 72.f) < 1e-5f &&
              std::abs(lineGainUnityPos - (20.f / 72.f)) < 1e-5f &&
              std::abs(preampGainDb(0.f, true) - 0.f) < 1e-5f &&
              std::abs(preampGainDb(1.f, true) - 72.f) < 1e-5f &&
              std::abs(preampGainDb(0.f, false) - (-20.f)) < 1e-5f &&
              std::abs(preampGainDb(1.f, false) - 52.f) < 1e-5f &&
              std::abs(preampGainDb(lineGainUnityPos, false) - 0.f) < 1e-4f,
          "Dual-scale +72 dB MIC / -20..+52 dB LINE preamp calibration");
    check(readout(*gainIt, lineGainUnityPos, spec, stateWithMic0) == "+0.0 dB" &&
              readout(*gainIt, 0.0f, spec, stateWithMic0) == "-20.0 dB" &&
              readout(*gainIt, 1.0f, spec, stateWithMic0) == "+52.0 dB" &&
              readout(*gainIt, lineGainUnityPos - 0.0001f, spec, stateWithMic0) == "+0.0 dB" &&
              readout(*gainIt, lineGainUnityPos, spec, stateWithMic1) == "+20.0 dB" &&
              readout(*gainIt, 0.0f, spec, stateWithMic1) == "+0.0 dB" &&
              readout(*gainIt, 1.0f, spec, stateWithMic1) == "+72.0 dB" &&
              readout(*gainIt, lineGainUnityPos, spec, {}) == "+20.0 dB",
          "Mode-aware dual-scale +72 dB gain readout");

    Clip clip;
    check(clip.audio == nullptr, "Clip::audio defaults to null");
    auto payload = std::make_shared<int>(42);
    clip.audio = payload;
    check(clip.audio == payload, "Clip::audio attaches opaque payload");
}
int main(int argc, char** argv) {

    try {
        if (argc != 2)
            return 2;
        Kit k = readKit(argv[1]);
        auto spec = k.spec;
        checkPhysicalLayout(spec, k.theme);
        checkTimeline(spec, compose(spec, k.theme));
        checkStage(compose(spec, k.theme), k.theme.wood);
        checkInputAndMonitoring(spec, compose(spec, k.theme));
        checkAudioCoreContracts(spec, compose(spec, k.theme));
        check(sendGain(0) == 0 && sendGain(sendUnity) == 1 && sendUnity > .7f &&
                  std::abs(sendGain(1) - std::sqrt(10.f)) < .00001f,
              "Send calibration");
        for (int i = 1; i <= 1000; ++i)
            check(sendGain(i * .001f) > sendGain((i - 1) * .001f), "Monotonic send taper");
        TapTempo tempo;
        {
            std::vector<DeviceIdentity> devices;
            devices.push_back(nextDeviceIdentity("mixing-console", "Mixing Console", devices));
            check(devices[0].id == kDefaultBoardId && devices[0].displayName == kDefaultBoardName,
                  "Stable ID and numbered default for the first console");
            check(renameDevice(devices[0], "  Reverb 1 ", devices) && devices[0].id == kDefaultBoardId,
                  "Rename preserves hidden device identity");
            devices.push_back(nextDeviceIdentity("mixing-console", "Mixing Console", devices));
            devices.push_back(nextDeviceIdentity("reverb", "Reverb", devices));
            check(devices[1].displayName == "Mixing Console 2" && devices[2].displayName == "Reverb 2" &&
                      devices[1].id != devices[0].id && !renameDevice(devices[2], "reverb 1", devices),
                  "Spawn and rename avoid occupied IDs and names across device families");
        }
        Values clock{{"fx.select", 10.f / 15.f}, {"fx.time", .375f}};
        auto lit = [&](double seconds) {
            clock["fx.time"] = tempo.tappedTime(spec.effects[10], clock.at("fx.time"));
            return tempo.lamp(spec, clock, seconds) == 1.f;
        };
        check(lit(0) && !lit(.18) && lit(.375), "Delay blinks without a tap");
        tempo.tap(0);
        check(lit(0) && !lit(.1) && lit(.375), "First tap keeps the current repeat time");
        tempo.tap(.5);
        tempo.tap(.55);
        check(std::abs(tempo.tappedTime(spec.effects[10], .1f) - .5f) < .00001f &&
                  tempo.tappedTime(spec.effects[0], .3f) == .3f,
              "TAP sets stereo delay to 500 ms at 120 BPM and leaves reverb decay alone");
        check(lit(.51) && !lit(.75) && lit(1) && lit(4), "120 BPM and debounce");
        tempo.tap(1.02);
        check(lit(1.53) && !lit(1.51), "Average tap intervals");
        tempo.tap(1.32);
        check(lit(1.62) && !lit(1.83), "Tempo change");
        tempo.tap(5);
        check(lit(5) && !lit(5.15) && lit(5.3), "Keep blinking while restarting the tap sequence");
        tempo.tap(5.5);
        auto demo = compose(spec, k.theme);
        checkMeterHold();
        check(!demo.defaults().at("meter.hold") && !demo.defaults(true).at("meter.hold"),
              "Peak hold defaults to off");
        auto tight = k.theme;
        tight.row = 21;
        tight.compToHigh = 24;
        tight.midGap = 4;
        tight.lowToSend = 26;
        checkMaster(compose(spec, tight), spec, tight);
        check(std::abs(demo.w - demo.master - 190.f) < .001f, "Default compact master bay");
        auto values = demo.defaults();
        tempo.restart(6);
        for (size_t i = 0; i < spec.effects.size(); ++i) {
            values["fx.select"] = float(i) / float(spec.effects.size() - 1);
            const bool available = i == 9 || i == 10 || i == 11 || i == 15;
            check(spec.effects[i].acceptsTap() == available &&
                      simulate(spec, demo, values, 6, tempo).lamps.at("fx.beat") == (available ? 1.f : 0) &&
                      simulate(spec, demo, values, 6.2, tempo).lamps.at("fx.beat") == 0 &&
                      simulate(spec, demo, values, 6.375, tempo).lamps.at("fx.beat") == (available ? 1.f : 0),
                  "TAP availability and beat lamp follow the selected program");
        }
        values["fx.select"] = 1;
        values["fx.time"] = .9f;
        check(tempo.lamp(spec, values, 6.45) == 1 && tempo.lamp(spec, values, 6.6) == 0,
              "Echo Plate flashes on its 450 ms subdivision of a saved 900 ms time");
        values["fx.time"] = .375f;
        values["fx.select"] = 0;
        check(meterDb == std::array<int, 12>{15, 10, 6, 3, 0, -3, -6, -12, -18, -24, -36, -48} &&
                  std::abs(vuReferenceDbfs - (-18.f)) < 1e-5f,
              "Analog VU meter markings (+15..-48 dB VU, 0 VU = -18 dBFS)");
        for (int j = 0; j < int(meterDb.size()); ++j) {
            float threshold = std::pow(10.f, (float(meterDb[j]) + vuReferenceDbfs) / 20.f);
            check(meterSegments(threshold * 1.0005f) == int(meterDb.size()) - j &&
                      meterSegments(threshold * .999f) == int(meterDb.size()) - j - 1,
                  "Analog VU meter calibration " + num(meterDb[j]));
        }
        check(meterSegments(0) == 0 && meterSegments(0.126f) == 8 && meterSegments(0.71f) == 12,
              "Analog VU meter endpoints (0 VU = 8 LEDs, +15 VU = 12 LEDs)");
        for (int count : {2, 16, 17, 32}) {
            auto custom = spec;
            custom.effects.resize(count, spec.effects.front());
            auto theme = k.theme;
            theme.compToHigh = 28;
            theme.lowToSend = 27;
            theme.monitorSpacing = 44;
            theme.monitorKeySpacing = 12;
            theme.monitorKeyOffset = 21;
            theme.returnLane = 37;
            theme.mainLane = 33;
            theme.phonesClearance = 35;
            for (int aux = spec.minAux; aux <= spec.maxAux; ++aux) {
                custom.aux = aux;
                checkMaster(compose(custom, theme), custom, theme);
            }
        }
        for (auto [input, counts] : spec.presets)
            for (int aux = spec.minAux; aux <= spec.maxAux; aux++) {
                auto s = spec;
                s.inputs = input;
                s.counts = counts;
                s.aux = aux;
                auto l = compose(s, k.theme);
                auto v = l.defaults();
                check(l.strips.size() == size_t(counts[0] + counts[1]), "Strip count");
                check(v.contains(auxName(aux - 1) + ".mute") && !v.contains(auxName(aux) + ".level"),
                      "Aux range");
                for (const auto& group : spec.groups)
                    check(v.at("sub" + group + ".left.level") == unity &&
                              v.at("sub" + group + ".right.level") == unity,
                          "Stereo pair unity");
                for (size_t i = 0; i < l.items.size(); i++) {
                    auto& a = l.items[i];
                    if (!a.active())
                        continue;
                    auto r = a.box;
                    check(r.x >= 0 && r.x + r.w <= l.w && r.y >= 0 && r.y + r.h <= l.h,
                          a.id + " outside panel");
                    if (a.type == Part::Pot && r.x < l.master) {
                        float col = (r.x + r.w / 2) / l.pitch;
                        check(std::abs(col - std::floor(col) - k.theme.knobX) < .0001f,
                              "Rotary axis " + a.id);
                    }
                    if (a.type == Part::Fader)
                        check(r.h == k.theme.travel, "Travel");
                    for (float scale : {.4f, 1.5f, 5.f, 12.f}) {
                        float x = (r.x + r.w * .5f) * scale, y = (r.y + r.h * .5f) * scale;
                        check(l.hit(x / scale, y / scale) == int(i), "Hit " + a.id);
                    }
                    for (size_t j = i + 1; j < l.items.size(); ++j) {
                        auto& b = l.items[j];
                        if (!b.active())
                            continue;
                        auto t = b.box;
                        check(r.x + r.w <= t.x || t.x + t.w <= r.x || r.y + r.h <= t.y ||
                                  t.y + t.h <= r.y,
                              a.id + " overlaps " + b.id);
                    }
                }
                // New default board contract: all faders & AUX/FX masters at unity, all routing OFF.
                for (const auto& strip : l.strips) {
                    check(v.at(strip.id + ".level") == unity && v.at(strip.id + ".gain") == 0.f &&
                              !v.at(strip.id + ".main") && !v.at(strip.id + ".subA") &&
                              !v.at(strip.id + ".subB"),
                          "Default strip unity & routing off");
                }
                check(v.at("main.level") == unity && v.at("return.level") == unity &&
                          !v.at("return.main") && !v.at("return.subA") && !v.at("return.subB") &&
                          v.at("fx.level") == sendUnity,
                      "Default master unity & routing off");
                for (const auto& group : spec.groups)
                    check(!v.at("sub" + group + ".main"), "Default subgroup routing off");
                for (int a = 0; a < aux; ++a)
                    check(v.at(auxName(a) + ".level") == sendUnity, "Default aux master unity");
                check(simulate(s, l, v, 0).lamps.at("main.l") == 0,
                      "Default unrouted board is silent");
                auto routed = v;
                routed["ch1.gain"] = .5f;
                routed["ch1.main"] = 1.f;
                check(simulate(s, l, routed, 0).lamps.at("main.l") > 0, "Simulated input");
            }
        auto invalid = [&](Spec s) {
            try {
                s.validate();
            } catch (const std::exception&) {
                return true;
            }
            return false;
        };
        auto bad = spec;
        bad.aux = 5;
        check(invalid(bad), "Aux validation");
        bad = spec;
        bad.counts[1]++;
        check(invalid(bad), "Input total");
        bad = spec;
        bad.groups[1] = bad.groups[0];
        check(invalid(bad), "Duplicate groups");
        bad = spec;
        bad.types["stereo_line"]["eq"] = "bogus";
        check(invalid(bad), "Template validation");
        bad = spec;
        bad.effects.clear();
        check(invalid(bad), "Empty effects list");
        bad = spec;
        bad.midHz[2] = bad.midHz[1];
        check(invalid(bad), "Duplicate frequency");
        bad = spec;
        bad.sends.clear();
        check(invalid(bad), "Missing send definitions");
        for (int i = 0; i < int(spec.effects.size()); ++i) {
            float selection = i / float(spec.effects.size() - 1);
            check(spec.program(selection) == i && spec.snap(selection) == selection, "Selector snap");
            check(spec.parameter(selection, .5f).ends_with(spec.effects[i].unit), "Program units");
        }
        for (int i = 1; i < 1000; ++i)
            check(spec.frequency(i / 1000.f) > spec.frequency((i - 1) / 1000.f), "Sweep monotonic");
        for (size_t i = 0; i < positions.size(); ++i) {
            check(std::abs(db(positions[i]) - marks[i]) < .0001f, "Calibrated ladder");
        }
        for (int j = 1; j <= 1000; ++j)
            check(db(j * .001f) > db((j - 1) * .001f), "Monotone taper");
        auto l = compose(spec, k.theme);
        check(l.strips.size() == 19 && l.strips[15].number == "16" && l.strips[16].number == "17/18" &&
                  l.strips[17].number == "19/20" && l.strips.back().number == "21/22",
              "16 mono inputs and three stereo pairs");
        const auto defaults = l.defaults(true);
        for (size_t i = 0; i < l.strips.size(); ++i) {
            const auto& strip = l.strips[i];
            check(strip.stereo == (i >= 16) &&
                      defaults.contains(strip.id + ".insertBypass") == !strip.stereo &&
                      defaults.contains(strip.id + ".comp") == !strip.stereo &&
                      defaults.contains(strip.id + ".freq") == !strip.stereo,
                  "Full mono controls");
        }
        auto v = l.defaults(true);
        for (const auto& group : spec.groups)
            check(!v.at("sub" + group + ".main"), "Reset subgroup routing off");
        check(!v.at("return.main"), "Reset return routing off");
        for (auto& st : l.strips)
            check(!v.at(st.id + ".main"), "Reset strip routing off");
        v["subA.main"] = v["subB.main"] = v["return.main"] = 1;
        v["ch1.main"] = 1;
        v["ch1.gain"] = .49f;
        auto sim = [&] { return simulate(spec, l, v, .83); };
        auto read = [&](string key) { return sim().lamps.at(key); };
        auto gain = read("ch1.sig");
        v["ch1.gain"] += .1f;
        check(read("ch1.sig") > gain, "Gain activity");
        v["ch1.comp"] = 1;
        check(read("ch1.gr") > 0, "Gain reduction");
        v["ch1.comp"] = 0;
        v["ch1.gain"] = .49f;
        v["ch1.pan"] = 0;
        check(read("main.r") == 0 && read("main.l") > 0, "Left pan");
        v["ch1.pan"] = .5f;
        float base = read("main.l");
        check(base > 0 && read("main.l") == base, "Deterministic");
        for (const auto& group : spec.groups) {
            const string id = "sub" + group;
            v["ch1.main"] = 0;
            v["ch1." + id] = 1;
            v[id + ".left.level"] = 0;
            check(!read("main.l") && read("main.r") > 0, "Left fader isolates right");
            v[id + ".left.level"] = unity;
            v[id + ".right.level"] = 0;
            check(read("main.l") == base && !read("main.r"), "Right fader isolates left");
            v[id + ".right.level"] = unity;
            v[id + ".mute"] = 1;
            check(!read("main.l") && !read("main.r"), "Pair mute");
            v[id + ".mute"] = v["ch1." + id] = 0;
            v["ch1.main"] = 1;
        }
        v["ch1.subA"] = v["ch1.subB"] = 1;
        check(std::abs(read("main.l") - 3 * base) < .000001f, "Additive assign");
        v["ch1.main"] = 0;
        v["subA.main"] = 0;
        check(read("main.l") == base && read("subA.l") == base, "Bus independence");
        v["subA.afl"] = 1;
        check(read("L") == base && read("main.l") == base, "Sub AFL independent of MAIN");
        v["subA.left.level"] = 0;
        check(read("L") == 0 && read("R") > 0 && read("main.l") == base, "Sub left AFL post fader");
        v["subA.left.level"] = unity;
        v["subA.right.level"] = 0;
        check(read("L") == base && read("R") == 0 && read("main.r") > 0, "Sub right AFL post fader");
        v["subA.right.level"] = unity;
        v["subA.afl"] = 0;
        v["subB.mute"] = 1;
        check(read("main.l") == 0, "Sub mute");
        v["ch1.aux1"] = v["ch1.aux2"] = v["ch1.fx"] = .8f;
        check(v.at("geq.main") && !l.defaults(true).at("return.main") && !v.contains("return.fx"),
              "Destination defaults");
        check(v.contains("ch21/22.mic") && v.contains("ch21/22.mid") &&
                  !v.contains("ch21/22.insertBypass"),
              "Pair 21/22");
        check(!v.at("ch1.aux1.pre") && !v.at("ch1.aux2.pre") && !v.contains("ch1.aux3.pre") &&
                  !v.contains("ch1.aux4.pre"),
              "Send defaults");
        check(v.contains("ch1.insertBypass") && !v.contains("phantom") && !v.contains("ch1.hiz"),
              "Preamp topology");
        for (auto& strip : l.strips) {
            check(v.contains(strip.id + ".cut") && v.contains(strip.id + ".phantom") &&
                      v.contains(strip.id + ".mic"),
                  "Universal preamp");
        }
        for (int i = 0; i < 5; i++)
            check(frequencyLabel(spec.frequency(.25f * i)) == frequencyLabel(float(spec.midHz[i])),
                  "Frequency marks");
        for (float fps : {30.f, 60.f, 120.f}) {
            float up = 0, down = 1;
            for (int i = 0; i < int(fps / 10); i++) {
                up = approach(up, 1, 1000 / fps, 17, 33);
                down = approach(down, 0, 1000 / fps, 17, 33);
            }
            check(up > .99f && down < .01f, "Optical response rate");
        }
        check(std::abs(approach(0, 1, 17, 17, 33) - .9f) < .001f &&
                  std::abs(approach(1, 0, 33, 17, 33) - .1f) < .001f,
              "LED attack/release");
        v["ch1.aux3"] = v["ch1.aux4"] = .6f;
        float fx = read("fx.l");
        v["fx.afl"] = 1;
        check(read("L") == fx && read("R") == fx, "Dry FX send AFL");
        v["fx.mute"] = 1;
        check(!read("L") && !read("return.l"), "FX master mute");
        v["fx.mute"] = v["fx.afl"] = 0;
        auto wet = read("return.l");
        v["fx.value"] = .9f;
        check(read("return.l") > wet, "FX value affects wet signal");
        v["fx.value"] = .5f;
        v["return.main"] = 0;
        check(read("main.l") == 0, "Return assignment");
        check(!v.at("return.subA") && !v.at("return.subB"), "Return subgroup defaults");
        auto saved = v;
        v["ch1.subA"] = v["ch1.subB"] = v["subB.mute"] = 0;
        v["return.subA"] = v["subA.main"] = 1;
        check(wet > 0 && read("subA.l") == wet && read("subA.r") == read("return.r") &&
                  read("subB.l") == 0 && read("main.l") == wet,
              "Wet stereo subgroup A");
        v["return.subB"] = 1;
        check(read("subB.r") == read("return.r") && read("main.l") == 2 * wet, "Wet subgroup sum");
        v["return.main"] = 1;
        check(std::abs(read("main.l") - 3 * wet) < .000001f && read("fx.l") == fx,
              "Wet triple routing without feedback");
        v["subA.left.level"] = v["subB.main"] = 0;
        check(read("subA.r") == read("return.r"), "Wet right leg independent of left fader");
        check(read("subA.l") == 0 && read("subB.l") == wet && read("main.l") == wet,
              "Wet feeds precede subgroup controls");
        v["return.level"] = 0;
        check(!read("main.l") && !read("subB.l"), "Wet assignments follow fader");
        v["return.level"] = unity;
        v["return.mute"] = 1;
        check(!read("main.l") && !read("subB.l"), "Wet assignments follow mute");
        v = saved;
        float dry = read("aux3.l");
        v["return.aux3"] = .5f;
        check(read("aux3.l") > dry && read("fx.l") == fx, "Return send without feedback");
        v["return.mute"] = 1;
        check(read("aux3.l") == dry, "Muted return");
        v["return.mute"] = 0;
        v["return.main"] = 1;
        v["return.aux3"] = 0;
        v["return.afl"] = 1;
        check(read("L") == read("return.l"), "Return AFL");
        v["return.afl"] = 0;
        float aux = read("aux1.l"), main = read("main.l");
        v["geq0"] = 1;
        check(read("main.l") > main && read("aux1.l") == aux, "Pressed GEQ MAIN");
        v["geq.main"] = 0;
        check(read("main.l") == main && read("aux1.l") > aux && read("aux3.l") == dry,
              "Raised GEQ AUX 1/2");
        v["bypass"] = 1;
        check(read("aux1.l") == aux, "EQ bypass");
        v["ch1.mute"] = 1;
        check(!read("aux1.l") && !read("aux2.l") && read("aux3.l") && read("aux4.l") && !read("fx.l"),
              "Default taps");
        v["ch1.mute"] = 0;
        v["ch1.aux1.pre"] = 1;
        check(read("main.l") > 0 && read("aux2.l") > 0, "Post sends");
        v["ch1.mute"] = v["ch1.pfl"] = 1;
        check(sim().listening && read("L") > 0 && read("aux1.l") > 0 && read("aux2.l") == 0 &&
                  read("subA.l") == 0 && read("main.l") == 0,
              "Pre mute priority");
        float one = read("L");
        v["ch2.pfl"] = 1;
        check(read("L") > one, "Sum PFL");
        check(sim().monitor.label(l) == "PFL · 2 channels", "Name multiple PFL channels");
        v["ch2.pfl"] = v["ch1.mute"] = v["ch1.level"] = 0;
        check(read("L") == one && read("aux1.l") > 0 && read("main.l") == 0, "Pre fader priority");
        v["aux1.afl"] = 1;
        check(read("L") == one, "PFL priority");
        v["ch1.pfl"] = 0;
        check(read("L") == read("aux1.l"), "AFL resume");
        check(sim().monitor.label(l) == "AFL · AUX 1", "Display resumed AUX solo");
        v["aux3.afl"] = 1;
        check(read("L") == read("aux1.l") + read("aux3.l"), "AFL sum");
        v["aux1.afl"] = v["aux3.afl"] = 0;
        check(read("L") == read("main.l"), "MAIN resume");
        check(sim().monitor.label(l) == "MAIN", "Display MAIN with no solos");
        check(v.at("ch1.mic") && !v.at("ch21/22.mic"), "MIC active on mono, LINE on pairs");
        v["ch21/22.main"] = 1;
        check(read("main.l") != read("main.r"), "Line balance");
        v["ch21/22.mic"] = 1;
        check(read("main.l") == read("main.r"), "Mono mic pan");
        auto v2 = l.defaults();
        restore(v2, v);
        check(v2 == v, "State restoration");
        Camera cam{5, 8, 2};
        cam.zoom(10, 20, 2);
        check(cam.x + 10 / cam.z == 10 && cam.y + 20 / cam.z == 18, "Zoom anchor");

        // Studio One-style drop-at-timestamp placement via Session::appendAt.
        {
            Session drop = Session::example();
            Track t1;
            t1.name = "Kick";
            t1.channels = 1;
            Clip c1;
            c1.start = 0.0;
            c1.length = 4.0;
            t1.clips.push_back(c1);
            drop.appendAt({t1}, 12.5, 0);
            check(!drop.demo && drop.tracks.size() == 1 && drop.tracks[0].clips.size() == 1 &&
                      std::abs(drop.tracks[0].clips[0].start - 12.5) < 1e-6 &&
                      std::abs(drop.duration() - 16.5) < 1e-6,
                  "First drop replaces demo and places clip at exact drop time");

            // Drop another mono clip onto lane 0 at non-overlapping time 20.0 -> inserts into lane 0.
            Track t2;
            t2.name = "Kick2";
            t2.channels = 1;
            Clip c2;
            c2.start = 0.0;
            c2.length = 3.0;
            t2.clips.push_back(c2);
            drop.appendAt({t2}, 20.0, 0);
            check(drop.tracks.size() == 1 && drop.tracks[0].clips.size() == 2 &&
                      std::abs(drop.tracks[0].clips[1].start - 20.0) < 1e-6,
                  "Non-overlapping drop onto compatible lane inserts clip into that track");

            // Drop overlapping clip onto lane 0 at time 14.0 -> falls back to creating a new track at 14.0.
            Track t3;
            t3.name = "Snare";
            t3.channels = 1;
            Clip c3;
            c3.start = 0.0;
            c3.length = 5.0;
            t3.clips.push_back(c3);
            drop.appendAt({t3}, 14.0, 0);
            check(drop.tracks.size() == 2 && std::abs(drop.tracks[1].clips[0].start - 14.0) < 1e-6,
                  "Overlapping drop creates a new track at exact drop time");

            // Drop stereo clip onto mono lane 0 at non-overlapping time 30.0 -> channel mismatch creates new track.
            Track t4;
            t4.name = "Keys";
            t4.channels = 2;
            Clip c4;
            c4.start = 0.0;
            c4.length = 6.0;
            t4.clips.push_back(c4);
            drop.appendAt({t4}, 30.0, 0);
            check(drop.tracks.size() == 3 && drop.tracks[2].channels == 2 &&
                      std::abs(drop.tracks[2].clips[0].start - 30.0) < 1e-6,
                  "Channel-mismatched drop creates a new track at exact drop time");

            // Negative drop time clamps cleanly to 0.0.
            Track t5;
            t5.name = "Lead";
            t5.channels = 1;
            Clip c5;
            c5.start = 0.0;
            c5.length = 2.0;
            t5.clips.push_back(c5);
            drop.appendAt({t5}, -5.0, -1);
            check(drop.tracks.size() == 4 && drop.tracks[3].clips[0].start == 0.0,
                  "Negative drop time clamps to 0.0");
        }

        // Component 2: 2-line scribble strip abbreviation, inherit source names, lower-right options tab.
        {
            auto checkLines = [](const string& formatted, size_t maxPerLine = 12, size_t maxLines = 2) {
                std::vector<string> lines;
                size_t start = 0;
                while (true) {
                    size_t nl = formatted.find('\n', start);
                    lines.push_back(nl == string::npos ? formatted.substr(start)
                                                       : formatted.substr(start, nl - start));
                    if (nl == string::npos)
                        break;
                    start = nl + 1;
                }
                if (lines.size() > maxLines)
                    return false;
                for (const auto& line : lines) {
                    size_t cp = 0;
                    for (unsigned char b : line)
                        if ((b & 0xc0u) != 0x80u)
                            ++cp;
                    if (cp > maxPerLine)
                        return false;
                }
                return !formatted.empty();
            };
            check(formatScribbleStripName("Kick") == "Kick", "Short scribble name stays on 1 line");
            check(formatScribbleStripName("Acoustic Guitar") == "Acoustic\nGuitar",
                  "Two-word scribble name wraps cleanly onto 2 lines");
            const string bgv = formatScribbleStripName("Background Vocals 1");
            check(checkLines(bgv) && bgv.find('1') != string::npos,
                  "Long scribble name abbreviates within 2x12 chars and preserves trailing number");
            const string oh = formatScribbleStripName("Overhead Left Condenser");
            check(checkLines(oh) && oh.find('\n') != string::npos,
                  "Very long scribble name abbreviates onto 2 lines within 12 chars/line");
            const string singleHuge = formatScribbleStripName("Supercalifragilistic");
            check(checkLines(singleHuge) && singleHuge[0] == 'S',
                  "Oversized single word abbreviates cleanly within 12 chars");

            Session ex = Session::example();
            SourceRegistry reg;
            reg.sync(ex, 2);
            PatchBay bay;
            auto vals = l.defaults();
            vals["ch1.mic"] = 1.f;
            vals["ch2.mic"] = 0.f;
            check(bay.connect({{0, 0}, "ch1.xlr"}, reg, l, true), "Patch Live 1 -> ch1.xlr");
            check(bay.connect({{ex.tracks[0].id, 0}, "ch2.line"}, reg, l, true),
                  "Patch Drums -> ch2.line");
            size_t stIdx = 0;
            while (stIdx < l.strips.size() && !l.strips[stIdx].stereo)
                ++stIdx;
            const auto& stStrip = l.strips.at(stIdx);
            vals[stStrip.id + ".mic"] = 0.f;
            // Keys is track index 3 (stereo).
            check(bay.connect({{ex.tracks[3].id, 0}, stStrip.id + ".line"}, reg, l, true) &&
                      bay.connect({{ex.tracks[3].id, 1}, stStrip.id + ".right"}, reg, l, true),
                  "Patch Keys L/R -> stereo strip");

            check(resolveStripInheritedName(l.strips[0], bay, reg, vals) == "Live 1",
                  "Mono MIC strip inherits XLR source name");
            check(resolveStripInheritedName(l.strips[1], bay, reg, vals) == "Drums",
                  "Mono LINE strip inherits LINE source name");
            check(resolveStripInheritedName(l.strips[2], bay, reg, vals).empty(),
                  "Unpatched strip returns empty inherited name");
            check(resolveStripInheritedName(stStrip, bay, reg, vals) == "Keys",
                  "Stereo pair Keys L + Keys R merges to 'Keys'");

            // Distinct L & R on stereo strip stack onto 2 lines.
            check(bay.connect({{ex.tracks[1].id, 0}, stStrip.id + ".line"}, reg, l, true) &&
                      bay.connect({{ex.tracks[2].id, 0}, stStrip.id + ".right"}, reg, l, true),
                  "Patch Bass + Guitar -> stereo strip");
            check(resolveStripInheritedName(stStrip, bay, reg, vals) == "Bass\nGuitar",
                  "Distinct L and R sources stack onto 2 scribble strip lines");

            const Rect opts = WorkspaceLayout::optionsTab(l.w, l.h);
            check(std::abs((opts.x + opts.w) - l.w) < 0.01f && opts.y > l.h,
                  "Console options tab sits at lower-right corner of board");
        }

        // Component 3: Track::on macros, track reordering preserving TrackId/patches, non-destructive clip trim/duplicate/delete.
        {
            Session s = Session::example();
            const TrackId drumsId = s.tracks[0].id;
            const TrackId keysId = s.tracks[3].id;
            SourceRegistry reg;
            reg.sync(s, 0);
            reg.sources.at({drumsId, 0}).properties = presets[1]; // Condenser
            PatchBay bay;
            check(bay.connect({{drumsId, 0}, "ch1.xlr"}, reg, l, true), "Patch Drums -> ch1.xlr");

            // Reorder track 0 (Drums) -> index 2.
            check(s.moveTrack(0, 2), "moveTrack(0, 2) succeeds");
            check(s.tracks[2].id == drumsId && s.tracks[2].name == "Drums",
                  "Reordered track keeps stable TrackId and name");
            reg.sync(s, 0);
            bay.reconcile(reg, l);
            check(reg.sources.at({drumsId, 0}).number == 3 &&
                      reg.sources.at({drumsId, 0}).properties.condenser &&
                      bay.at("ch1.xlr") == SourceId{drumsId, 0},
                  "Reordering updates source number while preserving properties and patch cable");

            // Track ON / All Off / Solo On macros.
            s.setAllOn(false);
            for (const auto& tr : s.tracks)
                check(!tr.on, "setAllOn(false) turns every track off");
            s.soloOn({1, 3});
            check(!s.tracks[0].on && s.tracks[1].on && !s.tracks[2].on && s.tracks[3].on &&
                      !s.tracks[4].on,
                  "soloOn turns only specified track indices ON");
            s.setAllOn(true);
            for (const auto& tr : s.tracks)
                check(tr.on, "setAllOn(true) turns every track on");

            // Batch source lookup for tracks (including both channels of stereo track Keys).
            const auto batchIds = reg.sourcesForTracks({drumsId, keysId});
            check(batchIds.size() == 3, "Mono + stereo track yields 3 SourceIds for batch editing");

            // Non-destructive clip trim left/right, duplicate, and delete.
            // Track 1 (Guitar or Bass) has multiple clips; let's use Drums at index 2 (single clip 0..120).
            const size_t drumsIdx = 2;
            check(s.tracks[drumsIdx].clips.size() == 1 &&
                      s.tracks[drumsIdx].clips[0].sourceDuration == 120.0 &&
                      s.tracks[drumsIdx].clips[0].sourceOffset == 0.0,
                  "Example clip initializes sourceDuration and sourceOffset");
            check(s.trimClipLeft(drumsIdx, 0, 10.0), "Trim left edge from 0 -> 10");
            check(std::abs(s.tracks[drumsIdx].clips[0].start - 10.0) < 1e-6 &&
                      std::abs(s.tracks[drumsIdx].clips[0].sourceOffset - 10.0) < 1e-6 &&
                      std::abs(s.tracks[drumsIdx].clips[0].length - 110.0) < 1e-6,
                  "Left trim advances start and sourceOffset while shrinking length");
            check(s.trimClipRight(drumsIdx, 0, 40.0), "Trim right edge to 40");
            check(std::abs(s.tracks[drumsIdx].clips[0].length - 30.0) < 1e-6,
                  "Right trim shortens clip length to 30");
            // Extend left back to 5.0 (non-destructive!).
            check(s.trimClipLeft(drumsIdx, 0, 5.0) &&
                      std::abs(s.tracks[drumsIdx].clips[0].start - 5.0) < 1e-6 &&
                      std::abs(s.tracks[drumsIdx].clips[0].sourceOffset - 5.0) < 1e-6 &&
                      std::abs(s.tracks[drumsIdx].clips[0].length - 35.0) < 1e-6,
                  "Left trim can non-destructively reveal earlier audio");
            check(s.duplicateClip(drumsIdx, 0) && s.tracks[drumsIdx].clips.size() == 2 &&
                      std::abs(s.tracks[drumsIdx].clips[1].start - 40.0) < 1e-6 &&
                      std::abs(s.tracks[drumsIdx].clips[1].sourceOffset - 5.0) < 1e-6,
                  "Duplicate clip places copy cleanly after original preserving sourceOffset");
            check(s.deleteClip(drumsIdx, 1) && s.tracks[drumsIdx].clips.size() == 1,
                  "Delete clip removes only targeted clip");
        }

        // Phase D TDD tests: TRS inherit fallback, hidden/disabled sources, linked color, cross-track clip move, RMS envelopes.
        {
            Session s = Session::example();
            SourceRegistry reg;
            reg.sync(s, 2);
            PatchBay bay;
            auto vals = l.defaults();
            // Mono strip ch1 defaults to mic == 1. Patch a TRS playback source into ch1.line ONLY.
            const SourceId drumsSrc{s.tracks[0].id, 0};
            vals["ch1.mic"] = 1.f;
            check(bay.connect({drumsSrc, "ch1.line"}, reg, l, true), "Patch Drums TRS -> ch1.line");
            check(resolveStripInheritedName(l.strips[0], bay, reg, vals) == "Drums",
                  "Inherit source names falls back to patched TRS LINE input when XLR is empty");
            // When BOTH XLR and LINE are patched, MIC/LINE switch selects which one wins.
            check(bay.connect({{0, 0}, "ch1.xlr"}, reg, l, true), "Patch Live 1 -> ch1.xlr too");
            check(resolveStripInheritedName(l.strips[0], bay, reg, vals) == "Live 1",
                  "With both XLR and LINE patched, MIC switch selects XLR name");
            vals["ch1.mic"] = 0.f;
            check(resolveStripInheritedName(l.strips[0], bay, reg, vals) == "Drums",
                  "With both XLR and LINE patched, LINE switch selects TRS name");

            // Hidden & disabled sources: disconnects cable, blocks connect, omitted from layout, countable & restorable.
            WorkspaceLayout wl;
            wl.init(l.w);
            wl.sync(reg);
            check(reg.hiddenCount() == 0 && wl.positions.contains(drumsSrc),
                  "Visible source starts in WorkspaceLayout");
            reg.sources.at(drumsSrc).hidden = true;
            bay.reconcile(reg, l);
            wl.sync(reg);
            check(reg.hiddenCount() == 1 && !bay.cables.contains(drumsSrc) &&
                      !bay.connect({drumsSrc, "ch1.line"}, reg, l, true) &&
                      !wl.positions.contains(drumsSrc),
                  "Hidden source disconnects, blocks patching, and leaves cloud layout");
            reg.sources.at(drumsSrc).hidden = false;
            wl.sync(reg);
            check(reg.hiddenCount() == 0 && wl.positions.contains(drumsSrc) &&
                      bay.connect({drumsSrc, "ch1.line"}, reg, l, true),
                  "Restoring hidden source returns it to cloud layout and enables patching");

            // Linked track color change via SourceId (updates both stereo sides, ignores live).
            const TrackId keysId = s.tracks[3].id;
            const SourceId keysL{keysId, 0}, keysR{keysId, 1}, live0{0, 0};
            check(s.setTrackColor(keysId, 11), "setTrackColor updates stereo track color");
            reg.sync(s, 2);
            check(s.tracks[3].color == 11 && reg.sources.at(keysL).color == 11 &&
                      reg.sources.at(keysR).color == 11 && !s.setTrackColor(0, 5),
                  "Track color syncs to both stereo sources and rejects live TrackId 0");
            (void)live0;

            // Cross-track clip move + moving past original duration.
            const double origDur = s.duration();
            // Track 1 (Bass, mono) clip 0 (0..56) cannot move onto Track 0 (Drums, mono) at 10 (overlap with 0..120),
            // nor onto Track 3 (Keys, stereo) at 130 (channel mismatch),
            // CAN move onto Track 0 at 125 (past original duration!).
            check(!s.canMoveClipToTrack(1, 0, 0, 10.0), "Rejects overlapping cross-track clip drop");
            check(!s.canMoveClipToTrack(1, 0, 3, 130.0), "Rejects mono->stereo cross-track clip drop");
            check(s.canMoveClipToTrack(1, 0, 0, 125.0) && s.moveClipToTrack(1, 0, 0, 125.0),
                  "Moves mono clip cleanly onto another mono track past original end");
            check(s.tracks[0].clips.size() == 2 && s.tracks[1].clips.size() == 1 &&
                      s.duration() > origDur + 50.0,
                  "Cross-track move transfers clip and grows session duration cleanly");

            // Detailed Peak + RMS envelope query.
            const Peak p = s.tracks[0].clips[0].traces[0].range(0.05, 0.25);
            const float maxAbs = std::max(-p.low, p.high);
            check(p.rms > 0.01f && p.rms <= maxAbs + 1e-4f,
                  "Envelope range returns valid RMS body bounded by peak amplitude");

            // Regression: NaN / OOB guards in Spec & Camera (CRIT-05).
            const float nanVal = std::numeric_limits<float>::quiet_NaN();
            check(spec.program(nanVal) == 0 && spec.program(-2.f) == 0 &&
                      spec.program(5.f) == int(spec.effects.size()) - 1,
                  "Spec::program() clamps NaN and out-of-range values");
            check(std::isfinite(spec.snap(nanVal)) && std::isfinite(spec.frequency(nanVal)) &&
                      spec.frequency(-1.f) >= float(spec.midHz.front()) &&
                      spec.frequency(2.f) <= float(spec.midHz.back()),
                  "Spec::snap() and frequency() guard against NaN and OOB");
            Camera guardCam{0.f, 0.f, 1.f};
            guardCam.frame({0.f, 0.f, 0.f, -5.f}, 0.f, 0.f);
            guardCam.zoom(0.f, 0.f, nanVal);
            check(std::isfinite(guardCam.x) && std::isfinite(guardCam.y) &&
                      std::isfinite(guardCam.z) && guardCam.z > 0.f,
                  "Camera::frame() and zoom() remain finite on degenerate inputs");

            // Regression: shrinking duration via deleteClip / trimClipRight clamps cursor and loop (HIGH-07).
            auto shrink = Session::example();
            shrink.setLoop(90.0, 120.0);
            shrink.cursor = 115.0;
            check(shrink.trimClipRight(0, 0, 40.0), "Trim rightmost Drums clip to 40s");
            for (size_t ti = 1; ti < shrink.tracks.size(); ++ti)
                while (!shrink.tracks[ti].clips.empty() &&
                       shrink.tracks[ti].clips.back().start + shrink.tracks[ti].clips.back().length > 40.0)
                    shrink.deleteClip(ti, shrink.tracks[ti].clips.size() - 1);
            check(shrink.duration() <= 40.01 && shrink.cursor <= shrink.duration() + 1e-6 &&
                      shrink.loopOut <= shrink.duration() + 1e-6 && shrink.loopIn < shrink.loopOut,
                  "Shrinking duration keeps cursor and loop range valid");

            // Regression: hiding all sources preserves manual layout mode.
            WorkspaceLayout manualWl;
            manualWl.init(l.w);
            manualWl.sync(reg);
            manualWl.automatic.reset();
            for (auto& [_, src] : reg.sources)
                src.hidden = true;
            manualWl.sync(reg);
            check(!manualWl.automatic.has_value(),
                  "WorkspaceLayout::sync preserves manual mode when all sources hidden");
        }

        // Milestone 1: Session::empty(), .clsession serialization, media resolution, relink, and RecentSessions.
        {
            const Session empty = Session::empty();
            check(!empty.demo && empty.tracks.empty() && empty.duration() == 0.0 && empty.cursor == 0.0 &&
                      !empty.playing && !empty.cycling,
                  "Session::empty() starts completely clean");

            const fs::path tempRoot = fs::temp_directory_path() / "consolelab_m1_session_test";
            std::error_code ec;
            fs::remove_all(tempRoot, ec);
            fs::create_directories(tempRoot / "audio", ec);
            fs::create_directories(tempRoot / "moved_stems", ec);
            fs::create_directories(tempRoot / "sessions", ec);

            const fs::path kickWav = tempRoot / "audio" / "kick.wav";
            const fs::path snareWav = tempRoot / "moved_stems" / "snare.wav";
            {
                std::ofstream(kickWav, std::ios::binary) << "dummy-wav-kick";
                std::ofstream(snareWav, std::ios::binary) << "dummy-wav-snare";
            }

            // Build a rich session with non-default topology, controls, 2-line scribble names,
            // trimmed/duplicated clips, Source Cloud custom properties/icons/hidden/manual positions,
            // cables, audition target, and camera.
            Spec customSpec = spec;
            customSpec.inputs = 32;
            customSpec.counts = customSpec.presets.at(32);
            customSpec.aux = 2;
            const Layout customBoard = compose(customSpec, k.theme);
            Values customVals = customBoard.defaults();
            customVals["ch1.gain"] = 0.62f;
            customVals["ch1.main"] = 1.0f;
            customVals["ch1.subA"] = 1.0f;
            customVals["ch1.phantom"] = 1.0f;
            customVals["ch2.mic"] = 0.0f;
            customVals["main.level"] = 0.84f;
            customVals["geq3"] = 0.72f;
            customVals["fx.select"] = customSpec.snap(0.5f);

            std::map<string, string> scribble{{"ch1", "Kick\nIn"}, {"ch2", "Snare"}, {"ch3", ""}};
            AuditionTarget customAud{AuditionBus::SubA, AuditionLegs::LeftOnly};

            Session sess = Session::empty();
            sess.bpm = 124;
            sess.beats = 3;
            sess.bars = false;
            sess.cursor = 17.25;
            sess.cycling = true;

            Track t1;
            t1.name = "Kick";
            t1.gain = -2.5f;
            t1.on = true;
            t1.color = 5;
            t1.channels = 1;
            Clip c1;
            c1.start = 2.0;
            c1.length = 10.0;
            c1.sourceOffset = 1.5;
            c1.sourceDuration = 20.0;
            c1.sourcePath = kickWav;
            t1.clips.push_back(c1);
            Clip c1Dup = c1;
            c1Dup.start = 15.0;
            t1.clips.push_back(c1Dup);

            Track t2;
            t2.name = "Snare";
            t2.gain = 1.0f;
            t2.on = false;
            t2.color = 11;
            t2.channels = 2;
            Clip c2;
            c2.start = 0.5;
            c2.length = 8.0;
            c2.sourceOffset = 0.0;
            c2.sourceDuration = 8.0;
            c2.sourcePath = tempRoot / "audio" / "snare.wav"; // intentionally missing here, lives in moved_stems!
            t2.clips.push_back(c2);

            sess.append({t1, t2});
            sess.setLoop(4.0, 20.0);

            SourceRegistry reg;
            reg.sync(sess, 3);
            const SourceId kickSrc{sess.tracks[0].id, 0};
            const SourceId snareL{sess.tracks[1].id, 0};
            const SourceId live0{0, 0};
            reg.sources.at(kickSrc).properties = presets[1]; // Condenser +48V
            reg.sources.at(kickSrc).icon = Icon::Drums;
            reg.sources.at(snareL).hidden = true;
            reg.sources.at(live0).properties.dbu = -42.0f;

            WorkspaceLayout wl;
            wl.init(customBoard.w);
            wl.sync(reg);
            wl.desk = {42.5f, -18.0f};
            wl.place(kickSrc, {145.0f, 52.0f});

            PatchBay bay;
            check(bay.connect({kickSrc, "ch1.xlr"}, reg, customBoard, true), "Connect kick");
            check(bay.connect({live0, "ch2.xlr"}, reg, customBoard, true), "Connect live0");

            Camera customCam{123.5f, 456.25f, 2.75f};
            const fs::path sessionPath = tempRoot / "sessions" / "mix_01.clsession";

            // Fingerprint excludes cursor & camera, catches real edits.
            const uint64_t fp0 = computeSessionStateFingerprint(customSpec, customVals, scribble,
                                                                customAud, sess, reg, bay, wl, 3);
            sess.cursor = 99.0;
            const uint64_t fpCursor = computeSessionStateFingerprint(
                customSpec, customVals, scribble, customAud, sess, reg, bay, wl, 3);
            check(fp0 == fpCursor, "Session dirty fingerprint ignores transient playhead cursor");
            sess.cursor = 17.25;
            customVals["ch1.gain"] = 0.63f;
            check(computeSessionStateFingerprint(customSpec, customVals, scribble, customAud, sess,
                                                 reg, bay, wl, 3) != fp0,
                  "Session dirty fingerprint detects control change");
            customVals["ch1.gain"] = 0.62f;
            const uint64_t fpNamedBase = computeSessionStateFingerprint(
                customSpec, customVals, scribble, customAud, sess, reg, bay, wl, 3);
            check(computeSessionStateFingerprint(customSpec, customVals, scribble, customAud, sess,
                                                 reg, bay, wl, 3, "Studio Desk", kDefaultBoardId) !=
                      fpNamedBase,
                  "Session dirty fingerprint detects console rename");

            const SessionDocument captured = captureSessionDocument(
                customSpec, customVals, scribble, customAud, sess, reg, bay, wl, 3, customCam, 0,
                sessionPath, "Studio Desk", "mixing-console-1");
            const Json serialized = serializeSessionDocument(captured);
            // Verify strict exclusion of system settings & personal preferences.
            const string dumpStr = serialized.dump();
            for (const char* forbidden : {"audioSettings", "driver", "sampleRate", "bufferSize",
                                          "outputGain", "limiter", "dark", "theme", "grid",
                                          "showValues", "fullscreen"}) {
                check(dumpStr.find(string("\"") + forbidden + "\"") == string::npos,
                      string("System setting leaked into .clsession: ") + forbidden);
            }

            writeSessionFile(sessionPath, captured);
            const SessionDocument loaded = readSessionFile(sessionPath);
            check(loaded.schemaVersion == kSessionSchemaVersion && loaded.inputs == 32 &&
                      loaded.boardName == "Studio Desk" && loaded.boardId == "mixing-console-1" &&
                      loaded.counts == customSpec.counts && loaded.aux == 2 && loaded.liveCount == 3 &&
                      std::abs(loaded.controls.at("ch1.gain") - 0.62f) < 1e-5f &&
                      loaded.controls.at("ch1.main") == 1.0f &&
                      loaded.scribbleNames.at("ch1") == "Kick\nIn" &&
                      !loaded.scribbleNames.contains("ch3") && loaded.audition == customAud &&
                      std::abs(loaded.deskPos.x - 42.5f) < 1e-4f && !loaded.cloudAutomatic &&
                      std::abs(loaded.cloudPositions.at(kickSrc).x - 145.0f) < 1e-4f &&
                      std::abs(loaded.camera.z - 2.75f) < 1e-4f && loaded.cameraView == 0 &&
                      !loaded.demo && loaded.bpm == 124 && loaded.beats == 3 && !loaded.bars &&
                      loaded.cycling && std::abs(loaded.cursor - 17.25) < 1e-6 &&
                      loaded.tracks.size() == 2 && loaded.tracks[0].clips.size() == 2 &&
                      std::abs(loaded.tracks[0].clips[0].sourceOffset - 1.5) < 1e-6 &&
                      loaded.sourceMeta.at(kickSrc).properties.requiresPhantom &&
                      loaded.sourceMeta.at(kickSrc).icon == Icon::Drums &&
                      loaded.sourceMeta.at(snareL).hidden && loaded.cables.size() == 2,
                  "Full .clsession round-trip preserves all session data");

            // Version 1 sessions retain their stored controls and are upgraded to version 2
            // with the numbered console name and stable default identity.
            Json legacyJson = serialized;
            legacyJson["version"] = 1;
            legacyJson["console"].erase("boardId");
            legacyJson["console"].erase("boardName");
            const SessionDocument legacy = deserializeSessionDocument(legacyJson);
            const Json upgradedJson = serializeSessionDocument(legacy);
            check(legacy.loadedFromLegacy && legacy.sourceSchemaVersion == 1 &&
                      legacy.schemaVersion == kSessionSchemaVersion &&
                      legacy.boardId == kDefaultBoardId && legacy.boardName == kDefaultBoardName &&
                      legacy.controls.at("ch1.gain") == 0.62f && legacy.controls.at("ch1.main") == 1.0f &&
                      legacy.audition == customAud && upgradedJson.at("version") == kSessionSchemaVersion &&
                      upgradedJson.at("console").at("boardName") == kDefaultBoardName,
                  "Version 1 opens with settings active and upgrades to version 2 defaults");

            // Relative path resolution + missing file detection + folder auto-match.
            MediaResolution media = resolveSessionMedia(loaded, sessionPath);
            check(media.resolved.size() == 1 && media.missing.size() == 1 &&
                      media.missing[0].displayName == "snare.wav",
                  "Resolves existing relative path and detects missing file once");
            const int matched = matchMissingMediaInFolder(media.missing, tempRoot / "moved_stems");
            check(matched == 1 && !media.missing[0].relinkedPath.empty() &&
                      fs::exists(media.missing[0].relinkedPath),
                  "Folder search auto-matches missing audio file");

            // Relative path takes priority over stale absolute path when session + audio move together.
            {
                SessionDocument relDoc = loaded;
                relDoc.tracks[0].clips[0].absolutePath = pathToUtf8(tempRoot / "nonexistent" / "kick.wav");
                relDoc.tracks[0].clips[1].absolutePath = relDoc.tracks[0].clips[0].absolutePath;
                MediaResolution relRes = resolveSessionMedia(relDoc, sessionPath);
                check(relRes.resolved.contains(clipMediaKey(relDoc.tracks[0].clips[0])),
                      "Relative path resolves even when absolute path is stale");
            }
            // Absolute path fallback when session file moves to a different directory.
            {
                const fs::path movedSession = tempRoot / "other" / "deep" / "moved.clsession";
                MediaResolution absRes = resolveSessionMedia(loaded, movedSession);
                check(absRes.resolved.contains(clipMediaKey(loaded.tracks[0].clips[0])),
                      "Absolute fallback resolves when .clsession moves away from relative path");
            }

            // Invalid / unsupported schema rejection.
            {
                bool badFormat = false;
                try {
                    (void)deserializeSessionDocument(Json{{"format", "Wrong"}, {"version", 1}});
                } catch (const std::exception&) {
                    badFormat = true;
                }
                bool badVersion = false;
                try {
                    (void)deserializeSessionDocument(
                        Json{{"format", kSessionFormatTag}, {"version", 999}});
                } catch (const std::exception&) {
                    badVersion = true;
                }
                check(badFormat && badVersion, "Rejects invalid format and unsupported schema version");
            }

            // RecentSessions MRU ordering, dedup, cap-10, remove, clear, and persistence.
            {
                const fs::path recentFile = tempRoot / "recent_sessions.json";
                RecentSessions recent;
                for (int i = 0; i < 12; ++i)
                    recent.add(tempRoot / "sessions" / ("sess_" + std::to_string(i) + ".clsession"));
                check(recent.entries.size() == RecentSessions::kMaxEntries &&
                          recent.entries.front().name == "sess_11" &&
                          recent.entries.back().name == "sess_2",
                      "RecentSessions caps at 10 entries in MRU order");
                recent.add(tempRoot / "sessions" / "sess_5.clsession");
                check(recent.entries.size() == RecentSessions::kMaxEntries &&
                          recent.entries.front().name == "sess_5",
                      "RecentSessions promotes re-opened session to top without duplicating");
                recent.save(recentFile);
                RecentSessions reloaded;
                reloaded.load(recentFile);
                check(reloaded.entries.size() == RecentSessions::kMaxEntries &&
                          reloaded.entries.front().name == "sess_5",
                      "RecentSessions persists and reloads cleanly");
                reloaded.remove(tempRoot / "sessions" / "sess_5.clsession");
                check(reloaded.entries.size() == RecentSessions::kMaxEntries - 1 &&
                          reloaded.entries.front().name == "sess_11",
                      "RecentSessions removes single entry");
                reloaded.clear();
                check(reloaded.entries.empty(), "RecentSessions clears all entries");
            }

            fs::remove_all(tempRoot, ec);
        }
        std::cout << "15 layouts, calibrated faders, hit regions, routing and validation passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
