# Lock-On Aim

When you play with a controller and are locked on to someone, you can move the aim around that person with the right stick, as in GTA V. So you can aim at the head or a leg without losing the lock. L1 and R1 still switch targets.

This is one part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). If you have the Steam or the Rockstar version, downgrade it to 1.0 US first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- A controller that works in the game, for example through [GInput](https://silentsblog.com/mods/gta-sa/#ginput).
- Optional: [Void Ultimate Aim System](https://libertycity.net/files/gta-san-andreas/243919-void-ultimate-aim-system.html) 1.0. Set `SwitchTargetsWithRightStick = 0` in its settings, because it uses the same stick.
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), to build the add-on. There is no finished file to download yet.

## Install

1. Install everything under "What you need".
2. Download this repository and build the add-on, see [Build and tests](#build-and-tests). You get the file `AppRecipes.LockOnAim.asi`.
3. Close the game. Make a new folder in `modloader`, for example `modloader/Lock-On Aim`, and copy `AppRecipes.LockOnAim.asi` and `AppRecipes.LockOnAim.ini` into it.
4. Start the game. Then open `AppRecipes.LockOnAim.log`, which is in the same folder. A line that starts with `1.1.2 on` means that the add-on works.

To remove the add-on, delete that folder.

I normally install my whole game with [App Recipes](https://github.com/Jorl17/app-recipes), my personal installer. You do not need it here.

## Settings

The settings are in `AppRecipes.LockOnAim.ini`, each with an explanation. The most important ones are:

- `MaxSpeed`: how fast the aim moves, in metres per second.
- `OnBodyShare`: how much slower it is while it is over the body of the target. 1 is not slower.
- `EdgeSide`, `EdgeUp` and `EdgeDown`: how far the aim can go from the chest, in metres. When you keep pushing at this edge, free aim starts.
- `Deadzone`: how far you have to move the stick before something happens, from 0 to 128.
- `Crosshair`: 1 shows the crosshair at the aim point.
- `FreeAimPick`: 1 lets you lock on with L1 and R1 from free aim.
- `Enabled`: 0 turns the add-on off.

With [Settings Menu](https://github.com/Jorl17/gtasa-settings-menu) you can change `MaxSpeed` and `Crosshair` while you play.

## How it works

**The aim point.** While the player is locked on, the game chooses a point on the target in every frame: a bone and an offset, stored in `CPlayerData` (`m_nTargetBone` at `+0x70` and `m_vecTargetBoneOffset` at `+0x74`). It is the chest, or the head when the target is close. The target marker, the arm with the gun and the shot each read this point through `CPed::GetTransformedBonePosition`. We replace these three calls and add an offset that the right stick moves. The offset moves with the target and starts at zero for each new one.

**Headshots.** A bullet hits the body part at that point. But a headshot kills at once only in free aim, or when the lock-on itself chose the head. So we set the flag for free aim while `ComputeWillForceDeath` runs for damage that the player does while locked on. Everywhere else we leave the flag alone, because it also controls the targeting.

**Leaving the lock.** The original game drops the lock when the right stick is pushed further than 100 of 128. We let the two comparisons read a value of our own, which is normally so high that the lock stays. When the aim is at the edge of its range and you keep pushing outwards, we lower this value for one frame, and the lock ends as in the original game.

**Camera.** The camera looks at the spine of the target. We move that point with the aim, so there is no jump when you touch the stick or when free aim starts. Free aim is much faster than the aim while locked on, so we slow it down for a short time after the lock.

**Crosshair.** After the game has drawn its crosshairs, we draw the one of free aim at the aim point.

**L1 and R1 in free aim.** They lock on to the nearest target to the left or right of the aim. When there is none on that side, they take the nearest on the other side. There is code for this in the game, but it is skipped when the player aims with the mouse. [GInput](https://silentsblog.com/mods/gta-sa/#ginput) makes this check, and the one that drops the lock, read a flag of its own that is also set while L2 is only half pressed. We let the first check read the mouse flag again. The second one reads a copy of [GInput](https://silentsblog.com/mods/gta-sa/#ginput)'s flag, except after you locked on with L1 or R1. That lock stays until you release L2, the target is lost, or the stick drops the lock.

### Addresses in gta_sa.exe 1.0 US

We read, call or change these addresses:

| Address | Name in the source | What it is |
|---|---|---|
| `0x4AD610` | `COMPUTE_WILL_FORCE_DEATH` | CPedDamageResponseCalculator::ComputeWillForceDeath(ped, response) |
| `0x4B324B` | `FORCE_DEATH_CALL` | its call in CPedDamageResponseCalculator::ComputeWillKillPed |
| `0x521EDC` | `CAMERA_TARGET_CALL` | in CCam::Process_AimWeapon, the point the lock-on camera looks at |
| `0x5222DB` | `AIM_LEFT_RIGHT_CALL` | in CCam::Process_AimWeapon: the call of AIM_LEFT_RIGHT for the free-aim camera |
| `0x5222FD` | `AIM_UP_DOWN_CALL` | the same for up and down |
| `0x540670` | `GET_TARGET` | CPad::GetTarget(), thiscall: the player holds the aim button |
| `0x540850` | `SHIFT_TARGET_LEFT` | CPad::ShiftTargetLeftJustDown(), thiscall |
| `0x540880` | `SHIFT_TARGET_RIGHT` | CPad::ShiftTargetRightJustDown(), thiscall |
| `0x541040` | `AIM_LEFT_RIGHT` | CPad::AimWeaponLeftRight(CPed *), thiscall, returns int16 |
| `0x5410C0` | `AIM_UP_DOWN` | CPad::AimWeaponUpDown(CPed *), thiscall, returns int16 |
| `0x58E020` | `DRAW_CROSSHAIRS` | CHud::DrawCrossHairs() |
| `0x58FBBF` | `CROSSHAIRS_CALL` | its call in CHud::Draw |
| `0x5E01C0` | `GET_TRANSFORMED_BONE_POSITION` | CPed::GetTransformedBonePosition(CVector *, int bone, bool), thiscall |
| `0x5E4280` | `GET_BONE_POSITION` | CPed::GetBonePosition(CVector *, int bone, bool), thiscall |
| `0x609CD0` | `WEAPON_RADIUS_ON_SCREEN` | CPlayerPed::GetWeaponRadiusOnScreen(), thiscall |
| `0x60E530` | `FIND_NEXT_TARGET` | CPlayerPed::FindNextWeaponLockOnTarget(CEntity *, bool left), thiscall |
| `0x60EEC3` | `MARKER_CALL` | in CPlayerPed::ProcessControl, once per frame while locked on |
| `0x61EDEF` | `GUN_ARM_CALL` | in CTaskSimpleUseGun, the point at which the arm of the player is aimed |
| `0x686899` | `GET_TARGET_CALL` | its call before the targeting code in ProcessPlayerWeapon |
| `0x686965` | `STICK_BREAK_COMPARE_1` | fcomps [0x858628]: \|AimWeaponLeftRight\| against 100.0 |
| `0x686987` | `STICK_BREAK_COMPARE_2` | fcomps [0x858628]: \|AimWeaponUpDown\| against 100.0 |
| `0x6869AF` | `DROP_CHECK` | cmp byte [MOUSE_AIM], 1: the lock drops when it is 1 |
| `0x686C64` | `PICK_CHECK` | mov al, [MOUSE_AIM]: L1 and R1 do nothing in free aim when it is set |
| `0x686CB9` | `FIND_FROM_FREE_AIM_CALL` | its call for free aim, without a current target |
| `0x70CE30` | `CALC_SCREEN_COORS` | CSprite::CalcScreenCoors(const RwV3d &, RwV3d *, float *, float *, bool, bool) |
| `0x727B60` | `DRAW_RECT` | CSprite2d::DrawRect(const CRect &, const CRGBA &) |
| `0x728350` | `SPRITE2D_DRAW` | CSprite2d::Draw(const CRect &, const CRGBA &), thiscall |
| `0x73FE47` | `SHOT_CALL` | in CWeapon::FireInstantHit, the point where a shot of the player goes |
| `0xB6EC2E` | `MOUSE_AIM` | CCamera::m_bUseMouse3rdPerson |
| `0xB73458` | `PAD0` | CPad::Pads[0] |
| `0xB7345C` | `PAD0_RIGHT_STICK_X` | CPad::Pads[0].NewState.RightStickX, -128 (left) to 127 (right) |
| `0xB7CB5C` | `TIME_STEP` | CTimer::ms_fTimeStep, 1.0 = 1/50 s |
| `0xB7CB84` | `GAME_TIME_MS` | CTimer::m_snTimeInMilliseconds |
| `0xB7CD98` | `PLAYER_PED` | CWorld::Players[0].m_pPed |
| `0xC17048` | `SCREEN_HEIGHT_PIXELS` | RsGlobal.maximumHeight |

## Build and tests

Put the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in `PATH` and run this in a shell such as [Git Bash](https://git-scm.com/downloads):

    sh build.sh

The test runs the targeting code of your own `gta_sa.exe` together with our changes. It does not start the game:

    test_lock_on_aim.exe <gta_sa.exe>

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods belong to their authors. This project has no connection to them.
