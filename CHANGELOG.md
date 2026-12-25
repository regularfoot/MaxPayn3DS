# Changelog

## 0.4.6 — 2026-12-25

- Fix a Ragna Rock fight where an enemy stranded on the upper level could keep Jack Lupino from appearing. Pursuing enemies can now drop to a lower route after checking that they can land safely.
- Stop Max from walking through closed cellar doors at the top of the stairs in Part III, Chapter 5.
- Correct black rectangles around stained glass and neon projections. Rebuild the full 3DSX to update the affected maps.
- On New 3DS, gunfire, fire and explosions briefly light nearby walls and floors.
- Cache more animation frames when memory allows. Textures still take priority.

## 0.4.5 — 2026-12-19

- Add **Turok Style** as a fifth preset on Old and New 3DS. Move with ABXY and aim with the Circle Pad at the same time.
- Press L to fire, R while moving to shoot-dodge and D-Pad Down to jump. Tap the Bullet Time meter to toggle slow motion.
- Save the preset and show its bindings in English and Russian. Switching back restores the previous Swap Sticks preference.

## 0.4.4 — 2026-12-19

- Launch directly from the HOME Menu with the optional Mini CIA, custom icon and antialiased banner.
- The Windows and macOS installers include the matching English or Russian Mini CIA alongside the full 3DSX. Existing 0.4.3 users can download Mini separately.
- Mini reads resources from `/3ds/maxpayne/maxpayne.3dsx` and shares saves and settings with HBL. No second copy of the game data is needed.

## 0.4.3 — 2026-12-19

- Fix the Windows installer stopping at **[11/20] Characters** when looking up character models inside Xbox archives.
- Use the same archive paths on Windows and macOS for sound definitions, facial expressions, item and weapon textures, and navigation files.
- Add a regression test for Windows path separators. Gameplay, saves and settings are unchanged.

## 0.4.2 — 2026-12-18

- Add **Options → Controls → Swap Sticks** on New 3DS. Enable it to move with the C-Stick and aim with the Circle Pad in the campaign and practice modes.
- Show the active layout in the controls menu and update the movement hints when switching. Keep each stick’s dead zone and apply aim sensitivity to the camera.
- Save the layout across restarts. Earlier settings default to the standard layout. Old 3DS keeps that layout even when sharing an SD card with New 3DS.

## 0.4.1 — 2026-12-18

- Put one uncompressed original Xbox ISO, XISO or MDF beside the launcher. You can keep its filename.
- The installer now finds game partitions at additional sector offsets and checks compatible animation code even when the full `default.xbe` checksum differs.
- Both reference discs (PAL and NTSC-U) were tested. Additional checks used modified copies of those discs. Other retail revisions still need confirmation.
- Keep gameplay, settings and saves unchanged from 0.4.0.

## 0.4.0 — 2026-12-18

- On New 3DS, lift midtones in room lightmaps, strengthen distance haze inside the existing fog range, and direct contact shadows away from the main light. Gunshots briefly light nearby characters.
- Distribute slow snowfall near the player within the original emitter bounds. Red flakes are already falling at different heights after loading a nightmare.
- Check manual save slots during the intro and reuse verified labels when opening Load. Recheck quicksaves, autosaves and the selected slot on disk.
- Choose texture detail automatically on Old and New 3DS. New 3DS uses vertical supersampling when the GPU has time for it and returns to native resolution for stereo. Remove the Graphics page from both menus. Existing settings and saves remain compatible.
- Reduce work on moving geometry and enemy line of sight. Prepare nearby character models during loading and skip off-screen characters outside the visible doorway.
- Fix the police escort and the scientist's route around low obstacles. Keep control with the opening sequence until the player reaches the starting position.
- Fix doors that missed the player, breakable windows, the shipyard lock and the laboratory mine that opens the airlock. Follow the intended switch conditions when an impact destroys an object.
- Fix footing at stair landings, rubble, plank seams, the lowered bridge and the crane railing. Prevent the player from entering solid posts at room boundaries.
- Carry bodies, weapons, ammunition and casings on moving platforms. Release unsupported bodies and pickups in older saves. Keep pickups aligned with moving drawers.
- Use the original casing velocities and bounce data. Let grenades fall away from characters after slow impacts. Check diagonal laser beams against their actual paths and allow aiming higher at the elevator explosives.

