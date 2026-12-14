// VI Menu: a mod menu for GTA VI (Keystone mod dazacode.vi-menu).
// Copyright (C) 2026 dazacode
// Built on the trainer sample of ScriptHook VI (https://github.com/modpapi/scripthook-vi), (C) modpapi,
// GPL-3.0-or-later. src/trainer/ is its engine, unchanged; this file is the trainer's host glue with
// VI Menu's title, colours and file names.
//
// This program is free software: you can redistribute it and/or modify it under the terms of the GNU
// General Public License as published by the Free Software Foundation, either version 3 of the License,
// or (at your option) any later version. See LICENSE.
//
// F4 opens/closes. Arrow keys move, left/right change a value, Enter selects, Backspace goes back
// (the numpad works too). With no-clip on, W/S move along the camera.
//
// Files in the shvi folder (all optional):
//   vi-menu_cmd.txt      commands to run once (feature ids, "call NATIVE args", "wait ms"), then deleted:
//                        lets a person or an AI agent drive and test the menu from outside the game
//   vi-menu_autorun.txt  "<seconds> <feature id> [on|off|number]" steps from the moment the player exists
//   vi-menu_models.txt   models for the spawner;  vi-menu_names.txt  more model names
//
// Files VI Menu writes there for other programs (the VI Menu app for phone-kit reads them):
//   vi-menu_state.json   the menu as the game shows it: pages, sections, rows, values, what is usable;
//                        rewritten when it changes
//   vi-menu_models.json  the spawner's ped and vehicle models by group, written once

#include "trainer/trainer.hpp"
#include <shvi/platform.h>
#include <shvi/vi_ui.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

