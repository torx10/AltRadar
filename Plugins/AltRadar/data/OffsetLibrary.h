#pragma once

// The offset library: the PoE2 1.0 offsets an overlay framework reads (game states, the area,
// entities and their components, the camera, UI elements, inventories, game files), as the open
// projects GameHelper2 (Gordin/GameHelper2, GameOffsets) and imkk000/poe2-offsets publish them,
// side by side. A reference for building or checking a reader; nothing here reads the game.
// Rows the offset finder checks in game name its target (data/OffsetFinder.h), so the Diagnostics
// table can show what was found next to them.
//
// shortcut: copied by hand from both projects' 12 Dec 2026 commits, GameHelper2's brought up to its
// 1.0.1 commit (179a0a0, 24 Dec 2026: only the area level moved here); refresh after a game patch
// (or generate from GameHelper2's FieldOffset attributes) once both sources have re-anchored.

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>
#include <string_view>

namespace RadarData::OffsetLibrary {

/// One field: the object it is in, what it holds, and where each source puts it. An offset is
/// hex from the object's start ("0x5C8"), or pointer hops ("0x328 -> 0x190"); nullptr: that source
/// does not say. `finder`: the offset finder target or pointer path that checks it in game,
/// nullptr: none.
struct Field {
    const char* object;
    const char* field;
    const char* type;
    const char* gameHelper2;
    const char* imkk000;
    const char* finder;
    const char* note;
};

inline constexpr Field kFields[] = {
    // How a reader finds the roots. Patterns are GameHelper2's (StaticOffsetsPatterns.cs); RVAs
    // are imkk000's and hold for one game build only.
    {"Statics", "Game states", "pointer", "pattern \"Game States\"", nullptr, nullptr, "The root of everything below"},
    {"Statics", "File root (loaded files)", "pointer", "pattern \"File Root\"", "RVA 0x462B098", nullptr, nullptr},
    {"Statics", "Area change counter", "u32", "pattern \"AreaChangeCounter\"", "RVA 0x3926FE8", nullptr, "Goes up on each area change"},
    {"Statics", "Terrain rotation selector", "u8[]", "pattern \"Terrain Rotation Selector\"", nullptr, nullptr, nullptr},
    {"Statics", "Terrain rotator helper", "u8[]", "pattern \"Terrain Rotator Helper\"", nullptr, nullptr, nullptr},
    {"Statics", "Game cull size", "i32", "pattern \"GameCullSize\"", nullptr, nullptr, "Hidden screen edge, for world-to-screen"},

    {"GameState", "Current state", "vector", "0x10", nullptr, nullptr, "Top of a stack of state pointers"},
    {"GameState", "States", "(ptr, ptr)[13]", "0x50", nullptr, nullptr, "Indexed by state type, 0x10 each"},
    {"GameState", "AreaLoadingState", "pointer", "0x50", nullptr, nullptr, "State 0"},
    {"GameState", "InGameState", "pointer", "0x90", "0x90", nullptr, "State 4"},

    {"InGameState", "AreaInstance", "pointer", "0x290", "0x290", nullptr, nullptr},
    {"InGameState", "Mouse-over host", "pointer", "0x2F0", nullptr, nullptr, "-> 0x3F0 -> 0xA8 is the hovered entity"},
    {"InGameState", "Input state", "pointer", "0x300", nullptr, nullptr, "-> 0x290 (u8) keyboard or controller"},
    {"InGameState", "UI root", "pointer", "0x308", "0x308", nullptr, "GameHelper2 calls it GameUi"},
    {"InGameState", "WorldData", "pointer", "0x328", "0x328", nullptr, "imkk000 reads the camera from it"},
    {"InGameState", "World-to-screen matrix", "matrix", "0x328 -> 0x190", "0x328 -> 0x1A0", "path.camera", "They differ; the offset finder checks which holds the SDK's matrix"},
    {"InGameState", "Atlas state", "pointer", nullptr, "0x350", nullptr, nullptr},

    {"AreaLoadingState", "Is loading", "i32", "0x770", nullptr, nullptr, nullptr},
    {"AreaLoadingState", "Loading screen time", "u32", "0xF30", nullptr, nullptr, "Milliseconds, total"},
    {"AreaLoadingState", "Area details", "pointer", "0xFB0", nullptr, nullptr, "A WorldAreas row"},

    {"WorldData", "Area details", "pointer", "0x98 -> 0xA8", nullptr, nullptr, "A WorldAreas row"},
    {"WorldData", "Camera", "struct", "0x98", nullptr, nullptr, "Inline"},
    {"Camera", "Width", "i32", "0x8", nullptr, nullptr, "From the camera's start (WorldData + 0x98)"},
    {"Camera", "Height", "i32", "0xC", nullptr, nullptr, nullptr},
    {"Camera", "Position", "vec3", "0xF0", nullptr, nullptr, nullptr},
    {"Camera", "Far plane", "f32", "0x1C4", nullptr, nullptr, nullptr},

    {"AreaInstance", "Area level", "u8", "0xD0", "0xCC", "area.level", "0xCC before 1.0.1"},
    {"AreaInstance", "Area info", "pointer", nullptr, "0xA8", nullptr, "-> 0x0 the area code, then its name (UTF-16)"},
    {"AreaInstance", "Content tags", "vector", "0x110", nullptr, nullptr, nullptr},
    {"AreaInstance", "Area hash", "u32", "0x12C", "0x114", "area.hash", "imkk000's may predate 1.0"},
    {"AreaInstance", "Area stats", "vector", "0x148", nullptr, nullptr, "(stat id, value) i32 pairs"},
    {"AreaInstance", "Map mods", "vector", "0x168", nullptr, nullptr, nullptr},
    {"AreaInstance", "Generation seed", "u32", "0x4CC", nullptr, nullptr, nullptr},
    {"AreaInstance", "Graph regions", "vector", "0x4D8", nullptr, nullptr, "0x98-byte records"},
    {"AreaInstance", "Environments", "vector", "0x508", nullptr, nullptr, "Key (u16) at +0x10"},
    {"AreaInstance", "Server data", "pointer", "0x5C8", "0x5C8", nullptr, "PlayerInfo's first field; the quest log reader proves it"},
    {"AreaInstance", "Local player", "pointer", "0x5E8", "0x5E8", "area.player", "PlayerInfo + 0x20"},
    {"AreaInstance", "Awake entities", "map", "0x750", "0x750", nullptr, "std::map: head, then size at +0x8"},
    {"AreaInstance", "Sleeping entities", "map", "0x760", "0x760", nullptr, nullptr},
    {"AreaInstance", "Terrain", "struct", "0x940", nullptr, nullptr, "Inline; the rows below are from the AreaInstance"},
    {"AreaInstance", "Terrain tiles (x, y)", "(i64, i64)", "0x958", nullptr, nullptr, nullptr},
    {"AreaInstance", "Terrain tile details", "vector", "0x968", nullptr, nullptr, nullptr},
    {"AreaInstance", "Terrain size", "(i32, i32)", "0x9CC", "0x9C8", nullptr, "GameHelper2's is the tile count again; imkk000 reads width, height"},
    {"AreaInstance", "Walkable grid", "vector", "0xA10", "0xA10", nullptr, nullptr},
    {"AreaInstance", "Landscape grid", "vector", "0xA28", "0xA28", nullptr, nullptr},
    {"AreaInstance", "Terrain layer 2", "vector", nullptr, "0xA40", nullptr, nullptr},
    {"AreaInstance", "Terrain layer 3", "vector", nullptr, "0xA58", nullptr, nullptr},
    {"AreaInstance", "Grid bytes per row", "i32", "0xA70", "0xA70", nullptr, nullptr},
    {"AreaInstance", "Tile height multiplier", "i16", "0xA74", nullptr, nullptr, nullptr},

    {"Entity map node", "Entity id", "u32", "0x20", "0x20", nullptr, "Key"},
    {"Entity map node", "Entity", "pointer", "0x28", "0x28", nullptr, "Value"},
    {"Entity map node", "Is nil", "u8", "0x19", "0x19", nullptr, "The end of the tree"},

    {"Entity", "Details", "pointer", "0x08", "0x08", "entity.details", nullptr},
    {"Entity", "Components", "vector", "0x10", "0x10", nullptr, "Component pointers, in the lookup's order"},
    {"Entity", "Area instance", "pointer", "0x70", nullptr, nullptr, nullptr},
    {"Entity", "Id", "u32", "0x88", nullptr, "entity.id", "imkk000 treats ids from 0x40000000 as client-side"},
    {"Entity", "Is valid", "u8", "0x8C", "0x84", nullptr, "GameHelper2: 0x0C valid, 0x03 not; imkk000 tests bit 0"},
    {"Entity details", "Path", "wstring", "0x08", "0x08", nullptr, "Metadata/..."},
    {"Entity details", "Component lookup", "pointer", "0x28", "0x28", nullptr, nullptr},
    {"Component lookup", "Names and indexes", "vector", "0x28", "0x28", nullptr, "(name pointer, index) pairs, 0x10 each"},

    {"Component", "Owner entity", "pointer", "0x08", nullptr, "component.owner", "Every component starts with this header"},
    {"Actor", "Action flags", "i32", nullptr, "0x2A0", "actor.actionFlags", "0x40 dead, 0x02 using a skill"},
    {"Actor", "Stance", "u8", nullptr, "0x2BE", nullptr, nullptr},
    {"Actor", "Animation id", "i32", "0x8D0", nullptr, "actor.animation", nullptr},
    {"Actor", "Current target", "pointer", nullptr, "0x900", nullptr, nullptr},
    {"Actor", "Skill manager", "struct", nullptr, "0x9E0", nullptr, "Inline; skills vector at +0x148"},
    {"Actor", "Vaal souls", "vector", "0xA70", nullptr, nullptr, nullptr},
    {"Actor", "Active skills", "vector", "0xB28", nullptr, nullptr, nullptr},
    {"Actor", "Cooldowns", "vector", "0xB40", nullptr, nullptr, "0x48 each in imkk000"},
    {"Actor", "Deployed entities", "vector", "0xC48", nullptr, nullptr, "Minions, totems, mines"},
    {"AnimationController", "Animation id", "i32", nullptr, "0x190", nullptr, "A component of the animated entity; -1 none"},
    {"Animated", "Animated entity", "pointer", "0x280", "0x438", nullptr, "An entity with an AnimationController"},
    {"Animated", "Model", "pointer", "0x440", nullptr, nullptr, "-> 0x18 its file record"},
    {"Base", "Display name row", "pointer", "0x10", nullptr, nullptr, "-> 0x30 the name"},
    {"Base", "BaseItemTypes row", "pointer", "0x18", nullptr, nullptr, nullptr},
    {"Base", "Flags", "u8", nullptr, "0xC7", nullptr, "Bit 0x01 corrupted, 0x40 twice corrupted"},
    {"Buffs", "Status effects", "vector", "0x160", "0x160", nullptr, nullptr},
    {"Status effect", "Buff definition", "pointer", "0x08", "0x08", nullptr, "A BuffDefinitions row; name at +0x0"},
    {"Status effect", "Total time", "f32", "0x18", "0x18", nullptr, nullptr},
    {"Status effect", "Time left", "f32", "0x1C", "0x1C", nullptr, nullptr},
    {"Status effect", "Source entity id", "u32", "0x28", "0x28", nullptr, nullptr},
    {"Status effect", "Charges", "i16", "0x40", "0x40", nullptr, nullptr},
    {"Status effect", "Flask slot", "i16", "0x42", nullptr, nullptr, nullptr},
    {"Charges", "Current", "i32", "0x18", "0x18", "charges.current", nullptr},
    {"Charges", "Per use", "i32", "0x10 -> 0x18", "0x10 -> 0x18", "charges.perUse", nullptr},
    {"Chest", "Opened", "u8", "0x168", "0x168", "chest.opened", nullptr},
    {"Chest", "Label visible", "u8", nullptr, "0x21", "chest.label", nullptr},
    {"Chest", "Label visible (chest data)", "u8", "0x160 -> 0x21", nullptr, "chest.labelData", nullptr},
    {"Chest", "Strongbox row", "pointer", "0x160 -> 0x50", nullptr, nullptr, nullptr},
    {"Life", "Life (vital)", "vital", "0x1B0", nullptr, nullptr, "Vital: reserved flat +0x10, % +0x14, regen +0x28, max +0x2C, current +0x30"},
    {"Life", "Life regeneration", "f32", "0x1D8", nullptr, "life.regen", nullptr},
    {"Life", "Maximum life", "i32", "0x1DC", "0x1DC", "life.max", nullptr},
    {"Life", "Life", "i32", "0x1E0", "0x1E0", "life.current", nullptr},
    {"Life", "Mana (vital)", "vital", "0x208", nullptr, nullptr, nullptr},
    {"Life", "Mana reserved", "i32", "0x218", nullptr, "mana.reservedFlat", nullptr},
    {"Life", "Mana reserved %", "i32", "0x21C", nullptr, "mana.reservedPercent", nullptr},
    {"Life", "Maximum mana", "i32", "0x234", "0x234", "mana.max", nullptr},
    {"Life", "Mana", "i32", "0x238", "0x238", "mana.current", nullptr},
    {"Life", "Energy shield (vital)", "vital", "0x248", nullptr, nullptr, nullptr},
    {"Life", "Maximum energy shield", "i32", "0x274", "0x274", "es.max", nullptr},
    {"Life", "Energy shield", "i32", "0x278", "0x278", "es.current", nullptr},
    {"Life", "Ward (vital)", "vital", "0x338", nullptr, nullptr, nullptr},
    {"Life", "Divinity (vital)", "vital", "0x388", nullptr, nullptr, nullptr},
    {"Life", "Spirit reservations", "vector", "0x3D0", "0x3D0", nullptr, "0x28 each: reserved +0x18, max +0x20"},
    {"MinimapIcon", "Completed", "u8", nullptr, "0x10", nullptr, nullptr},
    {"MinimapIcon", "Icon row", "pointer", nullptr, "0x20", "minimapIcon.row", nullptr},
    {"Mods", "Identified", "u8", nullptr, "0x90", "mods.identified", nullptr},
    {"Mods", "Sanctified", "u8", nullptr, "0x92", nullptr, nullptr},
    {"Mods", "Rarity", "i32", "0x94", "0x94", "mods.rarity", "0 normal, 1 magic, 2 rare, 3 unique"},
    {"Mods", "All mods", "struct", "0xA0", "0xA0", nullptr, "Mod arrays, 0x40 each: values vector +0x0, Mods row +0x28"},
    {"Mods", "Stats from mods", "vector", "0x148", "0x148", nullptr, "imkk000 calls it the implicit mods"},
    {"Mods", "Granted skills", "vector", nullptr, "0x210", nullptr, nullptr},
    {"Mods", "Item level", "i32", nullptr, "0x240", "mods.itemLevel", nullptr},
    {"Mods", "Required level", "i32", nullptr, "0x244", "mods.requiredLevel", nullptr},
    {"Mods", "Tier", "i32", nullptr, "0x248", nullptr, nullptr},
    {"Mods", "Mod list", "vector", nullptr, "0x3B8", nullptr, nullptr},
    {"ObjectMagicProperties", "Details", "struct", "0xB0", "0xB0", nullptr, "The Mods layout, 0xB0 later"},
    {"ObjectMagicProperties", "Rarity", "i32", "0x144", "0x144", "omp.rarity", nullptr},
    {"Player", "Name", "wstring", "0x1B0", "0x1B0", "player.name", nullptr},
    {"Player", "Experience", "u32", "0x1E0", "0x1E0", "player.xp", nullptr},
    {"Player", "Level", "u8", "0x20C", "0x20C", "player.level", nullptr},
    {"Player", "League state", "pointer", nullptr, "0x430", nullptr, nullptr},
    {"Player", "Gold", "i32", nullptr, "0x498 -> 0x1B0 -> 0x3C58", nullptr, nullptr},
    {"Positioned", "Reaction", "u8", "0x1E0", "0x1E0", "positioned.reaction", nullptr},
    {"Render", "Class name", "wstring", "0xA0", nullptr, nullptr, nullptr},
    {"Render", "Rotation", "f32", "0xC0", nullptr, nullptr, nullptr},
    {"Render", "World position", "vec3", "0x138", "0x138", "render.x", nullptr},
    {"Render", "Model bounds", "vec3", "0x144", nullptr, "render.boundsX", nullptr},
    {"Render", "Name", "wstring", nullptr, "0x160", nullptr, "Monster names; named flag at 0x1B9"},
    {"Render", "Bearing", "f32", nullptr, "0x188", nullptr, nullptr},
    {"Render", "Terrain height", "f32", "0x1B0", nullptr, "render.terrain", nullptr},
    {"RenderItem", "Art path", "pointer", "0x28", "0x28", nullptr, nullptr},
    {"Shrine", "Last used by", "i32", "0x20", nullptr, nullptr, "An entity id"},
    {"Shrine", "Used", "u8", "0x24", "0x24", "shrine.used", nullptr},
    {"Shrine", "Shrines row", "pointer", "0x30", nullptr, nullptr, nullptr},
    {"Stack", "Count", "i32", "0x18", "0x18", "stack.count", nullptr},
    {"Stack", "Maximum", "i32", "0x10 -> 0x28", nullptr, "stack.max", nullptr},
    {"StateMachine", "States", "pointer", "0x158", nullptr, "stateMachine.states", nullptr},
    {"StateMachine", "State values", "vector", "0x160", "0x160", nullptr, nullptr},
    {"StateMachine", "Timers", "vector", nullptr, "0x178", nullptr, nullptr},
    {"Stats", "Stats from items", "pointer", "0x160", "0x160", nullptr, "-> 0xF8 the (stat, value) vector"},
    {"Stats", "Weapon set", "i32", "0x168", nullptr, "stats.weaponSet", nullptr},
    {"Stats", "Shapeshift form", "pointer", "0x170", nullptr, nullptr, "0 when not shapeshifted"},
    {"Stats", "Stats from buffs", "pointer", "0x1C8", "0x198", nullptr, "imkk000 has base resistances at 0x1C8"},
    {"Targetable", "Targetable", "u8", "0x69", "0x69", "targetable.targetable", nullptr},
    {"Targetable", "Highlightable", "u8", "0x6A", "0x6A", "targetable.highlightable", nullptr},
    {"Targetable", "Targeted by you", "u8", "0x6B", "0x6B", "targetable.targeted", nullptr},
    {"Targetable", "Meets quest state", "u8", "0x6E", nullptr, "targetable.questState", nullptr},
    {"Targetable", "Hidden from you", "u8", "0x73", "0x71", "targetable.hidden", nullptr},
    {"Transitionable", "State", "i16", "0x120", "0x120", "transitionable.state", nullptr},
    {"TriggerableBlockage", "Blocked", "u8", "0x30", "0x30", "blockage.blocked", nullptr},
    {"WorldItem", "Item entity", "pointer", "0x28", "0x28", nullptr, nullptr},

    {"UI element", "Self", "pointer", "0x08", "0x08", nullptr, "Points back at the element"},
    {"UI element", "Children", "vector", "0x10", "0x10", nullptr, nullptr},
    {"UI element", "Name", "wstring", nullptr, "0x98", nullptr, "imkk000 reads it on its controls"},
    {"UI element", "Parent", "pointer", "0xB8", "0xB8", nullptr, nullptr},
    {"UI element", "Position", "vec2", "0x100", "0x100", nullptr, "Relative to the parent"},
    {"UI element", "Position modifier", "vec2", "0x108", nullptr, nullptr, nullptr},
    {"UI element", "Scale", "f32", "0x118", nullptr, nullptr, nullptr},
    {"UI element", "String id", "wstring", "0x128", nullptr, nullptr, nullptr},
    {"UI element", "Flags", "u32", "0x168", "0x168", nullptr, "Bit 0x0B visible, 0x0A position modified"},
    {"UI element", "Scale index", "u8", "0x172", nullptr, nullptr, nullptr},
    {"UI element", "Size", "vec2", "0x270", "0x270", nullptr, "Unscaled"},
    {"UI element", "Background colour", "u32", "0x28C", nullptr, nullptr, nullptr},
    {"UI element", "Text", "wstring", nullptr, "0x3E0", nullptr, "Encoded (imkk000 decodes it)"},
    {"Map element", "Shift", "vec2", "0x350", "0x350", nullptr, nullptr},
    {"Map element", "Default shift", "vec2", "0x358", "0x358", nullptr, nullptr},
    {"Map element", "Zoom", "f32", "0x394", "0x394", nullptr, nullptr},

    {"UI root", "Chat", "pointer", "0x668", nullptr, nullptr, nullptr},
    {"UI root", "Left panel", "pointer", "0x710", nullptr, nullptr, nullptr},
    {"UI root", "Right panel", "pointer", "0x718", nullptr, nullptr, nullptr},
    {"UI root", "Passive tree", "pointer", "0x770", nullptr, nullptr, "-> 0x5B0 the node elements"},
    {"UI root", "Atlas skills", "pointer", "0x778", nullptr, nullptr, nullptr},
    {"UI root", "Gemcutting", "pointer", "0x7B0", nullptr, nullptr, nullptr},
    {"UI root", "Support gemcutting", "pointer", "0x7B8", nullptr, nullptr, nullptr},
    {"UI root", "World map", "pointer", "0x7C8", nullptr, nullptr, nullptr},
    {"UI root", "Map parent", "pointer", "0x808", "0x808", nullptr, nullptr},
    {"UI root", "Hover host", "pointer", nullptr, "0x818", nullptr, "Its tracker is inline at +0x5C8; tracker + 0x48 the hovered entity"},
    {"UI root", "Trial of the Sekhemas map", "pointer", "0x988", nullptr, nullptr, nullptr},
    {"UI root", "Controller map parent", "pointer", "0xB88", nullptr, nullptr, nullptr},
    {"Map parent", "Large map", "pointer", "0x28", "0x368", nullptr, "GameHelper2: from a cache location"},
    {"Map parent", "Minimap", "pointer", "0x30", "0x370", nullptr, "GameHelper2: from a cache location"},

    {"Server data", "Player server data", "vector", "0x48", nullptr, nullptr, nullptr},
    {"Server data", "Area markers", "struct", "0x21C8", nullptr, nullptr, nullptr},
    {"Server data", "Game world", "pointer", nullptr, "0x2270", nullptr, "-> 0x140 the map stats"},
    {"Player server data", "Inventories", "vector", "0x320", nullptr, nullptr, "(id, pad, inventory, inventory - 0x10), 0x18 each"},
    {"Player server data", "Worn cosmetics", "struct", "0x7B50", nullptr, nullptr, nullptr},
    {"Player server data", "Allocated passives", "vector", nullptr, "0x8A8", nullptr, "imkk000 reaches it: server data -> 0x60 -> 0x40 -> 0xCE0 -> 0x418"},
    {"Inventory", "Type", "i32", "0x00", nullptr, nullptr, nullptr},
    {"Inventory", "Slot", "i32", "0x04", nullptr, nullptr, nullptr},
    {"Inventory", "Grid size", "(i32, i32)", "0x150", "0x150", nullptr, "Width, height"},
    {"Inventory", "Items", "vector", "0x170", nullptr, nullptr, nullptr},
    {"Inventory", "Items by id", "map", "0x180", "0x188", nullptr, "imkk000's is the map's head; size at 0x190"},
    {"Inventory", "Server request counter", "i32", "0x1E8", nullptr, nullptr, nullptr},
    {"Inventory item", "Item entity", "pointer", "0x00", nullptr, nullptr, nullptr},
    {"Inventory item", "Slot start", "(i32, i32)", "0x08", nullptr, nullptr, nullptr},
    {"Inventory item", "Slot end", "(i32, i32)", "0x10", nullptr, nullptr, nullptr},

    {"Loaded file", "Name", "wstring", "0x08", "0x08", nullptr, nullptr},
    {"Loaded file", "Type", "i32", "0x28", nullptr, nullptr, nullptr},
    {"Loaded file", "Area change count", "i32", "0x38", "0x38", nullptr, "Loaded in this area when it equals the counter"},
    {"WorldAreas row", "Id", "pointer", "0x00", nullptr, nullptr, nullptr},
    {"WorldAreas row", "Name", "pointer", "0x08", nullptr, nullptr, nullptr},
    {"WorldAreas row", "Act", "i32", "0x10", nullptr, nullptr, nullptr},
    {"WorldAreas row", "Town", "u8", "0x14", nullptr, nullptr, nullptr},
    {"WorldAreas row", "Waypoint", "u8", "0x15", nullptr, nullptr, nullptr},
    {"BuffDefinitions row", "Name", "pointer", "0x00", "0x00", nullptr, nullptr},
    {"BuffDefinitions row", "Type", "u8", "0x67", nullptr, nullptr, nullptr},
    {"BuffDefinitions row", "Spirit reserved", "i32", nullptr, "0xC4", nullptr, "Percent at 0x1F4"},
    {"Words row", "Text", "pointer", "0x30", "0x30", nullptr, "Display names"},
};

enum class Agreement : uint8_t { Same, Differ, OneSource, NotComparable };

// Two offsets compare only when both are offsets ("0x..."), not a pattern or an RVA.
inline Agreement Compare(const Field& f) {
    if (!f.gameHelper2 || !f.imkk000) return Agreement::OneSource;
    const auto isOffset = [](const char* s) { return std::strncmp(s, "0x", 2) == 0; };
    if (!isOffset(f.gameHelper2) || !isOffset(f.imkk000)) return Agreement::NotComparable;
    return std::strcmp(f.gameHelper2, f.imkk000) == 0 ? Agreement::Same : Agreement::Differ;
}

/// Case-insensitive: the filter text is in the object or the field's name.
inline bool Matches(const Field& f, std::string_view filter) {
    if (filter.empty()) return true;
    const auto has = [&](std::string_view s) {
        return std::search(s.begin(), s.end(), filter.begin(), filter.end(), [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
               }) != s.end();
    };
    return has(f.object) || has(f.field);
}

/// The library as a Markdown table, the rows `filter` matches.
inline std::string ExportMarkdown(std::string_view filter = {}) {
    std::string out = "| Object | Field | Type | GameHelper2 | imkk000 | Note |\n|---|---|---|---|---|---|\n";
    for (const Field& f : kFields) {
        if (!Matches(f, filter)) continue;
        const auto cell = [](const char* s) { return std::string(s ? s : "-"); };
        out += "| " + cell(f.object) + " | " + cell(f.field) + " | " + cell(f.type) + " | " + cell(f.gameHelper2) + " | " +
               cell(f.imkk000) + " | " + cell(f.note) + " |\n";
    }
    return out;
}

}  // namespace RadarData::OffsetLibrary
