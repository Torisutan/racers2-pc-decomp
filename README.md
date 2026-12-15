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

*Generated 2026-12-15 from the project ledger by `tools/render_readme.py`.*

Byte-identical: **19.4 %** of game code bytes `######........................`  
Byte-identical: **48.7 %** of game functions `###############...............`

| Stage | Functions | Code bytes |
|---|---:|---:|
| Byte-identical with the original | 3,517 (48.7 %) | 204,672 (19.4 %) |
| Reimplemented, accepted near-match | 95 | 24,672 |
| Written, not yet byte-identical | 644 | 311,933 |
| Not yet written | 2,959 | 515,349 |
| **Game code total** | **7,215** | **1,056,626** |

Excluded from the totals: 23 statically linked library functions (166,893 bytes: C runtime, third-party SDKs), which are not reimplemented.

- Last full byte-accuracy gate: PASS (2026-12-15)
- Remaining raw constructs to remove (inline asm / hard-coded addresses / raw offsets): 28 / 2 / 45
- PS2 functions paired with their PC counterpart: 3,406

<details><summary>Per source file</summary>

| Source file | Functions byte-identical | Bytes byte-identical |
|---|---:|---:|
| `src/actorfactory/ActorFactory.cpp` | 4/5 | 64.0 % |
| `src/ai/AISystem.cpp` | 45/54 | 38.3 % |
| `src/ai/BergAI.cpp` | 17/17 | 100.0 % |
| `src/ai/CarAI.cpp` | 33/55 | 10.5 % |
| `src/ai/MechAI.cpp` | 17/18 | 70.0 % |
| `src/anim/AnimMaster.cpp` | 20/23 | 66.8 % |
| `src/anim/AnimPlayer.cpp` | 6/7 | 12.4 % |
| `src/animhandler/AnimHandler.cpp` | 8/8 | 100.0 % |
| `src/award/AwardDisplay.cpp` | 11/11 | 100.0 % |
| `src/award/GoldenBrick.cpp` | 20/22 | 36.9 % |
| `src/battle/BattleControl.cpp` | 20/22 | 63.2 % |
| `src/bodyparts/MinifigBodyparts.cpp` | 17/17 | 100.0 % |
| `src/bonusgame/AdventurersBonusGame.cpp` | 14/14 | 100.0 % |
| `src/bonusgame/ArcticBonusGame.cpp` | 8/9 | 48.2 % |
| `src/bonusgame/BonusGamePickups.cpp` | 26/27 | 85.0 % |
| `src/bonusgame/BonusGamesCommon.cpp` | 38/48 | 50.2 % |
| `src/bonusgame/BonusPickups.cpp` | 3/3 | 100.0 % |
| `src/bonusgame/BonusVortex.cpp` | 17/19 | 40.3 % |
| `src/bonusgame/BonusgameAI.cpp` | 0/6 | 0.0 % |
| `src/bonusgame/CCBonusGame.cpp` | 6/6 | 100.0 % |
| `src/bonusgame/LOMBonusGame.cpp` | 6/6 | 100.0 % |
| `src/bonusgame/SandyBonusGame.cpp` | 26/29 | 80.9 % |
| `src/boulder/BoulderSpitter.cpp` | 6/6 | 100.0 % |
| `src/brick/BrickBuilder.cpp` | 28/39 | 38.4 % |
| `src/brick/BrickCollision.cpp` | 6/6 | 100.0 % |
| `src/brick/BrickModifier.cpp` | 3/3 | 100.0 % |
| `src/brick/LegoBrickUtils.cpp` | 3/4 | 26.1 % |
| `src/brick/LegoBricks.cpp` | 13/14 | 64.2 % |
| `src/builder/BuilderCommon.cpp` | 55/68 | 45.3 % |
| `src/builder/CarDisplay.cpp` | 8/9 | 37.2 % |
| `src/camera/Camera.cpp` | 29/37 | 31.4 % |
| `src/camera/CinematicCamera.cpp` | 8/11 | 28.8 % |
| `src/camera/CinematicOperator.cpp` | 43/52 | 49.1 % |
| `src/camera/CinematicSpline.cpp` | 4/4 | 100.0 % |
| `src/camerashaker/CameraShaker.cpp` | 12/12 | 100.0 % |
| `src/car/Car.cpp` | 12/12 | 100.0 % |
| `src/car/LegoCar.cpp` | 53/74 | 20.1 % |
| `src/car/LegoCarBricks.cpp` | 28/37 | 43.0 % |
| `src/car/LegoWheel.cpp` | 20/24 | 23.3 % |
| `src/car/Wheel.cpp` | 12/15 | 27.7 % |
| `src/carbuilder/CarBuilderManager.cpp` | 51/55 | 41.9 % |
| `src/characterbuilder/CharacterBuilder.cpp` | 22/25 | 55.7 % |
| `src/checkpoint/CheckPoint.cpp` | 19/27 | 27.6 % |
| `src/cinematicdirector/CinematicDirector.cpp` | 17/17 | 100.0 % |
| `src/cinematicgameinterface/CinematicGameInterfaceLR2.cpp` | 16/16 | 100.0 % |
| `src/circularthing/CircularThing.cpp` | 13/17 | 27.9 % |
| `src/classregister/ClassRegister.cpp` | 2/2 | 100.0 % |
| `src/clouds/Clouds.cpp` | 8/10 | 18.5 % |
| `src/collision/BoundingBox.cpp` | 5/5 | 100.0 % |
| `src/collision/CollisionPhysics.cpp` | 3/6 | 22.9 % |
| `src/collision/CollisionSFXHolder.cpp` | 12/12 | 100.0 % |
| `src/collision/ScAABBtree.cpp` | 2/2 | 100.0 % |
| `src/collision/ScHierarchy.cpp` | 5/8 | 21.8 % |
| `src/collision/ScInterface.cpp` | 13/14 | 66.4 % |
| `src/collision/ScInterfaceImplementation.cpp` | 17/17 | 100.0 % |
| `src/collision/ScMesh.cpp` | 9/9 | 100.0 % |
| `src/collision/ScOBBox.cpp` | 5/9 | 18.6 % |
| `src/collision/ScPhysics.cpp` | 0/1 | 0.0 % |
| `src/collision/ScShape.cpp` | 3/7 | 10.5 % |
| `src/collision/ScShell.cpp` | 8/10 | 31.7 % |
| `src/collision/ScSphere.cpp` | 2/4 | 29.7 % |
| `src/collision/ScTerrain.cpp` | 9/9 | 100.0 % |
| `src/collision/ScTriangle.cpp` | 5/8 | 10.8 % |
| `src/control/ControlGeneric.cpp` | 18/27 | 19.9 % |
| `src/control/SecondaryControls.cpp` | 7/9 | 34.2 % |
| `src/controllerconfig/ControllerConfig.cpp` | 3/7 | 11.5 % |
| `src/crt/VectorCtorIterator.cpp` | 2/2 | 100.0 % |
| `src/debug/DebugHandling.cpp` | 8/8 | 100.0 % |
| `src/demo/DemoMode.cpp` | 15/16 | 60.5 % |
| `src/dinput/DInput.cpp` | 15/19 | 61.1 % |
| `src/dinput/DInputController.cpp` | 3/4 | 28.7 % |
| `src/dinput/DInputFormat.cpp` | 1/7 | 0.1 % |
| `src/dinput/ForceEffect.cpp` | 7/8 | 89.1 % |
| `src/effects/CarSmoke.cpp` | 5/5 | 100.0 % |
| `src/effects/DustPuffs.cpp` | 11/11 | 100.0 % |
| `src/effects/EffectsManager.cpp` | 9/9 | 100.0 % |
| `src/effects/FlameTrail.cpp` | 14/19 | 20.6 % |
| `src/effects/FlareFX.cpp` | 8/10 | 44.5 % |
| `src/effects/Skidmark.cpp` | 10/12 | 91.4 % |
| `src/effects/Sparkles.cpp` | 4/5 | 48.3 % |
| `src/effects/Wind.cpp` | 3/3 | 100.0 % |
| `src/engine/EngineLinking.cpp` | 1/1 | 100.0 % |
| `src/engine/EnsureObjectsLinked.cpp` | 1/1 | 100.0 % |
| `src/engine/InitEngine.cpp` | 3/3 | 100.0 % |
| `src/events/ScriptActor.cpp` | 22/24 | 73.0 % |
| `src/events/ScriptedEventList.cpp` | 22/30 | 56.5 % |
| `src/events2/ScriptedEvents.cpp` | 51/52 | 92.2 % |
| `src/explosion/ExplosionEffects.cpp` | 20/32 | 20.8 % |
| `src/explosion/ExplosionManager.cpp` | 24/28 | 32.0 % |
| `src/file/FileSupport.cpp` | 20/21 | 96.7 % |
| `src/file/FileSupportGeneric.cpp` | 24/31 | 35.1 % |
| `src/file/IDXFileSystem.cpp` | 0/1 | 0.0 % |
| `src/firework/FireWorks.cpp` | 17/19 | 30.2 % |
| `src/flare/cFlare.cpp` | 7/9 | 53.0 % |
| `src/font/Font.cpp` | 4/6 | 23.9 % |
| `src/fonts/Fonts.cpp` | 4/5 | 59.9 % |
| `src/force/BaseForceObjects.cpp` | 5/7 | 51.3 % |
| `src/force/ForceObjects.cpp` | 1/2 | 4.5 % |
| `src/force/MaterialPoint.cpp` | 6/8 | 43.3 % |
| `src/foyer/Foyer.cpp` | 33/37 | 73.0 % |
| `src/foyer/FoyerCtor.cpp` | 6/7 | 40.8 % |
| `src/foyer/Hotspots.cpp` | 2/3 | 32.3 % |
| `src/gamecontrol/GameControl.cpp` | 41/46 | 54.1 % |
| `src/gamedata/CarLockData.cpp` | 37/40 | 87.7 % |
| `src/gamedata/GameData.cpp` | 2/2 | 100.0 % |
| `src/genmobile/GenMobile.cpp` | 16/16 | 100.0 % |
| `src/genstatic/GenStatic.cpp` | 7/8 | 40.4 % |
| `src/geyser/Geyser.cpp` | 13/14 | 77.5 % |
| `src/hud/Hud.cpp` | 54/58 | 78.7 % |
| `src/hud/HudMap.cpp` | 15/17 | 10.8 % |
| `src/hud/HudPositions.cpp` | 2/2 | 100.0 % |
| `src/laptimer/LapTimer.cpp` | 16/17 | 92.9 % |
| `src/laser/Laser.cpp` | 12/13 | 62.8 % |
| `src/leaguetracks/LeagueTracks.cpp` | 5/7 | 35.0 % |
| `src/legobergracer/LegoBergRacer.cpp` | 29/29 | 100.0 % |
| `src/legocheats/LegoCheats.cpp` | 11/13 | 49.8 % |
| `src/legomechracer/LegoMechRacer.cpp` | 19/19 | 100.0 % |
| `src/legomessages/LegoObjectMessages.cpp` | 28/28 | 100.0 % |
| `src/legonormalracer/LegoNormalRacer.cpp` | 27/29 | 40.3 % |
| `src/legospecialchars/LegoSpecialChars.cpp` | 7/7 | 100.0 % |
| `src/legoterrain/LegoTerrain.cpp` | 13/13 | 100.0 % |
| `src/lighting/Lighting.cpp` | 9/9 | 100.0 % |
| `src/lighting/PS2Lighting.cpp` | 9/11 | 72.8 % |
| `src/lightning/Lightning.cpp` | 7/13 | 10.2 % |
| `src/list/IntrusiveList.cpp` | 9/10 | 67.6 % |
| `src/loadingscreens/LoadingScreens.cpp` | 6/7 | 80.8 % |
| `src/loadworld/Layers.cpp` | 6/6 | 100.0 % |
| `src/loadworld/LoadWorld.cpp` | 41/42 | 84.0 % |
| `src/localisation/LocalisationStrings.cpp` | 9/10 | 84.0 % |
| `src/magnatrack/MagnaTrack.cpp` | 17/17 | 100.0 % |
| `src/materialanimators/MaterialAnimators.cpp` | 11/14 | 11.3 % |
| `src/maths/Bezier.cpp` | 1/1 | 100.0 % |
| `src/maths/IntSqrt.cpp` | 1/1 | 100.0 % |
| `src/maths/Maths.cpp` | 9/30 | 10.1 % |
| `src/mech/StomperMech.cpp` | 12/12 | 100.0 % |
| `src/memory/Memory.cpp` | 14/20 | 36.5 % |
| `src/menu/Menu.cpp` | 61/71 | 16.6 % |
| `src/menu/MenuCtor.cpp` | 4/6 | 19.4 % |
| `src/menu_box/MenuBox.cpp` | 26/30 | 35.0 % |
| `src/menu_items/MenuItems.cpp` | 39/49 | 48.9 % |
| `src/messagebox/MessageBox.cpp` | 3/4 | 29.3 % |
| `src/minifigs/CDFMiniFigs.cpp` | 12/12 | 100.0 % |
| `src/minifigs/Minifigs.cpp` | 49/58 | 61.9 % |
| `src/models/Models.cpp` | 28/33 | 34.8 % |
| `src/motion/ObjectMotion.cpp` | 4/6 | 8.5 % |
| `src/mousecontrol/MouseControl.cpp` | 6/6 | 100.0 % |
| `src/nameentry/NameEntry.cpp` | 7/8 | 89.0 % |
| `src/network/Network.cpp` | 14/14 | 100.0 % |
| `src/network/NetworkControl.cpp` | 35/37 | 83.7 % |
| `src/network/NetworkHelper.cpp` | 18/18 | 100.0 % |
| `src/network/Networking.cpp` | 1/1 | 100.0 % |
| `src/npctext/NPCText.cpp` | 14/15 | 92.4 % |
| `src/npctext/NPCTextCtor.cpp` | 3/3 | 100.0 % |
| `src/object/AppMainLoop.cpp` | 0/1 | 0.0 % |
| `src/object/ObjectControl.cpp` | 20/26 | 63.8 % |
| `src/object/ObjectRendering.cpp` | 5/8 | 18.8 % |
| `src/object/TimeController.cpp` | 1/1 | 100.0 % |
| `src/overlay/Overlay.cpp` | 44/49 | 89.6 % |
| `src/overlaytextures/OverlayTextures.cpp` | 22/36 | 13.1 % |
| `src/parser/AsciiParser.cpp` | 7/8 | 65.9 % |
| `src/parser/ScriptKeyValuePairs.cpp` | 13/13 | 100.0 % |
| `src/parser/ScriptParsing.cpp` | 29/31 | 71.1 % |
| `src/particles/Particles.cpp` | 9/13 | 34.1 % |
| `src/partitioner/scPartitioner.cpp` | 17/17 | 100.0 % |
| `src/partitioner/scPartitionerInfo.cpp` | 6/11 | 26.8 % |
| `src/partitioner/scPartitionerList.cpp` | 19/24 | 60.9 % |
| `src/partitioner/scPartitionerMobile.cpp` | 23/23 | 100.0 % |
| `src/partitioner/scPartitionerStatic.cpp` | 12/12 | 100.0 % |
| `src/patches/Patches.cpp` | 2/2 | 100.0 % |
| `src/pause/Pause.cpp` | 15/15 | 100.0 % |
| `src/physics/RigidPhysics.cpp` | 12/24 | 25.9 % |
| `src/pits/ThePits.cpp` | 16/16 | 100.0 % |
| `src/platform/CmdLine.cpp` | 2/4 | 39.9 % |
| `src/platform/WindowUtil.cpp` | 10/11 | 81.6 % |
| `src/race/RaceControl.cpp` | 33/35 | 42.0 % |
| `src/race/RaceControlCtor.cpp` | 1/1 | 100.0 % |
| `src/race/RaceStart.cpp` | 34/38 | 70.4 % |
| `src/racer/LegoRacer.cpp` | 37/45 | 24.0 % |
| `src/rain/Rain.cpp` | 11/11 | 100.0 % |
| `src/random/Random.cpp` | 5/5 | 100.0 % |
| `src/render/Models.cpp` | 1/1 | 100.0 % |
| `src/render/Renderer.cpp` | 12/24 | 29.2 % |
| `src/render/Rendering.cpp` | 80/107 | 31.3 % |
| `src/render/VertexBuffers.cpp` | 14/17 | 65.3 % |
| `src/renderobject/RenderObject.cpp` | 7/8 | 81.5 % |
| `src/reverb/cReverbArea.cpp` | 27/29 | 81.8 % |
| `src/scfileread/scFileRead.cpp` | 5/6 | 84.4 % |
| `src/scfilewrite/scFileWrite.cpp` | 6/6 | 100.0 % |
| `src/screenfades/ScreenFades.cpp` | 3/5 | 26.0 % |
| `src/screenprint/ScreenPrint.cpp` | 7/8 | 51.3 % |
| `src/sea/Sea.cpp` | 5/10 | 6.8 % |
| `src/secondaries/Secondaries.cpp` | 49/67 | 16.9 % |
| `src/secondariesbg/SecondariesBackground.cpp` | 6/6 | 100.0 % |
| `src/secondaryfx/SecondaryEffectsManager.cpp` | 6/6 | 100.0 % |
| `src/selectcar/SelectCar.cpp` | 7/9 | 58.9 % |
| `src/selectracer/SelectRacer.cpp` | 9/9 | 100.0 % |
| `src/shadows/Shadows.cpp` | 2/9 | 7.7 % |
| `src/shootingstars/ShootingStars.cpp` | 4/6 | 15.6 % |
| `src/skeleton/Bone.cpp` | 0/1 | 0.0 % |
| `src/skeleton/Skeleton.cpp` | 14/14 | 100.0 % |
| `src/skeleton/WalkerSkeleton.cpp` | 18/18 | 100.0 % |
| `src/skinprocess/SkinProcess.cpp` | 4/6 | 33.3 % |
| `src/skybox/Skybox.cpp` | 8/8 | 100.0 % |
| `src/snow/Snow.cpp` | 12/12 | 100.0 % |
| `src/sound/SoundEngine.cpp` | 7/64 | 7.2 % |
| `src/specialchars/SpecialChars.cpp` | 13/15 | 80.8 % |
| `src/spinner/cSpinner.cpp` | 5/6 | 35.3 % |
| `src/splinelinker/SplineLinker.cpp` | 4/4 | 100.0 % |
| `src/splines/Splines.cpp` | 11/12 | 19.1 % |
| `src/splineskeleton/SplineSkeleton.cpp` | 9/11 | 51.1 % |
| `src/spotlightlinker/SpotLightLinker.cpp` | 6/6 | 100.0 % |
| `src/story/StoryControl.cpp` | 57/66 | 69.3 % |
| `src/sunshine/Sunshine.cpp` | 5/6 | 22.8 % |
| `src/surface/SurfaceManager.cpp` | 6/6 | 100.0 % |
| `src/terrain/TerrainCollision.cpp` | 5/9 | 15.3 % |
| `src/terrain/TerrainEditor.cpp` | 2/2 | 100.0 % |
| `src/terrain/TerrainGeneric.cpp` | 16/35 | 10.3 % |
| `src/terrainocclusion/TerrainOclusion.cpp` | 6/25 | 9.2 % |
| `src/text/WideString.cpp` | 3/4 | 76.7 % |
| `src/textbox/TextBox.cpp` | 18/21 | 25.5 % |
| `src/textures/Textures.cpp` | 28/31 | 58.4 % |
| `src/tgareader/TGAReader.cpp` | 2/3 | 24.4 % |
| `src/thruster/ThrusterMobile.cpp` | 9/10 | 26.8 % |
| `src/timing/Timing.cpp` | 5/8 | 54.5 % |
| `src/trigger/ScriptTrigger.cpp` | 16/19 | 72.8 % |
| `src/trigger/ScriptTriggerManager.cpp` | 8/8 | 100.0 % |
| `src/uniqueblocks/UniqueBlocks.cpp` | 13/14 | 51.4 % |
| `src/uniqueblocks/UniqueModifier.cpp` | 5/6 | 51.2 % |
| `src/unknown/tu_004d62b0.cpp` | 1/1 | 100.0 % |
| `src/unknown/tu_004e2850.cpp` | 22/28 | 10.1 % |
| `src/video/PlayMovie.cpp` | 3/9 | 15.0 % |
| `src/viz/VisualizationObjects.cpp` | 31/31 | 100.0 % |
| `src/viz/VisualizationObjectsInternal.cpp` | 8/10 | 62.7 % |
| `src/water/Water.cpp` | 8/10 | 59.6 % |
| `src/watercourse/WaterCourses.cpp` | 4/7 | 11.5 % |
| `src/waterfalls/Waterfalls.cpp` | 17/20 | 44.5 % |
| `src/waveforms/Waveforms.cpp` | 12/13 | 91.1 % |
| `src/weapons/LegoWeapons.cpp` | 12/12 | 100.0 % |
| `src/weapons/WeaponBloodhound.cpp` | 26/28 | 56.7 % |
| `src/weapons/WeaponCorkScrew.cpp` | 20/22 | 54.8 % |
| `src/weapons/WeaponIcespikes.cpp` | 16/19 | 13.3 % |
| `src/weapons/WeaponNemesis.cpp` | 17/18 | 13.9 % |
| `src/weapons/WeaponOilslick.cpp` | 11/12 | 39.8 % |
| `src/weapons/WeaponPickups.cpp` | 14/15 | 88.8 % |
| `src/weapons/WeaponShockwave.cpp` | 20/24 | 32.8 % |
| `src/weapons/WeaponSlizer.cpp` | 39/44 | 35.6 % |
| `src/weapons/WeaponStealth.cpp` | 22/22 | 100.0 % |
| `src/weapons/WeaponThunderBall.cpp` | 14/17 | 42.0 % |
| `src/weapons/WeaponsManager.cpp` | 24/27 | 85.2 % |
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