## 0.3.2 — 2026-12-14

- Add **Performance**, **Quality** (default) and **Maximum** under **Options → Graphics** on New 3DS. Performance retains the previous graphics settings. Old 3DS keeps its existing rendering budget.
- In Quality and Maximum, load more 512-pixel environment textures and panoramic skies up to 2048 pixels wide when the disc and available memory allow. Sharpen texture filtering, soften character lighting and add contact shadows for nearby characters. If a detailed sky cannot fit, keep the complete lower-resolution sky.
- In Maximum, render twice the vertical resolution in 2D and downsample to the top screen. Raising the 3D slider switches to native stereo. Lowering it restores supersampling.
- Reveal graphic novel panels in time with narration on both models. Press **A** or tap **Show Full Page** to reveal the rest of the page without cutting off the voice track.
- Improve transitions at the end of scripted animations. Restore intermediate particle frames and changes in color and opacity, correct the Commando flash, and smooth transparency on lenses and visors.
- Remember a reload press while the current action finishes. Changing the equipped weapon clears the pending request.
- Rebuild from your Xbox image to include the new textures, particle sequences and panel timings. Existing saves and settings remain compatible.

## 0.3.1 — 2026-12-14

- Show the chapter and room from the intact save copy that the game will load. Continue and Quickload are disabled when neither copy of the corresponding slot passes verification.
- Keep the last working checkpoint after an SD write fails. A level can still start and save checkpoints if the background save thread cannot start. In this case saving may briefly pause gameplay.
- Skip empty pages when tapping through Load Game and return to the first occupied page after the last one.
- Return to the menu that opened Aim or Gyroscope when using Back or B, including the shortcuts under Controls.
- Add regression checks for damaged saves, interrupted writes, menu navigation, HBL language and version labels, and camera order from the train chase through the manor and rooftop finale. The save format is unchanged.

## 0.3.0 — 2026-12-13

- Restore the original camera movement on grenade and M79 detonations during gameplay.
- Preserve the roll of scripted cameras when drawing smoke and muzzle flashes. The Part II prologue includes shots rolled through 90 degrees, where camera-facing effects could collapse to a line.
- Keep combat and autosaving out of the brief black lead-in to scripted chapter openings. The original camera script returns control at the playable spawn. This also repairs existing Part III, Chapter 5 entry saves where the waiting mercenary fired an M79 before the intro began.
- Fix the bunker scientist's escort route around the railing, off the stopped lift and onto the raised airlock console. Unarmed, nonreactive companions no longer acquire Max as an enemy from sight or gunfire.
- Let NPCs take a small, collision-checked offset around a flat navigation corner instead of endlessly retrying a blocked straight segment. Both legs must have real floor support and body clearance; closed walls and raised route nodes retain their collision. This fixes Mickey getting stuck in the courtyard on his way to the laundromat.
- Add physical escort regressions for the subway cop, Mickey and the storage scientist. English and Russian data pass at 20 and 60 Hz. The original bunker quicksave also reaches the next level in the collision replay; Old-profile Azahar replays cover the scientist and Mickey. This is targeted coverage, not a complete manual playthrough of every NPC.
- Restore the training combat encounters and repeatable six-enemy practice rounds.
- Improve footing when Max lands on the exterior ledge during the helicopter attack. Explosions also respect the original blocking flags on movable objects, including the tower on the final roof.
- Restore scripted widescreen transitions, selected character facial cues and bone attachments used by animation effects.
- Verify 67 campaign transitions, all 69 map openings and 15,306 animation endpoint cases. The bunker scientist route was confirmed on a physical console. Targeted Azahar checks covered the Punchinello scene, the rolled camera in the Part II prologue and the M79 blast.

## 0.2.9 — 2026-12-10

### Camera and rendering

- Fix geometry intruding into the view when Max has a wall behind him or the camera crosses a room opening. Overlapping stencil passes cover the near-plane seam without changing world depth.
- Keep the widened gameplay lens within the camera's collision clearance, including stereo. Hide Max's body when the camera enters his coat; authored cinematic cameras retain their framing.
- Soften the exposed edges of horizontal nightmare blood surfaces, including the cradle platform. Small alpha charts preserve the original texture, lighting and collision geometry, with no fade across internal triangle seams or joins to the narrow trail. The established Alpha Order and campaign sky fog remain in use.
- Keep restored nightmare-trail collision separate from its original transparent drawing material.

