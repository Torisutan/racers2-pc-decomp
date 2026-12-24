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

*Generated 2026-12-24 from the project ledger by `tools/render_readme.py`.*

Byte-identical: **91.6 %** of game code bytes `###########################...`  
Byte-identical: **98.5 %** of game functions `##############################`

| Stage | Functions | Code bytes |
|---|---:|---:|
| Byte-identical with the original | 6,367 (98.5 %) | 921,666 (91.6 %) |
| Reimplemented, accepted near-match | 26 | 32,469 |
| Written, not yet byte-identical | 23 | 37,129 |
| Not yet written | 46 | 15,438 |
| **Game code total** | **6,462** | **1,006,702** |

Excluded from the totals: 107 blocks of statically linked library code (169,407 bytes: C runtime, third-party SDKs), which are not reimplemented.

- Last full byte-accuracy gate: PASS (2026-12-24)
- Remaining raw constructs to remove (inline asm / hard-coded addresses / raw offsets): 1 / 0 / 0
- PS2 functions paired with their PC counterpart: 3,432 of 5,646 (60.8 %)

<details><summary>Per source file</summary>

| Source file | Functions byte-identical | Bytes byte-identical |
|---|---:|---:|
| `src/actorfactory/ActorFactory.cpp` | 29/29 | 100.0 % |
| `src/ai/AISystem.cpp` | 71/72 | 96.3 % |
| `src/ai/BergAI.cpp` | 27/27 | 100.0 % |
| `src/ai/CarAI.cpp` | 57/57 | 100.0 % |
| `src/ai/MechAI.cpp` | 28/28 | 100.0 % |
| `src/anim/AnimMaster.cpp` | 27/27 | 100.0 % |
| `src/anim/AnimPlayer.cpp` | 7/7 | 100.0 % |
| `src/animhandler/AnimHandler.cpp` | 9/9 | 100.0 % |
| `src/award/AwardDisplay.cpp` | 14/14 | 100.0 % |
| `src/award/GoldenBrick.cpp` | 30/30 | 100.0 % |
| `src/battle/BattleControl.cpp` | 24/24 | 100.0 % |
| `src/bodyparts/MinifigBodyparts.cpp` | 26/26 | 100.0 % |
| `src/bonusgame/AdventurersBonusGame.cpp` | 14/14 | 100.0 % |
| `src/bonusgame/ArcticBonusGame.cpp` | 17/17 | 100.0 % |
| `src/bonusgame/BonusGamePickups.cpp` | 30/30 | 100.0 % |
| `src/bonusgame/BonusGamesCommon.cpp` | 61/61 | 100.0 % |
| `src/bonusgame/BonusPickups.cpp` | 3/3 | 100.0 % |
| `src/bonusgame/BonusVortex.cpp` | 36/36 | 100.0 % |
| `src/bonusgame/BonusgameAI.cpp` | 20/20 | 100.0 % |
| `src/bonusgame/CCBonusGame.cpp` | 8/8 | 100.0 % |
| `src/bonusgame/LOMBonusGame.cpp` | 8/8 | 100.0 % |
| `src/bonusgame/SandyBonusGame.cpp` | 29/29 | 100.0 % |
| `src/boulder/BoulderSpitter.cpp` | 9/9 | 100.0 % |
| `src/brick/BrickBuilder.cpp` | 51/51 | 100.0 % |
| `src/brick/BrickCollision.cpp` | 10/10 | 100.0 % |
| `src/brick/BrickModifier.cpp` | 6/6 | 100.0 % |
| `src/brick/LegoBrickUtils.cpp` | 10/10 | 100.0 % |
| `src/brick/LegoBricks.cpp` | 26/26 | 100.0 % |
| `src/builder/BuilderCommon.cpp` | 84/84 | 100.0 % |
| `src/builder/BuilderOverlays.cpp` | 2/2 | 100.0 % |
| `src/builder/CarDisplay.cpp` | 13/13 | 100.0 % |
| `src/camera/Camera.cpp` | 44/44 | 100.0 % |
| `src/camera/CinematicCamera.cpp` | 23/23 | 100.0 % |
| `src/camera/CinematicOperator.cpp` | 59/59 | 100.0 % |
| `src/camera/CinematicSpline.cpp` | 7/7 | 100.0 % |
| `src/camerashaker/CameraShaker.cpp` | 13/13 | 100.0 % |
| `src/car/Car.cpp` | 16/16 | 100.0 % |
| `src/car/CarBuilderMenu.cpp` | 4/4 | 100.0 % |
| `src/car/CarBuilderOverlays.cpp` | 4/4 | 100.0 % |
| `src/car/LegoCar.cpp` | 86/87 | 96.1 % |
| `src/car/LegoCarBricks.cpp` | 46/47 | 76.9 % |
| `src/car/LegoWheel.cpp` | 30/31 | 57.4 % |
| `src/car/Wheel.cpp` | 20/20 | 100.0 % |
| `src/carbuilder/CarBuilderManager.cpp` | 84/84 | 100.0 % |
| `src/characterbuilder/CharacterBuilder.cpp` | 35/35 | 100.0 % |
| `src/characterbuilder/CharacterBuilderMenuTest.cpp` | 2/2 | 100.0 % |
| `src/checkpoint/CheckPoint.cpp` | 34/34 | 100.0 % |
| `src/cinematicdirector/CinematicDirector.cpp` | 25/25 | 100.0 % |
| `src/cinematicgameinterface/CinematicGameInterfaceLR2.cpp` | 17/17 | 100.0 % |
| `src/circularthing/CircularThing.cpp` | 32/32 | 100.0 % |
| `src/classregister/ClassRegister.cpp` | 8/8 | 100.0 % |
| `src/clouds/Clouds.cpp` | 11/12 | 44.9 % |
| `src/collision/BoundingBox.cpp` | 5/5 | 100.0 % |
| `src/collision/CollisionPhysics.cpp` | 6/8 | 34.9 % |
| `src/collision/CollisionSFXHolder.cpp` | 14/14 | 100.0 % |
| `src/collision/ScAABBtree.cpp` | 9/9 | 100.0 % |
| `src/collision/ScAABBtreeAABBoxIntersection.cpp` | 15/16 | 78.1 % |
| `src/collision/ScAABBtreeRayIntersection.cpp` | 6/6 | 100.0 % |
| `src/collision/ScDebugOutput.cpp` | 2/2 | 100.0 % |
| `src/collision/ScHierarchy.cpp` | 8/8 | 100.0 % |
| `src/collision/ScInterface.cpp` | 14/14 | 100.0 % |
| `src/collision/ScInterfaceImplementation.cpp` | 17/17 | 100.0 % |
| `src/collision/ScMesh.cpp` | 11/11 | 100.0 % |
| `src/collision/ScOBBox.cpp` | 15/17 | 57.3 % |
| `src/collision/ScPhysics.cpp` | 3/3 | 100.0 % |
| `src/collision/ScShape.cpp` | 11/13 | 52.5 % |
| `src/collision/ScShell.cpp` | 16/17 | 81.2 % |
| `src/collision/ScSphere.cpp` | 6/6 | 100.0 % |
| `src/collision/ScTerrain.cpp` | 10/10 | 100.0 % |
| `src/collision/ScTriangle.cpp` | 21/21 | 100.0 % |
| `src/collision/ScVisualisation.cpp` | 2/2 | 100.0 % |
| `src/control/ControlGeneric.cpp` | 35/35 | 100.0 % |
| `src/control/ControlInterface.cpp` | 9/9 | 100.0 % |
| `src/control/SecondaryControls.cpp` | 11/11 | 100.0 % |
| `src/controllerconfig/ControllerConfig.cpp` | 31/31 | 100.0 % |
| `src/crt/VectorCtorIterator.cpp` | 2/2 | 100.0 % |
| `src/debug/DebugHandling.cpp` | 9/9 | 100.0 % |
| `src/demo/DemoMode.cpp` | 19/19 | 100.0 % |
| `src/dinput/DInput.cpp` | 15/15 | 100.0 % |
| `src/dinput/DInputController.cpp` | 41/41 | 100.0 % |
| `src/dinput/DInputFormat.cpp` | 9/9 | 100.0 % |
| `src/dinput/DInputKeyboard.cpp` | 4/4 | 100.0 % |
| `src/dinput/DInputMouse.cpp` | 7/7 | 100.0 % |
| `src/dinput/ForceEffect.cpp` | 11/11 | 100.0 % |
| `src/effects/CarSmoke.cpp` | 10/10 | 100.0 % |
| `src/effects/DustPuffs.cpp` | 15/15 | 100.0 % |
| `src/effects/EffectsManager.cpp` | 9/9 | 100.0 % |
| `src/effects/FlameTrail.cpp` | 22/22 | 100.0 % |
| `src/effects/FlareFX.cpp` | 11/11 | 100.0 % |
| `src/effects/Skidmark.cpp` | 23/23 | 100.0 % |
| `src/effects/Sparkles.cpp` | 8/8 | 100.0 % |
| `src/effects/Wind.cpp` | 5/5 | 100.0 % |
| `src/engine/EngineLinking.cpp` | 3/3 | 100.0 % |
| `src/engine/EnsureObjectsLinked.cpp` | 3/3 | 100.0 % |
| `src/engine/InitEngine.cpp` | 4/4 | 100.0 % |
| `src/events/ScriptActor.cpp` | 26/26 | 100.0 % |
| `src/events/ScriptedEventList.cpp` | 48/48 | 100.0 % |
| `src/events2/ScriptedEvents.cpp` | 56/56 | 100.0 % |
| `src/explosion/ExplosionEffects.cpp` | 36/37 | 90.2 % |
| `src/explosion/ExplosionManager.cpp` | 32/32 | 100.0 % |
| `src/file/FileSupport.cpp` | 22/22 | 100.0 % |
| `src/file/FileSupportGeneric.cpp` | 29/30 | 96.7 % |
| `src/file/IDXFileSystem.cpp` | 1/1 | 100.0 % |
| `src/firework/FireWorks.cpp` | 30/31 | 57.0 % |
| `src/flare/cFlare.cpp` | 12/12 | 100.0 % |
| `src/font/Font.cpp` | 6/6 | 100.0 % |
| `src/fonts/Fonts.cpp` | 7/8 | 23.2 % |
| `src/force/BaseForceObjects.cpp` | 11/11 | 100.0 % |
| `src/force/ForceObjects.cpp` | 12/12 | 100.0 % |
| `src/force/MaterialPoint.cpp` | 10/10 | 100.0 % |
| `src/foyer/Foyer.cpp` | 43/43 | 100.0 % |
| `src/foyer/FoyerCtor.cpp` | 7/7 | 100.0 % |
| `src/foyer/Hotspots.cpp` | 8/8 | 100.0 % |
| `src/gamecontrol/GameControl.cpp` | 66/66 | 100.0 % |
| `src/gamedata/CarLockData.cpp` | 40/40 | 100.0 % |
| `src/gamedata/GameData.cpp` | 5/5 | 100.0 % |
| `src/genmobile/GenMobile.cpp` | 21/21 | 100.0 % |
| `src/genstatic/GenStatic.cpp` | 11/11 | 100.0 % |
| `src/geyser/Geyser.cpp` | 18/19 | 46.8 % |
| `src/hud/Hud.cpp` | 75/76 | 82.7 % |
| `src/hud/HudMap.cpp` | 19/19 | 100.0 % |
| `src/hud/HudPositions.cpp` | 11/11 | 100.0 % |
| `src/laptimer/LapTimer.cpp` | 18/18 | 100.0 % |
| `src/laser/Laser.cpp` | 19/19 | 100.0 % |
| `src/leaguetracks/LeagueTracks.cpp` | 14/14 | 100.0 % |
| `src/legobergracer/LegoBergRacer.cpp` | 33/33 | 100.0 % |
| `src/legocheats/LegoCheats.cpp` | 13/13 | 100.0 % |
| `src/legomechracer/LegoMechRacer.cpp` | 42/42 | 100.0 % |
| `src/legomessages/LegoObjectMessages.cpp` | 28/28 | 100.0 % |
| `src/legonormalracer/LegoNormalRacer.cpp` | 34/34 | 100.0 % |
| `src/legospecialchars/LegoSpecialChars.cpp` | 7/7 | 100.0 % |
| `src/legoterrain/LegoTerrain.cpp` | 14/14 | 100.0 % |
| `src/legotextstrings/LegoTextStrings.cpp` | 2/2 | 100.0 % |
| `src/lighting/Lighting.cpp` | 26/26 | 100.0 % |
| `src/lighting/PS2Lighting.cpp` | 19/19 | 100.0 % |
| `src/lightning/Lightning.cpp` | 18/18 | 100.0 % |
| `src/list/IntrusiveList.cpp` | 9/9 | 100.0 % |
| `src/loadingscreens/LoadingScreens.cpp` | 21/21 | 100.0 % |
| `src/loadworld/Layers.cpp` | 6/6 | 100.0 % |
| `src/loadworld/LoadWorld.cpp` | 44/44 | 100.0 % |
| `src/localisation/LocalisationStrings.cpp` | 10/10 | 100.0 % |
| `src/magnatrack/MagnaTrack.cpp` | 17/17 | 100.0 % |
| `src/main/main.cpp` | 10/10 | 100.0 % |
| `src/materialanimators/MaterialAnimators.cpp` | 43/44 | 92.2 % |
| `src/maths/Bezier.cpp` | 4/4 | 100.0 % |
| `src/maths/IntSqrt.cpp` | 1/1 | 100.0 % |
| `src/maths/Maths.cpp` | 29/30 | 85.5 % |
| `src/mech/StomperMech.cpp` | 30/30 | 100.0 % |
| `src/memory/Memory.cpp` | 20/20 | 100.0 % |
| `src/menu/Menu.cpp` | 91/92 | 79.7 % |
| `src/menu/MenuCtor.cpp` | 6/6 | 100.0 % |
| `src/menu_box/MenuBox.cpp` | 55/55 | 100.0 % |
| `src/menu_items/MenuItems.cpp` | 64/64 | 100.0 % |
| `src/messagebox/MessageBox.cpp` | 7/7 | 100.0 % |
| `src/minifigs/CDFMiniFigs.cpp` | 13/13 | 100.0 % |
| `src/minifigs/Minifigs.cpp` | 76/76 | 100.0 % |
| `src/misc/Misc.cpp` | 4/4 | 100.0 % |
| `src/models/Models.cpp` | 36/38 | 54.2 % |
| `src/motion/ObjectMotion.cpp` | 13/13 | 100.0 % |
| `src/mousecontrol/MouseControl.cpp` | 16/16 | 100.0 % |
| `src/nameentry/NameEntry.cpp` | 25/25 | 100.0 % |
| `src/network/Network.cpp` | 45/45 | 100.0 % |
| `src/network/NetworkControl.cpp` | 47/47 | 100.0 % |
| `src/network/NetworkHelper.cpp` | 20/20 | 100.0 % |
| `src/network/NetworkMenu.cpp` | 14/14 | 100.0 % |
| `src/network/NetworkMessages.cpp` | 39/41 | 91.5 % |
| `src/network/Networking.cpp` | 3/3 | 100.0 % |
| `src/npctext/NPC.cpp` | 2/2 | 100.0 % |
| `src/npctext/NPCText.cpp` | 16/16 | 100.0 % |
| `src/npctext/NPCTextCtor.cpp` | 3/3 | 100.0 % |
| `src/nvr/NVRsystem.cpp` | 8/8 | 100.0 % |
| `src/object/AppMainLoop.cpp` | 2/2 | 100.0 % |
| `src/object/ObjectControl.cpp` | 29/29 | 100.0 % |
| `src/object/ObjectDebugRendering.cpp` | 8/8 | 100.0 % |
| `src/object/ObjectRendering.cpp` | 11/11 | 100.0 % |
| `src/object/TimeController.cpp` | 2/2 | 100.0 % |
| `src/overlay/Overlay.cpp` | 57/58 | 83.4 % |
| `src/overlaytextures/OverlayTextures.cpp` | 36/36 | 100.0 % |
| `src/parser/AsciiParser.cpp` | 8/8 | 100.0 % |
| `src/parser/ScriptKeyValuePairs.cpp` | 13/13 | 100.0 % |
| `src/parser/ScriptParsing.cpp` | 35/35 | 100.0 % |
| `src/particles/Particles.cpp` | 15/15 | 100.0 % |
| `src/partitioner/scPartitioner.cpp` | 17/17 | 100.0 % |
| `src/partitioner/scPartitionerInfo.cpp` | 11/11 | 100.0 % |
| `src/partitioner/scPartitionerList.cpp` | 24/24 | 100.0 % |
| `src/partitioner/scPartitionerMobile.cpp` | 40/40 | 100.0 % |
| `src/partitioner/scPartitionerStatic.cpp` | 16/16 | 100.0 % |
| `src/patches/Patches.cpp` | 9/9 | 100.0 % |
| `src/pause/Pause.cpp` | 21/21 | 100.0 % |
| `src/pause/PauseMode.cpp` | 19/19 | 100.0 % |
| `src/physics/RigidPhysics.cpp` | 53/53 | 100.0 % |
| `src/pits/ThePits.cpp` | 19/19 | 100.0 % |
| `src/platform/CmdLine.cpp` | 4/4 | 100.0 % |
| `src/platform/FPUControl.cpp` | 3/3 | 100.0 % |
| `src/platform/PlatformSpecificAccelerator.cpp` | 6/6 | 100.0 % |
| `src/platform/Screenshot.cpp` | 6/6 | 100.0 % |
| `src/platform/WindowUtil.cpp` | 17/17 | 100.0 % |
| `src/postrace/PostRace.cpp` | 7/7 | 100.0 % |
| `src/race/RaceControl.cpp` | 36/36 | 100.0 % |
| `src/race/RaceControlCtor.cpp` | 1/1 | 100.0 % |
| `src/race/RaceStart.cpp` | 52/52 | 100.0 % |
| `src/racer/LegoRacer.cpp` | 52/52 | 100.0 % |
| `src/rain/Rain.cpp` | 19/20 | 79.6 % |
| `src/random/Random.cpp` | 6/6 | 100.0 % |
| `src/raytracing/Raytracing.cpp` | 8/8 | 100.0 % |
| `src/render/AVIVideoFile.cpp` | 4/4 | 100.0 % |
| `src/render/DeviceMaterial.cpp` | 3/3 | 100.0 % |
| `src/render/OverlayRenderer.cpp` | 3/3 | 100.0 % |
| `src/render/PCRendererSetup.cpp` | 93/93 | 100.0 % |
| `src/render/PCTextures.cpp` | 36/38 | 93.9 % |
| `src/render/Renderer.cpp` | 27/28 | 78.3 % |
| `src/render/Rendering.cpp` | 65/70 | 80.3 % |
| `src/render/TerrainRendering.cpp` | 4/4 | 100.0 % |
| `src/render/VertexBuffers.cpp` | 34/34 | 100.0 % |
| `src/renderobject/RenderObject.cpp` | 17/17 | 100.0 % |
| `src/reverb/cReverbArea.cpp` | 44/44 | 100.0 % |
| `src/scfileread/scFileRead.cpp` | 8/8 | 100.0 % |
| `src/scfilewrite/scFileWrite.cpp` | 8/8 | 100.0 % |
| `src/screenfades/ScreenFades.cpp` | 7/7 | 100.0 % |
| `src/screenprint/ScreenPrint.cpp` | 10/10 | 100.0 % |
| `src/sea/Sea.cpp` | 15/15 | 100.0 % |
| `src/secondaries/Secondaries.cpp` | 79/79 | 100.0 % |
| `src/secondariesbg/SecondariesBackground.cpp` | 11/11 | 100.0 % |
| `src/secondaryfx/SecondaryEffectsManager.cpp` | 8/8 | 100.0 % |
| `src/selectcar/SelectCar.cpp` | 42/42 | 100.0 % |
| `src/selectracer/SelectRacer.cpp` | 48/48 | 100.0 % |
| `src/shadows/Shadows.cpp` | 9/11 | 29.1 % |
| `src/shootingstars/ShootingStars.cpp` | 12/12 | 100.0 % |
| `src/skeleton/Bone.cpp` | 4/4 | 100.0 % |
| `src/skeleton/Skeleton.cpp` | 23/23 | 100.0 % |
| `src/skeleton/WalkerSkeleton.cpp` | 23/24 | 69.8 % |
| `src/skinprocess/SkinProcess.cpp` | 6/6 | 100.0 % |
| `src/skybox/Skybox.cpp` | 11/11 | 100.0 % |
| `src/snow/Snow.cpp` | 20/20 | 100.0 % |
| `src/sound/CdMusic.cpp` | 16/16 | 100.0 % |
| `src/sound/CommentaryStream.cpp` | 19/19 | 100.0 % |
| `src/sound/SoundEngine.cpp` | 80/80 | 100.0 % |
| `src/sound/SoundEngineExternal.cpp` | 8/8 | 100.0 % |
| `src/sound/SoundHelpers.cpp` | 10/10 | 100.0 % |
| `src/sound/SoundOutput3D.cpp` | 17/17 | 100.0 % |
| `src/sound/SoundOutputBasic.cpp` | 15/15 | 100.0 % |
| `src/sound/SoundOutputStereo.cpp` | 10/10 | 100.0 % |
| `src/sound/SoundWindow.cpp` | 3/3 | 100.0 % |
| `src/sound/StreamingMusic.cpp` | 22/22 | 100.0 % |
| `src/sound/StreamingSFX.cpp` | 12/12 | 100.0 % |
| `src/sound/cSound.cpp` | 5/5 | 100.0 % |
| `src/specialchars/SpecialChars.cpp` | 15/15 | 100.0 % |
| `src/spinner/cSpinner.cpp` | 10/10 | 100.0 % |
| `src/splinelinker/SplineLinker.cpp` | 13/13 | 100.0 % |
| `src/splines/SplineDefaults.cpp` | 8/8 | 100.0 % |
| `src/splines/Splines.cpp` | 30/30 | 100.0 % |
| `src/splineskeleton/SplineSkeleton.cpp` | 13/13 | 100.0 % |
| `src/spotlightlinker/SpotLightLinker.cpp` | 9/9 | 100.0 % |
| `src/story/StoryControl.cpp` | 68/68 | 100.0 % |
| `src/sunshine/Sunshine.cpp` | 11/11 | 100.0 % |
| `src/surface/SurfaceManager.cpp` | 9/9 | 100.0 % |
| `src/terrain/TerrainCollision.cpp` | 11/11 | 100.0 % |
| `src/terrain/TerrainEditor.cpp` | 4/4 | 100.0 % |
| `src/terrain/TerrainGeneric.cpp` | 39/40 | 85.8 % |
| `src/terrainocclusion/TerrainOclusion.cpp` | 29/31 | 82.9 % |
| `src/text/WideString.cpp` | 4/4 | 100.0 % |
| `src/textbox/TextBox.cpp` | 49/49 | 100.0 % |
| `src/textures/Textures.cpp` | 39/39 | 100.0 % |
| `src/tgareader/TGAReader.cpp` | 7/8 | 40.7 % |
| `src/thruster/ThrusterMobile.cpp` | 12/12 | 100.0 % |
| `src/timerbars/TimerBars.cpp` | 5/5 | 100.0 % |
| `src/timing/MultimediaTimer.cpp` | 14/14 | 100.0 % |
| `src/timing/Timing.cpp` | 14/14 | 100.0 % |
| `src/trigger/ScriptTrigger.cpp` | 21/21 | 100.0 % |
| `src/trigger/ScriptTriggerManager.cpp` | 16/16 | 100.0 % |
| `src/uniqueblocks/UniqueBlocks.cpp` | 16/16 | 100.0 % |
| `src/uniqueblocks/UniqueModifier.cpp` | 14/15 | 82.1 % |
| `src/unknown/tu_004e2850.cpp` | 48/49 | 80.6 % |
| `src/video/MovieTextureRenderer.cpp` | 10/10 | 100.0 % |
| `src/video/PlayMovie.cpp` | 4/4 | 100.0 % |
| `src/viz/VisualizationObjects.cpp` | 36/36 | 100.0 % |
| `src/viz/VisualizationObjectsInternal.cpp` | 39/39 | 100.0 % |
| `src/water/Water.cpp` | 18/18 | 100.0 % |
| `src/watercourse/WaterCourses.cpp` | 16/17 | 68.7 % |
| `src/waterfalls/Waterfalls.cpp` | 29/30 | 79.7 % |
| `src/waveforms/Waveforms.cpp` | 16/16 | 100.0 % |
| `src/weapons/LegoWeapons.cpp` | 17/17 | 100.0 % |
| `src/weapons/WeaponBloodhound.cpp` | 48/48 | 100.0 % |
| `src/weapons/WeaponCorkScrew.cpp` | 45/45 | 100.0 % |
| `src/weapons/WeaponIcespikes.cpp` | 29/29 | 100.0 % |
| `src/weapons/WeaponNemesis.cpp` | 38/38 | 100.0 % |
| `src/weapons/WeaponOilslick.cpp` | 19/19 | 100.0 % |
| `src/weapons/WeaponPickups.cpp` | 22/22 | 100.0 % |
| `src/weapons/WeaponShockwave.cpp` | 42/42 | 100.0 % |
| `src/weapons/WeaponSlizer.cpp` | 69/70 | 88.8 % |
| `src/weapons/WeaponStealth.cpp` | 30/30 | 100.0 % |
| `src/weapons/WeaponThunderBall.cpp` | 28/28 | 100.0 % |
| `src/weapons/WeaponsManager.cpp` | 39/40 | 78.4 % |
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
