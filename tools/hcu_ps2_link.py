"""Link the rooted HCU image into an R5900 ELF.

Toolchain symbols are left for the C library. Every other undefined symbol
gets a typed definition. Simulation symbols are not in that set: the closure
already defines them.
"""
from __future__ import annotations

import os
import re
import argparse
import subprocess
import sys
from pathlib import Path

from build_toolchain import ROOT, environment
from c3_build_preset import apply_c3_build_preset
from hcu_ps2_closure import HCU, classify

OUT = ROOT / "build/hcu-ps2-closure/all"
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
PREPROC = re.compile(r"^\s*#.*?(?<!\\)$", re.M | re.S)
SKIP = {
	"halo_ps2_render_snapshot_begin", "halo_ps2_render_snapshot_commit",
	# The PS2 bitmap-request port implements the public entry and forwards to
	# its bounded `_rasterizer_screen_effect` handler. Do not satisfy this with
	# the generated no-op platform shim.
	"rasterizer_screen_effect",
	# The dedicated provider object is linked into both CE and combined parent links.
	"halo_ps2_sound_playback_note", "halo_ps2_sound_playback_bind_sink",
	# C3: weak writer hooks; the parent snapshot bank (src/stream/hcu_snapshot_bank.c) implements them.
	"halo_ps2_frame_snapshot_begin", "halo_ps2_frame_snapshot_commit",
	"halo_ps2_frame_snapshot_intern_object",
	"halo_ps2_frame_snapshot_find_object",
    # Implemented by the real PS2 memory provider. Keep undefined references
    # unresolved in every profile so the provider object must satisfy them.
    "ps2_step8_dynamic_sim_diagnostics",
    "ps2_step8_malloc_phase_begin", "ps2_step8_malloc_phase_end",
    "physical_memory_allocate", "physical_memory_verify", "physical_memory_free",
    "physical_memory_bind_game_state", "physical_memory_bind_tag_cache",
    "physical_memory_bind_structure_bsp_cache", "physical_memory_bind_texture_cache",
    "physical_memory_bind_sound_cache", "physical_memory_bind_malloc_arena",
    "physical_memory_bind_tag_validation_scratch",
    "physical_memory_ready", "physical_memory_get_game_state_size",
    "physical_memory_get_texture_cache_size", "physical_memory_get_sound_cache_size",
    "physical_memory_get_malloc_arena_size",
    "physical_memory_get_game_state_base_address", "physical_memory_get_tag_cache_base_address",
    "physical_memory_get_tag_cache_size",
    "physical_memory_get_structure_bsp_cache_base_address",
    "physical_memory_get_structure_bsp_cache_size",
    "physical_memory_get_texture_cache_base_address", "physical_memory_get_sound_cache_base_address",
    "malloc", "free", "calloc", "realloc",
    "GlobalAlloc", "GlobalReAlloc", "LocalFree",
    "DmWalkLoadedModules", "DmWalkModuleSections", "DmCloseModuleSections",
    "XGetLaunchInfo", "rasterizer_initialize",
    "rasterizer_transparent_geometry_is_enclosure",
    "global_rasterizer_model_ambient_reflection_tint",
    "ui_stop_main_menu_music", "virtual_keyboard_active", "virtual_keyboard_close",
    "halo_screen_width", "DirectSoundCreate",
    "XInputDebugGetKeystroke", "GetFileAttributesA", "GetFileAttributesExA", "CreateDirectoryA",
    "CreateFileA", "ReadFile", "GetFileSize", "SetFilePointer",
    "FindFirstFileA", "FindNextFileA",
    "CreateMutexA", "WaitForSingleObject", "ReleaseMutex", "CloseHandle",
    "GetTickCount", "GetTimerSystemTime", "QueryPerformanceCounter", "QueryPerformanceFrequency",
    "XDEVICE_TYPE_DEBUG_KEYBOARD_TABLE", "XDEVICE_TYPE_GAMEPAD_TABLE",
    "XDEVICE_TYPE_MEMORY_UNIT_TABLE", "XPhysicalFree", "allow_out_of_sync",
    "bink_playback_active", "cheat", "coop_spectating",
    "dispose_global_network_game_client", "dispose_global_network_game_server",
    "game_in_editor", "global_connection_dont_timeout",
    "halo_custom_edition_tag_cache", "halo_interpolation_enabled",
    "halo_keyboard_actions", "halo_linux_mouse_aiming", "halo_linux_mouse_look",
    "halo_linux_touch_aiming", "halo_linux_touch_look", "halo_linux_touch_move",
    "map_share_downloading", "rasterizer_fps_accumulate", "rasterizer_frame_update",
    "rasterizer_model_ambient_reflection_tint",
    "rasterizer_preinitialize__fill_you_up_with_the_devils_cock",
    "rasterizer_screen_effect_set_convolution", "rasterizer_screen_effect_set_filter",
    "rasterizer_screen_effect_set_filter_desaturation_tint",
    "rasterizer_screen_effect_set_video", "rasterizer_screen_effect_start",
    "rasterizer_screen_effect_stop", "rasterizer_script_screen_effect_set_value",
    "rasterizer_set_vblank_callback", "ui_main_menu_music_active",
    "GetSystemTime", "XGetDeviceChanges", "XInputOpen", "XInputClose", "XInputGetState",
    "GetLastError", "SetLastError",
    "render_location_visible", "D3D__RenderState",
    "rasterizer_widget_set_texture",
    "render", "render_contrails_enabled", "render_dispose", "render_dispose_from_old_map",
    "render_effects", "render_fov_vertical", "render_fov_reticle_scale", "render_frame", "render_frame_pregame",
    "render_initialize", "render_initialize_for_new_map",
    "render_interpolation_camera", "render_interpolation_fraction",
    "render_interpolation_frame_begin", "render_interpolation_frame_end",
	"render_interpolation_first_person",
	"render_interpolation_object_node_matrices", "render_interpolation_reset",
    "render_interpolation_tick",
	"pal_tags_first_person_fraction",
    "render_particle_systems_enabled", "render_particles_enabled", "render_shadows",
    "render_weather_particle_systems_enabled",
    "reset_last_player1_profile_index",
    "CreateThread",
    "DeleteFileA",
    "GlobalMemoryStatus",
    "SetEndOfFile",
    "Sleep",
    "WriteFile",
    "XCalculateSignatureBegin",
    "XCalculateSignatureEnd",
    "XCalculateSignatureUpdate",
    "XCreateSaveGame",
    "XDeleteSaveGame",
    "XFindClose",
    "XFindFirstSaveGame",
    "XFindNextSaveGame",
    "_control87",
    "_sound_cache_sound_request",
    "_texture_cache_bitmap_get_hardware_format",
    "_vsnwprintf",
    "attract_mode_start",
    "build_sprite",
    "build_sprites_begin",
    "build_sprites_end",
    "config_boolean",
    "config_changes",
    "config_real",
    "config_string",
    "connected_geometry_add_triangle",
    "connected_geometry_delete",
    "connected_geometry_group_coplanar",
    "connected_geometry_new",
    "create_global_network_game_client",
    "create_global_network_game_server",
    "custom_edition_cache_refuse",
    "custom_edition_cache_tags_load",
    "custom_edition_cache_tags_loaded",
    "custom_edition_cache_tags_unload",
    "custom_edition_level_name",
    "custom_edition_maps_description",
    "custom_edition_maps_name",
    "custom_edition_structure_bsp_load",
    "main_menu_active",
    "main_menu_is_active",
    "main_screen_shell_load",
    "menu_tags_loaded",
    "menu_tags_unloaded",
    "mods_enable",
    "mods_list",
    "mods_reload",
    "mods_tags_loaded",
    "mods_tags_unloaded",
    "network_distributed_new_game",
    "network_distributed_player_killed",
    "network_distributed_player_picked_up",
    "network_distributed_tick",
    "network_game_abort",
    "network_game_accept_remote_connections",
    "network_game_client_end_frame",
    "network_game_client_request_immediate_start",
    "network_game_client_start_frame",
    "network_game_distributed_client",
    "network_game_server_ban_player",
    "network_game_server_get_game",
    "network_game_server_kick_player",
    "network_game_server_matching_player_names",
    "network_game_server_reset_to_pregame",
    "network_game_server_start_frame",
    "network_game_server_switch_to_postgame",
    "network_game_server_update_ticks",
    "network_votekick_matching_player_names",
    "rasterizer_dynamic_vertices_new",
    "rasterizer_dynamic_vertices_unlock",
    "rasterizer_frame_begin",
    "rasterizer_globals",
    "rasterizer_initialize_for_new_map",
    "rasterizer_lights_reset_for_new_map",
    "rasterizer_screen_effects_initialize_for_new_map",
    "rasterizer_set_near_clip_distance",

    "custom_edition_vehicle_placement_allowed",
    "custom_edition_vehicles_by_placement",
    "display_error_damaged_media",
    "display_error_deferred",
    "display_scenario_help",
    "distributed_player_to_byte",
    "network_votekick_player_named",
    "pal_tags_first_person_advance",
    "pal_tags_first_person_frames",
    "pal_tags_loaded",
    "pc_menus_screen",
    "powerup_render_bounds_tags_loaded",
    "process_ui_widgets",
    "progress_bar_dispose",
    "progress_bar_initialize",
    "rasterizer_bitmap_delete",
    "rasterizer_debug_options",
    "rasterizer_decal_vertices_delete",
    "rasterizer_decal_vertices_lock",
    "rasterizer_decal_vertices_new",
    "rasterizer_decal_vertices_unlock",
    "rasterizer_decals_dispose",
    "rasterizer_decals_dispose_from_old_map",
    "rasterizer_decals_flush",
    "rasterizer_decals_initialize",
    "rasterizer_decals_initialize_for_new_map",
    "rasterizer_decals_update_function_pointers",
    "rasterizer_dispose",
    "rasterizer_dispose_from_old_map",
    "rasterizer_dynamic_triangles_delete",
    "rasterizer_dynamic_triangles_lock",
    "rasterizer_dynamic_triangles_new",
    "rasterizer_dynamic_triangles_unlock",
    "rasterizer_dynamic_unlit_geometry_draw",
    "rasterizer_dynamic_vertices_delete",
    "rasterizer_dynamic_vertices_lock",
    "sound_cache_close",
    "sound_cache_delete",
    "sound_cache_flush",
    "sound_cache_idle",
    "sound_cache_new",
    "sound_cache_open",
    "sound_cache_sound_finished",
    "structure_bsp_header_deregister_vertex_buffers",
    "structure_bsp_header_register_vertex_buffers",
    "tags_header_deregister_vertex_and_index_buffers",
    "tags_header_register_vertex_and_index_buffers",
    "texture_cache_close",
    "texture_cache_debug_options",
    "texture_cache_flush",
    "texture_cache_open",
    "towlower",
    "transport_dispose",
    "transport_initialize",
    "ui_set_next_level",
    "ui_widget_load_by_name_or_tag",
    "ui_widget_load_progress_widget",
    "ui_widgets_active_for_local_player",
    "ui_widgets_close_all",
    "ui_widgets_disable_pause_game",
    "ui_widgets_dispose",
    "ui_widgets_inhibit_processing",
    "ui_widgets_initialize",
    "ui_widgets_set_fade_value",
    "vswprintf",
    "xbox_set_machine_name",

    "game_end_credits_start",
}


