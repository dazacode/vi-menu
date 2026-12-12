// VI Menu: a mod menu for GTA VI, as a ScriptHook VI plugin (Keystone mod dazacode.vi-menu).
//
// F4 opens and closes it. Arrow keys or numpad 8/2 move, left/right (4/6) change a value,
// Enter (5) selects, Backspace (0) goes back.
//
// Only game commands the ScriptHook VI native table marks as checked for build 1.0.2.1 are used,
// called by name. The menu holds no game addresses.

#include <shvi/shvi.hpp>
#include <shvi/ui.hpp>
#include <shvi/vi_ui.hpp>
#include <shvi/natives_vi.hpp>

#include <cstdio>
#include <iterator>

namespace {

namespace N = shvi::natives;
using shvi::api;

shvi::ui::InputQueue g_input;
const shvi_entity_ref kNone{0, 0};

void Notify(const char* text) {
    if (SHVI_API_HAS(api(), notify)) api()->notify(text, 0);
    char line[256];
    std::snprintf(line, sizeof line, "vi-menu: %s", text);
    api()->log(line);
}

bool Valid(shvi_entity_ref e) { return e.lo || e.hi; }

// SET_ENTITY_COORDS with the first flag true: false ends the ped's tasks on each call, and that faulted
// when repeated (ScriptHook VI's notes).
void MoveTo(shvi_entity_ref e, N::Vec3 p) { N::ENTITY::SET_ENTITY_COORDS(e, p, true, false, false, false, -1.0f); }

struct Weather {
    const char* name;
    std::uint32_t hash;
};
// joaat names the game's own scripts pass to SET_WEATHER_TYPE.
const Weather kWeather[] = {{"Sunny", 0x614A1F91u}, {"Overcast", 0xBB898D2Du}, {"Fog", 0xD61BDE01u},
                            {"Thunderstorm", 0x7C1C4A13u}, {"Hurricane", 0x320D0951u}};
void SetWeather(std::uint32_t h) { N::MISC::SET_WEATHER_TYPE(h, true, true, false, 0.0f, false, true); }

struct State {
    // player
    bool god = false, neverWanted = false, autoHeal = false;
    bool godWas = false, neverWantedWas = false;
    // teleport
    N::Vec3 saved[3]{};
    bool hasSaved[3]{};
    float jump = 5.0f;
    // vehicle
    bool vehGod = false, vehGodWas = false;
    shvi_entity_ref vehGodRef{};
    // world
    int hour = 12;
    bool freezeTime = false;
    int weather = 0;
    bool holdWeather = false;
    // hud
    bool showCoords = false;
    int accent = 0;
};

void Every(State& s, shvi_entity_ref me) {
    // God mode: applied every frame while on (a mission or death can reset it); switched off once.
    if (s.god) N::ENTITY::SET_ENTITY_INVINCIBLE(me, true);
    else if (s.godWas) N::ENTITY::SET_ENTITY_INVINCIBLE(me, false);
    s.godWas = s.god;

    if (s.autoHeal) {
        int mx = N::ENTITY::GET_ENTITY_MAX_HEALTH(me, false);
        if (N::ENTITY::GET_ENTITY_HEALTH(me) < mx) N::ENTITY::SET_ENTITY_HEALTH(me, mx, kNone, false, false);
    }

    if (s.neverWanted) {
        N::PLAYER::SET_MAX_WANTED_LEVEL(0);
        if (N::PLAYER::GET_PLAYER_WANTED_LEVEL(me) > 0) N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me);
    } else if (s.neverWantedWas) {
        N::PLAYER::SET_MAX_WANTED_LEVEL(5);  // the story's normal maximum
    }
    s.neverWantedWas = s.neverWanted;

    if (s.vehGod) {
        shvi_entity_ref v = N::PLAYER::GET_PLAYERS_LAST_VEHICLE();
        if (Valid(v)) {
            N::ENTITY::SET_ENTITY_INVINCIBLE(v, true);
            s.vehGodRef = v;
        }
    } else if (s.vehGodWas && Valid(s.vehGodRef)) {
        N::ENTITY::SET_ENTITY_INVINCIBLE(s.vehGodRef, false);
    }
    s.vehGodWas = s.vehGod;

    if (s.freezeTime) N::CLOCK::SET_CLOCK_TIME(s.hour, 0, 0, false);
    if (s.holdWeather) SetWeather(kWeather[s.weather].hash);
}

void DrawCoords(shvi::vi::EngineBackend& backend, shvi_entity_ref me) {
    N::Vec3 p = N::ENTITY::GET_ENTITY_COORDS(me, true);
    char text[96];
    std::snprintf(text, sizeof text, "X %.1f   Y %.1f   Z %.1f   %02d:%02d", p.x, p.y, p.z, N::CLOCK::GET_CLOCK_HOURS(),
                  N::CLOCK::GET_CLOCK_MINUTES());
    shvi::ui::DrawCmd d;
    d.kind = shvi::ui::DrawCmd::Text;
    d.text = text;
    d.x = 0.01f;
    d.y = 0.96f;
    d.scale = 0.30f;
    d.color = {255, 255, 255, 230};
    backend.Draw(d);
}