std::uint32_t NowMs() {
    using namespace std::chrono;
    return static_cast<std::uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

shvi::ui::InputQueue g_input;
std::atomic<int> g_forward{0}, g_back{0};

void OnKey(std::uint32_t vk, int isDown, void* user) {
    if (vk == 'W' || vk == shvi::ui::vk::Numpad9) g_forward = isDown ? 1 : 0;
    if (vk == 'S' || vk == shvi::ui::vk::Numpad3) g_back = isDown ? 1 : 0;
    shvi::ui::InputQueue::OnKey(vk, isDown, user);
}

// The lines of a text file without their '\n' (like std::getline), or false if it cannot be opened. stdio, not
// <fstream>: iostreams pull libc++'s whole locale machinery into the PS5 image, which must fit in the few MiB
// GTA VI leaves free.
bool ReadLines(const std::string& path, std::vector<std::string>& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string line;
    char buf[512];
    bool any = false;
    while (std::fgets(buf, sizeof(buf), f)) {
        line += buf;
        any = true;
        if (!line.empty() && line.back() == '\n') {
            line.pop_back();
            out.push_back(std::move(line));
            line.clear();
            any = false;
        }
    }
    if (any) out.push_back(std::move(line));
    std::fclose(f);
    return true;
}

// Unattended test: shvi\vi-menu_autorun.txt, one step per line: "<seconds> <feature id> [on|off|number]".
// Seconds count from the first frame in which the player ped exists. Each step and a status line every
// ten seconds go to shvi.log, so a run can be judged from the log alone.
struct AutoStep {
    float at = 0;
    std::string id, arg;
    bool done = false;
};
std::vector<AutoStep> LoadAutorun(const std::string& shviDir) {
    std::vector<AutoStep> steps;
    std::vector<std::string> lines;
    ReadLines(shviDir + "vi-menu_autorun.txt", lines);
    for (const std::string& line : lines) {
        if (line.empty() || line[0] == '#') continue;
        AutoStep st;
        char id[96] = {}, arg[64] = {};
        if (std::sscanf(line.c_str(), "%f %95s %63s", &st.at, id, arg) >= 2) {
            st.id = id;
            st.arg = arg;
            steps.push_back(st);
        }
    }
    return steps;
}

// One autorun or command step: a feature id with an optional value, or a settings pseudo step. Logs what it did.
void RunStep(trainer::Trainer& t, const std::string& id, const std::string& arg, const char* when) {
    char b[320];
    if (id == "settings.experimental") {
        t.settings.allowExperimental = arg != "off";
        t.Refresh();
        std::snprintf(b, sizeof(b), "trainer: %s experimental features %s", when, t.settings.allowExperimental ? "allowed" : "locked");
        shvi::api()->log(b);
        return;
    }
    if (id == "settings.pintask") { t.settings.pinTask = arg != "off"; return; }
    if (id == "settings.status") { t.settings.showStatus = arg != "off"; return; }
    if (id == "settings.reapply" && !arg.empty()) {
        t.settings.reapplyMs = std::clamp(std::atoi(arg.c_str()), 100, 5000);
        return;
    }
    if (id == "settings.logavailability") { t.LogAvailability(); return; }
    if (id == "settings.runblocked") {
        t.settings.runBlocked = arg != "off";
        t.Refresh();
        std::snprintf(b, sizeof(b), "trainer: %s blocked features %s", when, t.settings.runBlocked ? "allowed" : "off");
        shvi::api()->log(b);
        return;
    }
    // "spawn.ped cs_mandy", "spawn.ped 0xD7C0CDFF" (the name's joaat), "spawn.vehicle sultan", "spawn.object <name>"
    if (!arg.empty() && (id == "spawn.ped" || id == "spawn.vehicle" || id == "spawn.object")) {
        bool ok = t.SpawnNearby(id, arg);
        std::snprintf(b, sizeof(b), "trainer: %s %s %s -> %s", when, id.c_str(), arg.c_str(), ok ? "requested" : "refused");
        shvi::api()->log(b);
        return;
    }
    trainer::Feature* f = t.Find(id);
    if (!f) {
        std::snprintf(b, sizeof(b), "trainer: %s %s: no such feature", when, id.c_str());
        shvi::api()->log(b);
        return;
    }
    if (f->kind == trainer::Kind::Toggle) f->on = arg != "off";
    else if ((f->kind == trainer::Kind::Int || f->kind == trainer::Kind::Choice) && !arg.empty()) f->i = std::atoi(arg.c_str());
    else if (f->kind == trainer::Kind::Float && !arg.empty()) f->f = static_cast<float>(std::atof(arg.c_str()));
    bool ok = t.Activate(*f);
    std::snprintf(b, sizeof(b), "trainer: %s %s %s -> %s%s%s", when, id.c_str(), arg.c_str(), ok ? "called" : "refused",
                  f->available ? "" : " missing ", f->available ? "" : f->missing.c_str());
    shvi::api()->log(b);
}

// "call NAME arg..." in a command file: one native by name, for read-backs while testing a feature. Arguments:
// ped / veh (the player's ped or vehicle, two cells), nveh / nped (the nearest other vehicle or ped), last (the
// entity spawned last), i:N, u:HEX, f:X, b:0|1, h:NAME (the name's joaat), and vectors (two cells each): here (the
// player's position), ahead:D (D metres ahead of the player), v:X,Y,Z. Logs the first two return cells, and the
// result as a vector.
void CallNative(trainer::Trainer& t, const std::string& line) {
    char name[96] = {};
    int used = 0;
    if (std::sscanf(line.c_str(), "call %95s%n", name, &used) < 1) return;
    const shvi_api* a = shvi::api();
    std::uint64_t hash = shvi_engine_hash(name);
    char b[320];
    if (!a->native_exists || !a->native_exists(hash)) {
        std::snprintf(b, sizeof(b), "trainer: call %s: not bound", name);
        a->log(b);
        return;
    }
    // Every argument is worked out first: the tokens that look something up call natives themselves.
    std::vector<std::uint64_t> cells;
    auto pushRef = [&](const trainer::Ref& r) { cells.push_back(r.lo); cells.push_back(r.hi); };
    auto pushVec = [&](const trainer::Vec3& v) { cells.push_back(trainer::PackXY(v)); cells.push_back(shvi_f2u(v.z)); };
    const char* p = line.c_str() + used;
    for (char tok[64]; std::sscanf(p, "%63s%n", tok, &used) == 1; p += used) {
        std::string s = tok;
        const auto& c = t.Context();
        if (s == "ped") pushRef(c.ped);
        else if (s == "veh") pushRef(c.veh);
        else if (s == "nveh") pushRef(t.NearestEntity(SHVI_ENTITY_VEHICLE));
        else if (s == "nped") pushRef(t.NearestEntity(SHVI_ENTITY_PED));
        else if (s == "last") pushRef(t.LastSpawned());
        else if (s == "&buf") {  // a 32-byte scratch buffer that stays between calls, for out and in-out arguments
            static std::uint64_t buf[4];
            cells.push_back(shvi_p2u(buf));
        }
        else if (s == "&last" || s == "&nveh" || s == "&nped") {  // the address of a reference, as the DELETE_* natives take it
            static trainer::Ref held;
            held = s == "&last" ? t.LastSpawned() : t.NearestEntity(s == "&nveh" ? SHVI_ENTITY_VEHICLE : SHVI_ENTITY_PED);
            cells.push_back(shvi_p2u(&held));
        }
        else if (s == "here") pushVec(t.PlayerPosition(0.0f));
        else if (s.rfind("ahead:", 0) == 0) pushVec(t.PlayerPosition(static_cast<float>(std::atof(s.c_str() + 6))));
        else if (s.rfind("v:", 0) == 0) {
            float x = 0, y = 0, z = 0;
            std::sscanf(s.c_str() + 2, "%f,%f,%f", &x, &y, &z);
            pushVec(trainer::V(x, y, z));
        } else if (s.rfind("h:", 0) == 0) cells.push_back(trainer::HashName32(s.c_str() + 2));
        else if (s.rfind("i:", 0) == 0) cells.push_back(static_cast<std::uint64_t>(static_cast<std::int64_t>(std::atoll(s.c_str() + 2))));
        else if (s.rfind("u:", 0) == 0) cells.push_back(std::strtoull(s.c_str() + 2, nullptr, 16));
        else if (s.rfind("f:", 0) == 0) cells.push_back(shvi_f2u(static_cast<float>(std::atof(s.c_str() + 2))));
        else if (s.rfind("b:", 0) == 0) cells.push_back(std::atoi(s.c_str() + 2) ? 1 : 0);
    }
    a->native_init(hash);
    for (std::uint64_t v : cells) a->native_push64(v);
    const std::uint64_t* r = a->native_call();
    const trainer::Vec3 rv = shvi::nativedb::detail::ret<trainer::Vec3>(r);
    std::snprintf(b, sizeof(b), "trainer: call %s -> 0x%llX 0x%llX (float %.3f, int %d, vector %.2f %.2f %.2f)", line.c_str() + 5,
                  (unsigned long long)r[0], (unsigned long long)r[1], shvi_u2f(r[0]), static_cast<int>(static_cast<std::int32_t>(r[0])),
                  rv.x, rv.y, rv.z);
    a->log(b);
}

// ---- State for other programs ------------------------------------------------------------------------
void JsonString(std::string& o, std::string_view s) {
    o += '"';
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c == '\n') o += "\\n";
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += static_cast<char>(c);
    }
    o += '"';
}
void JsonNumber(std::string& o, double v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.6g", v);
    o += b;
}

