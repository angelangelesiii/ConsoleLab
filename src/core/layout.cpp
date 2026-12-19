// SPDX-License-Identifier: GPL-3.0-or-later
#include "console.hpp"
#include "channel_eq.hpp"

namespace lab {
Layout compose(const Spec& s, const Theme& t) {
    s.validate();
    Layout l;
    const float p = l.pitch = t.pitch, row = t.row;
    const float padRow = 13.f, gain = t.jacks + padRow + row * .5f;
    const float sourceY = gain + row * .91f, filterY = sourceY + 15;
    const float comp = filterY + row, high = comp + t.compToHigh;
    const float midStart = high + row + t.midGap, low = midStart + 2 * row + t.midGap;
    const float sends = low + t.lowToSend, fx = sends + s.aux * row, pan = fx + row + t.fxGap;
    const float mute = pan + t.panToMute;
    l.firstSend = sends;
    l.bed = mute + 7;
    const float top = l.bed + 4 + t.tapeHeight + 14, end = top + t.travel;
    l.h = end + 26;
    auto add = [&](Part kind, float x, float y, float w, float h, string id, string label,
                   string skin = "", float v = 0, float def = 0) {
        l.items.push_back({kind, {x - w / 2, y - h / 2, w, h}, id, label, skin, v, def});
    };
    auto text = [&](string label, float x, float y, float w, float size) {
        add(Part::Text, x, y, w, size, "", label);
    };
    auto line = [&](float x, float y, float len) { add(Part::Line, x, y, len, .23f, "", ""); };
    auto knob = [&](string id, string label, string skin, float x, float y, float v, float def = 0) {
        add(Part::Pot, x, y, t.knob, t.knob, id, label, skin, v, def);
    };
    auto key = [&](string id, string label, float x, float y, float w = 11, float v = 0, float def = 0) {
        string size = w < 9 ? "pre" : w >= 15 ? "wide" : "";
        float width = size == "wide" ? 15.3f : size == "pre" ? 8.1f : 11.f;
        float height = size == "wide" ? 9.35f : size == "pre" ? 5.8f : 7.f;
        add(Part::Button, x, y, width, height, id, label, size, v, def);
    };
    auto lamp = [&](string id, float x, float y, float d = 3.5f) { add(Part::Lamp, x, y, d, d, id, ""); };
    auto socket = [&](string type, float x, float y, string id = "") {
        bool phone = type == "trs";
        // Both spring-retained jacks include a 2.81 mm seat at each 9.9 mm offset.
        const float span = phone ? 14.2875f : 25.42f;
        add(Part::Socket, x, y, span, span, id, "", type);
    };
    auto track = [&](float center, const string& id, const string& label, const string& skin,
                     float initial) {
        add(Part::Fader, center, (top + end) / 2, faderCapWidth, t.travel, id + ".level", label, skin,
            initial, unity);
    };
    auto fader = [&](float x, float width, float axis, const string& id, const string& name,
                     const string& skin, float initial) {
        l.columns.push_back(x);
        track(x + width * axis, id, name, skin, initial);
        text(name, x + width / 2, end + 17, width - 2, name.size() > 3 ? 4.4f : 5.4f);
    };
    auto assignments = [&](const string& id, float right) {
        key(id + ".main", "MAIN", right, top + .33f * t.travel, 11, 0, 0);
        float y = top + .45f * t.travel;
        for (int i = 0; i < int(s.groups.size()); ++i) {
            key(id + ".sub" + s.groups[i], groupPair(i), right, y);
            y += .12f * t.travel;
        }
    };
    const char* types[] = {"mono_mic_line", "stereo_line"};
    int n = 1;
    float x = 0;
    for (int k = 0; k < int(s.counts.size()); ++k) {
        const auto& features = s.types.at(types[k]);
        for (int i = 0; i < s.counts[k]; ++i, x += p) {
            bool pair = k > 0;
            string number = num(n) + (pair ? "/" + num(n + 1) : "");
            string id = "ch" + number;
            l.strips.push_back({id, number, pair});
            n += pair ? 2 : 1;
            float cx = x + p * t.knobX, right = x + p * t.routeX;
            socket("xlr", x + p / 2, 18, id + ".xlr");
            text("MIC", x + p / 2, 33, p - 2, t.legend);
            socket("trs", x + p / 2, 44, id + ".line");
            socket("trs", x + p / 2, 63, pair ? id + ".right" : "");
            const float labelWidth = p / 2 - 8;
            text(pair ? "L (mono)" : "LINE", x + (labelWidth + .7f) / 2, 44, labelWidth,
                 pair ? std::min(t.scale, labelWidth / 4.2f) : t.scale);
            text(pair ? "R" : "INS", x + 5, 63, 9, t.scale);
            text(number, x + p / 2, t.jacks - 5, p - 2, 4.3f);
            line(x + p / 2, t.jacks - 1, p - 2);
            const float padY = t.jacks + padRow / 2;
            key(id + ".pad", "PAD", cx, padY);
            const float labelStart = cx + 7, space = x + p - 1.2f - labelStart;
            add(Part::Text, labelStart + space / 2, padY, space, std::min(t.legend, space / 3.4f),
                id + ".padLabel", padLegend());
            knob(id + ".gain", "GAIN", "gain", cx, gain, 0.f);
            lamp(id + ".sig", x + p - 4, gain - 4);
            text("SIG", x + p - 4, gain - 8, 7, t.scale);
            float leftKey = x + p * .26f, rightKey = x + p * .74f;
            float mic = pair ? 0.f : 1.f;
            key(id + ".mic", "MIC", leftKey, sourceY, 11, mic, mic);
            text("MIC/LINE", leftKey, sourceY + 6.3f, 15, 2.48f);
            lamp(id + ".phantom", rightKey, gain + 12, 3.65f);
            key(id + ".phantom", "+48V", rightKey, sourceY);
            key(id + ".cut", "HPF", leftKey, filterY);
            text("100Hz", leftKey, filterY + 6.3f, 14, 2.48f);
            if (features.at("insert")) {
                key(id + ".insertBypass", "BYP", rightKey, filterY);
                text("INSERT", rightKey, filterY + 6.3f, 15, 2.48f);
            }
            if (features.at("compressor")) {
                knob(id + ".comp", "COMP", "comp", cx, comp, 0.f);
                lamp(id + ".gr", x + p - 4, comp - 4);
                text("GR", x + p - 4, comp - 8, 7, t.scale);
            } else
                text("STEREO", x + p / 2, comp, p - 3, 3.2f);
            line(x + p / 2, (high + comp) * .5f, p - 2);
            auto eq = features.at("eq");
            if (eq != "none") {
                const float eqMarkX = x + p * .86f;
                knob(id + ".hi", "HIGH", "eq", cx, high, .5f, .5f);
                constexpr float markWidth = 5.8f, markHeight = 3.6f;
                text(frequencyLabel(channelEq::highHz), eqMarkX, high - 10.1f, 9.f, t.scale);
                add(Part::Symbol, eqMarkX, high - 5.7f, markWidth, markHeight, "eq.highShelf", "");
                if (eq == "sweep")
                    knob(id + ".freq", "MID FREQ", "freq", cx, midStart, .5f, .5f);
                const float midY = midStart + (eq == "sweep" ? row : .5f * row);
                knob(id + ".mid", "MID", "eq", cx, midY, .5f, .5f);
                // Leave clearance below the 8 kHz mark at the end of the frequency sweep.
                const float midIconY = eq == "sweep" ? midY - 8.5f : (high + midY) * .5f;
                add(Part::Symbol, eqMarkX, midIconY, markWidth, markHeight, "eq.midBell", "");
                knob(id + ".low", "LOW", "eq", cx, low, .5f, .5f);
                text(frequencyLabel(channelEq::lowHz), eqMarkX, low - 10.1f, 9.f, t.scale);
                add(Part::Symbol, eqMarkX, low - 5.7f, markWidth, markHeight, "eq.lowShelf", "");
            }
            line(x + p / 2, (low + sends) * .5f, p - 2);
            for (int a = 0; a < s.aux; ++a) {
                float y = sends + a * row;
                string send = id + "." + auxName(a);
                knob(send, "AUX " + num(a + 1), a < 2 ? "aux" : "forest", cx, y, 0.f);
                if (s.sends[a] == "switch")
                    key(send + ".pre", "PRE", x + p * .857f, y + row * .39f, 8.1f);
                else
                    text("PRE", x + p * .855f, y + 7.5f, 9, t.scale);
            }
            knob(id + ".fx", "FX", "fx", cx, fx, 0.f);
            knob(id + ".pan", pair ? "BAL" : "PAN", "pan", cx, pan, .5f, .5f);
            key(id + ".mute", "MUTE", x + p * .42f, mute, 15);
            lamp(id + ".mute", x + p * .78f, mute, 4.7f);
            // The paper is shared. Each input still owns its own writing area.
            const float start = x == 0 ? -t.tapeOverhang : x;
            const float stop = x + p + (n > s.inputs ? t.tapeOverhang : 0.f);
            add(Part::Tape, (start + stop) / 2, l.bed + 2 + t.tapeHeight / 2, stop - start, t.tapeHeight,
                id, number);
            fader(x, p, t.faderX, id, number, "channelFader", unity);
            key(id + ".polarity", "POLARITY", right, top + .09f * t.travel);
            line(right, top + .21f * t.travel, 11);
            assignments(id, right);
            line(right, end - .30f * t.travel, 11);
            key(id + ".pfl", "PFL", right, end - .16f * t.travel, 10.8f);
        }
    }
    l.master = x;
    l.tape = {-t.tapeOverhang, l.bed + 2, l.master + 2 * t.tapeOverhang, t.tapeHeight};
    const int programs = int(s.effects.size());
    const int columns = (programs + 9) / 10;
    const int rows = (programs + columns - 1) / columns;
    const float monitorTop = sends - 11, monitorHeight = fx + row / 2 - monitorTop;
    const float stackHeight = t.phonesClearance + t.monitorKeySpacing + 45;
    const bool stacked = monitorHeight >= stackHeight;
    const float monitorWidth = t.monitorKeyOffset + 37 + (stacked ? 0 : t.monitorSpacing);
    const float processorWidth = 90.f;
    const float mainWidth = 60;
    const float minBayWidth = mainWidth + 18.f * std::max(2 * int(s.groups.size()), s.aux + 1);
    const int pairs = int(s.groups.size());
    const float separation = faderCapWidth + t.subFaderGap;
    // Keep the two caps together. Extra panel width belongs between banks.
    const float pairWidth = 42 + separation;
    const float bankWidth = (pairWidth + t.groupGap) * pairs;
    const float minFaders = t.returnLane + bankWidth + t.mainLane + t.mainGap;
    const float w = std::max({t.masterWidth, minFaders, minBayWidth, p + 96 + monitorWidth,
                              processorWidth + 8 + columns * 45.f});
    const float mid = x + .5f * w, mainX = x + w - t.mainLane;
    const float firstPair = x + t.returnLane + t.groupGap + (w - minFaders) * .5f;
    l.w = x + w;
    const float bandTop = pan - row * .5f, bandHeight = mute - 8 - bandTop;
    const float heading = l.tape.y + l.tape.h / 2;
    auto muteKey = [&](const string& id, float center) {
        key(id + ".mute", "MUTE", center - 3, mute, 15);
        lamp(id + ".mute", center + 10, mute, 4.7f);
    };
    auto aflKey = [&](const string& id, float right) {
        line(right, end - .3f * t.travel, 11);
        key(id + ".afl", "AFL", right, end - .16f * t.travel);
    };
    const float returnCenter = x + t.returnLane / 2;
    text("FX RETURN", returnCenter + t.tapeOverhang / 2, heading, t.returnLane - t.tapeOverhang - 3,
         4.7f);
    muteKey("return", returnCenter);
    fader(x, t.returnLane, t.faderX, "return", "FX RTN", "fxFader", unity);
    assignments("return", x + t.returnLane * t.routeX);
    aflKey("return", x + t.returnLane * t.routeX);
    for (int i = 0; i < pairs; ++i) {
        const string id = "sub" + s.groups[i], name = "SUB " + groupPair(i);
        const float bx = firstPair + i * (pairWidth + t.groupGap);
        const float center = bx + pairWidth / 2, keys = bx + pairWidth - 8;
        text(name, center, heading, pairWidth - 2, 5.7f);
        muteKey(id, center);
        l.columns.push_back(bx);
        Layout::FaderPair pair;
        for (int side : {0, 1}) {
            const float axis = bx + 13 + side * separation;
            const string channel = num(2 * i + side + 1) + (side ? " R" : " L");
            track(axis, id + (side ? ".right" : ".left"), "SUB " + channel, "subFader", unity);
            (side ? pair.right : pair.left) = int(l.items.size()) - 1;
            text(channel, axis, end + 17, separation, 4.5f);
        }
        l.linkedFaders.push_back(pair);
        key(id + ".main", "MAIN", keys, top + .20f * t.travel, 11, 0, 0);
        aflKey(id, keys);
    }
    const float mainCenter = mainX + t.mainLane / 2;
    text("MAIN L/R", mainCenter, heading, t.mainLane - 1, 5.f);
    muteKey("main", mainCenter);
    fader(mainX, t.mainLane, .5f, "main", "MAIN", "masterFader", unity);
    const float lineWidth = w - mainWidth;
    auto port = [&](const string& label, float cx, float cy, bool xlr = false, const string& id = "") {
        socket(xlr ? "out" : "trs", cx, cy, id);
        text(label, cx, cy + (xlr ? 17.f : 11.5f), xlr || label.starts_with("C / ROOM") ? 26.f : 17.5f,
             t.legend);
    };
    for (int i = 0; i < pairs; ++i) {
        const float bay = lineWidth / pairs, center = x + (i + .5f) * bay;
        text("SUB " + groupPair(i), center, 6, bay - 4, 3.2f);
        port(num(2 * i + 1) + " L", center - bay * .218f, 19, false, "sub" + s.groups[i] + ".l");
        port(num(2 * i + 2) + " R", center + bay * .218f, 19, false, "sub" + s.groups[i] + ".r");
    }
    line(x + lineWidth / 2, 36, lineWidth - 6);
    for (int i = 0; i <= s.aux; ++i) {
        float cx = x + (i + .5f) * lineWidth / (s.aux + 1);
        port(i == s.aux ? "FX" : "AUX " + num(i + 1), cx, 51, false,
             i == s.aux ? string("fx.out") : auxName(i) + ".out");
    }
    for (int i = 0; i < 2; ++i) {
        float cx = x + lineWidth + (i + .5f) * mainWidth / 2;
        port(i ? "MAIN R" : "MAIN L", cx, 18, true, i ? "main.r" : "main.l");
        port(i ? "C / ROOM R" : "C / ROOM L", cx, 51, false, i ? "room.r" : "room.l");
    }
    line(mid, t.jacks - 8, w - 6);
    float graphic = x + .26f * w;
    const float masterTop = gain - padRow;
    text("STEREO GRAPHIC EQ", graphic, masterTop - 6, w * .43f, 3.6f);
    for (int j = 0; j < int(s.bands.size()); ++j) {
        float xx = x + w * (.081f + .363f * j / float(s.bands.size() - 1));
        int hz = s.bands[j];
        string label = hz >= 1000 ? num(hz / 1000) + "k" : num(hz);
        add(Part::Slider, xx, masterTop + 27, geqSlotWidth + 1, 41, "geq" + num(j), label, "", .5f, .5f);
        text(label, xx, masterTop + 56, 9, 2.55f);
    }
    for (int i : {-1, 0, 1})
        text(i == 0 ? "0" : i < 0 ? "+15" : "–15", x + w * .031f, masterTop + 27 + i * 20.5f, 9, 2.4f);
    key("bypass", "BYPASS", x + .14f * w, masterTop + 69, 15);
    const float routeX = x + .303f * w;
    key("geq.main", "ROUTE", routeX, masterTop + 69, 15, 1, 1);
    for (bool in : {true, false}) {
        const float cy = masterTop + (in ? 65.5f : 72.5f);
        add(Part::Symbol, routeX + 15, cy, 8, 5, in ? "switch.in" : "switch.out", "");
        text(in ? "MAIN" : "AUX 1/2", routeX + 27, cy, 15, 2.85f);
    }
    const float monitorX = x + .744f * w;
    add(Part::Meter, monitorX, masterTop + 38, std::min(w * .43f, 82.f), 95, "meter", "");
    const float meterBottom = l.items.back().box.y + l.items.back().box.h;
    const float module = std::max(meterBottom + 10.f, sends - 91.f - padRow);
    const float holdY = (meterBottom + module) * .5f;
    key("meter.hold", "", monitorX - 18.f, holdY);
    text("Hold peaks (3 sec)", monitorX + 7.f, holdY, 35.f, 3.65f);
    // One painted effects panel. Its directory grows horizontally with the program count.
    const float panelBottom = sends - 20;
    l.processor = {x + 3, module, w - 6, panelBottom - module};
    const float panelH = l.processor.h;
    const float split = x + processorWidth;
    l.directory = {split, module, l.processor.x + l.processor.w - split, panelH};
    const float directoryWidth = l.directory.w - 2;
    const float columnWidth = directoryWidth / columns;
    const float fxCenter = x + processorWidth * .55f - t.fxShift;
    auto rule = [&](float cx, float cy, float width, float height, const string& skin) {
        add(Part::Line, cx, cy, width, height, "", "", skin);
    };
    auto title = [&](const string& name, float cx, float width, float gap) {
        add(Part::Text, cx, module + 7, gap, 4.15f, "", name, "fxInk");
        for (int side : {-1, 1})
            rule(cx + side * (width + gap) / 4, module + 7, (width - gap) / 2, .65f, "accent");
    };
    title("STEREO EFFECTS", (x + 3 + split) / 2, processorWidth - 13, 41);
    title("PROGRAMS", split + directoryWidth / 2, directoryWidth - 8, 31);
    const float knobY = module + panelH * .575f;
    add(Part::Display, fxCenter, module + 22, 28, 18, "display", "");
    add(Part::Symbol, x + 15, module + 22, 9, 9, "fx.help", "?");
    l.fxHelp = l.items.back().box;
    knob("fx.select", "SELECT", "fx", fxCenter - t.fxSpacing / 2, knobY, 0);
    knob("fx.value", "VALUE", "pan", fxCenter + t.fxSpacing / 2, knobY, .5f, .5f);
    const float tapX = fxCenter + 30;
    key("fx.tap", "TAP", tapX, module + 22, 15);
    lamp("fx.beat", tapX, module + 14.25f, 4.5f);
    add(Part::Text, tapX, module + 29.6f, 19, t.legend, "", "TEMPO", "fxInk");
    const float credit = panelBottom - 8.3f;
    rule(x + 46.5f, credit - 6.3f, 75, .32f, "accent");
    add(Part::Text, x + 19.5f, credit, 21, 3.45f, "", "Effects by", "fxInk");
    add(Part::Symbol, x + 57, credit, 54, 6.75f, "fx.brand", "Kessler-Vogt Labs");
    const float listTop = module + 13, listHeight = panelH - 18;
    const float leading = std::min(9.f, listHeight / rows);
    for (int i = 0; i < programs; ++i) {
        const int column = i / rows;
        const float col = split + columnWidth * column;
        const float yy = listTop + leading * (i % rows + .5f);
        if (column && i % rows == 0)
            rule(col, listTop + listHeight / 2, .32f, listHeight, "accent");
        add(Part::Text, col + 6, yy, 7, 3.9f, "", (i < 9 ? "0" : "") + num(i + 1), "number");
        add(Part::Text, col + 10.5f + (columnWidth - 13) / 2, yy, columnWidth - 13, 3.85f, "",
            s.effects[i].name, "program");
    }

    // The short two-send version puts the monitor stations alongside each other.
    const float monitorLeft = l.w - monitorWidth;
    const float monitorCenter = monitorLeft + monitorWidth / 2;
    l.monitor = {monitorLeft, monitorTop, monitorWidth, monitorHeight};
    const float roomX = monitorLeft + 16 + t.monitorKeyOffset;
    const float phonesX = roomX + (stacked ? 0 : t.monitorSpacing);
    const float phonesY = monitorTop + monitorHeight - 16;
    const float roomY =
        stacked ? monitorTop + 6 + t.monitorKeySpacing + (monitorHeight - stackHeight) * .18f : phonesY;
    const float jackY = phonesY - t.phonesClearance;
    socket("trs", phonesX, jackY, "phones.jack");
    add(Part::Symbol, phonesX - 15, jackY, 9, 9, "headphones", "");
    knob("room", "CONTROL ROOM", "pan", roomX, roomY, .48f);
    knob("phones", "PHONES", "pan", phonesX, phonesY, .4f);
    const float switches = roomX - t.monitorKeyOffset;
    key("room.mute", "MUTE", switches, roomY - t.monitorKeySpacing);
    lamp("room.mute", switches - 9.65f, roomY - t.monitorKeySpacing, 4.1f);
    key("room.dim", "DIM", switches, roomY);
    key("room.mono", "MONO", switches, roomY + t.monitorKeySpacing);
    key("phones.mono", "MONO", phonesX - t.monitorKeyOffset, phonesY);
    rule(monitorLeft, sends - 18 + (bandTop - sends + 18) / 2, .48f, bandTop - sends + 18, "divider");
    if (stacked)
        line(monitorCenter, (roomY + 15.5f + jackY - 7.2f) / 2, monitorWidth - 9);
    const float mx = x + p, mw = monitorLeft - mx;
    line(mid, sends - 18, w - 6);
    text("FX RETURN", x + p / 2, sends - 14, p - 1, 2.8f);
    text("OUTPUT MASTERS", mx + mw / 2, sends - 14, mw - 4, 3.15f);
    text("MONITOR", monitorCenter, sends - 14, monitorWidth - 4, 3.4f);
    line(mid, sends - 11, w - 6);
    for (int i = 0; i <= s.aux; ++i) {
        float yy = sends + i * row;
        bool effect = i == s.aux;
        auto id = effect ? string("fx") : auxName(i);
        auto name = effect ? string("FX") : "AUX " + num(i + 1);
        string skin = effect ? "fx" : i < 2 ? "aux" : "forest";
        if (!effect)
            knob("return." + id, name, skin, x + p / 2, yy, 0);
        else
            line(x + p / 2, yy, p * .5f);
        if (i)
            line(x + (p + mw) / 2, yy - row * .5f, p + mw - 6);
        text(name, mx + .105f * mw, yy, mw * .19f, 3.45f);
        knob(id + ".level", "", skin, mx + .328f * mw, yy, sendUnity, sendUnity);
        key(id + ".mute", "MUTE", mx + .592f * mw, yy, 15);
        lamp(id + ".mute", mx + .721f * mw, yy, 4.5f);
        key(id + ".afl", "AFL", mx + .884f * mw, yy);
    }
    line(mid, bandTop, w - 6);
    const float logoWidth = .87f * std::min({w - 18, 176.f, bandHeight * 6.f});
    add(Part::Symbol, mid, bandTop + bandHeight * .5f, logoWidth, logoWidth / 12, "wordmark", boardName);
    line(mid, mute - 8, w - 6);
    return l;
}
} // namespace lab
