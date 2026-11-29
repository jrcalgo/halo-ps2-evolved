# Compile pinned upstream world-viewer sources into parent-owned output only.
ENGINE = submodules/halo-ps2/engine
WORLD_VIS_SOURCE ?= src/world/visibility.c
EE_BIN = $(WORLD_OUTPUT)/world.elf
EE_OBJS = $(WORLD_OUTPUT)/platform/screenshot_sdk.o \
	$(WORLD_OUTPUT)/visibility_adapter.o \
	$(WORLD_OUTPUT)/core/config.o \
	$(WORLD_OUTPUT)/core/mat.o \
	$(WORLD_OUTPUT)/core/mem.o \
	$(WORLD_OUTPUT)/platform/fbdump.o \
	$(WORLD_OUTPUT)/platform/pad.o \
	$(WORLD_OUTPUT)/platform/profiler.o \
	$(WORLD_OUTPUT)/platform/video.o \
	$(WORLD_OUTPUT)/sim/fpview.o \
	$(WORLD_OUTPUT)/sim/objects.o \
	$(WORLD_OUTPUT)/sim/skeleton.o \
	$(WORLD_OUTPUT)/render/bsp_render.o \
	$(WORLD_OUTPUT)/render/camera.o \
	$(WORLD_OUTPUT)/render/chain.o \
	$(WORLD_OUTPUT)/render/clip.o \
	$(WORLD_OUTPUT)/render/flycam.o \
	$(WORLD_OUTPUT)/render/fp_depth.o \
	$(WORLD_OUTPUT)/render/lodctl.o \
	$(WORLD_OUTPUT)/render/obj_render.o \
	$(WORLD_OUTPUT)/render/selftest.o \
	$(WORLD_OUTPUT)/render/text.o \
	$(WORLD_OUTPUT)/render/texcache.o \
	$(WORLD_OUTPUT)/render/upload.o \
	$(WORLD_OUTPUT)/render/vis.o \
	$(WORLD_OUTPUT)/stream/file.o \
	$(WORLD_OUTPUT)/stream/hp2.o \
	$(WORLD_OUTPUT)/stream/cbsp_catalog.o \
	$(WORLD_OUTPUT)/stream/ctag_mount.o \
	$(WORLD_OUTPUT)/stream/ctag_resource_index.o \
	$(WORLD_OUTPUT)/stream/ctag_map_source.o \
	$(WORLD_OUTPUT)/stream/sha256.o \
	$(WORLD_OUTPUT)/stream/hmap.o \
	$(WORLD_OUTPUT)/world/anim.o \
	$(WORLD_OUTPUT)/world/bsp.o \
	$(WORLD_OUTPUT)/world/model.o \
	$(WORLD_OUTPUT)/world/scen.o \
	$(WORLD_OUTPUT)/world/section.o \
	$(WORLD_OUTPUT)/world/tex.o \
	$(WORLD_OUTPUT)/world/world.o \
	$(WORLD_OUTPUT)/vu1/world.o
WORLD_HCU_GAMEPLAY ?= 0
WORLD_HCU_RENDER_CLEAR_TEST ?= 0
WORLD_HCU_ANIMATION_TRACE_TEST ?= 0
# HCU_LOAD_TRACE=1 prints HALO_PS2_LOCAL load-trace phase lines (off by default).
HCU_LOAD_TRACE ?= 0
WORLD_HCU_M2_UI_LIFECYCLE_TEST ?= 0
WORLD_HCU_STEP8_MP_CAPACITY_DIAGNOSTIC ?= 0
WORLD_HCU_STEP8_MP_WORKLOAD_PLAYERS ?= 2
# Partition row (hcu_memory_partition_select_v2) whose generated production image
# header is built in. Empty keeps the bootstrap partition.
WORLD_HCU_PARTITION_PROFILE ?=
WORLD_HCU_HEADLESS_RUNTIME_GUEST ?=0
WORLD_HCU_MAIN_MENU ?= 1
HCU_EMBED_IOMANX = $(PS2SDK)/iop/irx/iomanX.irx
HCU_EMBED_FILEXIO = $(PS2SDK)/iop/irx/fileXio.irx
HCU_EMBED_LIBSD = $(PS2SDK)/iop/irx/libsd.irx
ifeq ($(WORLD_HCU_PACKED_IRX),1)
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_irx_unpack.o
HCU_EMBED_IOMANX = $(WORLD_OUTPUT)/stream/iomanx.lz4
HCU_EMBED_FILEXIO = $(WORLD_OUTPUT)/stream/filexio.lz4
HCU_EMBED_LIBSD = $(WORLD_OUTPUT)/stream/libsd.lz4
endif
WORLD_HCU_PROFILE_PACKAGE_ROOT ?=build/m2-c2-r3-selected-packages/pkg
ifeq ($(WORLD_HCU_GAMEPLAY),1)
# Optional CE machine path; the regular measured viewer remains the default.
WORLD_HCU_MEMORY_BRIDGE := 1
# Diagnostic builds keep the installed production CRT, with a register-only
# entry trampoline. Disabled builds contain neither display nor exception code.
WORLD_HCU_BOOT_DIAG ?= 0
# Live UDP telemetry is an OPL diagnostic-ISO ELF only. The release packer
# rejects the marker, and the default leaves this object out of the link.
WORLD_HCU_OPL_DIAG_TELEMETRY ?= 0
# Binary UDP telemetry over the guest's own network stack (src/stream/hcu_telemetry.c). Never in a
# release ELF: the packers reject its marker. An empty PS2 IP keeps DHCP (PCSX2 Sockets); a PS2 on a
# direct cable to the PC has no DHCP server and uses the static address.
WORLD_HCU_TELEMETRY ?= 0
WORLD_HCU_TELEMETRY_PS2_IP ?= 192.168.1.10
WORLD_HCU_TELEMETRY_NETMASK ?= 255.255.255.0
WORLD_HCU_TELEMETRY_GATEWAY ?= 192.168.1.2
WORLD_HCU_TELEMETRY_HOST ?= 192.168.1.2
WORLD_HCU_TELEMETRY_PORT ?= 18195
ifeq ($(WORLD_HCU_BOOT_DIAG),1)
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_boot_diag.o $(WORLD_OUTPUT)/stream/hcu_boot_entry.o $(WORLD_OUTPUT)/stream/hcu_boot_screen.o
EE_LDFLAGS += -Wl,-e,hcu_boot_entry -Wl,--wrap,_libcglue_init -Wl,--wrap,SetupHeap -Wl,--wrap,_InitSys -Wl,--wrap,_libcglue_args_parse -Wl,--wrap,InitAlarm -Wl,--wrap,_ps2sdk_init_timer -Wl,--wrap,InitThread -Wl,--wrap,InitExecPS2 -Wl,--wrap,InitTLBFunctions
endif