// Writes the file only when its text changed, through a temporary file so a reader never sees half of it.
bool WriteIfChanged(const std::string& path, const std::string& text, std::string& last) {
    if (text == last) return false;
    std::string tmp = path + ".tmp";
    std::FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = std::fclose(f) == 0 && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0) return false;
    last = text;
    return true;
}

// The menu as BuildMenu lays it out: one page per category (sections and rows in menu order), then settings.
std::string StateJson(trainer::Trainer& t) {
    static const char* const kIds[] = {"player", "weapons", "vehicle", "spawn", "teleport", "time", "weather", "world", "misc"};
    static const char* const kTitles[] = {"Player", "Weapons", "Vehicle", "Spawn", "Teleport", "Time", "Weather", "World", "Misc"};
    static const char* const kKinds[] = {"action", "toggle", "int", "float", "choice"};
    std::string o = "{\"version\":1,\"pages\":[";
    for (int c = 0; c < static_cast<int>(trainer::Category::Count); ++c) {
        const auto cat = static_cast<trainer::Category>(c);
        int total = 0, usable = 0;
        for (auto& f : t.Features())
            if (f.cat == cat) { ++total; usable += t.Usable(f) ? 1 : 0; }
        if (c) o += ',';
        o += "{\"id\":"; JsonString(o, kIds[c]);
        o += ",\"title\":"; JsonString(o, kTitles[c]);
        o += ",\"usable\":" + std::to_string(usable) + ",\"total\":" + std::to_string(total) + ",\"rows\":[";
        bool first = true;
        for (const auto& entry : t.Ordered(cat)) {
            if (!first) o += ',';
            first = false;
            if (entry.first) { o += "{\"section\":"; JsonString(o, entry.first); o += "},"; }
            const trainer::Feature& f = *entry.second;
            o += "{\"id\":"; JsonString(o, f.id);
            o += ",\"label\":"; JsonString(o, f.label);
            o += ",\"kind\":"; JsonString(o, kKinds[static_cast<int>(f.kind)]);
            o += ",\"usable\":"; o += t.Usable(f) ? "true" : "false";
            const std::string tag = t.Tag(f), hint = t.Hint(f);
            if (!tag.empty()) { o += ",\"tag\":"; JsonString(o, tag); }
            if (!hint.empty()) { o += ",\"hint\":"; JsonString(o, hint); }
            switch (f.kind) {
                case trainer::Kind::Toggle: o += ",\"on\":"; o += f.on ? "true" : "false"; break;
                case trainer::Kind::Int:
                    o += ",\"value\":" + std::to_string(f.i) + ",\"min\":" + std::to_string(f.imin) +
                         ",\"max\":" + std::to_string(f.imax) + ",\"step\":" + std::to_string(f.istep);
                    break;
                case trainer::Kind::Float:
                    o += ",\"value\":"; JsonNumber(o, f.f); o += ",\"min\":"; JsonNumber(o, f.fmin);
                    o += ",\"max\":"; JsonNumber(o, f.fmax); o += ",\"step\":"; JsonNumber(o, f.fstep);
                    break;
                case trainer::Kind::Choice:
                    o += ",\"value\":" + std::to_string(f.i) + ",\"options\":[";
                    for (std::size_t i = 0; i < f.options.size(); ++i) { if (i) o += ','; JsonString(o, f.options[i]); }
                    o += ']';
                    break;
                default: break;
            }
            o += '}';
        }
        o += "]}";
    }
    o += "],\"settings\":{\"experimental\":";
    o += t.settings.allowExperimental ? "true" : "false";
    o += ",\"status\":"; o += t.settings.showStatus ? "true" : "false";
    o += ",\"reapplyMs\":" + std::to_string(t.settings.reapplyMs);
    o += "},\"spawn\":{\"ped\":";
    o += t.Find("spawn.ped") && t.Usable(*t.Find("spawn.ped")) ? "true" : "false";
    o += ",\"vehicle\":";
    o += t.Find("spawn.vehicle") && t.Usable(*t.Find("spawn.vehicle")) ? "true" : "false";
    o += "}}\n";
    return o;
}