def top_level(text: str) -> str:
    out = []
    depth = 0
    for ch in text:
        if ch == "{":
            depth += 1
            out.append(" ")
        elif ch == "}":
            depth -= 1
            out.append(" " if depth else ";")
        else:
            out.append(ch if depth == 0 else (" " if ch != "\n" else "\n"))
    return "".join(out)


def clean(text: str) -> str:
    return " ".join(PREPROC.sub(" ", text).split())


def load_texts() -> dict[Path, str]:
    texts = {}
    for root in (HCU / "source", HCU / "port"):
        for path in root.rglob("*"):
            if path.suffix in {".h", ".c"} and path.is_file():
                texts[path] = COMMENT.sub(" ", path.read_text(encoding="latin-1", errors="replace"))
    return texts


def find_declaration(name: str, texts: dict[Path, str], tops: dict[Path, str]):
    func = re.compile(r"(?:^|;|\n)\s*((?:extern\s+)?[A-Za-z_][\w\s\*]*?[\s\*])" + re.escape(name) +
                      r"\s*\(([^;{}]*?)\)\s*;", re.S)
    data = re.compile(r"(?:^|;|\n)\s*extern\s+([A-Za-z_][\w\s\*]*?[\s\*])" + re.escape(name) +
                      r"\s*((?:\[[^\]]*\])*)\s*;", re.S)
    order = sorted(texts, key=lambda path: (path.suffix != ".h", str(path)))
    for path in order:
        top = tops[path]
        if name not in top:
            continue
        match = func.search(top)
        if match and "typedef" not in match.group(1):
            return "func", path, match.group(1), match.group(2)
        match = data.search(top)
        if match:
            return "data", path, match.group(1), match.group(2)
    return None