### Campaign interactions

- Show a container's contents as its opening animation begins. The original script still decides when the items can be collected.
- Keep Max supported while his feet overlap a narrow flat ledge instead of snapping him onto a nearby lower surface. This improves the final thin trail in the second nightmare; stepping beyond the edge still starts a fall.
- Clear old movement targets and patrol routes on scripted teleports. This fixes Max walking down the subway corridor while drawing his pistols in the corpse-discovery scene, and applies to reused cinematic characters elsewhere.
- Fix the terminal door after the fire valve in `p3_l2b-1`. Small floor-level exit sensors now recognize standing contact and run their original transition scripts. A scan of all 69 maps identified 21 qualifying sensors. Damage zones, one-way closures and larger exit sensors keep their existing contact ranges.

### Updating and validation

- Rebuild with the Windows or macOS launcher to include the new level conversion and English/Russian port engines. Existing saves and settings remain compatible.
- The tester confirmed the near-wall camera fix, immediate container contents, nightmare footing and the terminal-door transition on a physical 3DS. The console-tested English build is retained locally for comparison.
- Targeted Azahar checks covered the door from the console save on Old and New profiles, camera clipping and blood edges. Three original floor-exit chains pass standing, crouched, disabled, wrong-room and separation checks. Native checks also passed all 67 campaign transitions, 69 level openings and 15,306 forward/reverse animation-endpoint cases, including pause/resume. These are script-completion checks, not a visual audit of every cutscene. The new blood-edge appearance is awaiting physical-console confirmation.

## 0.2.8 — 2026-12-09

### Performance and cameras

- Prepare the next frame while the top screen finishes displaying the previous one. Wait for the GPU before reusing shared vertices and for a pending screen swap before submitting either eye. This avoids an extra refresh delay when a frame runs long.
- Warm nearby animation keys and restored faces and pickups during loading. Both console families can use spare memory for more animation pages. The cache yields space to graphics when needed. Loading can take a little longer.
- Reuse identical skeletal poses, skip redundant interpolation reads and remove unused copies of equipment from 47 campaign models. Body textures, geometry and attachment points are preserved.
- Reuse nearby collision triangles for camera, movement and ground checks. Moving surfaces invalidate the cache. Crowded queries fall back to the full search.
- Smooth camera movement near obstructions, keep the subject framed during death shots and restore the gameplay view after orbiting in pause.

### Campaign and combat

- Restore walkable support at 14 bends in the second nightmare’s red trail. The original gaps and fall triggers remain.
- Match spherical trigger contact more closely on the Part II drawbridge. Correct moving hazard contacts on the crane route. Bodies and loose objects follow their support and can fall when it moves away.
- Respect visibility when guards acquire Max and when crane snipers track him. Scripted wake-ups still work and the original damage values are unchanged.
- Fix premature fire closures near the restaurant trolleys, including recovery for affected checkpoints. Small actors use their own dimensions. Push doors respond to shoulder contact on either leaf.
- Restore the scripted mansion door breach and the service shaft’s reaction to a passing projectile. Painkillers retain the ordinary inventory limit and cost one per use.

### Effects, audio and HUD

- Correct spotlight blending in the bank and on the dance floor. Preserve halo gradients and keep translucent light volumes from hiding smoke. The established decal order and campaign sky fog are unchanged.
- Preserve depth on physical translucent surfaces such as water tanks. Keep bubbles below each cooler’s lid and give nearby flames space in the particle pool.
- Match graphic novel narration to the disc’s page tables, preserving intentionally silent pages. Clear the reload label on completion or interruption.

### Installation and checks

- The Windows and macOS launchers build a complete 3DSX from your own supported Xbox image using the bundled English or Russian port engine. Download a fresh copy and run the builder again for the updated embedded assets. Replace the game files and keep saves and settings.
- Checks covered 67 campaign transitions, 300 nightmare path traversals at 20, 30 and 60 Hz, and a comparison of all 47 converted character bodies. Collision results matched the previous implementation in a movement and camera comparison across 600 rooms. Targeted emulator tests covered save restoration and normal painkiller consumption. Physical-console performance for this release is still unmeasured.

