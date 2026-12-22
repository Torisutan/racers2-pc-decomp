# racers2-pc-decomp

A work-in-progress decompilation of **LEGO Racers 2** for Windows (`LEGO Racers 2.exe`, built with
MSVC 6.0 / DirectX 8): a C++ reimplementation whose goal is byte-identical output from the original
compiler, function by function.

**This repository contains no game code or data.** You need your own legally obtained copy of the game,
plus the original toolchain, to build or verify anything. Retail binaries, symbol maps, toolchains and SDKs
are deliberately excluded, as are the per-function "goldens" (disassembly of the original code) that the
matcher compares against.

## Layout

| Path | What |
|---|---|
| `src/`, `include/` | the reconstruction: one `src/` file per original object file; shared class layouts in `include/` |
| `tools/` | the match / audit pipeline (VC6 compile, instruction-level diff vs the original, byte-accuracy gate) |
| `docs/evidence/_db/dump/` | the project ledger (functions, match verdicts, PC/PS2 pairings) as JSONL |

<!-- STATUS:BEGIN -->
## Progress

*Generated 2026-12-22 from the project ledger by `tools/render_readme.py`.*

Byte-identical: **57.6 %** of game code bytes `#################.............`  
Byte-identical: **79.6 %** of game functions `########################......`

| Stage | Functions | Code bytes |
|---|---:|---:|
| Byte-identical with the original | 5,746 (79.6 %) | 608,159 (57.6 %) |
| Reimplemented, accepted near-match | 118 | 37,084 |
| Written, not yet byte-identical | 150 | 166,652 |
| Not yet written | 1,201 | 244,731 |
| **Game code total** | **7,215** | **1,056,626** |

Excluded from the totals: 23 statically linked library functions (166,893 bytes: C runtime, third-party SDKs), which are not reimplemented.

- Last full byte-accuracy gate: PASS (2026-12-22)
- Remaining raw constructs to remove (inline asm / hard-coded addresses / raw offsets): 13 / 0 / 19
- PS2 functions paired with their PC counterpart: 3,432 of 5,646 (60.8 %)

<details><summary>Per source file</summary>

