// CC Bonus Game.cpp — cCarCrazeBonusGame (the Car-Craze bonus game). PS2 __vt @0x0039f030.
// PC vtable 0x00534610; pickup model bonus_xalax.md2 (confirmed by decoding the PS2 ctor's model load).
// Backend base.

#include "BonusGames.h"

// cCarCrazeBonusGame::cCarCrazeBonusGame()  (OG FUN_004982c0, 0x1c) -- base-construct, install vtable, point
// modelPath at the pickup model.
cCarCrazeBonusGame::cCarCrazeBonusGame()
{
    modelPath = "game data\\common\\models\\pickups\\bonus_xalax.md2";
}

// cCarCrazeBonusGame::~cCarCrazeBonusGame()  (OG FUN_00498300, 0xb) -- trivial dtor (+ ??_G at FUN_004982e0).
cCarCrazeBonusGame::~cCarCrazeBonusGame()
{
}

// cCarCrazeBonusGame::Begin(int)  (OG FUN_00498310, PS2 Begin__18cCarCrazeBonusGameFi) -- start at difficulty
// `arg`: base begin, then per-difficulty drop distance @+0x68 + count @+0x58 (180/10 hard, 240/8 easy), f70=5,
// mirror @+0x64=f68, f94=1. Body-confirmed vs OG bytes. Twin of the other worlds' Begin.
void cCarCrazeBonusGame::Begin(int arg)
{
    cBonusGameManager::Begin(arg);
    if (arg != 0) {
        f68 = 180.0f;
        count = 10;
    } else {
        f68 = 240.0f;
        count = 8;
    }
    f70 = 5;
    f64 = f68;
    f94 = 1;
}

// cCarCrazeBonusGame::Restart()  (OG FUN_00498360, PS2 0x315ac0) -- chain to the base Restart, then set the
// per-world pickup count + drop distance by the difficulty flag (this+0x7c).
void cCarCrazeBonusGame::Restart()
{
    cBonusGameManager::Restart();
    if (f7c != 0) {
        f68 = 180.0f;
        count = 10;
    } else {
        f68 = 240.0f;
        count = 8;
    }
    f70 = 5;
    f64 = f68;
    f94 = 1;
}

// cCarCrazeBonusGame::LoadTextures()  (OG FUN_004983b0, PS2 0x315b30) -- base LoadTextures, then load the two
// "power crystals" HUD indicator textures into texA(+0x84)/texB(+0x80) via the renderer.
void cCarCrazeBonusGame::LoadTextures()
{
    cBonusGameManager::LoadTextures();
    texA = gpRenderer->LoadTexture("Game Data\\HUD\\Bonus Games\\PC\\power crystals full.tga", 0, -1, 1, 1);
    texB = gpRenderer->LoadTexture("Game Data\\HUD\\Bonus Games\\PC\\power crystals grey.tga", 0, -1, 1, 1);
}