WORLD_HCU_TAG_CACHE_BYTES ?= 2097152
WORLD_HCU_ASSET_PROFILE ?= host
include tools/hcu-asset-profile.mk
EE_LDFLAGS += -Wl,--wrap,malloc -Wl,--wrap,free -Wl,--wrap,calloc -Wl,--wrap,realloc
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_main.o \
	$(WORLD_OUTPUT)/stream/hcu_file_bridge.o \
	$(WORLD_OUTPUT)/stream/hcu_input_bridge.o \
	$(WORLD_OUTPUT)/stream/hcu_ingame_overlay.o \
	$(WORLD_OUTPUT)/stream/hcu_main_menu.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_ui.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_pages.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_keyboard.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_gametypes.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_gametypes_ui.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_settings.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_settings_ui.o \
	$(WORLD_OUTPUT)/stream/hcu_menu_link.o \
	$(WORLD_OUTPUT)/stream/hcu_loading_screen.o \
	$(WORLD_OUTPUT)/stream/hcu_sound_requests.o \
	$(WORLD_OUTPUT)/stream/hcu_spu_playback.o \
	$(WORLD_OUTPUT)/stream/hcu_spu_stream.o \
	$(WORLD_OUTPUT)/stream/hcu_spu_hw_ps2.o \
	$(WORLD_OUTPUT)/stream/hcu_spu_irx.o \
	$(WORLD_OUTPUT)/stream/hcu_render_snapshot.o \
	$(WORLD_OUTPUT)/stream/hcu_storage_boot.o \
	$(WORLD_OUTPUT)/stream/hcu_map_service.o \
	$(WORLD_OUTPUT)/stream/hcu_load_trace.o \
	$(WORLD_OUTPUT)/stream/hcu_profile_mount.o \
	$(WORLD_OUTPUT)/stream/hcu_profile_metadata.o \
	$(WORLD_OUTPUT)/stream/hcu_asset_profile.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_quad.o \
	$(WORLD_OUTPUT)/stream/hcu_pose_asset.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_dispatch.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_frame.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_renderer.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_attach.o \
	$(WORLD_OUTPUT)/stream/hcu_bitmap_screen_effect.o \
	$(WORLD_OUTPUT)/stream/hcu_owner_telemetry.o \
	$(WORLD_OUTPUT)/stream/hcu_render_telemetry.o \
	$(WORLD_OUTPUT)/stream/hcu_map_catalog.o \
	$(WORLD_OUTPUT)/stream/hcu_local_setup.o \
	$(WORLD_OUTPUT)/stream/hcu_filexio_irx.o \
	$(WORLD_OUTPUT)/stream/ctag_ps2_backend.o \
	$(WORLD_OUTPUT)/stream/hcu_c3_tz.o \
	$(WORLD_OUTPUT)/stream/hcu_link.o \
	$(WORLD_OUTPUT)/stream/hcu_link_net.o \
	$(WORLD_OUTPUT)/stream/hcu_net_irx.o \
	$(WORLD_OUTPUT)/stream/hcu_online_menu.o \
	$(WORLD_OUTPUT)/stream/hcu_online_predict.o \
	$(WORLD_OUTPUT)/stream/hcu_online_interp.o \
	$(WORLD_OUTPUT)/stream/hcu_online_runtime.o
ifeq ($(WORLD_HCU_OPL_DIAG_TELEMETRY),1)
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_opl_diag_telemetry.o
endif
ifeq ($(WORLD_HCU_TELEMETRY),1)
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_telemetry.o $(WORLD_OUTPUT)/stream/hcu_telemetry_wire.o \
	$(WORLD_OUTPUT)/stream/hcu_telemetry_ce.o
endif
EE_OBJS += $(WORLD_OUTPUT)/render/hud_effect.o
WORLD_FILEXIO := 1
# C3 (opt-in HCU_C3=1): snapshot bank, sound-request recorder, render content and frame layout.
ifeq ($(HCU_C3),1)
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_snapshot_bank.o \
	$(WORLD_OUTPUT)/stream/hcu_render_content.o \
	$(WORLD_OUTPUT)/stream/hcu_render_frame.o \
	$(WORLD_OUTPUT)/stream/hcu_render_media.o \
	$(WORLD_OUTPUT)/stream/hcu_render_world.o \
	$(WORLD_OUTPUT)/stream/hcu_render_views.o
