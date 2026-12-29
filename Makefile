DEVKITPRO ?= /opt/devkitpro
DEVKITARM ?= $(DEVKITPRO)/devkitARM
MP_LANG ?= auto
export MP_LANG
CC_HOST ?= cc
HOST_FLAGS = -std=c11 -O2 -Wall -Wextra -Werror -pedantic
.DEFAULT_GOAL := native
.PHONY: native test

native:
	DEVKITPRO="$(DEVKITPRO)" DEVKITARM="$(DEVKITARM)" GAME_DISC="$(GAME_DISC)" $(ASSET_PYTHON) scripts/build_native.py
	@mkdir -p dist/native/3ds/maxpayne
	cp build/native/maxpayne-native.3dsx dist/native/3ds/maxpayne/maxpayne.3dsx

build/host/test-native-presentation: tests/test_native_presentation.c source/native/presentation.c source/native/presentation.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_native_presentation.c source/native/presentation.c -lm -o $@

build/host/test-native-scene: tests/test_native_scene.c source/native/portal.c source/native/portal.h source/native/scene.c source/native/scene.h source/native/room.h source/native/touch.c source/native/touch.h source/native/trigger_contact.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_native_scene.c source/native/scene.c source/native/touch.c source/native/portal.c -lm -o $@

build/host/test-campaign-ballistics: tests/test_campaign_ballistics.c source/native/campaign_combat.c source/native/combatants.h source/native/campaign_combat.h source/native/game_rules.h source/native/campaign_world.h source/native/director.h source/native/scene.c source/native/scene.h source/native/particle_layer.h source/native/npc_ai.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_campaign_ballistics.c source/native/campaign_combat.c source/native/scene.c -lm -o $@

build/host/test-visual-tracks: tests/test_visual_tracks.c source/native/lighting.h source/native/particle_track.h source/native/animation_timing.h source/native/particle_layer.h source/native/weapon_timing.h source/native/comic_panels.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_visual_tracks.c -lm -o $@

build/host/test-mesh-order: tests/test_mesh_order.c source/native/mesh_order.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_mesh_order.c -lm -o $@

build/host/test-mesh-split: tests/test_mesh_split.c source/native/mesh_split.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_mesh_split.c -lm -o $@

build/host/test-particle-share: tests/test_particle_share.c source/native/particle_share.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_particle_share.c -lm -o $@

build/host/test-world-depth: tests/test_world_depth.c source/native/world_depth.h source/native/sampling.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_world_depth.c -lm -o $@

build/host/test-npc-ai: tests/test_npc_ai.c source/native/npc_ai.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_npc_ai.c -lm -o $@

build/host/test-campaign-bounds: tests/test_campaign_bounds.c source/native/campaign_bounds.c source/native/campaign_bounds.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_campaign_bounds.c -lm -o $@

build/host/test-native-nav: tests/test_native_nav.c source/native/campaign_nav.c source/native/campaign_nav.h source/native/director.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) tests/test_native_nav.c -lm -o $@

build/host/test-native-voice: tests/native_voice_probe.c source/native/audio_bank.c source/native/audio_bank.h source/native/ui.h
	@mkdir -p build/host
	$(CC_HOST) -std=c11 -O2 -Wall -Wextra -Werror -pthread -Itests/audio_host -Isource/native tests/native_voice_probe.c -lm -o $@

build/host/test-pose-frame-cache: tests/test_pose_frame_cache.c source/native/pose_bank.c source/native/pose_bank.h source/native/bone_pose.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) -Isource/native tests/test_pose_frame_cache.c -lm -o $@

build/host/test-native-gyro: tests/native_gyro_probe.c source/native/gyro.c source/native/gyro.h tests/ui_host/3ds.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) -Itests/ui_host -Isource/native tests/native_gyro_probe.c -lm -o $@

build/host/test-stereo-comfort: tests/test_stereo_comfort.c source/native/stereo_comfort.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) -Isource/native $< -lm -o $@

build/host/test-save-recovery: tests/test_save_recovery.c source/native/save.c source/native/save.h
	@mkdir -p build/host
	$(CC_HOST) $(HOST_FLAGS) $< -o $@