TYPE_WORDS = {
    "void", "int", "long", "short", "char", "float", "double", "signed", "unsigned",
    "const", "volatile", "struct", "union", "enum", "boolean", "real", "byte", "word",
    "DWORD", "HRESULT", "BOOL", "HANDLE", "LPVOID", "LPCSTR", "LPSTR",
}


def name_params(params: str) -> str:
    if not params or params.strip() == "void":
        return "void"
    parts = []
    depth = 0
    current = []
    for ch in params:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append("".join(current))
            current = []
        else:
            current.append(ch)
    if current:
        parts.append("".join(current))
    named = []
    for index, raw in enumerate(parts):
        piece = clean(raw)
        if not piece or piece == "void":
            continue
        if piece.endswith("..."):
            named.append(piece)
            continue
        pointer = re.sub(r"\(\s*(?:__\w+\s*)?\*\s*\)", f"(*p{index})", piece, count=1)
        if pointer != piece:
            named.append(pointer)
            continue
        tokens = piece.split()
        if tokens[-1] in TYPE_WORDS or tokens[-1].endswith("*"):
            named.append(piece + f" p{index}")
        else:
            named.append(piece)
    return ", ".join(named) or "void"


# Bodies for the desktop port's non-MCC hooks (port/linux/game/*.c) that the merged CE sources call unconditionally and the
# PS2 closure does not compile. A generated zero-returning stub is wrong for each of these: objects_update_passes is the
# object update loop itself (a no-op froze every object, the player included), the others are pass-throughs or defaults.
PORT_INACTIVE_STUBS = {
    # the object update's main loop; no biped rides a vehicle here, so nothing defers (port/linux/game/vehicle_riding_bipeds.c)
    "objects_update_passes": (
        "void objects_update_passes(boolean dont_update_object, boolean (*deferred)(long object_index), boolean (*update)(long object_index)) {"
        " struct object_header_datum *object_header = (struct object_header_datum *)object_header_data->data; short i;"
        " (void)deferred;"
        " for (i = 0; i < object_header_data->count; ++object_header) {"
        " if (object_header->identifier) {"
        " if (TEST_FLAG(object_header->flags, _object_header_active_bit) && !TEST_FLAG(object_header->flags, _object_header_being_created_bit)) {"
        " long object_index = DATUM_INDEX_NEW(i, object_header->identifier);"
        " if (!dont_update_object || (TEST_FLAG(_object_mask_unit, object_header->type) && unit_get(object_index)->unit.player_index != NONE))"
        " update(object_index); } }"
        " ++i; } }"),
    "object_update_deferred": "boolean object_update_deferred(long object_index) { (void)object_index; return FALSE; }",
    # the game's own engine, whatever the OpenCE mode layer would have said (a NULL engine is no game rules at all)
    "game_modes_engine": "struct game_engine *game_modes_engine(struct game_engine *engine) { return engine; }",
    "infection_allow_weapon_drop": "boolean infection_allow_weapon_drop(long unit_index, long weapon_index) { (void)unit_index; (void)weapon_index; return TRUE; }",
    "infection_melee_multiplier": "real infection_melee_multiplier(long unit_index) { (void)unit_index; return 1.0f; }",
    # stock: the model's own geometry for the level, as the pre-merge models.c read it
    "model_detail_geometry_index": (
        "short model_detail_geometry_index(struct model const *model, struct model_region_permutation const *permutation, short level, short rules) {"
        " (void)model; (void)rules; return permutation->geometry_indices[level]; }"),
    # vehicle riding is off here: nothing rides, no deck frame, no support velocity. These are the "idle" paths of
    # port/linux/game/vehicle_riding_bipeds.c; a no-op stub left the physics' velocity and the jump frame unset.
    "biped_riding_prepare": (
        "void biped_riding_prepare(long biped_index, struct biped_datum *biped, struct biped_definition *definition, struct biped_physics *physics, struct biped_riding_tick *tick) {"
        " (void)biped_index; (void)definition;"
        " tick->riding_step_valid = FALSE; tick->riding_exception = FALSE; tick->riding_cabin_settled = FALSE; tick->riding_idle = TRUE;"
        " physics->riding_applies = FALSE; physics->riding_object_index = NONE; physics->tracked_object_index = NONE;"
        " physics->tracked_deck_velocity = *global_zero_vector3d; physics->support_object_index = NONE; physics->support_node_index = NONE;"
        " physics->support_velocity = *global_zero_vector3d; physics->cabin_object_index = NONE; physics->carrier_object_index = NONE;"
        " physics->carrier_node_index = NONE; physics->riding_frame_velocity = *global_zero_vector3d;"
        " physics->air_frame_velocity = *global_zero_vector3d; physics->velocity = biped->object.translational_velocity; }"),
    "biped_riding_support": (
        "void biped_riding_support(struct biped_physics *physics, struct collision_plane const *collision) {"
        " (void)collision; physics->support_object_index = NONE; physics->support_node_index = NONE;"
        " physics->support_velocity = *global_zero_vector3d; }"),
    "biped_riding_relative_velocity": (
        "void biped_riding_relative_velocity(long unit_index, real_vector3d *velocity) {"
        " *velocity = object_get(unit_index)->object.translational_velocity; }"),
    "biped_riding_falling_velocity": "real biped_riding_falling_velocity(struct biped_datum const *biped) { return biped->object.translational_velocity.k; }",
    "biped_riding_claimed_support": (
        "short biped_riding_claimed_support(struct biped_physics const *physics, struct collision_plane const *collisions, short collision_count, short best) {"
        " (void)physics; (void)collisions; (void)collision_count; return best; }"),
    "vehicle_riding_landing_velocity": (
        "real vehicle_riding_landing_velocity(real_vector3d const *velocity, real_vector3d const *frame_velocity, real_vector3d const *support_velocity, real_vector3d const *normal) {"
        " (void)frame_velocity; (void)support_velocity; return -(velocity->i*normal->i + velocity->j*normal->j + velocity->k*normal->k); }"),
    "vehicle_riding_jump_frame": (
        "void vehicle_riding_jump_frame(struct vehicle_riding_state const *state, real_vector3d *jump_frame) {"
        " (void)state; jump_frame->i = jump_frame->j = jump_frame->k = 0.f; }"),
    # TRUE: no passenger reticle projection is active, so the weapon reticle draws as usual (FALSE returns before drawing it)
    "passenger_camera_reticle_begin": "boolean passenger_camera_reticle_begin(short local_player_index, long weapon_index) { (void)local_player_index; (void)weapon_index; return TRUE; }",
    "coop_spectate_unit": "long coop_spectate_unit(short local_player_index) { (void)local_player_index; return NONE; }",
    "halo_model_detail_scale": "float halo_model_detail_scale(int level) { (void)level; return 1.0f; }",
    "halo_stick_dead_range": "short halo_stick_dead_range(short stick) { (void)stick; return 9000; }",
    "overshield_effect_values": "real const *overshield_effect_values(long unit_index, real const *values, boolean arms) { (void)unit_index; (void)arms; return values; }",
    "shield_color_colors": "real_rgb_color const *shield_color_colors(long unit_index, real_rgb_color const *colors) { (void)unit_index; return colors; }",
    "hud_hires_crosshair_bitmap": "struct bitmap_data const *hud_hires_crosshair_bitmap(struct bitmap_data const *bitmap, short sequence_index, short frame_index) { (void)sequence_index; (void)frame_index; return bitmap; }",
}