### Emulator timing

These are in-game timings in Azahar, comparing the development build immediately before the performance work with 0.2.8. Each value is the median of three runs of the first 300 frames. The combat test uses the opening of `end_combat` with 30 actors. The hitch test restores the same mansion save just before the door opens. Loading time is excluded.

| Profile and display | Combat FPS before → after | Longest mansion frame before → after |
| --- | ---: | ---: |
| Old 3DS, 2D | 29.0 → 58.0 | 120 → 45 ms |
| New 3DS, stereo | 19.9 → 27.5 | 337 → 22 ms |

Compare each row with itself because stereo renders both eyes. Occasional long frames remain, particularly in the crowded scene. Console results depend on the scene, hardware and SD card.

## 0.2.7 — 2026-11-30

- Fixed the black screen after the “Murderer!” cry in the Part II prologue. A 0.0001-second authored relay animation never reached its endpoint because the director divided its time by a minimum of 0.001 seconds. Short clips now reach their real final transform and dispatch completion events, including reverse playback and pause/resume.
- Restored externally triggered NPC wake-up when a script switches from `nonreactive` to `idleuntilenemyseen`, as well as `idle`. Enemies still wait for their authored opponent and activation cue; the subway rat encounter and passive ambient rats retain their original behavior.
- Clear stale airborne velocity and shoot-dodge state on scripted NPC teleports. When loading an already damaged checkpoint, recover a protected, non-hostile story actor only if its completed jump left it below every navigation floor in its room. This repairs the affected Vinnie chase save without snapping normal live jumps or ordinary enemies onto the floor. The original cause of that saved failed jump remains unconfirmed.
- Restored outdoor breath effects at the authored head/neck attachment instead of the actor’s feet. Effects follow the cached rendered bone without another pose calculation or animation read. Bone-specific stop commands no longer stop unrelated emitters. Breath can replace ambient snow when the fixed particle pool is full, while preserving combat effects and the existing memory limit. Bindings are restored when loading saves.
- Moved the interaction exclamation mark above and to the right of the aiming point, changed it to gray, and kept the aiming dot visible.
- Added animation-endpoint and complete level-opening checks to campaign packaging. An optional cinematic-start audit reports cases requiring scene context separately instead of counting them as passed.

Validation: the reported nightmare scene completes on a physical 3DS. Old-profile Azahar replays covered the user’s pre-door save through the next chapter’s opening and return of control, the already blocked scene save, the train chase, and both final rooftop cuts. Automatic checks passed 15,306 forward/reverse endpoint cases on 69 maps, all level openings and event tables, and 67 campaign transitions. Of 141 cinematic start points, 129 completed in isolation, eight more in their full level openings, and three in native emulator replays; one unreferenced original camera chain was left unchanged. This is a script-completion audit, not a visual inspection of every cutscene. Existing saves and settings remain compatible.

## 0.2.6 — 2026-11-30

- Fixed excess moving-platform momentum during scripted shoot-dodges, including Max and Vinnie's jumps from the train onto the Chapter 7 roof. Cinematic trajectories no longer add the support's velocity; player-controlled jumps retain their existing behavior.
- Fixed exact landing contacts missing zero-thickness script detectors because of floating-point rounding. This lets the original Chapter 7 window-entry script disable its invisible support and drop Max onto the real floor. The shared contact check also covers standing and crouched characters on similar detectors elsewhere.
- Keep short ambient loops up to 128 KiB resident within the existing bounded sound cache. The laundry's washing-machine loop no longer needs to stream its tail during every cycle; identical emitters and voice-language variants share the cached data.
- Flush save writes to storage and verify the written header and full payload checksum before reporting success. Retry failed background checkpoints after a five-second delay instead of losing the pending autosave request. Existing save formats remain compatible.
- Show chapter and room together in save-slot labels, and log checkpoint positions and the exact save bank selected for loading to help diagnose console-only failures.
- Restored the approved poster with the original game screenshots, current lower-screen HUD, and bullet/red-trail title treatment. Removed the version label so the artwork can be reused.