test: build/host/test-stereo-comfort build/host/test-mesh-order build/host/test-mesh-split build/host/test-native-presentation build/host/test-particle-share build/host/test-world-depth build/host/test-campaign-bounds build/host/test-native-gyro build/host/test-native-scene build/host/test-campaign-ballistics build/host/test-npc-ai build/host/test-native-nav build/host/test-native-voice build/host/test-pose-frame-cache build/host/test-save-recovery build/host/test-visual-tracks
	./build/host/test-visual-tracks
	./build/host/test-stereo-comfort
	./build/host/test-save-recovery
	./build/host/test-native-presentation
	./build/host/test-campaign-bounds
	./build/host/test-native-gyro
	./build/host/test-native-scene
	./build/host/test-campaign-ballistics
	./build/host/test-mesh-order
	./build/host/test-mesh-split
	./build/host/test-particle-share
	./build/host/test-world-depth
	./build/host/test-npc-ai
	./build/host/test-native-nav
	./build/host/test-native-voice
	./build/host/test-pose-frame-cache
	python3 tests/test_voice_bank.py
	python3 tests/test_comic_audio.py
	$(ASSET_PYTHON) tests/test_comic_panels.py
	python3 tests/test_kf2_primitives.py
	$(ASSET_PYTHON) tests/test_decal_fade.py

.PHONY: native-full
GAME_DISC ?= game
CAMPAIGN_CACHE ?= build/campaign-source
CAMPAIGN_DIR ?= dist/native/3ds/maxpayne/campaign
ASSET_PYTHON ?= python3
CAMPAIGN_TEXTURE_LIMIT ?= 512
VOICE_DISC ?=
VOICE_LANGUAGE ?= en

.PHONY: campaign-assets
campaign-assets:
	$(ASSET_PYTHON) scripts/campaign_source.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)"
	$(ASSET_PYTHON) scripts/pack_campaign.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)" --texture-limit $(CAMPAIGN_TEXTURE_LIMIT)
	$(ASSET_PYTHON) scripts/pack_campaign_events.py "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)" --disc "$(GAME_DISC)"
	$(ASSET_PYTHON) scripts/pack_campaign_rules.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_bounds.py "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_room_surfaces.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_nav.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_media.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_audio.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)/audio.bank"
	$(ASSET_PYTHON) scripts/pack_campaign_cast.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_faces.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_cameras.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)/cameras.pak"
	$(ASSET_PYTHON) scripts/pack_campaign_poses.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_cues.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_items.py "$(GAME_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)"
	$(ASSET_PYTHON) scripts/pack_campaign_particles.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)/particles.pak"
	$(ASSET_PYTHON) scripts/pack_campaign_projectiles.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)/projectiles.bin"
	$(ASSET_PYTHON) scripts/pack_campaign_moves.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)/moves.anim"
	$(ASSET_PYTHON) scripts/pack_campaign_movies.py "$(GAME_DISC)" "$(CAMPAIGN_DIR)"
	$(if $(strip $(VOICE_DISC)),$(ASSET_PYTHON) scripts/pack_voice.py "$(GAME_DISC)" "$(VOICE_DISC)" "$(CAMPAIGN_CACHE)" "$(CAMPAIGN_DIR)" --other-language "$(VOICE_LANGUAGE)",@true)

native-full: native
	DEVKITPRO="$(DEVKITPRO)" GAME_DISC="$(GAME_DISC)" $(ASSET_PYTHON) scripts/package_campaign.py "$(CAMPAIGN_DIR)" dist/native-full/3ds/maxpayne/maxpayne.3dsx

.PHONY: installer-code
installer-code:
	DEVKITPRO="$(DEVKITPRO)" DEVKITARM="$(DEVKITARM)" MP_CODE_ONLY=1 MP_LANG=en $(ASSET_PYTHON) scripts/build_native.py
	DEVKITPRO="$(DEVKITPRO)" DEVKITARM="$(DEVKITARM)" MP_CODE_ONLY=1 MP_LANG=ru $(ASSET_PYTHON) scripts/build_native.py
	DEVKITPRO="$(DEVKITPRO)" DEVKITARM="$(DEVKITARM)" MP_CODE_ONLY=1 MP_MINI_CIA=1 MP_LANG=en $(ASSET_PYTHON) scripts/build_native.py
	DEVKITPRO="$(DEVKITPRO)" DEVKITARM="$(DEVKITARM)" MP_CODE_ONLY=1 MP_MINI_CIA=1 MP_LANG=ru $(ASSET_PYTHON) scripts/build_native.py
	$(ASSET_PYTHON) scripts/bundle_builder_code.py