| Source file | Functions byte-identical | Bytes byte-identical |
|---|---:|---:|
| `src/actorfactory/ActorFactory.cpp` | 29/29 | 100.0 % |
| `src/ai/AISystem.cpp` | 68/72 | 73.3 % |
| `src/ai/BergAI.cpp` | 26/26 | 100.0 % |
| `src/ai/CarAI.cpp` | 49/57 | 46.1 % |
| `src/ai/MechAI.cpp` | 28/28 | 100.0 % |
| `src/anim/AnimMaster.cpp` | 27/27 | 100.0 % |
| `src/anim/AnimPlayer.cpp` | 6/7 | 12.4 % |
| `src/animhandler/AnimHandler.cpp` | 9/9 | 100.0 % |
| `src/award/AwardDisplay.cpp` | 14/14 | 100.0 % |
| `src/award/GoldenBrick.cpp` | 29/30 | 76.8 % |
| `src/battle/BattleControl.cpp` | 23/24 | 92.2 % |
| `src/bodyparts/MinifigBodyparts.cpp` | 27/27 | 100.0 % |
| `src/bonusgame/AdventurersBonusGame.cpp` | 14/14 | 100.0 % |
| `src/bonusgame/ArcticBonusGame.cpp` | 17/17 | 100.0 % |
| `src/bonusgame/BonusGamePickups.cpp` | 29/29 | 100.0 % |
| `src/bonusgame/BonusGamesCommon.cpp` | 57/61 | 79.8 % |
| `src/bonusgame/BonusPickups.cpp` | 3/3 | 100.0 % |
| `src/bonusgame/BonusVortex.cpp` | 34/35 | 73.3 % |
| `src/bonusgame/BonusgameAI.cpp` | 19/20 | 91.9 % |
| `src/bonusgame/CCBonusGame.cpp` | 8/8 | 100.0 % |
| `src/bonusgame/LOMBonusGame.cpp` | 8/8 | 100.0 % |
| `src/bonusgame/SandyBonusGame.cpp` | 27/29 | 88.9 % |
| `src/boulder/BoulderSpitter.cpp` | 8/8 | 100.0 % |
| `src/brick/BrickBuilder.cpp` | 45/50 | 78.5 % |
| `src/brick/BrickCollision.cpp` | 10/10 | 100.0 % |
| `src/brick/BrickModifier.cpp` | 6/6 | 100.0 % |
| `src/brick/LegoBrickUtils.cpp` | 10/10 | 100.0 % |
| `src/brick/LegoBricks.cpp` | 20/21 | 82.6 % |
| `src/builder/BuilderCommon.cpp` | 81/83 | 80.0 % |
| `src/builder/CarDisplay.cpp` | 13/13 | 100.0 % |
| `src/camera/Camera.cpp` | 43/44 | 97.5 % |
| `src/camera/CinematicCamera.cpp` | 23/23 | 100.0 % |
| `src/camera/CinematicOperator.cpp` | 54/59 | 80.3 % |
| `src/camera/CinematicSpline.cpp` | 7/7 | 100.0 % |
| `src/camerashaker/CameraShaker.cpp` | 12/12 | 100.0 % |
| `src/car/Car.cpp` | 15/15 | 100.0 % |
| `src/car/CarBuilderMenu.cpp` | 4/4 | 100.0 % |
| `src/car/CarBuilderOverlays.cpp` | 4/4 | 100.0 % |
| `src/car/LegoCar.cpp` | 70/78 | 39.6 % |
| `src/car/LegoCarBricks.cpp` | 40/44 | 75.9 % |
| `src/car/LegoWheel.cpp` | 27/30 | 47.5 % |
| `src/car/Wheel.cpp` | 19/20 | 56.5 % |
| `src/carbuilder/CarBuilderManager.cpp` | 80/82 | 72.3 % |
| `src/characterbuilder/CharacterBuilder.cpp` | 33/34 | 86.1 % |
| `src/checkpoint/CheckPoint.cpp` | 32/34 | 59.0 % |
| `src/cinematicdirector/CinematicDirector.cpp` | 25/25 | 100.0 % |
| `src/cinematicgameinterface/CinematicGameInterfaceLR2.cpp` | 17/17 | 100.0 % |
| `src/circularthing/CircularThing.cpp` | 29/31 | 48.0 % |
| `src/classregister/ClassRegister.cpp` | 8/8 | 100.0 % |
| `src/clouds/Clouds.cpp` | 10/12 | 33.5 % |
| `src/collision/BoundingBox.cpp` | 5/5 | 100.0 % |
| `src/collision/CollisionPhysics.cpp` | 6/8 | 34.9 % |
| `src/collision/CollisionSFXHolder.cpp` | 14/14 | 100.0 % |
| `src/collision/ScAABBtree.cpp` | 9/9 | 100.0 % |
| `src/collision/ScAABBtreeAABBoxIntersection.cpp` | 13/13 | 100.0 % |
| `src/collision/ScAABBtreeRayIntersection.cpp` | 4/4 | 100.0 % |
| `src/collision/ScHierarchy.cpp` | 8/8 | 100.0 % |
| `src/collision/ScInterface.cpp` | 14/14 | 100.0 % |
| `src/collision/ScInterfaceImplementation.cpp` | 17/17 | 100.0 % |
| `src/collision/ScMesh.cpp` | 11/11 | 100.0 % |
| `src/collision/ScOBBox.cpp` | 11/13 | 77.4 % |
| `src/collision/ScPhysics.cpp` | 2/3 | 23.8 % |
| `src/collision/ScShape.cpp` | 10/12 | 48.7 % |
| `src/collision/ScShell.cpp` | 12/15 | 51.0 % |
| `src/collision/ScSphere.cpp` | 4/5 | 61.2 % |
| `src/collision/ScTerrain.cpp` | 10/10 | 100.0 % |
| `src/collision/ScTriangle.cpp` | 15/18 | 45.5 % |
| `src/control/ControlGeneric.cpp` | 31/32 | 96.1 % |
| `src/control/ControlInterface.cpp` | 8/8 | 100.0 % |
| `src/control/SecondaryControls.cpp` | 11/11 | 100.0 % |
| `src/controllerconfig/ControllerConfig.cpp` | 30/31 | 99.9 % |
| `src/crt/VectorCtorIterator.cpp` | 2/2 | 100.0 % |
| `src/debug/DebugHandling.cpp` | 8/8 | 100.0 % |
| `src/demo/DemoMode.cpp` | 19/19 | 100.0 % |
| `src/dinput/DInput.cpp` | 15/15 | 100.0 % |
| `src/dinput/DInputController.cpp` | 40/40 | 100.0 % |
| `src/dinput/DInputFormat.cpp` | 5/9 | 24.7 % |
| `src/dinput/DInputKeyboard.cpp` | 4/4 | 100.0 % |
| `src/dinput/DInputMouse.cpp` | 6/6 | 100.0 % |
| `src/dinput/ForceEffect.cpp` | 10/11 | 93.4 % |
| `src/effects/CarSmoke.cpp` | 8/8 | 100.0 % |
| `src/effects/DustPuffs.cpp` | 14/14 | 100.0 % |
| `src/effects/EffectsManager.cpp` | 9/9 | 100.0 % |
| `src/effects/FlameTrail.cpp` | 21/21 | 100.0 % |
| `src/effects/FlareFX.cpp` | 10/11 | 66.5 % |
| `src/effects/Skidmark.cpp` | 18/21 | 66.0 % |
| `src/effects/Sparkles.cpp` | 7/8 | 64.5 % |
| `src/effects/Wind.cpp` | 3/4 | 20.4 % |
| `src/engine/EngineLinking.cpp` | 3/3 | 100.0 % |
| `src/engine/EnsureObjectsLinked.cpp` | 3/3 | 100.0 % |
| `src/engine/InitEngine.cpp` | 4/4 | 100.0 % |
| `src/events/ScriptActor.cpp` | 25/25 | 100.0 % |
| `src/events/ScriptedEventList.cpp` | 44/48 | 81.5 % |
| `src/events2/ScriptedEvents.cpp` | 55/56 | 92.3 % |
| `src/explosion/ExplosionEffects.cpp` | 28/36 | 44.5 % |
| `src/explosion/ExplosionManager.cpp` | 27/29 | 46.5 % |
| `src/file/FileSupport.cpp` | 22/22 | 100.0 % |
| `src/file/FileSupportGeneric.cpp` | 28/30 | 96.4 % |
| `src/file/IDXFileSystem.cpp` | 1/1 | 100.0 % |
| `src/firework/FireWorks.cpp` | 19/20 | 31.9 % |
| `src/flare/cFlare.cpp` | 10/12 | 53.9 % |
| `src/font/Font.cpp` | 6/6 | 100.0 % |
| `src/fonts/Fonts.cpp` | 6/6 | 100.0 % |
| `src/force/BaseForceObjects.cpp` | 11/11 | 100.0 % |
| `src/force/ForceObjects.cpp` | 10/11 | 58.3 % |
| `src/force/MaterialPoint.cpp` | 9/10 | 79.4 % |
| `src/foyer/Foyer.cpp` | 42/43 | 90.8 % |
| `src/foyer/FoyerCtor.cpp` | 6/7 | 40.8 % |
| `src/foyer/Hotspots.cpp` | 8/8 | 100.0 % |
| `src/gamecontrol/GameControl.cpp` | 60/60 | 100.0 % |
| `src/gamedata/CarLockData.cpp` | 40/40 | 100.0 % |
| `src/gamedata/GameData.cpp` | 5/5 | 100.0 % |
| `src/genmobile/GenMobile.cpp` | 22/22 | 100.0 % |
| `src/genstatic/GenStatic.cpp` | 11/11 | 100.0 % |
| `src/geyser/Geyser.cpp` | 18/18 | 100.0 % |
| `src/hud/Hud.cpp` | 68/70 | 96.9 % |
| `src/hud/HudMap.cpp` | 19/19 | 100.0 % |
| `src/hud/HudPositions.cpp` | 11/11 | 100.0 % |
| `src/laptimer/LapTimer.cpp` | 18/18 | 100.0 % |
| `src/laser/Laser.cpp` | 19/19 | 100.0 % |
| `src/leaguetracks/LeagueTracks.cpp` | 12/12 | 100.0 % |
| `src/legobergracer/LegoBergRacer.cpp` | 33/33 | 100.0 % |
| `src/legocheats/LegoCheats.cpp` | 13/13 | 100.0 % |
| `src/legomechracer/LegoMechRacer.cpp` | 40/40 | 100.0 % |
| `src/legomessages/LegoObjectMessages.cpp` | 28/28 | 100.0 % |
| `src/legonormalracer/LegoNormalRacer.cpp` | 34/34 | 100.0 % |
| `src/legospecialchars/LegoSpecialChars.cpp` | 7/7 | 100.0 % |
| `src/legoterrain/LegoTerrain.cpp` | 14/14 | 100.0 % |
| `src/lighting/Lighting.cpp` | 26/26 | 100.0 % |
| `src/lighting/PS2Lighting.cpp` | 15/15 | 100.0 % |
| `src/lightning/Lightning.cpp` | 14/16 | 65.6 % |
| `src/list/IntrusiveList.cpp` | 9/10 | 67.6 % |
| `src/loadingscreens/LoadingScreens.cpp` | 20/20 | 100.0 % |
| `src/loadworld/Layers.cpp` | 6/6 | 100.0 % |
| `src/loadworld/LoadWorld.cpp` | 43/43 | 100.0 % |
| `src/localisation/LocalisationStrings.cpp` | 9/10 | 84.0 % |
| `src/magnatrack/MagnaTrack.cpp` | 17/17 | 100.0 % |
| `src/main/main.cpp` | 9/9 | 100.0 % |
| `src/materialanimators/MaterialAnimators.cpp` | 25/28 | 49.0 % |
| `src/maths/Bezier.cpp` | 4/4 | 100.0 % |
| `src/maths/IntSqrt.cpp` | 1/1 | 100.0 % |
| `src/maths/Maths.cpp` | 23/30 | 55.8 % |
| `src/mech/StomperMech.cpp` | 15/15 | 100.0 % |
| `src/memory/Memory.cpp` | 17/20 | 90.9 % |
| `src/menu/Menu.cpp` | 87/92 | 30.5 % |
| `src/menu/MenuCtor.cpp` | 5/6 | 52.3 % |
| `src/menu_box/MenuBox.cpp` | 55/56 | 97.3 % |
| `src/menu_items/MenuItems.cpp` | 61/62 | 98.9 % |
| `src/messagebox/MessageBox.cpp` | 6/6 | 100.0 % |
| `src/minifigs/CDFMiniFigs.cpp` | 13/13 | 100.0 % |
| `src/minifigs/Minifigs.cpp` | 75/75 | 100.0 % |
| `src/misc/Misc.cpp` | 4/4 | 100.0 % |
| `src/models/Models.cpp` | 33/38 | 39.5 % |
| `src/motion/ObjectMotion.cpp` | 12/13 | 41.2 % |
| `src/mousecontrol/MouseControl.cpp` | 16/16 | 100.0 % |
| `src/nameentry/NameEntry.cpp` | 22/23 | 96.1 % |
| `src/network/Network.cpp` | 78/78 | 100.0 % |
| `src/network/NetworkControl.cpp` | 46/46 | 100.0 % |
| `src/network/NetworkHelper.cpp` | 20/20 | 100.0 % |
| `src/network/NetworkMenu.cpp` | 11/11 | 100.0 % |
| `src/network/Networking.cpp` | 3/3 | 100.0 % |
| `src/npctext/NPCText.cpp` | 15/15 | 100.0 % |
| `src/npctext/NPCTextCtor.cpp` | 3/3 | 100.0 % |
| `src/nvr/NVRsystem.cpp` | 8/8 | 100.0 % |
| `src/object/AppMainLoop.cpp` | 2/2 | 100.0 % |
| `src/object/ObjectControl.cpp` | 27/28 | 93.4 % |
| `src/object/ObjectRendering.cpp` | 8/10 | 86.9 % |
| `src/object/TimeController.cpp` | 2/2 | 100.0 % |
| `src/overlay/Overlay.cpp` | 56/56 | 100.0 % |
| `src/overlaytextures/OverlayTextures.cpp` | 30/36 | 42.0 % |
| `src/parser/AsciiParser.cpp` | 8/8 | 100.0 % |
| `src/parser/ScriptKeyValuePairs.cpp` | 13/13 | 100.0 % |
| `src/parser/ScriptParsing.cpp` | 34/34 | 100.0 % |
| `src/particles/Particles.cpp` | 14/15 | 82.1 % |
| `src/partitioner/scPartitioner.cpp` | 17/17 | 100.0 % |
| `src/partitioner/scPartitionerInfo.cpp` | 10/11 | 93.3 % |
| `src/partitioner/scPartitionerList.cpp` | 22/24 | 79.9 % |
| `src/partitioner/scPartitionerMobile.cpp` | 39/39 | 100.0 % |
| `src/partitioner/scPartitionerStatic.cpp` | 16/16 | 100.0 % |
| `src/patches/Patches.cpp` | 9/9 | 100.0 % |
| `src/pause/Pause.cpp` | 21/21 | 100.0 % |
| `src/pause/PauseMode.cpp` | 18/18 | 100.0 % |
| `src/physics/RigidPhysics.cpp` | 51/51 | 100.0 % |
| `src/pits/ThePits.cpp` | 19/19 | 100.0 % |
| `src/platform/CmdLine.cpp` | 2/4 | 39.9 % |
| `src/platform/PlatformSpecificAccelerator.cpp` | 5/5 | 100.0 % |
| `src/platform/Screenshot.cpp` | 5/5 | 100.0 % |
| `src/platform/WindowUtil.cpp` | 16/17 | 91.0 % |
| `src/postrace/PostRace.cpp` | 7/7 | 100.0 % |
| `src/race/RaceControl.cpp` | 33/35 | 42.0 % |
| `src/race/RaceControlCtor.cpp` | 1/1 | 100.0 % |
| `src/race/RaceStart.cpp` | 49/52 | 88.2 % |
| `src/racer/LegoRacer.cpp` | 47/51 | 48.2 % |
| `src/rain/Rain.cpp` | 12/13 | 75.3 % |
| `src/random/Random.cpp` | 6/6 | 100.0 % |
| `src/raytracing/Raytracing.cpp` | 6/6 | 100.0 % |
| `src/render/AVIVideoFile.cpp` | 4/4 | 100.0 % |
| `src/render/DeviceMaterial.cpp` | 3/3 | 100.0 % |
| `src/render/Renderer.cpp` | 24/24 | 100.0 % |
| `src/render/Rendering.cpp` | 154/168 | 74.6 % |
| `src/render/TerrainRendering.cpp` | 4/4 | 100.0 % |
| `src/render/VertexBuffers.cpp` | 31/32 | 97.3 % |
| `src/renderobject/RenderObject.cpp` | 13/14 | 77.9 % |
| `src/reverb/cReverbArea.cpp` | 41/42 | 94.9 % |
| `src/scfileread/scFileRead.cpp` | 8/8 | 100.0 % |
| `src/scfilewrite/scFileWrite.cpp` | 8/8 | 100.0 % |
| `src/screenfades/ScreenFades.cpp` | 7/7 | 100.0 % |
| `src/screenprint/ScreenPrint.cpp` | 10/10 | 100.0 % |
| `src/sea/Sea.cpp` | 12/15 | 36.2 % |
| `src/secondaries/Secondaries.cpp` | 69/75 | 56.5 % |
| `src/secondariesbg/SecondariesBackground.cpp` | 10/10 | 100.0 % |
| `src/secondaryfx/SecondaryEffectsManager.cpp` | 8/8 | 100.0 % |
| `src/selectcar/SelectCar.cpp` | 42/42 | 100.0 % |
| `src/selectracer/SelectRacer.cpp` | 47/48 | 88.7 % |
| `src/shadows/Shadows.cpp` | 7/11 | 14.2 % |
| `src/shootingstars/ShootingStars.cpp` | 10/11 | 97.2 % |
| `src/skeleton/Bone.cpp` | 4/4 | 100.0 % |
| `src/skeleton/Skeleton.cpp` | 23/23 | 100.0 % |
| `src/skeleton/WalkerSkeleton.cpp` | 22/23 | 93.7 % |
| `src/skinprocess/SkinProcess.cpp` | 4/6 | 33.3 % |
| `src/skybox/Skybox.cpp` | 11/11 | 100.0 % |
| `src/snow/Snow.cpp` | 17/17 | 100.0 % |
| `src/sound/CommentaryStream.cpp` | 12/12 | 100.0 % |
| `src/sound/SoundEngine.cpp` | 147/149 | 93.7 % |
| `src/sound/SoundWindow.cpp` | 3/3 | 100.0 % |
| `src/sound/StreamingSFX.cpp` | 12/12 | 100.0 % |
| `src/sound/cSound.cpp` | 5/5 | 100.0 % |
| `src/specialchars/SpecialChars.cpp` | 13/15 | 80.8 % |
| `src/spinner/cSpinner.cpp` | 9/10 | 68.6 % |
| `src/splinelinker/SplineLinker.cpp` | 13/13 | 100.0 % |
| `src/splines/SplineDefaults.cpp` | 8/8 | 100.0 % |
| `src/splines/Splines.cpp` | 26/28 | 51.9 % |
| `src/splineskeleton/SplineSkeleton.cpp` | 12/13 | 81.6 % |
| `src/spotlightlinker/SpotLightLinker.cpp` | 9/9 | 100.0 % |
| `src/story/StoryControl.cpp` | 65/68 | 98.6 % |
| `src/sunshine/Sunshine.cpp` | 9/9 | 100.0 % |
| `src/surface/SurfaceManager.cpp` | 9/9 | 100.0 % |
| `src/terrain/TerrainCollision.cpp` | 7/10 | 31.2 % |
| `src/terrain/TerrainEditor.cpp` | 4/4 | 100.0 % |
| `src/terrain/TerrainGeneric.cpp` | 32/38 | 56.7 % |
| `src/terrainocclusion/TerrainOclusion.cpp` | 21/29 | 36.2 % |
| `src/text/WideString.cpp` | 3/4 | 76.7 % |
| `src/textbox/TextBox.cpp` | 49/49 | 100.0 % |
| `src/textures/Textures.cpp` | 39/39 | 100.0 % |
| `src/tgareader/TGAReader.cpp` | 7/7 | 100.0 % |
| `src/thruster/ThrusterMobile.cpp` | 12/12 | 100.0 % |
| `src/timerbars/TimerBars.cpp` | 5/5 | 100.0 % |
| `src/timing/MultimediaTimer.cpp` | 14/14 | 100.0 % |
| `src/timing/Timing.cpp` | 13/13 | 100.0 % |
| `src/trigger/ScriptTrigger.cpp` | 20/21 | 88.0 % |
| `src/trigger/ScriptTriggerManager.cpp` | 16/16 | 100.0 % |
| `src/uniqueblocks/UniqueBlocks.cpp` | 17/17 | 100.0 % |
| `src/uniqueblocks/UniqueModifier.cpp` | 14/14 | 100.0 % |
| `src/unknown/tu_004e2850.cpp` | 28/32 | 19.1 % |
| `src/video/PlayMovie.cpp` | 3/6 | 21.0 % |
| `src/viz/VisualizationObjects.cpp` | 36/36 | 100.0 % |
| `src/viz/VisualizationObjectsInternal.cpp` | 36/38 | 86.1 % |
| `src/water/Water.cpp` | 17/17 | 100.0 % |
| `src/watercourse/WaterCourses.cpp` | 13/15 | 58.7 % |
| `src/waterfalls/Waterfalls.cpp` | 24/27 | 65.8 % |
| `src/waveforms/Waveforms.cpp` | 15/16 | 92.7 % |
| `src/weapons/LegoWeapons.cpp` | 17/17 | 100.0 % |
| `src/weapons/WeaponBloodhound.cpp` | 37/38 | 88.8 % |
| `src/weapons/WeaponCorkScrew.cpp` | 31/32 | 97.8 % |
| `src/weapons/WeaponIcespikes.cpp` | 25/27 | 44.7 % |
| `src/weapons/WeaponNemesis.cpp` | 19/20 | 26.0 % |
| `src/weapons/WeaponOilslick.cpp` | 16/17 | 62.4 % |
| `src/weapons/WeaponPickups.cpp` | 21/22 | 91.1 % |
| `src/weapons/WeaponShockwave.cpp` | 26/29 | 55.8 % |
| `src/weapons/WeaponSlizer.cpp` | 64/67 | 78.5 % |
| `src/weapons/WeaponStealth.cpp` | 30/30 | 100.0 % |
| `src/weapons/WeaponThunderBall.cpp` | 18/19 | 85.5 % |
| `src/weapons/WeaponsManager.cpp` | 38/38 | 100.0 % |
| `src/weapons/WeaponsManagerCtor.cpp` | 0/1 | 0.0 % |
| `src/world/World.cpp` | 3/3 | 100.0 % |

</details>
<!-- STATUS:END -->

## Method in one paragraph

The PS2 release and its link map are used as the oracle for names, class layouts and source-file
boundaries; the PC executable is the target. Each function is rebuilt in C++, compiled with the original
MSVC 6.0 toolchain and diffed instruction-by-instruction against the retail binary. A function counts as
done only when it is byte-identical **and** written with real classes and members: no inline assembly, no
hard-coded addresses, no raw offset arithmetic.

## License

All rights reserved. See `LICENSE`. LEGO and LEGO Racers are trademarks of the LEGO Group; this project is
not affiliated with or endorsed by the LEGO Group or the game's developers.