endif
else
EE_OBJS += $(WORLD_OUTPUT)/main.o
endif
ifeq ($(WORLD_STREAM_DIAGNOSTIC),1)
EE_OBJS += $(WORLD_OUTPUT)/hybrid/staging.o $(WORLD_OUTPUT)/hybrid/reader_ee.o $(WORLD_OUTPUT)/hybrid/viewer_diagnostic.o
$(WORLD_OUTPUT)/main.o: EE_CFLAGS += -DHALO_STREAM_DIAGNOSTIC -Dbsp_render_build=hybrid_stream_build
ifeq ($(WORLD_HCU_HEADLESS_RUNTIME_GUEST),1)
$(WORLD_OUTPUT)/main.o: EE_CFLAGS += -DHALO_PS2_C2_PRODUCTION_RUNTIME_GUEST=1
endif
endif
ifeq ($(WORLD_PLAY),1)
EE_OBJS += $(WORLD_OUTPUT)/play_ee.o \
	$(WORLD_OUTPUT)/game/collpack.o $(WORLD_OUTPUT)/game/collide.o \
	$(WORLD_OUTPUT)/game/gun.o $(WORLD_OUTPUT)/game/shot.o $(WORLD_OUTPUT)/game/vital.o \
	$(WORLD_OUTPUT)/game/grenade.o $(WORLD_OUTPUT)/game/grenade_blast.o \
	$(WORLD_OUTPUT)/game/combat_targets.o \
	$(WORLD_OUTPUT)/game/move.o $(WORLD_OUTPUT)/game/pad.o $(WORLD_OUTPUT)/game/pill.o \
	$(WORLD_OUTPUT)/game/play_fp.o
EE_LDFLAGS += -Wl,--wrap,flycam_update -Wl,--wrap,profiler_overlay -Wl,--wrap,fpview_place \
	-Wl,--wrap,fpview_tick -Wl,--wrap,objects_pose_model -Wl,--wrap,objects_tick
endif
WORLD_HCU_MEMORY_BRIDGE ?= 0
ifeq ($(WORLD_HCU_MEMORY_BRIDGE),1)
# Compile the parent-to-HCU arena binders for the combined-link probe or an
# explicitly profiled HCU play target. The stock viewer does not depend on HCU.
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_memory_bind.o \
	$(WORLD_OUTPUT)/stream/hcu_memory_profile.o
endif

$(WORLD_OUTPUT)/hybrid/%.o: src/stream/%.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/ctag_mount.o: src/stream/ctag_mount.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/ctag_ps2_backend.o: src/stream/ctag_ps2_backend.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/cbsp_catalog.o: src/stream/cbsp_catalog.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/ctag_resource_index.o: src/stream/ctag_resource_index.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/ctag_map_source.o: src/stream/ctag_map_source.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/sha256.o: src/stream/sha256.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hmap.o: src/stream/hmap.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

HCU_ROOT = submodules/halo-ce-universal
ifeq ($(WORLD_HCU_GAMEPLAY),1)
# Always rebuild the entry object because its asset-root profile is a make
# variable and is not represented by a source-file timestamp.
.PHONY: hcu-profile-force
hcu-profile-force:

# C2.4: a selected partition row names its generated image header. The header
# pins that row's package, metadata, source maps and datum table.
$(WORLD_OUTPUT)/c2/%.h: tools/c2_profile_image_header.py
	@mkdir -p $(@D)
	python3 -I tools/c2_profile_image_header.py --row $* \
		--package-root "$(WORLD_HCU_PROFILE_PACKAGE_ROOT)" --output $@

WORLD_HCU_MAIN_SOURCE ?= src/stream/hcu_main.c
$(WORLD_OUTPUT)/stream/hcu_main.o: $(WORLD_HCU_MAIN_SOURCE) src/stream/hcu_main_menu.h hcu-profile-force \
	$(if $(WORLD_HCU_PARTITION_PROFILE),$(WORLD_OUTPUT)/c2/$(WORLD_HCU_PARTITION_PROFILE).h)
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		$(if $(filter 1,$(HCU_LOAD_TRACE)),-DHCU_LOAD_TRACE=1,) \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar -I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-DHALO_HCU_TAG_CACHE_BYTES=$(WORLD_HCU_TAG_CACHE_BYTES) \
		-DHALO_HCU_ASSET_ROOT=\"$(WORLD_HCU_ASSET_ROOT)\" \
		$(if $(WORLD_HCU_PARTITION_PROFILE),-DHALO_HCU_PARTITION_PROFILE=\"$(WORLD_HCU_PARTITION_PROFILE)\" -DHALO_HCU_PROFILE_IMAGE_HEADER=\"$(WORLD_HCU_PARTITION_PROFILE).h\" -I$(WORLD_OUTPUT)/c2,) \
		$(if $(filter 1,$(WORLD_HCU_HEADLESS_RUNTIME_GUEST)),-DHALO_HCU_HEADLESS_RUNTIME_GUEST=1,) \
		$(if $(filter 1,$(WORLD_HCU_HEADLESS_RUNTIME_GUEST)),-DHALO_PS2_C2_PRODUCTION_RUNTIME_GUEST=1,) \
		$(if $(filter 1,$(WORLD_HCU_RENDER_CLEAR_TEST)),-DHALO_PS2_M3_RENDER_CLEAR_TEST=1,) \
		$(if $(filter 1,$(WORLD_HCU_STEP8_MP_CAPACITY_DIAGNOSTIC)),-DHALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC=1,) \
		$(if $(filter 2 4,$(WORLD_HCU_STEP8_MP_WORKLOAD_PLAYERS)),-DHALO_PS2_STEP8_MP_WORKLOAD_PLAYERS=$(WORLD_HCU_STEP8_MP_WORKLOAD_PLAYERS),) \
		$(if $(filter 1,$(WORLD_HCU_ANIMATION_TRACE_TEST)),-DHALO_PS2_M2_ANIMATION_TRACE=1,) \
		$(if $(filter 1,$(WORLD_HCU_MAIN_MENU)),-DHALO_PS2_MAIN_MENU=1,) \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_main_menu.o: src/stream/hcu_main_menu.c src/stream/hcu_main_menu.h hcu-profile-force \
	src/stream/assets/ps2_button_glyphs.rgb5a1
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -I$(HCU_ROOT)/source -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_ui.o: src/stream/hcu_menu_ui.c src/stream/hcu_menu_ui.h src/stream/hcu_menu_screens.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_pages.o: src/stream/hcu_menu_pages.c src/stream/hcu_menu_pages.h src/stream/hcu_menu_ui.h \
	src/stream/hcu_main_menu.h src/stream/hcu_menu_gametypes.h src/stream/hcu_menu_gametypes_ui.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_gametypes.o: src/stream/hcu_menu_gametypes.c src/stream/hcu_menu_gametypes.h \
	src/stream/hcu_main_menu.h src/stream/hcu_menu_keyboard.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_gametypes_ui.o: src/stream/hcu_menu_gametypes_ui.c src/stream/hcu_menu_gametypes_ui.h \
	src/stream/hcu_menu_gametypes.h src/stream/hcu_menu_pages.h src/stream/hcu_menu_ui.h src/stream/hcu_menu_keyboard.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_settings.o: src/stream/hcu_menu_settings.c src/stream/hcu_menu_settings.h \
	src/stream/hcu_main_menu.h src/stream/hcu_menu_keyboard.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_settings_ui.o: src/stream/hcu_menu_settings_ui.c src/stream/hcu_menu_settings_ui.h \
	src/stream/hcu_menu_settings.h src/stream/hcu_menu_pages.h src/stream/hcu_menu_ui.h src/stream/hcu_menu_keyboard.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_keyboard.o: src/stream/hcu_menu_keyboard.c src/stream/hcu_menu_keyboard.h \
	src/stream/hcu_menu_ui.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_menu_link.o: src/stream/hcu_menu_link.c src/stream/hcu_menu_link.h src/stream/hcu_menu_pages.h \
	src/stream/hcu_online_menu.h src/stream/hcu_link.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_c3_tz.o: src/stream/hcu_c3_tz.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_file_bridge.o: src/stream/hcu_file_bridge.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_link.o: src/stream/hcu_link.c src/stream/hcu_link.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_link_net.o: src/stream/hcu_link_net.c src/stream/hcu_link.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

