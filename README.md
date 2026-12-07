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

*Generated 2026-12-07 from the project ledger by `tools/render_readme.py`.*

Byte-identical: **16.9 %** of game code bytes `#####.........................`  
Byte-identical: **34.2 %** of game functions `##########....................`

| Stage | Functions | Code bytes |
|---|---:|---:|
| Byte-identical with the original | 2,464 (34.2 %) | 178,530 (16.9 %) |
| Reimplemented, accepted near-match | 96 | 24,704 |
| Written, not yet byte-identical | 703 | 322,226 |
| Not yet written | 3,952 | 531,166 |
| **Game code total** | **7,215** | **1,056,626** |

Excluded from the totals: 23 statically linked library functions (166,893 bytes: C runtime, third-party SDKs), which are not reimplemented.

- Last full byte-accuracy gate: PASS (2026-12-07)
- Remaining raw constructs to remove (inline asm / hard-coded addresses / raw offsets): 50 / 65 / 1,168
- PS2 functions paired with their PC counterpart: 3,405 of 5,646 (60.3 %)

<details><summary>Per source file</summary>

| Source file | Functions byte-identical | Bytes byte-identical |
|---|---:|---:|
| `src/actorfactory/ActorFactory.cpp` | 4/5 | 64.0 % |
| `src/ai/AISystem.cpp` | 39/51 | 31.9 % |
| `src/ai/BergAI.cpp` | 4/4 | 100.0 % |
| `src/ai/CarAI.cpp` | 17/39 | 9.3 % |
| `src/ai/MechAI.cpp` | 5/6 | 64.4 % |
| `src/anim/AnimMaster.cpp` | 18/21 | 66.4 % |
| `src/anim/AnimPlayer.cpp` | 4/5 | 11.1 % |
| `src/animhandler/AnimHandler.cpp` | 6/6 | 100.0 % |
| `src/award/AwardDisplay.cpp` | 5/5 | 100.0 % |
| `src/award/GoldenBrick.cpp` | 6/8 | 27.9 % |
| `src/battle/BattleControl.cpp` | 8/10 | 55.6 % |
| `src/bodyparts/MinifigBodyparts.cpp` | 9/9 | 100.0 % |
| `src/bonusgame/AdventurersBonusGame.cpp` | 6/6 | 100.0 % |
| `src/bonusgame/ArcticBonusGame.cpp` | 8/9 | 48.2 % |
| `src/bonusgame/BonusGamePickups.cpp` | 18/19 | 84.3 % |
| `src/bonusgame/BonusGamesCommon.cpp` | 24/34 | 48.0 % |
| `src/bonusgame/BonusPickups.cpp` | 3/3 | 100.0 % |
| `src/bonusgame/BonusVortex.cpp` | 8/10 | 35.6 % |
| `src/bonusgame/BonusgameAI.cpp` | 0/6 | 0.0 % |
| `src/bonusgame/CCBonusGame.cpp` | 6/6 | 100.0 % |
| `src/bonusgame/LOMBonusGame.cpp` | 6/6 | 100.0 % |
| `src/bonusgame/SandyBonusGame.cpp` | 17/21 | 78.1 % |
| `src/boulder/BoulderSpitter.cpp` | 4/4 | 100.0 % |
| `src/brick/BrickBuilder.cpp` | 18/30 | 31.7 % |
| `src/brick/BrickCollision.cpp` | 4/4 | 100.0 % |
| `src/brick/BrickModifier.cpp` | 1/1 | 100.0 % |
| `src/brick/LegoBrickUtils.cpp` | 1/2 | 16.7 % |
| `src/brick/LegoBricks.cpp` | 13/14 | 64.2 % |
| `src/builder/BuilderCommon.cpp` | 34/46 | 34.3 % |
| `src/builder/CarDisplay.cpp` | 2/3 | 30.2 % |
| `src/camera/Camera.cpp` | 27/35 | 31.2 % |
| `src/camera/CinematicCamera.cpp` | 6/9 | 26.6 % |
| `src/camera/CinematicOperator.cpp` | 21/30 | 45.2 % |
| `src/camera/CinematicSpline.cpp` | 2/2 | 100.0 % |
| `src/camerashaker/CameraShaker.cpp` | 4/4 | 100.0 % |
| `src/car/Car.cpp` | 12/12 | 100.0 % |
| `src/car/LegoCar.cpp` | 38/60 | 18.7 % |
| `src/car/LegoCarBricks.cpp` | 16/26 | 37.8 % |
| `src/car/LegoWheel.cpp` | 12/16 | 21.9 % |
| `src/car/Wheel.cpp` | 11/15 | 20.5 % |
| `src/carbuilder/CarBuilderManager.cpp` | 14/25 | 19.3 % |
| `src/characterbuilder/CharacterBuilder.cpp` | 10/14 | 44.0 % |
| `src/checkpoint/CheckPoint.cpp` | 19/27 | 27.6 % |
| `src/cinematicdirector/CinematicDirector.cpp` | 14/15 | 87.9 % |
| `src/cinematicgameinterface/CinematicGameInterfaceLR2.cpp` | 4/4 | 100.0 % |
| `src/circularthing/CircularThing.cpp` | 7/12 | 12.7 % |
| `src/classregister/ClassRegister.cpp` | 2/2 | 100.0 % |
| `src/clouds/Clouds.cpp` | 6/8 | 17.3 % |
| `src/collision/BoundingBox.cpp` | 5/5 | 100.0 % |
| `src/collision/CollisionPhysics.cpp` | 3/6 | 22.9 % |
| `src/collision/CollisionSFXHolder.cpp` | 4/4 | 100.0 % |
| `src/collision/ScAABBtree.cpp` | 2/2 | 100.0 % |
| `src/collision/ScHierarchy.cpp` | 3/6 | 19.5 % |
| `src/collision/ScInterface.cpp` | 11/12 | 65.5 % |
| `src/collision/ScInterfaceImplementation.cpp` | 15/15 | 100.0 % |
| `src/collision/ScMesh.cpp` | 7/7 | 100.0 % |
| `src/collision/ScOBBox.cpp` | 3/7 | 17.4 % |
| `src/collision/ScPhysics.cpp` | 0/1 | 0.0 % |
| `src/collision/ScShape.cpp` | 3/7 | 10.5 % |
| `src/collision/ScShell.cpp` | 8/10 | 31.7 % |
| `src/collision/ScSphere.cpp` | 2/4 | 29.7 % |
| `src/collision/ScTerrain.cpp` | 6/6 | 100.0 % |
| `src/collision/ScTriangle.cpp` | 4/7 | 8.9 % |
| `src/control/ControlGeneric.cpp` | 16/25 | 19.5 % |
| `src/control/SecondaryControls.cpp` | 7/9 | 34.2 % |
| `src/controllerconfig/ControllerConfig.cpp` | 2/6 | 9.3 % |
| `src/crt/VectorCtorIterator.cpp` | 2/2 | 100.0 % |
| `src/debug/DebugHandling.cpp` | 6/6 | 100.0 % |
| `src/demo/DemoMode.cpp` | 9/10 | 55.9 % |
| `src/dinput/DInput.cpp` | 15/19 | 61.1 % |
| `src/dinput/DInputController.cpp` | 3/4 | 28.7 % |
| `src/dinput/DInputFormat.cpp` | 1/7 | 0.1 % |
| `src/dinput/ForceEffect.cpp` | 7/8 | 89.1 % |
| `src/effects/CarSmoke.cpp` | 3/3 | 100.0 % |
| `src/effects/DustPuffs.cpp` | 9/9 | 100.0 % |
| `src/effects/EffectsManager.cpp` | 6/6 | 100.0 % |
| `src/effects/FlameTrail.cpp` | 4/9 | 17.2 % |
| `src/effects/FlareFX.cpp` | 6/8 | 43.6 % |
| `src/effects/Skidmark.cpp` | 8/10 | 90.7 % |
| `src/effects/Sparkles.cpp` | 4/5 | 48.3 % |
| `src/effects/Wind.cpp` | 1/1 | 100.0 % |
| `src/engine/EngineLinking.cpp` | 1/1 | 100.0 % |
| `src/engine/EnsureObjectsLinked.cpp` | 1/1 | 100.0 % |
| `src/engine/InitEngine.cpp` | 1/1 | 100.0 % |
| `src/events/ScriptActor.cpp` | 11/14 | 61.5 % |
| `src/events/ScriptedEventList.cpp` | 18/28 | 42.8 % |
| `src/events2/ScriptedEvents.cpp` | 50/52 | 84.2 % |
| `src/explosion/ExplosionEffects.cpp` | 18/32 | 18.0 % |
| `src/explosion/ExplosionManager.cpp` | 16/20 | 30.2 % |
| `src/file/FileSupport.cpp` | 20/21 | 96.7 % |
| `src/file/FileSupportGeneric.cpp` | 24/31 | 35.1 % |
| `src/file/IDXFileSystem.cpp` | 0/1 | 0.0 % |
| `src/firework/FireWorks.cpp` | 15/17 | 29.8 % |
| `src/flare/cFlare.cpp` | 7/9 | 53.0 % |
| `src/font/Font.cpp` | 2/4 | 21.1 % |
| `src/fonts/Fonts.cpp` | 2/3 | 57.6 % |
| `src/force/BaseForceObjects.cpp` | 3/7 | 31.2 % |
| `src/force/ForceObjects.cpp` | 1/2 | 4.5 % |
| `src/force/MaterialPoint.cpp` | 4/6 | 42.1 % |
| `src/foyer/Foyer.cpp` | 21/25 | 71.2 % |
| `src/foyer/FoyerCtor.cpp` | 6/7 | 40.8 % |
| `src/foyer/Hotspots.cpp` | 2/3 | 32.3 % |
| `src/gamecontrol/GameControl.cpp` | 23/29 | 50.0 % |
| `src/gamedata/CarLockData.cpp` | 25/28 | 86.0 % |
| `src/gamedata/GameData.cpp` | 2/2 | 100.0 % |
| `src/genmobile/GenMobile.cpp` | 11/12 | 55.8 % |
| `src/genstatic/GenStatic.cpp` | 3/4 | 28.3 % |
| `src/geyser/Geyser.cpp` | 11/12 | 76.9 % |
| `src/hud/Hud.cpp` | 27/32 | 75.8 % |
| `src/hud/HudMap.cpp` | 1/3 | 0.4 % |
| `src/hud/HudPositions.cpp` | 2/2 | 100.0 % |
| `src/laptimer/LapTimer.cpp` | 16/17 | 92.9 % |
| `src/laser/Laser.cpp` | 8/9 | 60.7 % |
| `src/leaguetracks/LeagueTracks.cpp` | 3/5 | 33.5 % |
| `src/legobergracer/LegoBergRacer.cpp` | 17/17 | 100.0 % |
| `src/legocheats/LegoCheats.cpp` | 4/7 | 38.4 % |
| `src/legomechracer/LegoMechRacer.cpp` | 19/19 | 100.0 % |
| `src/legonormalracer/LegoNormalRacer.cpp` | 15/17 | 37.0 % |
| `src/legospecialchars/LegoSpecialChars.cpp` | 7/7 | 100.0 % |
| `src/legoterrain/LegoTerrain.cpp` | 5/5 | 100.0 % |
| `src/lighting/Lighting.cpp` | 7/7 | 100.0 % |
| `src/lighting/PS2Lighting.cpp` | 6/8 | 66.1 % |
| `src/lightning/Lightning.cpp` | 6/12 | 10.1 % |
| `src/list/IntrusiveList.cpp` | 9/10 | 67.6 % |
| `src/loadingscreens/LoadingScreens.cpp` | 6/7 | 80.8 % |
| `src/loadworld/Layers.cpp` | 2/2 | 100.0 % |
| `src/loadworld/LoadWorld.cpp` | 38/39 | 83.9 % |
| `src/localisation/LocalisationStrings.cpp` | 7/8 | 83.8 % |
| `src/magnatrack/MagnaTrack.cpp` | 3/3 | 100.0 % |
| `src/materialanimators/MaterialAnimators.cpp` | 4/7 | 8.1 % |
| `src/maths/Bezier.cpp` | 1/1 | 100.0 % |
| `src/maths/IntSqrt.cpp` | 1/1 | 100.0 % |
| `src/maths/Maths.cpp` | 5/28 | 7.0 % |
| `src/mech/StomperMech.cpp` | 5/6 | 32.0 % |
| `src/memory/Memory.cpp` | 12/18 | 35.7 % |
| `src/menu/Menu.cpp` | 49/59 | 16.2 % |
| `src/menu/MenuCtor.cpp` | 4/6 | 19.4 % |
| `src/menu_box/MenuBox.cpp` | 12/16 | 30.1 % |
| `src/menu_items/MenuItems.cpp` | 34/46 | 41.3 % |
| `src/messagebox/MessageBox.cpp` | 3/4 | 29.3 % |
| `src/minifigs/CDFMiniFigs.cpp` | 1/1 | 100.0 % |
| `src/minifigs/Minifigs.cpp` | 37/46 | 60.9 % |
| `src/models/Models.cpp` | 28/33 | 34.8 % |
| `src/motion/ObjectMotion.cpp` | 4/6 | 8.5 % |
| `src/mousecontrol/MouseControl.cpp` | 4/4 | 100.0 % |
| `src/nameentry/NameEntry.cpp` | 6/8 | 76.3 % |
| `src/network/Network.cpp` | 14/14 | 100.0 % |
| `src/network/NetworkControl.cpp` | 22/25 | 75.8 % |
| `src/network/NetworkHelper.cpp` | 12/12 | 100.0 % |
| `src/network/Networking.cpp` | 1/1 | 100.0 % |
| `src/npctext/NPCText.cpp` | 11/13 | 55.7 % |
| `src/npctext/NPCTextCtor.cpp` | 3/3 | 100.0 % |
| `src/object/AppMainLoop.cpp` | 0/1 | 0.0 % |
| `src/object/ObjectControl.cpp` | 20/26 | 63.8 % |
| `src/object/ObjectRendering.cpp` | 3/6 | 16.8 % |
| `src/object/TimeController.cpp` | 1/1 | 100.0 % |
| `src/overlay/Overlay.cpp` | 42/47 | 89.5 % |
| `src/overlaytextures/OverlayTextures.cpp` | 14/28 | 12.5 % |
| `src/parser/AsciiParser.cpp` | 5/6 | 65.0 % |
| `src/parser/ScriptKeyValuePairs.cpp` | 1/1 | 100.0 % |
| `src/parser/ScriptParsing.cpp` | 21/23 | 70.1 % |
| `src/particles/Particles.cpp` | 5/9 | 25.8 % |
| `src/partitioner/scPartitioner.cpp` | 16/16 | 100.0 % |
| `src/partitioner/scPartitionerInfo.cpp` | 4/9 | 24.7 % |
| `src/partitioner/scPartitionerList.cpp` | 17/22 | 60.2 % |
| `src/partitioner/scPartitionerMobile.cpp` | 23/23 | 100.0 % |
| `src/partitioner/scPartitionerStatic.cpp` | 10/10 | 100.0 % |
| `src/patches/Patches.cpp` | 2/2 | 100.0 % |
| `src/pause/Pause.cpp` | 14/14 | 100.0 % |
| `src/physics/RigidPhysics.cpp` | 12/24 | 25.9 % |
| `src/pits/ThePits.cpp` | 8/8 | 100.0 % |
| `src/platform/CmdLine.cpp` | 2/4 | 39.9 % |
| `src/platform/WindowUtil.cpp` | 10/11 | 81.6 % |
| `src/race/RaceControl.cpp` | 21/23 | 40.2 % |
| `src/race/RaceControlCtor.cpp` | 1/1 | 100.0 % |
| `src/race/RaceStart.cpp` | 26/30 | 70.0 % |
| `src/racer/LegoRacer.cpp` | 26/34 | 22.9 % |
| `src/rain/Rain.cpp` | 8/8 | 100.0 % |
| `src/random/Random.cpp` | 3/3 | 100.0 % |
| `src/render/Models.cpp` | 1/1 | 100.0 % |
| `src/render/Renderer.cpp` | 11/23 | 28.3 % |
| `src/render/Rendering.cpp` | 80/107 | 31.3 % |
| `src/render/VertexBuffers.cpp` | 14/17 | 65.3 % |
| `src/renderobject/RenderObject.cpp` | 7/8 | 81.5 % |
| `src/reverb/cReverbArea.cpp` | 19/21 | 80.5 % |
| `src/scfileread/scFileRead.cpp` | 5/6 | 84.4 % |
| `src/scfilewrite/scFileWrite.cpp` | 6/6 | 100.0 % |
| `src/screenfades/ScreenFades.cpp` | 3/5 | 26.0 % |
| `src/screenprint/ScreenPrint.cpp` | 5/6 | 48.9 % |
| `src/sea/Sea.cpp` | 5/10 | 6.8 % |
| `src/secondaries/Secondaries.cpp` | 37/55 | 15.9 % |
| `src/secondariesbg/SecondariesBackground.cpp` | 6/6 | 100.0 % |
| `src/secondaryfx/SecondaryEffectsManager.cpp` | 6/6 | 100.0 % |
| `src/selectcar/SelectCar.cpp` | 7/9 | 58.9 % |
| `src/selectracer/SelectRacer.cpp` | 9/9 | 100.0 % |
| `src/shadows/Shadows.cpp` | 2/9 | 7.7 % |
| `src/shootingstars/ShootingStars.cpp` | 4/6 | 15.6 % |
| `src/skeleton/Bone.cpp` | 0/1 | 0.0 % |
| `src/skeleton/Skeleton.cpp` | 14/14 | 100.0 % |
| `src/skeleton/WalkerSkeleton.cpp` | 6/6 | 100.0 % |
| `src/skinprocess/SkinProcess.cpp` | 2/4 | 32.2 % |
| `src/skybox/Skybox.cpp` | 6/6 | 100.0 % |
| `src/snow/Snow.cpp` | 7/9 | 81.9 % |
| `src/sound/SoundEngine.cpp` | 1/64 | 1.2 % |
| `src/specialchars/SpecialChars.cpp` | 13/15 | 80.8 % |
| `src/spinner/cSpinner.cpp` | 3/4 | 29.7 % |
| `src/splinelinker/SplineLinker.cpp` | 1/2 | 5.1 % |
| `src/splines/Splines.cpp` | 6/7 | 14.1 % |
| `src/splineskeleton/SplineSkeleton.cpp` | 9/11 | 51.1 % |
| `src/spotlightlinker/SpotLightLinker.cpp` | 2/2 | 100.0 % |
| `src/story/StoryControl.cpp` | 44/54 | 62.1 % |
| `src/sunshine/Sunshine.cpp` | 5/6 | 22.8 % |
| `src/surface/SurfaceManager.cpp` | 6/6 | 100.0 % |
| `src/terrain/TerrainCollision.cpp` | 5/9 | 15.3 % |
| `src/terrain/TerrainEditor.cpp` | 2/2 | 100.0 % |
| `src/terrain/TerrainGeneric.cpp` | 15/35 | 8.0 % |
| `src/terrainocclusion/TerrainOclusion.cpp` | 1/23 | 1.5 % |
| `src/text/WideString.cpp` | 3/4 | 76.7 % |
| `src/textbox/TextBox.cpp` | 18/21 | 25.5 % |
| `src/textures/Textures.cpp` | 28/31 | 58.4 % |
| `src/tgareader/TGAReader.cpp` | 0/1 | 0.0 % |
| `src/thruster/ThrusterMobile.cpp` | 6/8 | 16.3 % |
| `src/timing/Timing.cpp` | 5/8 | 54.5 % |
| `src/trigger/ScriptTrigger.cpp` | 4/7 | 66.5 % |
| `src/trigger/ScriptTriggerManager.cpp` | 8/8 | 100.0 % |
| `src/uniqueblocks/UniqueBlocks.cpp` | 13/14 | 51.4 % |
| `src/uniqueblocks/UniqueModifier.cpp` | 5/6 | 51.2 % |
| `src/unknown/tu_004132c0.cpp` | 0/1 | 0.0 % |
| `src/unknown/tu_004653b0.cpp` | 0/1 | 0.0 % |
| `src/unknown/tu_004d62b0.cpp` | 1/1 | 100.0 % |
| `src/unknown/tu_004e2850.cpp` | 22/28 | 10.1 % |
| `src/video/PlayMovie.cpp` | 2/8 | 14.1 % |
| `src/viz/VisualizationObjects.cpp` | 12/15 | 62.1 % |
| `src/viz/VisualizationObjectsInternal.cpp` | 7/9 | 55.7 % |
| `src/water/Water.cpp` | 8/10 | 59.6 % |
| `src/watercourse/WaterCourses.cpp` | 4/7 | 11.5 % |
| `src/waterfalls/Waterfalls.cpp` | 13/16 | 41.3 % |
| `src/waveforms/Waveforms.cpp` | 12/13 | 91.1 % |
| `src/weapons/LegoWeapons.cpp` | 10/10 | 100.0 % |
| `src/weapons/WeaponBloodhound.cpp` | 8/10 | 46.0 % |
| `src/weapons/WeaponCorkScrew.cpp` | 10/12 | 41.2 % |
| `src/weapons/WeaponIcespikes.cpp` | 5/9 | 6.0 % |
| `src/weapons/WeaponNemesis.cpp` | 5/6 | 9.4 % |
| `src/weapons/WeaponOilslick.cpp` | 3/4 | 24.0 % |
| `src/weapons/WeaponPickups.cpp` | 14/15 | 88.8 % |
| `src/weapons/WeaponShockwave.cpp` | 8/14 | 23.9 % |
| `src/weapons/WeaponSlizer.cpp` | 19/24 | 30.8 % |
| `src/weapons/WeaponStealth.cpp` | 10/10 | 100.0 % |
| `src/weapons/WeaponThunderBall.cpp` | 8/11 | 38.0 % |
| `src/weapons/WeaponsManager.cpp` | 16/19 | 84.1 % |
| `src/weapons/WeaponsManagerCtor.cpp` | 0/1 | 0.0 % |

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
