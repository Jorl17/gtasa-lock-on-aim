# Lock-On Aim

While you are locked on to someone with a controller, the right stick moves the aim around the target, as in GTA V.

An add-on for GTA San Andreas. It is part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game. That repository lists all the parts.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). Other versions have other addresses, and Steam and Rockstar copies must be downgraded first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- A controller that the game knows, for example through [GInput](https://silentsblog.com/mods/gta-sa/#ginput).
- [Void Ultimate Aim System](https://libertycity.net/files/gta-san-andreas/243919-void-ultimate-aim-system.html) 1.0 works with it when `SwitchTargetsWithRightStick = 0`.

## Install

1. Install everything under "What you need".
2. Build the add-on, see "Build". There are no ready builds here yet.
3. Close the game and put the `.asi` file and the `.ini` file into a new folder in `modloader`, for example `modloader/Lock-On Aim/`.
4. Start the game. The `.log` file next to the add-on says whether it works. To remove the add-on, delete the files again.

I install my own setup with [App Recipes](https://github.com/Jorl17/app-recipes), my personal tool that puts a whole modded game together from a recipe. You do not need it for this add-on.

## How it works

AppRecipes.LockOnAim.asi 1.1.2: while the player is locked on to a pedestrian with a controller in GTA San Andreas
1.0 US, the right stick slowly moves the aim anywhere around the target, as with the assisted aiming of GTA V.
The lock-on stays: L1 and R1 still switch targets, and the target marker with the target's health stays. The
free-aim crosshair is drawn at the point the shots go to, and the shots count as free-aim shots.

Each frame of CPlayerPed::ProcessControl, while the player is locked on to a pedestrian, the game chooses a point on
the target: a bone and an offset along it, kept in CPlayerData (m_nTargetBone at +0x70 and m_vecTargetBoneOffset
at +0x74). It is the chest, or the head when the target is close. Three places turn that bone and offset into a
world position with CPed::GetTransformedBonePosition: the target marker (0x60EEC3 in CPlayerPed::ProcessControl),
the arm that points the gun (0x61EDEF in CTaskSimpleUseGun) and the shot (0x73FE47 in CWeapon::FireInstantHit).

We replace those three calls. At the marker we add an offset to the game's point, and the right stick moves that
offset sideways and up and down: slowly while the aim is over the target's body, faster the further and the longer
the stick is pushed. The gun arm and the shot use the same point. Because the offset is relative to the target,
the aim moves along with a target that moves. The offset starts at zero for every new target.

A bullet hits whatever body part is at that point. The game kills a pedestrian at once with a headshot from the
player only when the player was free-aiming or the lock-on chose the head (CPedDamageResponseCalculator::
ComputeWillForceDeath), so for damage the player does while locked on we set the free-aiming flag while that
function runs.
We leave the flag alone everywhere else, because the game's targeting and controls read it.

The game drops the lock and starts free aim as soon as the right stick is pushed past 100 of 128 in any direction
(two comparisons with the constant 100.0 at 0x686965 and 0x686987 in CTaskSimplePlayerOnFoot::ProcessPlayerWeapon).
We point those comparisons at a value of our own. Normally it is so high that the stick never drops the lock. When
the aim has reached the edge of its range and the player keeps pushing outward, we lower it for one frame, and the
game drops the lock in its own way.

The lock-on camera looks at the target's spine (CPed::GetBonePosition, called at 0x521EDC in
CCam::Process_AimWeapon), and when the lock drops, the free-aim camera starts from the direction the lock-on camera
had. We move the camera's point with the aim and shift it smoothly from the spine to the aim point as the aim moves
out, so the camera follows the aim without a jump when the stick is first touched, and free aim starts from the
view the player has.

The free-aim camera turns with the square of the right stick (CPad::AimWeaponLeftRight and AimWeaponUpDown, called
at 0x5222DB and 0x5222FD in CCam::Process_AimWeapon), much faster than the aim moves while locked on. For a short
time after the lock drops, we scale the stick values those calls return so that free aim starts near the speed the
aim had and speeds up to its own.

After the game draws its crosshairs (CHud::DrawCrossHairs, called at 0x58FBBF), we draw the free-aim crosshair of
the game, the four corners of the SITE_M16 sprite with a dot in the middle, at the aim point.

In free aim, L1 locks on to the nearest target to the left of the aim and R1 to the nearest one to the right, or to
the nearest one on the other side when there is none. The game has code for this in ProcessPlayerWeapon: it calls
CPlayerPed::FindNextWeaponLockOnTarget without a current target (0x686CB9), and the search then starts from the
direction of the camera. It skips that code when the player aims with the mouse. GInput points that check, and the
one that drops the lock (0x6869AF), at a flag of its own, which is also set while L2 is not fully pressed. We point
the first check back at the game's mouse flag. We point the second at a flag of ours, which is a copy of GInput's
except after the player locked on with L1 or R1 from free aim: that lock stays until the player releases L2, the
target is lost, or the right stick drops the lock. We update our flag where the game reads the aim button
(0x686899), before both checks.

## Addresses

What we read, call or change in `gta_sa.exe` 1.0 US, with the names from the source:

| Address | Name | |
|---|---|---|
| `0x4AD610` | `COMPUTE_WILL_FORCE_DEATH` | CPedDamageResponseCalculator::ComputeWillForceDeath(ped, response) |
| `0x4B324B` | `FORCE_DEATH_CALL` | its call in CPedDamageResponseCalculator::ComputeWillKillPed |
| `0x521EDC` | `CAMERA_TARGET_CALL` | in CCam::Process_AimWeapon, the point the lock-on camera looks at |
| `0x5222DB` | `AIM_LEFT_RIGHT_CALL` | their calls for the free-aim camera in CCam::Process_AimWeapon |
| `0x5222FD` | `AIM_UP_DOWN_CALL` |  |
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
| `0x61EDEF` | `GUN_ARM_CALL` | in CTaskSimpleUseGun, the point the player's arm aims at |
| `0x686899` | `GET_TARGET_CALL` | its call before the targeting code in ProcessPlayerWeapon |
| `0x686965` | `STICK_BREAK_COMPARE_1` | fcomps [0x858628]: \|AimWeaponLeftRight\| against 100.0 |
| `0x686987` | `STICK_BREAK_COMPARE_2` | fcomps [0x858628]: \|AimWeaponUpDown\| against 100.0 |
| `0x6869AF` | `DROP_CHECK` | cmp byte [MOUSE_AIM], 1: the lock drops when it is 1 |
| `0x686C64` | `PICK_CHECK` | mov al, [MOUSE_AIM]: L1 and R1 do nothing in free aim when it is set |
| `0x686CB9` | `FIND_FROM_FREE_AIM_CALL` | its call for free aim, without a current target |
| `0x70CE30` | `CALC_SCREEN_COORS` | CSprite::CalcScreenCoors(const RwV3d &, RwV3d *, float *, float *, bool, bool) |
| `0x727B60` | `DRAW_RECT` | CSprite2d::DrawRect(const CRect &, const CRGBA &) |
| `0x728350` | `SPRITE2D_DRAW` | CSprite2d::Draw(const CRect &, const CRGBA &), thiscall |
| `0x73FE47` | `SHOT_CALL` | in CWeapon::FireInstantHit, the point a player's shot goes to |
| `0xB6EC2E` | `MOUSE_AIM` | CCamera::m_bUseMouse3rdPerson |
| `0xB73458` | `PAD0` | CPad::Pads[0] |
| `0xB7345C` | `PAD0_RIGHT_STICK_X` | CPad::Pads[0].NewState.RightStickX, -128 (left) to 127 (right) |
| `0xB7CB5C` | `TIME_STEP` | CTimer::ms_fTimeStep, 1.0 = 1/50 s |
| `0xB7CB84` | `GAME_TIME_MS` | CTimer::m_snTimeInMilliseconds |
| `0xB7CD98` | `PLAYER_PED` | CWorld::Players[0].m_pPed |
| `0xC17048` | `SCREEN_HEIGHT_PIXELS` | RsGlobal.maximumHeight |

## Settings

`AppRecipes.LockOnAim.ini` has the settings, each with an explanation.

## Build

`sh build.sh`, with the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (i686) in `PATH`.

Tests: `test_lock_on_aim.c`. The comment at the top of each one says how to run it.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods to their authors. This project has no connection to them.