Validation: host checks cover landing contacts, ambient-loop sharing and playback, save selection and recovery, and the existing campaign rules. Targeted Old 3DS Azahar replays covered both train-jump landings, the window-entry drop, saving and reloading all four first-page manual slots in Chapter 6, retrying an injected background-save failure, and both laundry emitters. Campaign progression checks passed all 67 transitions. The tester also confirmed that saves work on a physical Old 3DS. The latest train, window-entry and laundry changes still require console verification.

## 0.2.5 — 2026-11-30

- Fixed death and scripted-failure retries loading a save from another playthrough or chapter. Retrying now returns to the save loaded for the current run, or the latest successfully completed autosave, quicksave or manual save made during that run.
- Retry selection follows successful save operations, including background checkpoints, so copied files and differing console clocks cannot redirect it. Campaign, tutorial and Last Challenge retry points stay scoped to their mode.
- If a saved bank is damaged, retry checks its checksum and uses an intact point from the current run. Failed writes and browsing the load menu do not change the retry point. Existing save files remain compatible.

On a copy of console saves, Azahar on the Old 3DS profile reproduced the 0.2.4 failure from Chapter 5 to Chapter 1. The fix restored the exact loaded coordinates after death and the new coordinates after a subsequent background autosave. Pause-menu Y and Load Game → Quicksave restored the same position. Save regression checks cover legacy and future-dated files, failed writes, damaged banks, mode isolation and starting a new run. Physical-console verification of this fix is pending.

## 0.2.4 — 2026-11-29