# Inactive-path bodies of the desktop port's MCC hooks (port/linux/game/mcc_*.c with mcc_cache_tags_loaded() false).
MCC_INACTIVE_STUBS = {
    # -1 / NONE: "not an MCC map" / "no such script or object name" (a 0 would be script 0 or object 0)
    "mcc_syntax_scenario_valid": "int mcc_syntax_scenario_valid(const void *scenario) { (void)scenario; return -1; }",
    "mcc_script_find": "short mcc_script_find(const char *name) { (void)name; return -1; }",
    "mcc_object_names_get": "long mcc_object_names_get(short name) { (void)name; return -1; }",
    "mcc_parameter_type": "int mcc_parameter_type(const void *node, short *owner) { (void)node; (void)owner; return -1; }",
    "mcc_parameter_compile": "int mcc_parameter_compile(const void *node) { (void)node; return -1; }",
    "mcc_parameter_set_valid": "int mcc_parameter_set_valid(const void *node, const void *value) { (void)node; (void)value; return -1; }",
    "mcc_script_parse_ai": "int mcc_script_parse_ai(void *node, const char *text) { (void)node; (void)text; return -1; }",
    "mcc_grenades_next": "short mcc_grenades_next(long unit, short current, short delta) { (void)unit; (void)current; (void)delta; return -1; }",
    # success: checkpoints of a non-MCC map have nothing extra to capture, validate or restore
    "mcc_checkpoint_capture": "int mcc_checkpoint_capture(void *image, unsigned long total, unsigned long used, unsigned long capacity) { (void)image; (void)total; (void)used; (void)capacity; return 1; }",
    "mcc_checkpoint_validate": "int mcc_checkpoint_validate(const void *image, unsigned long total, unsigned long used, unsigned long capacity, const void *current) { (void)image; (void)total; (void)used; (void)capacity; (void)current; return 1; }",
    "mcc_checkpoint_restore": "int mcc_checkpoint_restore(const void *image, unsigned long total, unsigned long used, unsigned long capacity) { (void)image; (void)total; (void)used; (void)capacity; return 1; }",
    # pass-through values
    "mcc_hud_child_placement": "const void *mcc_hud_child_placement(const void *parent, const void *element, void *storage) { (void)element; (void)storage; return parent; }",
    "mcc_game_speed_client": "float mcc_game_speed_client(float original) { return original; }",
    "mcc_game_speed_clock": "unsigned long mcc_game_speed_clock(unsigned long now) { return now; }",
    "mcc_terminal_line_height": "short mcc_terminal_line_height(long font, short height) { (void)font; return height; }",
    "mcc_particle_system_markers": "short mcc_particle_system_markers(long object_index, short attachment_index, unsigned long flags, void *markers, short maximum, short world_count) { (void)object_index; (void)attachment_index; (void)flags; (void)markers; (void)maximum; return world_count; }",
    # real-valued neutral scales
    "mcc_campaign_mix_gain": "float mcc_campaign_mix_gain(int music) { (void)music; return 1.0f; }",
    "mcc_hud_canvas_scale": "float mcc_hud_canvas_scale(void) { return 1.0f; }",
    "mcc_hud_bitmap_scale": "float mcc_hud_bitmap_scale(long group) { (void)group; return 1.0f; }",
    # TRUE: no MCC rules to reject the object, nothing hides the particle system
    "mcc_vehicle_placement_allowed": "int mcc_vehicle_placement_allowed(const void *placement) { (void)placement; return 1; }",
    "mcc_particle_system_visible": "int mcc_particle_system_visible(long object_index, unsigned long flags, short viewer) { (void)object_index; (void)flags; (void)viewer; return 1; }",
    # the legacy scalar gate: struct damage_definition.instantaneous_acceleration (offset 48) > _real_epsilon
    "mcc_damage_acceleration": "int mcc_damage_acceleration(const void *definition, float scale, const void *direction, void *acceleration) { (void)scale; (void)direction; (void)acceleration; return *(const float *)((const char *)definition + 48) > 0.0001f; }",
}