void ScriptMain(void*) {
    using namespace shvi;
    State s;
    ui::Style style;
    const ui::Color accents[] = {{200, 40, 120, 235}, {20, 90, 160, 235}, {30, 130, 60, 235}, {40, 40, 40, 235}};
    style.header = accents[0];

    ui::Menu menu("VI MENU");
    ui::Page& player = menu.AddPage("PLAYER");
    ui::Page& teleport = menu.AddPage("TELEPORT");
    ui::Page& vehicle = menu.AddPage("VEHICLE");
    ui::Page& world = menu.AddPage("WORLD");
    ui::Page& settings = menu.AddPage("SETTINGS");

    menu.Root()
        .Submenu("Player", player)
        .Submenu("Teleport", teleport)
        .Submenu("Vehicle", vehicle)
        .Submenu("World", world)
        .Submenu("Settings", settings);

    player.Toggle("God mode", &s.god)
        .Toggle("Auto heal", &s.autoHeal)
        .Button("Heal now",
                [] {
                    shvi_entity_ref me = N::PLAYER::PLAYER_PED_ID();
                    N::ENTITY::SET_ENTITY_HEALTH(me, N::ENTITY::GET_ENTITY_MAX_HEALTH(me, false), kNone, false, false);
                    Notify("Healed");
                })
        .Toggle("Never wanted", &s.neverWanted)
        .Button("Clear wanted level", [] {
            N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(N::PLAYER::PLAYER_PED_ID());
            Notify("Wanted level cleared");
        });

    teleport.Float("Jump distance (m)", &s.jump, 1.0f, 50.0f, 1.0f, 0)
        .Button("Jump forward",
                [&] {
                    shvi_entity_ref me = N::PLAYER::PLAYER_PED_ID();
                    MoveTo(me, N::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, N::Vec3{0, s.jump, 0, 0}));
                })
        .Button("Jump up", [&] {
            shvi_entity_ref me = N::PLAYER::PLAYER_PED_ID();
            N::Vec3 p = N::ENTITY::GET_ENTITY_COORDS(me, true);
            p.z += s.jump;
            MoveTo(me, p);
        });
    for (int i = 0; i < 3; i++) {
        char save[32], go[32];
        std::snprintf(save, sizeof save, "Save spot %d", i + 1);
        std::snprintf(go, sizeof go, "Go to spot %d", i + 1);
        teleport
            .Button(save,
                    [&s, i] {
                        s.saved[i] = N::ENTITY::GET_ENTITY_COORDS(N::PLAYER::PLAYER_PED_ID(), true);
                        s.hasSaved[i] = true;
                        char t[64];
                        std::snprintf(t, sizeof t, "Spot %d saved", i + 1);
                        Notify(t);
                    })
            .Button(go, [&s, i] {
                if (!s.hasSaved[i]) {
                    Notify("Nothing saved in that spot yet");
                    return;
                }
                MoveTo(N::PLAYER::PLAYER_PED_ID(), s.saved[i]);
            });
    }

    vehicle
        .Button("Bring my last vehicle",
                [] {
                    shvi_entity_ref me = N::PLAYER::PLAYER_PED_ID();
                    shvi_entity_ref v = N::PLAYER::GET_PLAYERS_LAST_VEHICLE();
                    if (!Valid(v)) {
                        Notify("No last vehicle");
                        return;
                    }
                    MoveTo(v, N::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, N::Vec3{3.0f, 2.0f, 0, 0}));
                    Notify("Vehicle brought to you");
                })
        .Toggle("Vehicle god mode", &s.vehGod);

    std::vector<std::string> weathers;
    for (const auto& w : kWeather) weathers.push_back(w.name);
    world.Int("Hour", &s.hour, 0, 23, 1, [&] { N::CLOCK::SET_CLOCK_TIME(s.hour, 0, 0, false); })
        .Toggle("Freeze time", &s.freezeTime)
        .Choice("Weather", &s.weather, weathers, [&] { SetWeather(kWeather[s.weather].hash); })
        .Toggle("Hold weather", &s.holdWeather);

    settings.Toggle("Show coordinates", &s.showCoords)
        .Choice("Colour", &s.accent, {"Pink", "Blue", "Green", "Black"}, [&] { style.header = accents[s.accent]; })
        .Int("Visible rows", &style.maxVisible, 4, 16, 1)
        .Button("Close menu", [&] { menu.SetOpen(false); });

    vi::EngineBackend backend;
    Notify("VI Menu ready: F4 opens it");
    for (;;) {
        for (ui::Action a; (a = g_input.Pop()) != ui::Action::None;) menu.Handle(a);
        shvi_entity_ref me = N::PLAYER::PLAYER_PED_ID();
        if (Valid(me)) {
            Every(s, me);
            if (s.showCoords) DrawCoords(backend, me);
        }
        if (menu.IsOpen()) {
            vi::DisableMenuControls();
            if (SHVI_API_HAS(api(), input_block)) api()->input_block(SHVI_INPUT_BLOCK_KEYBOARD | SHVI_INPUT_BLOCK_PAD_NAV);
        }
        ui::Submit(backend, menu.Layout(style));
        wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* a) {
    if (!shvi_api_compatible(a)) return SHVI_E_ABI_MISMATCH;
    shvi::api() = a;
    int rc = a->keyboard_register(&shvi::ui::InputQueue::OnKey, &g_input);
    if (rc != SHVI_OK) return rc;
    return a->script_register(SHVI_THIS_MODULE, ScriptMain, nullptr);
}