- Max keeps his footing when stepping from a landing onto descending stairs and when crossing seams on sloped rubble. Stepping off a ledge with no reachable floor still starts a fall.
- Fixed rooms disappearing as the camera crosses a landing between floors. The camera and renderer now follow the room boundaries from Max's feet to the camera.
- Fixed Max and Vinnie's jumps in the train chase. They carry the train's motion into the jump, cross into the destination room, and land on the platform before control returns.
- Scripted characters keep their pose during timed pauses, including Horst and the escorted scientist. Max's double updates his grip when his weapon changes and when an older save is loaded.
- The converter preserves more of the original detail in character clothing. The runtime loads textures up to 256 pixels per side on Old 3DS and 512 on New 3DS, with a smaller size available when memory is tight. Rebuild the character assets from your Xbox disc using the [upgrade instructions](README.md#build-and-install).

Azahar checks covered both stair flights, the broken-wall ramp and the train chase. The campaign regression checks covered all 67 level transitions. Physical-console confirmation of the latest stair and room-visibility fixes is pending.

## 0.2.3 — 2026-11-29

- Restored the quicksave row beside the pause heading at the top of the screen. Press **X** to quicksave or **Y** to quickload, tap either shortcut, or select it with the D-Pad and **A**. Quickload becomes available when a quicksave exists.
- Restored the scripted wake-up for the ambush at the start of Part I, Chapter 6. The enemies wait for their alert cue before drawing weapons.
- NPCs now walk across room boundaries during scripted camera shots, including the first gunman’s entrance in the prologue.
- Reduced graphics memory use when turning toward groups of characters. NPCs share identical weapon textures with Max. If a required graphics allocation still fails, the game releases cached animation data in stages and streams those frames on demand.
- Restored the original opening movies before the main menu. They play once per launch and can be skipped with a button or a tap.
- Fixed the white patch that appeared on an extinguisher after a hit. The jet now runs for its authored duration, follows the nozzle, and deposits foam on the surfaces it hits. Scripted debris from other breakables also follows the emitter's orientation, clears its source mesh and uses the level's gravity.
- Added stationary gyro calibration and an adjustable dead zone from 0 to 5 degrees per second in steps of 0.5. Both work in campaign and practice. The gyro controls have more space on the touch screen.
- Fixed tilted pickups and weapons lying flat in racks. Corrected missing or mismapped surfaces when converting weapon, pickup and character models. Regenerate model assets when upgrading.
- Kept weapon icons inside their touch-screen buttons during use and reload. Restored the intended size and lifetime of fire and smoke near walls.
- Renamed the port **MaxPayn3DS** in the main menu and Homebrew Launcher. Existing save and settings paths are compatible.

The extinguisher and startup movies were confirmed on a physical 3DS. Emulator checks also covered six extinguisher activations and 17 other breakable-object activations. The restored menu row was tested with simulated touch and button input in Russian and English. On a copy of a console quicksave, turning on the Chapter 6 stairs reproduced the level error in the previous build. The fix passed repeated camera sweeps with up to 12 characters on the draw list. In the prologue replay the gunman’s displacement on the doorway frame dropped from 1.025 m to 0.025 m. The campaign tests also cover the ambush trigger and 67 level transitions.

## 0.2.2 — 2026-11-28

Early-access Old 3DS animation-streaming and menu-navigation update.

- Read ahead up to 16 animation frames per page on Old 3DS using a bounded 64-page cache, prepared after stage assets have loaded. Keep at least 4 MiB of linear memory free at allocation time and cap the optional pool at 2 MiB.
- Reduce the cache to eight frames per page when memory is limited, with the original four-frame cache as fallback. New 3DS retains the original cache policy.
- Evict the optional pool and retry when critical textures, geometry or the stereo target cannot allocate memory. Keep Max's resident movement animations available.
- Record animation read counts, bytes read and cache size in the existing performance log for hardware comparisons.

- Navigate touch-menu tiles by their on-screen positions with the D-Pad and Circle Pad, replacing the old linear list order. Preserve the selected column through full-width Continue/Resume tiles.
- Skip unavailable entries, continue vertically across settings/save pages, and stop at the menu edges instead of wrapping unexpectedly.
- Add directional hold-repeat while retaining faster numeric sensitivity adjustment and single-press toggles. Ignore conflicting diagonal stick edges.
- Start on Continue when an autosave exists, otherwise New Game; keep left/right for changing selected settings and B for returning.

Validation: on a deterministic workload using the original animation data, read requests fell from 1,338 to 234 with identical matrix checksums. This measures file access, not console FPS. Synthetic tests cover memory budgets, allocation failure, eviction and page ends; retail checks cover both Max models and all 362 animation clips. Hardware performance still needs comparison on the same save and camera route.

## 0.2.1 — 2026-11-28

Early-access interface readability update for Old 3DS and New 3DS. Includes all changes from 0.2.0.

- Render antialiased Latin and Cyrillic text at each final display size throughout menus, the weapon picker and the closed weapon panel, replacing scaled one-bit glyphs.
- Bake the health silhouette directly at HUD resolution for a sharper outline without repeated resizing.
- Enlarge the chapter label to 14 pixels with fitting for long labels, and the painkiller count to 20 pixels.
- Vertically center one- or two-line objectives using glyph bounds while retaining the same left alignment.
- Smooth the enlarged weapon icon without moving or resizing it when reload or empty status appears. Wrap long touch-menu labels instead of clipping them.
- Regenerate the lower-screen font and silhouette from the local font and personal disc data. Reject outdated UI assets during the native build with instructions to rebuild them.
- Update the README with the UI-only asset refresh command; existing campaign data and voice banks can be reused.

Validation: native Russian/English UI checks cover antialiasing, text clipping, packed-font validation, touch navigation, settings migration and the fixed weapon icon. One- and two-line objective layouts were checked in both languages. The full ARM build, existing host checks and local Russian archive checks passed. Physical-console verification remains necessary.

## 0.2.0 — 2026-11-28

Early-access touch-interface update for Old 3DS and New 3DS. Includes the graphics, performance, combat and collision fixes listed under 0.1.1.

### Lower screen and menus

- Replace list menus with large touch tiles and a shared upper-right Back target; retain physical navigation.
- Show four compact gameplay settings or save slots per page. Add draggable aiming sliders, touch adjustment buttons and full-row toggles.
- Move captions, notices and journal content to the darker lower edge and keep the loading meter near the bottom.
- Use native integer pixel coordinates for menu boundaries, lines and touch targets.
- Add the approved compact HUD: enlarged proportional health silhouette, upper-right weapon panel and two-line full-width objective strip. Keep Bullet Time and Crouch at the lower left and move journal access into pause.
- Keep the enlarged weapon icon at a fixed position and size during reload and empty states. Melee weapons show no ammunition or reload/empty status.
- Align comic-page, weapon-picker and animation-gallery touch input with the new buttons.

### Voice audio and build tools

- Add Russian/English voice selection under Sound when both languages are prepared from personal disc data. Keep interface text and comic lettering in the base language.
- Select subsequent speech without interrupting active playback or restarting audio streams. Select comic narration on each new page; optionally include alternate disc videos.
- Deduplicate identical PCM payloads in the combined bank and retain compatibility with single-language banks.
- Read existing settings files without losing sensitivity, graphics or control values when adding the voice preference.
- Allow private objective-translation overlays while keeping disc string tables and translations out of the repository.
- Document the optional second-disc build and update the poster to the new HUD and version 0.2.0.

### Graphics fixes and verification

- Retain the console-tested Alpha Order path and normal campaign sky fog. Includes the fixes for reported transparency/flicker regressions, explosion sprite squares, shotgun overlaps, glass masks and misplaced weapon smoke from 0.1.1.
- Host checks cover touch routing, settings pages, integer layouts, fixed icon pixels, voice-bank conversion/selection, scene controls, ballistics and navigation. Old 3DS Azahar checks cover touch menus, settings and a saved campaign HUD.
- The complete 0.2.0 release still requires physical-console verification; remaining hardware-specific artifacts and cutscene letterboxing are not claimed resolved.

## 0.1.1 — 2026-11-28

Early-access source update for Old 3DS and New 3DS.

### Graphics and effects

- Use the hardware-tested Alpha Order transparency path, drawing decals first and preserving submission order for the remaining transparent materials.
- Correct additive-particle fog blending that exposed rectangular sprite backgrounds, and calculate fog using the active projection's near plane.
- Cull proven overlapping opposite faces in weapon meshes to address partially transparent shotguns while preserving thin surfaces.
- Retain sharper alpha masks for glass and splinters, with lower-resolution mip levels for Old 3DS.
- Emit weapon smoke and flashes from the corresponding weapon sockets on authored animation cues, including both Berettas.
- Add independent environment and sky texture settings. New 3DS supports environment limits through 512 and sky limits through 1024. Old 3DS uses 128 for the environment and offers sky limits through 256. Changes apply on the next level load.

### Performance

- Batch compatible particle geometry and transparent draws while preserving the tested draw order.
- Reuse GPU state within each eye, cache shared particle drag calculations, and reduce per-vertex lighting work in busy scenes.
- Reduce pause-menu redraw work during settings adjustment and save configuration changes together when leaving the menu.

### Gameplay and collision

- Detect train contact in an adjoining tunnel before the moving train has registered with the receiving room, allowing the original fatal collision script to run.
- Detect contact from the falling lift hatch above the player and dispatch its authored damage event.
- Reserve projectile capacity for live gameplay objects so bursts of cosmetic debris and decals cannot consume every slot needed by grenades, damage volumes, and pickups.

### Controls, saves, and audio

- Add independent horizontal and vertical stick and touch sensitivity from 25% to 250%, in steps of 5%. Improve held-button adjustment and migrate previous configuration values.
- Write updated settings through a temporary file and recover an interrupted configuration write.
- Correct held ZR firing and the weapon-selection labels for alternate X/Y control layouts.
- Show Tutorial and Last Challenge autosaves in the load menu. Validate the selected save before leaving the menu and fall back to the older valid copy when the latest payload is damaged.
- Preserve adaptive retry death counts when restarting a level without a checkpoint.
- Restore the previous scoped view immediately after pause and resolve the orbit camera's room through the portals it crosses.
- Exclude HOME-menu and sleep time from active gameplay timers.
- Continue positional audio across cached and streamed sample boundaries when a sound becomes audible partway through playback.

### Verification and remaining work

- Passed host tests and scripted progression through all 67 campaign transitions with both PAL and NTSC data.
- Verified original lighting across 69 maps, 1,622 portals, and the animation and weapon-effect data against the supplied Xbox disc.
- Checked the combined build in Azahar on Old and New 3DS profiles, including graphics settings, stereoscopic intro rendering, quicksave loading, and scoped pause/resume. Train tests also covered the first station, an adjoining tunnel, a later train, and a safe platform position.
- The final combined 0.1.1 build still needs physical-console verification. Occasional graphical artifacts and Xbox cutscene letterboxing remain open work.

## 0.1.0

Initial early-access source release for Old 3DS and New 3DS. Includes the native campaign, stereoscopic rendering, touch-screen HUD, original graphic novels, saves, and build tools for supported PAL and NTSC Xbox discs.