HCU_NET_DEV9_IRX ?= $(PS2SDK)/iop/irx/ps2dev9.irx
HCU_NET_NETMAN_IRX ?= $(PS2SDK)/iop/irx/netman.irx
HCU_NET_SMAP_IRX ?= $(PS2SDK)/iop/irx/smap.irx

$(WORLD_OUTPUT)/stream/hcu_net_irx.o: src/stream/hcu_net_irx.S \
	$(HCU_NET_DEV9_IRX) $(HCU_NET_NETMAN_IRX) $(HCU_NET_SMAP_IRX)
	@mkdir -p $(@D)
	$(EE_CC) -G0 -x assembler-with-cpp \
		-DHCU_NET_DEV9_IRX=\"$(HCU_NET_DEV9_IRX)\" \
		-DHCU_NET_NETMAN_IRX=\"$(HCU_NET_NETMAN_IRX)\" \
		-DHCU_NET_SMAP_IRX=\"$(HCU_NET_SMAP_IRX)\" \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_online_menu.o: src/stream/hcu_online_menu.c src/stream/hcu_online_menu.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_online_predict.o: src/stream/hcu_online_predict.c src/stream/hcu_online_predict.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_online_interp.o: src/stream/hcu_online_interp.c src/stream/hcu_online_interp.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_online_runtime.o: src/stream/hcu_online_runtime.c src/stream/hcu_link.h src/stream/hcu_online_predict.h src/stream/hcu_online_interp.h src/stream/hcu_online_pose.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-fms-extensions -fshort-wchar \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/source/cseries -I$(HCU_ROOT)/source/memory \
		-I$(HCU_ROOT)/source/math -I$(HCU_ROOT)/source/game \
		-I$(HCU_ROOT)/source/objects -I$(HCU_ROOT)/source/tag_files \
		-I$(HCU_ROOT)/port/include \
		-DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_loading_screen.o: src/stream/hcu_loading_screen.c src/stream/hcu_loading_screen.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_opl_diag_telemetry.o: src/stream/hcu_opl_diag_telemetry.c src/stream/hcu_opl_diag_telemetry.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_telemetry.o: src/stream/hcu_telemetry.c src/stream/hcu_telemetry.h src/stream/hcu_telemetry_wire.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_telemetry_wire.o: src/stream/hcu_telemetry_wire.c src/stream/hcu_telemetry_wire.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_telemetry_ce.o: src/stream/hcu_telemetry_ce.c src/stream/hcu_telemetry_wire.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-fms-extensions -fshort-wchar \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/source/cseries -I$(HCU_ROOT)/source/memory \
		-I$(HCU_ROOT)/source/math -I$(HCU_ROOT)/source/game \
		-I$(HCU_ROOT)/source/objects -I$(HCU_ROOT)/source/tag_files \
		-I$(HCU_ROOT)/port/include \
		-DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_load_trace.o: src/stream/hcu_load_trace.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc $(if $(filter 1,$(HCU_LOAD_TRACE)),-DHCU_LOAD_TRACE=1 -DHCU_LOAD_TRACE_EE=1,) -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_map_service.o: src/stream/hcu_map_service.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		$(if $(filter 1,$(HCU_LOAD_TRACE)),-DHCU_LOAD_TRACE=1,) \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		$(if $(filter 1,$(WORLD_HCU_HEADLESS_RUNTIME_GUEST)),-DHALO_HCU_HEADLESS_RUNTIME_GUEST=1,) \
		$(if $(filter 1,$(WORLD_HCU_M2_UI_LIFECYCLE_TEST)),-DHALO_PS2_M2_UI_LIFECYCLE_TEST=1,) \
		$(if $(filter 1,$(WORLD_HCU_STEP8_MP_CAPACITY_DIAGNOSTIC)),-DHALO_PS2_STEP8_MP_CAPACITY_DIAGNOSTIC=1,) \
		$(if $(filter 2 4,$(WORLD_HCU_STEP8_MP_WORKLOAD_PLAYERS)),-DHALO_PS2_STEP8_MP_WORKLOAD_PLAYERS=$(WORLD_HCU_STEP8_MP_WORKLOAD_PLAYERS),) \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_profile_mount.o: src/stream/hcu_profile_mount.c src/stream/hcu_profile_mount.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		$(if $(filter 1,$(HCU_LOAD_TRACE)),-DHCU_LOAD_TRACE=1,) \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_profile_metadata.o: src/stream/hcu_profile_metadata.c src/stream/hcu_profile_metadata.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/ps2_ctag.o: $(HCU_ROOT)/port/ps2/src/ps2_ctag.c $(HCU_ROOT)/port/ps2/include/ps2_ctag.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_asset_profile.o: src/stream/hcu_asset_profile.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc $(if $(filter 1,$(HCU_LOAD_TRACE)),-DHCU_LOAD_TRACE=1,) -fshort-wchar \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_quad.o: src/stream/hcu_bitmap_quad.c src/stream/hcu_bitmap_quad.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -std=c11 $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_pose_asset.o: src/stream/hcu_pose_asset.c src/stream/hcu_pose_asset.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_dispatch.o: src/stream/hcu_bitmap_dispatch.c src/stream/hcu_bitmap_dispatch.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_frame.o: src/stream/hcu_bitmap_frame.c src/stream/hcu_bitmap_frame.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_renderer.o: src/stream/hcu_bitmap_renderer.c src/stream/hcu_bitmap_renderer.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_attach.o: src/stream/hcu_bitmap_attach.c src/stream/hcu_bitmap_renderer.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_bitmap_screen_effect.o: src/stream/hcu_bitmap_screen_effect.c src/stream/hcu_bitmap_screen_effect.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_owner_telemetry.o: src/stream/hcu_owner_telemetry.c src/stream/hcu_owner_telemetry.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_telemetry.o: src/stream/hcu_render_telemetry.c src/stream/hcu_render_telemetry.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_map_catalog.o: src/stream/hcu_map_catalog.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_local_setup.o: src/stream/hcu_local_setup.c src/stream/hcu_local_setup.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_storage_boot.o: src/stream/hcu_storage_boot.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -DHALO_PS2=1 \
		-DHALO_FILE_USE_FILEXIO -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_filexio_irx.o: src/stream/hcu_filexio_irx.S \
	$(HCU_EMBED_IOMANX) $(HCU_EMBED_FILEXIO)
	@mkdir -p $(@D)
	$(EE_CC) -G0 -x assembler-with-cpp \
		-DHALO_PS2_IOMANX_IRX=\"$(HCU_EMBED_IOMANX)\" \
		-DHALO_PS2_FILEXIO_IRX=\"$(HCU_EMBED_FILEXIO)\" \
		-DHALO_PS2_IOMANX_RAW_BYTES=$(shell stat -c %s $(PS2SDK)/iop/irx/iomanX.irx) \
		-DHALO_PS2_FILEXIO_RAW_BYTES=$(shell stat -c %s $(PS2SDK)/iop/irx/fileXio.irx) \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_input_bridge.o: src/stream/hcu_input_bridge.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar -I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_ingame_overlay.o: src/stream/hcu_ingame_overlay.c src/stream/hcu_ingame_overlay.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-fms-extensions -fshort-wchar \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/source/cseries -I$(HCU_ROOT)/source/cache \
		-I$(HCU_ROOT)/source/tag_files -I$(HCU_ROOT)/source/memory \
		-I$(HCU_ROOT)/source/math -I$(HCU_ROOT)/source/game \
		-I$(HCU_ROOT)/port/include -I$(HCU_ROOT)/port/include/xdk \
		-DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_snapshot.o: src/stream/hcu_render_snapshot.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@