// The spawner's model tables, grouped as the in-game "by name" pages group them.
template <std::size_t N>
void ModelsJson(std::string& o, const trainer::ModelName (&table)[N]) {
    std::vector<const trainer::ModelName*> rows;
    for (const auto& m : table) rows.push_back(&m);
    auto text = [](const trainer::ModelName* m) { return std::string_view(m->label ? m->label : m->name); };
    auto last = [](const trainer::ModelName* m) { return std::strcmp(m->group, "other") == 0; };
    std::sort(rows.begin(), rows.end(), [&](const trainer::ModelName* a, const trainer::ModelName* b) {
        if (last(a) != last(b)) return last(b);
        int g = std::strcmp(a->group, b->group);
        return g ? g < 0 : text(a) < text(b);
    });
    o += '[';
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (i) o += ',';
        o += "{\"name\":"; JsonString(o, rows[i]->name);
        if (rows[i]->label) { o += ",\"label\":"; JsonString(o, rows[i]->label); }
        o += ",\"group\":"; JsonString(o, rows[i]->group);
        o += '}';
    }
    o += ']';
}

// Commands for a test run: shvi\vi-menu_cmd.txt, one "<feature id> [on|off|number]" per line, read and deleted
// when it appears. "wait <ms>" pauses between lines; "call ..." calls a native (CallNative). Nothing happens while
// the file does not exist.
struct CommandFile {
    std::string path;
    std::vector<std::pair<std::string, std::string>> queue;
    std::uint32_t lastPoll = 0, resumeAt = 0;
    void Step(trainer::Trainer& t, std::uint32_t now) {
        if (queue.empty() && now - lastPoll > 150) {
            lastPoll = now;
            std::vector<std::string> lines;
            if (!ReadLines(path, lines)) return;
            for (std::string& line : lines) {
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                char id[96] = {}, arg[64] = {};
                if (line.rfind("call ", 0) == 0) queue.emplace_back("call", line);
                else if (std::sscanf(line.c_str(), "%95s %63s", id, arg) >= 1) queue.emplace_back(id, arg);
            }
            std::remove(path.c_str());
        }
        while (!queue.empty() && now >= resumeAt) {
            auto [id, arg] = queue.front();
            queue.erase(queue.begin());
            if (id == "wait") { resumeAt = now + static_cast<std::uint32_t>(std::atoi(arg.c_str())); return; }
            if (id == "call") { CallNative(t, arg); continue; }
            RunStep(t, id, arg, "cmd");
        }
    }
};