def emit(names: list[str], weak_names: set[str] | None = None) -> tuple[str, list[str]]:
    weak_names = weak_names or set()
    texts = load_texts()
    tops = {path: top_level(text) for path, text in texts.items()}
    lines = [
        "/* Typed definitions for symbols the reachable CE image still calls. */",
        '#include "cseries.h"',
        '#include "math/integer_math.h"',
        '#include "math/real_math.h"',
        '#include "rasterizer/rasterizer.h"',
        '#include "rasterizer/rasterizer_console_vars.h"',
        '#include "render/render.h"',
        '#include "game/cheats.h"',
        '#include "objects/objects.h"',
        '#include "units/units.h"',
        '#include "models/models.h"',
        '#include "models/model_definitions.h"',
        '#include "game/game_engine.h"',
        '#include "units/bipeds.h"',
        '#include "vehicle_riding_bipeds.h"',
        "#include <xtl.h>",
        "#include <xbdm.h>",
        "#include <string.h>",
        "",
        "/* The EE has no libgcc atomics; the merged CE sources take two debug/places spin locks with them. */",
        "__attribute__((weak)) unsigned int __sync_lock_test_and_set_4(volatile void *ptr, unsigned int value)",
        "{ volatile unsigned int *p = (volatile unsigned int *)ptr; unsigned int old = *p; *p = value; return old; }",
        "",
    ]
    missing = []
    for name in names:
        # The XDK declarations retain their source spellings; the forced PS2
        # prefix namespaces these exports when their definitions compile.
        name = {"halo_xbox_CreateThread": "CreateThread",
                "halo_xbox_ResumeThread": "ResumeThread"}.get(name, name)
        if name == "fast_ftol_C":
            # Xbox FISTP helper behind cseries.h fast_ftol: round to nearest,
            # ties to even. Not a libc symbol, so it cannot be left to the
            # C library; implemented without libm because the link has no -lm.
            # NaN and out-of-range inputs (including values that round to
            # 2^31 or -2^31-1) return the x87 integer indefinite 0x80000000.
            # The range test happens before any (long) cast, so no UB.
            # Inputs under 2^23 round in float (exact: the truncation and the
            # difference to it are), as the EE has no double hardware and
            # the HUD rounds hundreds of values a frame.
            lines.append(
                "long fast_ftol_C(real x) {"
                " if (x > -8388608.0f && x < 8388608.0f) { long t = (long)x; real f = x - (real)t;"
                " if (f > 0.5f || (f == 0.5f && (t & 1))) t++;"
                " else if (f < -0.5f || (f == -0.5f && (t & 1))) t--;"
                " return t; }"
                " double d = (double)x; long i; double r;"
                " if (!(d > -2147483649.0 && d < 2147483648.0)) return (long)0x80000000UL;"
                " i = (long)d; r = d - (double)i;"
                " if (r > 0.5 || (r == 0.5 && (i & 1))) {"
                " if (i == 2147483647L) return (long)0x80000000UL; i++; }"
                " else if (r < -0.5 || (r == -0.5 && (i & 1))) {"
                " if (i == -2147483647L - 1) return (long)0x80000000UL; i--; }"
                " return i; }")
            continue
        if name in SKIP or name in {"render_location_visible", "D3D__RenderState"} or name.startswith("__") or classify(name) == "toolchain":
            continue
        if name == "platform_log":
            lines.append("void platform_log(const char *format, ...) {}")
            continue
        # The gameplay ELF supplies the real client. The closure image only
        # needs a weak no-op so this link succeeds before that object exists.
        if name == "hcu_link_score_count":
            lines.append("__attribute__((weak)) int hcu_link_score_count(void) { return 0; }")
            continue
        if name == "hcu_link_score_at":
            lines.append("__attribute__((weak)) int hcu_link_score_at(int index, char *name, int cap, int *score, int *local_player) { (void)index; (void)name; (void)cap; (void)score; (void)local_player; return 0; }")
            continue
        if name == "halo_ps2_online_quiet_death":
            lines.append("__attribute__((weak)) int halo_ps2_online_quiet_death(long player_index) { (void)player_index; return 0; }")
            continue
        if name == "halo_ps2_online_respawn_gate":
            # defined by the parent's online runtime (src/stream/hcu_online_runtime.c); 0 = the engine's own spawn rule
            lines.append("__attribute__((weak)) int halo_ps2_online_respawn_gate(long player_index) { (void)player_index; return 0; }")
            continue
        if name == "hcu_online_after_objects":
            lines.append("__attribute__((weak)) void hcu_online_after_objects(void) {}")
            continue
        if name == "custom_edition_structure_bsp_proc_set":
            # declared only in the Linux port's cache_file_formats.h; the PS2 build has no custom-edition BSP validator
            lines.append("__attribute__((weak)) void custom_edition_structure_bsp_proc_set(void *proc) {}")
            continue
        # Streamer-mode text filtering (port/linux/game/text_filter.c) has no PS2 build: the strings pass through
        # unchanged. A generated stub returning 0 made draw_string assert on a NULL string.
        # The merged upstream sources call the desktop port's mcc_* hooks unconditionally; the PS2 build never loads an
        # MCC map, so each hook must answer as its real implementation does when mcc_cache_tags_loaded() is false.
        # The generic stub's 0 is wrong for these (0 means "script 0", "no knockback", "failed checkpoint"...).
        if name in PORT_INACTIVE_STUBS:
            lines.append("__attribute__((weak)) " + PORT_INACTIVE_STUBS[name])
            continue
        if name in MCC_INACTIVE_STUBS:
            lines.append("__attribute__((weak)) " + MCC_INACTIVE_STUBS[name])
            continue
        if name == "text_filter_string":
            lines.append("__attribute__((weak)) const char *text_filter_string(const char *string) { return string; }")
            continue
        if name == "text_filter_unicode":
            lines.append("__attribute__((weak)) const void *text_filter_unicode(const void *string) { return string; }")
            continue
        if name in ("text_filter_suspend", "text_filter_resume"):
            lines.append("__attribute__((weak)) void %s(void) {}" % name)
            continue
        if name == "hcu_online_note_action":
            lines.append("__attribute__((weak)) void hcu_online_note_action(void const *action) {}")
            continue
        found = find_declaration(name, texts, tops)
        if not found:
            missing.append(name)
            continue
        kind, path, rtype, rest = found
        rtype = clean(rtype).replace("extern ", "")
        rtype = re.sub(r"\b(static|__inline|_inline|__forceinline|__cdecl|__stdcall|__fastcall|WINAPI)\b", "", rtype)
        rtype = " ".join(rtype.split())
        if kind == "data":
            if name == "dsound_globals":
                lines.append("unsigned char dsound_globals[30924];")
                continue
            dims = rest.replace("[]", "[4]")
            dims = re.sub(r"\[[A-Z_][A-Z0-9_]*\]", "[32]", dims)
            lines.append(f"{rtype} {name}{dims};")
            continue
        rest = re.sub(r"__attribute__\s*\(\(.*?\)\)", "", rest)
        params = name_params(rest)
        params = re.sub(r"\[[A-Z_][A-Z0-9_]*\]", "[32]", params)
        if rtype == "void":
            body = ""
        else:
            body = f"{rtype} hcu_stub_result; memset(&hcu_stub_result, 0, sizeof(hcu_stub_result)); return hcu_stub_result;"
        linkage = "__attribute__((weak)) " if name in weak_names else ""
        lines.append(f"{linkage}{rtype} {name}({params}) {{ {body} }}")
    return "\n".join(lines) + "\n", missing