ifeq ($(HCU_C3),1)
$(WORLD_OUTPUT)/stream/hcu_snapshot_bank.o: src/stream/hcu_snapshot_bank.c src/stream/hcu_snapshot_bank.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_content.o: src/stream/hcu_render_content.c src/stream/hcu_render_content.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_views.o: src/stream/hcu_render_views.c src/stream/hcu_render_views.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_frame.o: src/stream/hcu_render_frame.c src/stream/hcu_render_frame.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@
$(WORLD_OUTPUT)/stream/hcu_render_media.o: src/stream/hcu_render_media.c src/stream/hcu_render_media.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -D_EE $(EE_INCS) -I$(ENGINE)/src -Isrc \
		-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_render_world.o: src/stream/hcu_render_world.c src/stream/hcu_render_world.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -D_EE $(EE_INCS) -I$(ENGINE)/src -Isrc \
		-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@
endif
endif

$(WORLD_OUTPUT)/stream/hcu_sound_requests.o: src/stream/hcu_sound_requests.c src/stream/hcu_sound_requests.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_spu_playback.o: src/stream/hcu_spu_playback.c src/stream/hcu_spu_playback.h src/stream/hcu_spu_hw.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_spu_stream.o: src/stream/hcu_spu_stream.c src/stream/hcu_spu_stream.h src/stream/hcu_spu_hw.h src/stream/hcu_spu_playback.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