void ScriptMain(void*) {
    using namespace shvi;
    trainer::Trainer t;
    ui::Style style;
    style.maxVisible = 16;
    style.header = {200, 40, 120, 235};  // VI Menu pink
    style.accent = {255, 90, 170, 255};
    vi::EngineBackend backend;

    // The shvi folder, from this plugin's own path (<game>\shvi\plugins\trainer.asi, or /data/shvi/ on
    // PS5). Not from the process exe: under a host such as VIctory that is the host's exe, not the game's.
    std::string shviDir;
    {
        char dir[1024] = {};
        shvi_mod_data_dir(dir, sizeof(dir));
        shviDir = dir;
    }
    // Optional: shvi\vi-menu_names.txt, more model names (one per line) than the built-in ped and vehicle tables,
    // so those models are known by name and by joaat too. samples/trainer/trainer_names_objects.txt is such a list.
    {
        std::vector<std::string> names;
        ReadLines(shviDir + "vi-menu_names.txt", names);
        t.AddModelNames(names);
        if (!names.empty()) {
            char b[96];
            std::snprintf(b, sizeof(b), "trainer: %zu extra model name(s) from vi-menu_names.txt", t.Names().ExtraCount());
            api()->log(b);
        }
    }
    // Optional model list for the spawner: shvi\vi-menu_models.txt, one model per line: a name, the joaat of a
    // known name, the 64-bit key, or "name  0xKEY".
    {
        std::vector<std::string> lines, models;
        ReadLines(shviDir + "vi-menu_models.txt", lines);
        for (std::string& line : lines) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
            if (!line.empty()) models.push_back(line);
        }
        t.SetModelList(models);
        t.SetModelFile(shviDir + "vi-menu_models.txt");
    }

    std::vector<AutoStep> autorun = LoadAutorun(shviDir);
    CommandFile commands;
    commands.path = shviDir + "vi-menu_cmd.txt";
    const std::string statePath = shviDir + "vi-menu_state.json";
    std::string lastState, lastModels;
    std::uint32_t lastStateCheck = 0;
    {
        std::string models = "{\"version\":1,\"ped\":";
        ModelsJson(models, trainer::kPedModels);
        models += ",\"vehicle\":";
        ModelsJson(models, trainer::kVehicleModels);
        models += "}\n";
        WriteIfChanged(shviDir + "vi-menu_models.json", models, lastModels);
    }
    std::uint32_t worldSince = 0, lastStatusLog = 0;
    if (!autorun.empty()) {
        char b[96];
        std::snprintf(b, sizeof(b), "trainer: autorun with %zu step(s)", autorun.size());
        api()->log(b);
    }

    auto menu = std::make_unique<ui::Menu>("VI MENU");
    std::uint32_t lastRefresh = 0;
    bool built = false, lastExperimental = t.settings.allowExperimental;
    int lastUsable = -1, keyLog = 0;

    api()->log("vi-menu: started, F4 opens the menu");
    if (SHVI_API_HAS(api(), notify)) api()->notify("VI Menu ready: F4 opens it", 0);
    for (;;) {
        // The host binds its native table once the game is ready; look again every two seconds and
        // rebuild the menu when what is usable changed.
        std::uint32_t now = NowMs();
        if (!built || now - lastRefresh > 2000 || lastExperimental != t.settings.allowExperimental) {
            lastRefresh = now;
            t.Refresh();
            int usable = 0;
            for (auto& f : t.Features()) usable += t.Usable(f) ? 1 : 0;
            if (!built || usable != lastUsable || lastExperimental != t.settings.allowExperimental) {
                bool wasOpen = built && menu->IsOpen();
                std::vector<int> path = built ? menu->Path() : std::vector<int>{};
                menu = std::make_unique<ui::Menu>("VI MENU");
                t.BuildMenu(*menu);
                menu->RestorePath(path);
                menu->SetOpen(wasOpen);
                if (usable != lastUsable) t.LogAvailability();
                lastUsable = usable;
                lastExperimental = t.settings.allowExperimental;
                built = true;
            }
        }

        t.SetNoclipInput(static_cast<float>(g_forward.load() - g_back.load()));
        t.Tick();

        if (!autorun.empty() && trainer::Valid(t.Context().ped)) {
            if (!worldSince) {
                worldSince = now;
                api()->log("trainer: autorun clock started (player ped exists)");
            }
            float secs = (now - worldSince) / 1000.0f;
            if (now - lastStatusLog > 10000) {
                lastStatusLog = now;
                api()->log(("trainer: status " + t.Status()).c_str());
            }
            for (auto& st : autorun) {
                if (st.done || secs < st.at) continue;
                st.done = true;
                char when[32];
                std::snprintf(when, sizeof(when), "autorun t=%.0fs", secs);
                RunStep(t, st.id, st.arg, when);
            }
        }
        if (trainer::Valid(t.Context().ped)) commands.Step(t, now);
        if (built && now - lastStateCheck > 250) {
            lastStateCheck = now;
            WriteIfChanged(statePath, StateJson(t), lastState);
        }

        for (ui::Action a; (a = g_input.Pop()) != ui::Action::None;) {
            menu->Handle(a);
            if (keyLog < 60) {  // the first key actions of a session, so a run shows the menu works from the keyboard
                ++keyLog;
                static const char* const kNames[] = {"none", "open", "up", "down", "left", "right", "select", "back"};
                const auto& items = menu->Current().Items();
                int cur = menu->Cursor();
                char b[256];
                std::snprintf(b, sizeof(b), "trainer: key %s -> menu %s, page '%s', item %d of %zu '%s'", kNames[static_cast<int>(a)],
                              menu->IsOpen() ? "open" : "closed", menu->Current().Title().c_str(), cur, items.size(),
                              cur >= 0 && cur < static_cast<int>(items.size()) ? items[static_cast<std::size_t>(cur)].label.c_str() : "");
                api()->log(b);
            }
        }
        if (menu->IsOpen()) {  // keep the menu keys and the pad's d-pad/A/B from the game too
            vi::DisableMenuControls();
            shvi::input_block(SHVI_INPUT_BLOCK_KEYBOARD | SHVI_INPUT_BLOCK_PAD_NAV);
        }

        if ((t.settings.showStatus || t.HasNotice()) && !t.Status().empty()) {  // a small dark pill at the top left
            ui::DrawCmd bg, d;
            d.kind = ui::DrawCmd::Text;
            d.text = t.Status();
            d.scale = 0.25f;
            d.font = ui::font::Bold;
            d.color = {235, 235, 240, 255};
            const float padX = 0.006f, h = 0.026f;
            bg.kind = ui::DrawCmd::Rect;
            bg.x = 0.008f;
            bg.y = 0.010f;
            bg.w = ui::TextWidth(d.text, d.scale, d.font, style) + 2 * padX;
            bg.h = h;
            bg.color = {0, 0, 0, 170};
            d.x = bg.x + padX;
            d.y = bg.y + (h - d.scale * style.textHeight) * 0.5f;
            ui::DrawCmd edge = bg;
            edge.w = 0.0018f;
            edge.color = style.accent;
            backend.Draw(bg);
            backend.Draw(edge);
            backend.Draw(d);
        }
        ui::Submit(backend, menu->Layout(style));
        wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* a) {
    if (!shvi_api_compatible(a)) return SHVI_E_ABI_MISMATCH;
    shvi::api() = a;
    int rc = a->keyboard_register(&OnKey, &g_input);
    if (rc != SHVI_OK) return rc;
    return a->script_register(SHVI_THIS_MODULE, ScriptMain, nullptr);
}