def main() -> None:
    global OUT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--no-bootstrap-memory", action="store_true",
                        help="link the external-only memory provider profile")
    parser.add_argument("--m2-ui-lifecycle-test", action="store_true",
                        help="link the opt-in CE UI lifecycle diagnostic closure")
    parser.add_argument("--step8-mp-capacity-diagnostic", action="store_true",
                        help="link the isolated target-sized Sidewinder load/query diagnostic")
    parser.add_argument("--step8-mp-workload-only", action="store_true",
                        help="link the Step 8 CE local-player workload-only image")
    parser.add_argument("--step8-mp-workload-players", type=int, choices=(2, 4), default=2,
                        help="local split-screen players for workload-only image (2 or CE maximum 4)")
    parser.add_argument("--m2-animation-trace", action="store_true",
                        help="link the opt-in CE animation trace diagnostic closure")
    parser.add_argument("--production-runtime-guest", action="store_true",
                        help="link the selected-map production guest closure")
    args = parser.parse_args()
    try:
        apply_c3_build_preset(os.environ)
    except ValueError as error:
        parser.error(str(error))
    if args.no_bootstrap_memory:
        OUT = ROOT / "build/hcu-ps2-closure/all-no-bootstrap-memory"
    if args.m2_ui_lifecycle_test:
        if not args.no_bootstrap_memory:
            parser.error("--m2-ui-lifecycle-test requires --no-bootstrap-memory")
        OUT = ROOT / "build/hcu-ps2-closure/all-no-bootstrap-memory-m2-ui-lifecycle"
    if args.step8_mp_capacity_diagnostic:
        if not args.no_bootstrap_memory or not args.m2_ui_lifecycle_test:
            parser.error("--step8-mp-capacity-diagnostic requires --no-bootstrap-memory and --m2-ui-lifecycle-test")
        OUT = ROOT / "build/hcu-ps2-closure/all-no-bootstrap-memory-step8-mp-capacity"
    if args.step8_mp_workload_only:
        if not args.step8_mp_capacity_diagnostic:
            parser.error("--step8-mp-workload-only requires --step8-mp-capacity-diagnostic")
        OUT = ROOT / f"build/hcu-ps2-closure/all-no-bootstrap-memory-step8-mp-workload-{args.step8_mp_workload_players}p"
    elif args.step8_mp_workload_players != 2:
        parser.error("--step8-mp-workload-players requires --step8-mp-workload-only")
    if args.m2_animation_trace:
        if not args.no_bootstrap_memory or args.m2_ui_lifecycle_test:
            parser.error("--m2-animation-trace requires --no-bootstrap-memory and is separate from lifecycle test")
        OUT = ROOT / "build/hcu-ps2-closure/all-no-bootstrap-memory-m2-animation-trace"
    if args.production_runtime_guest:
        if not args.no_bootstrap_memory or args.m2_ui_lifecycle_test:
            parser.error("--production-runtime-guest requires --no-bootstrap-memory and is separate from diagnostics")
        OUT = ROOT / "build/hcu-ps2-closure/all-no-bootstrap-memory-production-runtime-guest"
    if os.environ.get("HCU_C3") == "1":
        # C3 (opt-in) closure lives beside, never inside, the default closure directory.
        OUT = OUT.with_name(OUT.name + "-hcu-c3")
        if os.environ.get("HCU_C3_TELEMETRY") == "1":
            # Same directory name as hcu_ps2_closure.py and hcu_parent_link_probe.py.
            OUT = OUT.with_name(OUT.name + "-telemetry")
        if os.environ.get("HCU_C3_TIMING") == "1" or os.environ.get("HCU_C3_TELEMETRY") == "1":
            OUT = OUT.with_name(OUT.name + "-timing")
        if os.environ.get("HCU_C3_LAG_TRACE") == "1":
            OUT = OUT.with_name(OUT.name + "-lag-trace")
        if os.environ.get("HCU_C3_REALTIME_SCHEDULER") == "1":
            OUT = OUT.with_name(OUT.name + "-realtime")
        if os.environ.get("HCU_C3_SNAPSHOT_INDEX") == "1":
            OUT = OUT.with_name(OUT.name + "-snapshot-index")
        if os.environ.get("HCU_C3_MOVEMENT_TRACE") == "1":
            OUT = OUT.with_name(OUT.name + "-movement-trace")
        if os.environ.get("HCU_DEBUG_WEAPON_CYCLE") == "1":
            OUT = OUT.with_name(OUT.name + "-weapon-cycle")
        if os.environ.get("HCU_DEBUG_CAMO") == "1":
            OUT = OUT.with_name(OUT.name + "-camo")
        if os.environ.get("HCU_DEBUG_TELEPORTER") == "1":
            OUT = OUT.with_name(OUT.name + "-teleporter")
        if os.environ.get("HCU_DEBUG_PROMPT") == "1":
            OUT = OUT.with_name(OUT.name + "-prompt")
        if os.environ.get("HCU_DEBUG_FIRE") == "1":
            OUT = OUT.with_name(OUT.name + "-fire")
        if os.environ.get("HCU_ENGINE_TELEMETRY") == "1":
            OUT = OUT.with_name(OUT.name + "-engine-telemetry")
        if os.environ.get("HCU_DEBUG_ZOOM") == "1":
            OUT = OUT.with_name(OUT.name + "-zoom")
        if os.environ.get("HCU_DEBUG_FLASHLIGHT") == "1":
            OUT = OUT.with_name(OUT.name + "-flashlight")
        if os.environ.get("HCU_DEBUG_VEHICLE_EXIT") == "1":
            OUT = OUT.with_name(OUT.name + "-vehicle-exit")
        if os.environ.get("HCU_DEBUG_FLASH") == "1":
            OUT = OUT.with_name(OUT.name + "-flash")
        if os.environ.get("HCU_C3_SESSION_TRACE") == "1":
            OUT = OUT.with_name(OUT.name + "-session-trace")
        if os.environ.get("HCU_C3_PHASE_PROBE") == "1":
            OUT = OUT.with_name(OUT.name + "-phase-probe")
        if os.environ.get("HCU_C3_BITMAP_DEFER_PROBE") == "1":
            OUT = OUT.with_name(OUT.name + "-bitmap-defer-probe")
        fence_lag = (os.environ.get("HCU_C3_FENCE_LAG_KICKS") or "0").strip()
        if fence_lag not in ("", "0"):
            OUT = OUT.with_name(OUT.name + f"-fence-lag{fence_lag}")
    # Same workload key as hcu_ps2_closure.c3_workload_suffix() and hcu_parent_link_probe.py (CE main.c's players).
    for item in os.environ.get("C_INCLUDE_PATH", "").split(":"):
        workload_header = os.path.join(item, "hcu_c3_workload.h") if item else None
        if workload_header and os.path.isfile(workload_header):
            import hashlib
            with open(workload_header, "rb") as handle:
                OUT = OUT.with_name(OUT.name + "-workload-" + hashlib.sha256(handle.read()).hexdigest()[:12])
            break
    build, prefix, env, _jobs = environment()
    compiler = prefix / "ee/bin/mips64r5900el-ps2-elf-gcc"
    nm = prefix / "ee/bin/mips64r5900el-ps2-elf-nm"
    size = prefix / "ee/bin/mips64r5900el-ps2-elf-size"
    linkfile = prefix / "ps2sdk/ee/startup/linkfile"
    header = HCU / "port/ps2/include/halo_ps2_prefix.h"
    flags = [
        "-std=gnu89", "-Os", "-mabi=n32", "-G0", "-fms-extensions", "-fshort-wchar",
        "-fcommon", "-ffp-contract=off", "-fsigned-char", "-fwrapv", "-D_EE",
        "-D__STRICT_ANSI__", "-w", "-I" + str(HCU / "port/ps2/include"),
        "-I" + str(HCU / "source"), "-I" + str(HCU / "source/cseries"),
        "-I" + str(HCU / "source/cache"), "-I" + str(HCU / "source/tag_files"),
        "-I" + str(HCU / "source/memory"),
        "-I" + str(HCU / "source/math"),
        "-I" + str(HCU / "source/rasterizer"),
        "-I" + str(HCU / "source/render"),
        "-I" + str(HCU / "source/game"),
        "-I" + str(HCU / "source/sound"),
        "-I" + str(HCU / "port/include"),
        "-I" + str(HCU / "port/include/xdk"),
        "-I" + str(prefix / "ps2sdk/common/include"),
        "-I" + str(prefix / "ps2sdk/ee/include"),
        "-include", str(header),
        "-include", str(OUT / "halo_ps2_msvc_semantics.h"),
    ]
    units = [
        HCU / "port/ps2/src/ps2_main.c",
        HCU / "port/ps2/src/ps2_abi.c",
        HCU / "port/ps2/src/ps2_memory.c",
        HCU / "port/ps2/src/ps2_crt.c",
        HCU / "port/ps2/src/ps2_edge.c",
        HCU / "port/ps2/src/ps2_sound_playback_bind.c",
    ]
    objects = []
    for source in units:
        obj = OUT / (source.stem + ".o")
        extra = []
        if args.no_bootstrap_memory and source.name == "ps2_memory.c":
            extra.append("-DHALO_PS2_NO_BOOTSTRAP_MEMORY")
        if args.production_runtime_guest and source.name == "ps2_memory.c":
            extra.append("-DHALO_PS2_C2_PRODUCTION_RUNTIME_GUEST")
        if args.step8_mp_capacity_diagnostic and source.name == "ps2_memory.c":
            extra.append("-DHALO_PS2_STEP8_MEMORY_DIAGNOSTIC")
        run = subprocess.run([str(compiler), *flags, *extra, "-c", str(source), "-o", str(obj)],
                             cwd=ROOT, env=env, text=True, capture_output=True)
        if run.returncode:
            sys.exit(run.stderr or run.stdout)
        objects.append(obj)
    undefined = sorted({line.split()[-1] for line in subprocess.check_output(
        [str(nm), "-u", str(OUT / "rooted.o")], text=True).splitlines() if line.strip()})
    excluded = ({"hcu_map_service_lifecycle_trace",
                 "hcu_map_service_lifecycle_fail_preflight_once",
                 "hcu_map_service_lifecycle_arm_deferred_failure_once",
                 "hcu_map_service_lifecycle_consume_deferred_failure",
                 "halo_ps2_step8_mp_candidate_guards_intact"}
                if args.m2_ui_lifecycle_test else set())
    if args.step8_mp_capacity_diagnostic:
        excluded.add("physical_memory_get_malloc_diagnostics")
    generated, missing = emit(undefined, excluded)
    platform = OUT / "ps2_platform.c"
    platform.write_text(generated)
    (OUT / "ps2_platform_missing.txt").write_text("\n".join(missing) + ("\n" if missing else ""))
    platform_obj = OUT / "ps2_platform.o"
    run = subprocess.run([str(compiler), *flags, "-I" + str(HCU / "port/linux/game"), "-c", str(platform), "-o", str(platform_obj)],
                         cwd=ROOT, env=env, text=True, capture_output=True)
    (OUT / "ps2_platform.log").write_text(run.stdout + run.stderr)
    if run.returncode:
        sys.exit(f"platform compile failed; see {OUT / 'ps2_platform.log'}")
    elf = OUT / "halo-local.elf"
    map_file = OUT / "halo-local.map"
    link = subprocess.run(
        [str(compiler), "-mabi=n32", "-G0", "-T", str(linkfile),
         "-Wl,--gc-sections", "-Wl,--wrap,malloc", "-Wl,--wrap,free",
         "-Wl,--wrap,calloc", "-Wl,--wrap,realloc",
         "-Wl,-Map," + str(map_file),
         "-o", str(elf), *[str(obj) for obj in objects], str(platform_obj), str(OUT / "rooted.o")],
        cwd=ROOT, env=env, text=True, capture_output=True)
    (OUT / "elf-link.log").write_text(link.stdout + link.stderr)
    if link.returncode:
        sys.exit(f"ELF link failed; see {OUT / 'elf-link.log'}")
    print(subprocess.check_output([str(size), str(elf)], text=True))
    print(elf)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"HCU PS2 link failed: {error}")