ifneq ($(WORLD_HCU_SDRDRV_IRX),)
HCU_SDRDRV_IMAGE := $(WORLD_HCU_SDRDRV_IRX)
.PHONY: hcu_diag_irx_refresh
$(WORLD_OUTPUT)/stream/hcu_spu_irx.o: hcu_diag_irx_refresh
endif
ifeq ($(WORLD_HCU_BOOT_DIAG),1)
ifneq ($(WORLD_HCU_SDR_TRACE_IRX),)
$(WORLD_OUTPUT)/stream/hcu_spu_hw_ps2.o: EE_CFLAGS += -DHALO_PS2_SDR_START_TRACE=1
HCU_SDRDRV_IMAGE := $(WORLD_HCU_SDR_TRACE_IRX)
.PHONY: hcu_diag_irx_refresh
$(WORLD_OUTPUT)/stream/hcu_spu_irx.o: hcu_diag_irx_refresh
endif
endif
HCU_SDRDRV_IMAGE ?= $(PS2SDK)/iop/irx/sdrdrv.irx
HCU_EMBED_SDRDRV = $(HCU_SDRDRV_IMAGE)
ifeq ($(WORLD_HCU_PACKED_IRX),1)
HCU_EMBED_SDRDRV = $(WORLD_OUTPUT)/stream/sdrdrv.lz4
endif

$(WORLD_OUTPUT)/stream/hcu_spu_hw_ps2.o: src/stream/hcu_spu_hw_ps2.c src/stream/hcu_spu_hw.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_spu_irx.o: src/stream/hcu_spu_irx.S \
	$(HCU_EMBED_LIBSD) $(HCU_EMBED_SDRDRV)
	@mkdir -p $(@D)
	$(EE_CC) -G0 -x assembler-with-cpp \
		-DHALO_PS2_LIBSD_IRX=\"$(HCU_EMBED_LIBSD)\" \
		-DHALO_PS2_SDRDRV_IRX=\"$(HCU_EMBED_SDRDRV)\" \
		-DHALO_PS2_LIBSD_RAW_BYTES=$(shell stat -c %s $(PS2SDK)/iop/irx/libsd.irx) \
		-DHALO_PS2_SDRDRV_RAW_BYTES=$(shell stat -c %s $(HCU_SDRDRV_IMAGE)) \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_memory_bind.o: src/stream/hcu_memory_bind.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-fshort-wchar -I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_memory_profile.o: src/stream/hcu_memory_profile.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-fshort-wchar -I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@

$(WORLD_OUTPUT)/play_ee.o: src/game/play_ee.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/game/%.o: src/game/%.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

EE_LIBS = -ldraw -lgraph -lpacket2 -ldma -ldebug -lpad -lmtap -lmc -lm
ifeq ($(WORLD_HCU_GAMEPLAY),1)
EE_LIBS += -lps2ip -lnetman
endif
EE_INCS = -I$(ENGINE)/src
EE_CFLAGS = -std=gnu11 -Wall -Wextra -Wno-unused-parameter -MMD -MP -G0 \
	-ffile-prefix-map=$(PS2SDK)=/ps2sdk \
	-DBSP_SCREEN_EFFECT_SOURCE_PAGES=64u
EE_CFLAGS += $(EE_OPTFLAGS)
ifeq ($(WORLD_HCU_PACKED_IRX),1)
EE_CFLAGS += -DHALO_PS2_PACKED_IRX=1
endif
ifeq ($(WORLD_HCU_BOOT_COMPACT),1)
EE_CFLAGS += -DHALO_PS2_BOOT_COMPACT=1
endif
ifeq ($(WORLD_HCU_BOOT_DIAG),1)
EE_CFLAGS += -DHALO_PS2_BOOT_DIAG=1
endif
ifeq ($(WORLD_HCU_OPL_DIAG_TELEMETRY),1)
EE_CFLAGS += -DHALO_PS2_OPL_DIAG_TELEMETRY=1
endif
ifeq ($(WORLD_HCU_TELEMETRY),1)
EE_CFLAGS += -DHALO_PS2_TELEMETRY=1 '-DHCU_TELEMETRY_HOST="$(WORLD_HCU_TELEMETRY_HOST)"' \
	-DHCU_TELEMETRY_PORT=$(WORLD_HCU_TELEMETRY_PORT)
ifneq ($(strip $(WORLD_HCU_TELEMETRY_PS2_IP)),)
EE_CFLAGS += '-DHCU_NET_STATIC_IP="$(WORLD_HCU_TELEMETRY_PS2_IP)"' \
	'-DHCU_NET_STATIC_NETMASK="$(WORLD_HCU_TELEMETRY_NETMASK)"' \
	'-DHCU_NET_STATIC_GATEWAY="$(WORLD_HCU_TELEMETRY_GATEWAY)"'
endif
endif
# C3 umbrella (opt-in): the parent and the CE port compile the same frame-snapshot path.
# C3 telemetry is separate and off by default; set HCU_C3_TELEMETRY=1 for qualification logs.
HCU_C3 ?= 0
HCU_C3_TELEMETRY ?= 0
HCU_C3_TIMING ?= 0
HCU_C3_LAG_TRACE ?= 0
HCU_C3_SESSION_TRACE ?= 0
HCU_ONLINE_WORLD_PROBE ?= 0
ifeq ($(HCU_ONLINE_WORLD_PROBE),1)
EE_CFLAGS += -DHCU_ONLINE_WORLD_PROBE=1
endif
HCU_C3_PERF_PROBE ?= 0
HCU_C3_PHASE_PROBE ?= 0
HCU_C3_BITMAP_DEFER_PROBE ?= 0
HCU_TC_DEFER_TRACE ?= 0
HCU_C3_BITMAP_RESIDENT ?= 1
HCU_C3_BUILD_PRESET ?= quiet
# Preset values are canonical in tools/c3_build_presets.json. The Python
# build helpers read the same file; Make's ?= assignments preserve overrides.
ifeq ($(HCU_C3),1)
HCU_C3_PRESET_VALUES := $(shell python3 tools/c3_build_preset.py --make-values $(HCU_C3_BUILD_PRESET) 2>/dev/null || echo invalid)
ifeq ($(words $(HCU_C3_PRESET_VALUES)),9)
HCU_C3_REALTIME_SCHEDULER ?= $(word 1,$(HCU_C3_PRESET_VALUES))
HCU_C3_OBJECT_FASTPATH ?= $(word 2,$(HCU_C3_PRESET_VALUES))
HCU_C3_OBJECT_VIEW_CACHE ?= $(word 3,$(HCU_C3_PRESET_VALUES))
HCU_C3_BINDING_SEAL ?= $(word 4,$(HCU_C3_PRESET_VALUES))
HCU_C3_SNAPSHOT_INDEX ?= $(word 5,$(HCU_C3_PRESET_VALUES))
HCU_C3_OBJECT_PREPARE_CACHE ?= $(word 6,$(HCU_C3_PRESET_VALUES))
HCU_C3_TELEMETRY ?= $(word 7,$(HCU_C3_PRESET_VALUES))
HCU_C3_TIMING ?= $(word 8,$(HCU_C3_PRESET_VALUES))
HCU_C3_MOVEMENT_TRACE ?= $(word 9,$(HCU_C3_PRESET_VALUES))
else
$(error unknown HCU_C3_BUILD_PRESET '$(HCU_C3_BUILD_PRESET)' (choose quiet or diagnostic))
endif
ifeq ($(HCU_C3_LAG_TRACE),1)
EE_CFLAGS += -DHALO_PS2_C3_LAG_TRACE=1
endif
ifeq ($(HCU_C3_SESSION_TRACE),1)
EE_CFLAGS += -DHALO_PS2_C3_SESSION_TRACE=1
endif
ifeq ($(HCU_C3_PERF_PROBE),1)
EE_CFLAGS += -DHALO_PS2_C3_PERF_PROBE=1
endif
# Telemetry builds carry the phase probe: its per-phase cycles are the PROBE record (src/stream/hcu_telemetry.c).
ifneq ($(filter 1,$(HCU_C3_PHASE_PROBE) $(WORLD_HCU_TELEMETRY)),)
EE_CFLAGS += -DHALO_PS2_C3_PHASE_PROBE=1
endif
ifeq ($(HCU_C3_BITMAP_DEFER_PROBE),1)
EE_CFLAGS += -DHALO_PS2_C3_BITMAP_DEFER_PROBE=1
endif
# Diagnostic: print texture-cache defer bursts (causes, free pages, first keys) at most once a second.
ifeq ($(HCU_TC_DEFER_TRACE),1)
EE_CFLAGS += -DHALO_PS2_TC_DEFER_TRACE=1
endif
endif
# C3.7 stress only: texture-cache fence lag in kicks. Unset/0 adds no define (every other build is unchanged).
HCU_C3_FENCE_LAG_KICKS ?= 0
ifeq ($(HCU_C3),1)
ifneq ($(strip $(filter-out 0,$(HCU_C3_FENCE_LAG_KICKS))),)
EE_CFLAGS += -DHALO_PS2_C3_FENCE_LAG_KICKS=$(HCU_C3_FENCE_LAG_KICKS)
endif
EE_CFLAGS += -DHCU_C3=1 -DHCU_C3_FRAME_SNAPSHOT -DHALO_PS2_C3_FRAME_SNAPSHOT
EE_CFLAGS += -DHCU_C3_BITMAP_RESIDENT=$(HCU_C3_BITMAP_RESIDENT)
EE_CFLAGS += -DHCU_C3_OBJECT_FASTPATH=$(HCU_C3_OBJECT_FASTPATH) \
	-DHCU_C3_OBJECT_VIEW_CACHE=$(HCU_C3_OBJECT_VIEW_CACHE) \
	-DHCU_C3_OBJECT_PREPARE_CACHE=$(HCU_C3_OBJECT_PREPARE_CACHE) \
	-DHCU_C3_BINDING_SEAL=$(HCU_C3_BINDING_SEAL) \
	-DHALO_PS2_C3_SNAPSHOT_INDEX=$(HCU_C3_SNAPSHOT_INDEX)
ifeq ($(HCU_C3_MOVEMENT_TRACE),1)
EE_CFLAGS += -DHALO_PS2_C3_MOVEMENT_TRACE=1
endif
ifeq ($(HCU_C3_REALTIME_SCHEDULER),1)
EE_CFLAGS += -DHALO_PS2_C3_REALTIME_SCHEDULER=1
endif
ifeq ($(HCU_C3_TELEMETRY),1)
EE_CFLAGS += -DHALO_PS2_C3_TELEMETRY=1
endif
ifneq ($(filter 1,$(HCU_C3_TIMING) $(HCU_C3_TELEMETRY)),)
EE_CFLAGS += -DHALO_PS2_C3_TIMING=1
EE_CFLAGS += -DHCU_BITMAP_FRAME_EE_TIMER=1
endif
endif
# C3.objects (opt-in, needs HCU_C3=1): the object pass draws the published snapshot. HCU_C3_OBJECTS_SYNTHETIC=1
# publishes a synthetic object snapshot until the CE publisher fills the bank. The table header is generated
# per package by tools/hcu_c3_objects_table.py into HCU_C3_OBJECTS_GEN.
HCU_C3_OBJECTS ?= 0
HCU_C3_OBJECTS_SYNTHETIC ?= 0
HCU_C3_OBJECTS_GEN ?= build/c3/objects/gen
ifeq ($(HCU_C3_OBJECTS),1)
EE_CFLAGS += -DHCU_C3_OBJECTS=1 -DHCU_RENDER_OBJECTS_EE=1 -I$(HCU_C3_OBJECTS_GEN)
ifeq ($(HCU_C3_OBJECTS_SYNTHETIC),1)
EE_CFLAGS += -DHCU_C3_OBJECTS_SYNTHETIC=1
endif
EE_OBJS += $(WORLD_OUTPUT)/stream/hcu_render_objects.o $(WORLD_OUTPUT)/stream/hcu_render_bounds.o $(WORLD_OUTPUT)/stream/hcu_fx_bitmap.o
$(WORLD_OUTPUT)/stream/hcu_fx_bitmap.o: src/stream/hcu_fx_bitmap.c src/stream/hcu_fx_bitmap.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -D_EE $(EE_INCS) -I$(ENGINE)/src -Isrc \
		-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@
$(WORLD_OUTPUT)/stream/hcu_render_bounds.o: src/stream/hcu_render_bounds.c src/stream/hcu_render_bounds.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -D_EE $(EE_INCS) -I$(ENGINE)/src -Isrc \
		-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include \
		-I$(HCU_ROOT)/port/ps2/include -c $< -o $@
$(WORLD_OUTPUT)/stream/hcu_render_objects.o: src/stream/hcu_render_objects.c src/stream/hcu_render_objects.h src/stream/hcu_render_bounds.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) -D_EE $(EE_INCS) -I$(ENGINE)/src -Isrc \
		-I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include \
		-I$(HCU_ROOT)/port/ps2/include -I$(HCU_ROOT)/source \
		-I$(HCU_ROOT)/port/include -fshort-wchar \
		-I$(HCU_ROOT)/source/cseries -DHALO_PS2=1 \
		-include $(HCU_ROOT)/port/ps2/include/halo_ps2_prefix.h \
		-c $< -o $@
endif

ifeq ($(WORLD_HCU_LINK_PROBE),1)
# Diagnostic-only granularity lets the combined link discard unreferenced
# parent functions/data; it does not alter behavior of retained sections.
EE_CFLAGS += -ffunction-sections -fdata-sections
EE_LDFLAGS += -Wl,--gc-sections
endif
ifeq ($(WORLD_HCU_LINK_PROBE),1)
# The optical file reader calls fileXio. A relink of an out-of-date file.o
# must see the same library the gameplay link uses.
WORLD_FILEXIO ?= 1
endif
WORLD_FILEXIO ?= 0
ifeq ($(WORLD_FILEXIO),1)
# HCU gameplay startup owns module reuse/load and FileXio initialization;
# non-HCU users selecting this reader must provide the same startup service.
EE_CFLAGS += -DHALO_FILE_USE_FILEXIO
EE_INCS += -I$(PS2SDK)/ee/rpc/filexio/include
EE_LIBS += -lfileXio
EE_LIBS += -lpatches
EE_LIBS += -lsdr
endif
EE_DVP = dvp-as

.PHONY: all parent-objects
all: $(EE_BIN)
parent-objects: $(EE_OBJS)
$(EE_OBJS): tools/ee-world.mk
-include $(EE_OBJS:.o=.d)

# Consume the pinned readback fix directly; the existing installed debug archive
# is otherwise unchanged. These strong symbols prevent its old screenshot.o loading.
$(WORLD_OUTPUT)/platform/screenshot_sdk.o: submodules/ps2sdk/ee/debug/src/screenshot.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

$(WORLD_OUTPUT)/visibility_adapter.o: $(WORLD_VIS_SOURCE)
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

$(WORLD_OUTPUT)/render/vis.o: $(ENGINE)/src/render/vis.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Dvis_run=halo_upstream_vis_run -c $< -o $@

$(WORLD_OUTPUT)/%.o: $(ENGINE)/src/%.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@

$(WORLD_OUTPUT)/vu1/world.o: $(ENGINE)/src/vu1/world.vsm $(ENGINE)/src/vu1/bsp.vsm $(ENGINE)/src/vu1/model.vsm
	@mkdir -p $(@D)
	cd $(ENGINE) && $(EE_DVP) src/vu1/world.vsm -o $(abspath $@)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal

$(WORLD_OUTPUT)/stream/hcu_boot_diag.o: src/stream/hcu_boot_diag.c src/stream/hcu_boot_diag.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_boot_screen.o: src/stream/hcu_boot_screen.c submodules/ps2sdk/ee/debug/src/scr_printf.c
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_boot_entry.o: src/stream/hcu_boot_entry.S
	@mkdir -p $(@D)
	$(EE_CC) -G0 -c $< -o $@

$(WORLD_OUTPUT)/stream/hcu_irx_unpack.o: src/stream/hcu_irx_unpack.c src/stream/hcu_irx_unpack.h
	@mkdir -p $(@D)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -Isrc -c $< -o $@

$(WORLD_OUTPUT)/stream/iomanx.lz4: $(PS2SDK)/iop/irx/iomanX.irx tools/pack_hcu_irx.py
	python3 tools/pack_hcu_irx.py $< $@
$(WORLD_OUTPUT)/stream/filexio.lz4: $(PS2SDK)/iop/irx/fileXio.irx tools/pack_hcu_irx.py
	python3 tools/pack_hcu_irx.py $< $@
$(WORLD_OUTPUT)/stream/libsd.lz4: $(PS2SDK)/iop/irx/libsd.irx tools/pack_hcu_irx.py
	python3 tools/pack_hcu_irx.py $< $@
$(WORLD_OUTPUT)/stream/sdrdrv.lz4: $(HCU_SDRDRV_IMAGE) tools/pack_hcu_irx.py hcu_diag_irx_refresh
	python3 tools/pack_hcu_irx.py $< $@
