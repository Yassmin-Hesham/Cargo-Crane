# Cargo Crane — Complete Project Technical Specification & Context

> **Purpose:** Self-contained technical reference for developers and AI coding assistants. Reading this document provides full context on the repository structure, build toolchain, OpenGL/GLUT setup, coordinate geometry, physics formulas, level data, collision rules, and every function in `main.cpp`.

---

## 1. Project Overview

**Cargo Crane** is a 2D physics-based arcade game written in **C++20** using **legacy fixed-function OpenGL** (`gl/gl.h`, `glu32.lib`) and **32-bit GLUT 3.7.6** (`glut.h`, `glut32.dll`, `glut32.lib`) on Windows.

The player operates an overhead gantry crane trolley (`trolleyX`) with a variable-length swinging cable (`cableLen`, `angle`) to pick up weighted cargo boxes (`1t`–`3t`) from the left loading yard and deliver/stack them onto a delivery truck bed on the right across **5 levels** featuring increasing wind, a mid-field construction barrier hazard (Levels 4–5), and a moving truck bed (Level 5).

---

## 2. Repository & File Inventory

All source and project files live in the repository root (`d:\Projects\Cargo-Crane`):

| File / Folder | Role | Notes |
| :--- | :--- | :--- |
| `main.cpp` | Entire game source (502 lines) | Single translation unit: state, physics, collision, OpenGL rendering, input, GLUT loop. |
| `glut.h` | GLUT 3.7 header (716 lines) | Included locally via `#include "glut.h"`. Declares `GLUTAPI ... APIENTRY` (`__stdcall` on Win32). |
| `glut32.dll` | 32-bit GLUT runtime DLL | Must sit beside the executable (auto-copied to `Debug\` and `Release\` by MSBuild `<CopyFileToFolders>`). |
| `glut32.def` | Module-definition export list | Lists all 119 exports from `glut32.dll` with exact x86 `__stdcall` `@N` stack byte suffixes. |
| `glut32.lib` | MSVC x86 import library | Built from `glut32.def` with MSVC `lib.exe` and COFF `IMPORT_NAME_UNDECORATE` (`NameType=3`) so `cl.exe` resolves `_func@N` to undecorated `glut32.dll` exports while staying `/SAFESEH` & `/LTCG` compatible. |
| `computer graphics.vcxproj` | Visual Studio MSBuild project | `VCProjectVersion` `18.0`, toolset `v145` (VS 2026), `stdcpp20`, `Console` subsystem, `Unicode`. |
| `computer graphics.vcxproj.filters` | VS IDE solution explorer filters | Maps `main.cpp` (`Source Files`), `glut.h` (`Header Files`), `glut32.lib`, `glut32.dll`. |
| `computer graphics.vcxproj.user` | User-local VS overrides | Empty `<PropertyGroup />`. |
| `computer graphics.exe` | Root executable (Release copy) | Synced copy of `Release\computer graphics.exe` (25,088 bytes) for direct double-click launch. |
| `computer graphics.pdb` | Original repo PDB | Debug symbols from the original upstream commit. |
| `Debug\` | Debug Win32 build output | Contains `computer graphics.exe`, `computer graphics.pdb`, `glut32.dll`. |
| `Release\` | Release Win32 build output | Contains `computer graphics.exe`, `computer graphics.pdb`, `glut32.dll`. |
| `computer.f86f6da7\` | Intermediate MSBuild folder | Generated `.obj` / `.tlog` / `.lastbuildstate` artifacts. |

---

## 3. Build & Toolchain Instructions

- **Target Architecture:** **Must be `Win32` (x86)** because `glut32.dll` and `glut32.lib` are 32-bit. `Debug|x64` and `Release|x64` configurations exist in `.vcxproj` by default, **do not** configure `$(ProjectDir)` library paths, and will fail to link against 32-bit GLUT.
- **Compiler / Linker:** Visual Studio 2026 (`PlatformToolset = v145`), C++20 (`/std:c++20`), `/SUBSYSTEM:CONSOLE`.
- **Linked Libraries:** `opengl32.lib`, `glu32.lib`, `glut32.lib` (via `#pragma comment(lib, ...)` in `main.cpp` and `<Library Include="glut32.lib" />` in `.vcxproj`), plus `winmm.lib` (pulled by `glut.h`).

### CLI Build Commands (MSBuild)
```powershell
# Debug (Win32)
D:\Apps\VisualStudio\MSBuild\Current\Bin\MSBuild.exe "d:\Projects\Cargo-Crane\computer graphics.vcxproj" /t:Rebuild /p:Configuration=Debug /p:Platform=Win32 /v:minimal

# Release (Win32)
D:\Apps\VisualStudio\MSBuild\Current\Bin\MSBuild.exe "d:\Projects\Cargo-Crane\computer graphics.vcxproj" /t:Rebuild /p:Configuration=Release /p:Platform=Win32 /v:minimal
```
If you update `Release\computer graphics.exe` and want the root executable updated as well, copy `Release\computer graphics.exe` to `computer graphics.exe`.

---

## 4. World Coordinate System & Geometry Map

- **Window & Projection:** `800 × 600` fixed orthographic projection via `gluOrtho2D(0, 800, 0, 600)`. Origin `(0, 0)` is **bottom-left**; `+X` is right; `+Y` is up.
- **World Regions (`X` and `Y` in pixels):**
  - **Road / Ground (`GROUND = 80`):** `x ∈ [0, 800]`, `y ∈ [0, 80]`. Surface top is `y = 80`.
  - **Gantry Crane Frame:**
    - Left pillar: `x ∈ [40, 60]`, `y ∈ [80, 520]`
    - Right pillar: `x ∈ [740, 760]`, `y ∈ [80, 520]`
    - Top girder beam: `x ∈ [25, 775]`, `y ∈ [520, 540]`
    - Spinning warning beacon: centered at `(758, 556)`
    - Trolley carriage: `56 × 22` rect centered horizontally at `trolleyX`, `y ∈ [498, 520]`; cable pivot at `(trolleyX, PIVOT_Y = 500)`.
    - Trolley target range (`targetX`): clamped to `[100, 690]`.
    - Cable length (`cableLen`): clamped to `[40, 420]`.
  - **Cargo Boxes (`BOX = 40`):** `40 × 40` squares (`boxX[i]` = horizontal center, `boxY[i]` = bottom edge).
    - Levels 1–3 spawn: `boxX[i] = 110 + i * 60` (`y = 80`).
    - Levels 4–5 spawn (with barrier): `boxX[i] = 105 + i * 58` (`y = 80`), keeping all 6 boxes within `x ∈ [85, 415]`, left of the barrier.
  - **Hazard Barrier Pillar (Levels 4–5):**
    - `BARRIER_X = 455.0f`, `BARRIER_W = 24.0f` → horizontal span `[443, 467]`.
    - Vertical span: `y ∈ [80, levelBarrierTop[level]]` (`210` in Level 4, `235` in Level 5).
  - **Delivery Truck (`bedLeft` dynamic, default `520.0f`):**
    - **Bed:** `x ∈ [bedLeft, bedLeft + 190]`, top surface at `BED_TOP = 130` (`14 px` thick, `y ∈ [116, 130]`). Valid box center range on bed: `[bedLeft + 20, bedLeft + 170]`.
    - **Cabin:** `x ∈ [bedLeft + 192, bedLeft + 218]`, `y ∈ [112, 170]` (top at `170` in `SurfaceY` when `x > bedLeft + 172`).
    - **Wheels:** 3 wheels at `y = 98` (`r = 18`) at `x = bedLeft + 35`, `bedLeft + 90`, `bedLeft + 202`.
    - **Level 5 Movement:** `bedLeft` oscillates in `[482.0f, 520.0f]` at `0.45 px/frame` (stays clear of barrier right edge `467` and right crane pillar `740`).

---

## 5. Level Progression & Difficulty Table

Constants in `main.cpp` (`MAX_LEVELS = 5`, `MAX_BOXES = 6`, `MAX_DROPS = 3`):

| Level | Index | Boxes | Time (s) | Wind (`levelWind`) | Weights (`t`) | Barrier Top (`Y`) | Moving Truck |
| :---: | :---: | :---: | :---: | :---: | :--- | :---: | :---: |
| **1** | `0` | `4` | `90` | `0.000` (none) | `1, 1, 2, 2` | `0` (None) | `false` |
| **2** | `1` | `5` | `100` | `0.030` (light) | `1, 2, 2, 3, 1` | `0` (None) | `false` |
| **3** | `2` | `6` | `110` | `0.060` (strong) | `2, 2, 3, 3, 1, 3` | `0` (None) | `false` |
| **4** | `3` | `6` | `120` | `0.045` (medium) | `1, 2, 3, 2, 3, 2` | `210.0` | `false` |
| **5** | `4` | `6` | `130` | `0.075` (strong) | `2, 3, 1, 3, 2, 3` | `235.0` | `true` |

---

## 6. Physics, Collisions & Game Rules (`main.cpp`)

### State Machines
- **Box States:** `RESTING`, `CARRIED`, `FALLING`.
- **Game States:** `PLAYING`, `LEVEL_DONE`, `GAME_OVER`, `WIN`.

### Trolley & Pendulum Equations (`UpdateGame`, `L227–L243`)
1. **Weight-scaled trolley speed:**
   $$\text{maxSpeed} = \frac{6.0}{1.0 + 0.4 \cdot (w - 1)}, \quad \text{wanted} = \operatorname{clamp}\big(0.15(\text{targetX} - \text{trolleyX}), -\text{maxSpeed}, +\text{maxSpeed}\big)$$
   $$\text{trolleySpeed} \mathrel{+}= 0.2 \cdot (\text{wanted} - \text{trolleySpeed}), \quad \text{trolleyX} \mathrel{+}= \text{trolleySpeed}$$
2. **Wind torque (only when `carried >= 0`):**
   $$\text{wind} = \frac{\text{levelWind}[\text{level}] \cdot (0.6 + 0.4 \sin(0.02 \cdot \text{frameCount}))}{w}$$
3. **Driven damped pendulum (`accel = trolleySpeed - oldSpeed`):**
   $$\text{angleSpeed} \mathrel{+}= \frac{-0.5 \sin(\text{angle}) + (\text{wind} - \text{accel}) \cos(\text{angle})}{\text{cableLen}}$$
   $$\text{angleSpeed} \mathrel{*}= 0.98, \quad \text{angle} \mathrel{+}= \text{angleSpeed}$$
4. **Hook coordinates (`L78–L79`):**
   $$\text{HookX} = \text{trolleyX} + \text{cableLen} \cdot \sin(\text{angle}), \quad \text{HookY} = \text{PIVOT\_Y} - \text{cableLen} \cdot \cos(\text{angle})$$

### Collision & Constraint Rules
- **Barrier Side Collision (`L246–L265`):** When `levelBarrierTop[level] > 0` and the object bottom (`HookY() - BOX` if carrying, else `HookY()`) is below `levelBarrierTop[level] - 2.0f`, crossing `leftBound = BARRIER_X - 12 - halfObj` or `rightBound = BARRIER_X + 12 + halfObj` (where `halfObj = 20` with box, `8` empty) pushes `trolleyX` back outside the barrier, clamps `targetX`, zeros `trolleySpeed`, and bounces `angleSpeed` (`0.4x`).
- **Vertical Surface Clamping (`SurfaceY`, `L83–L94` & `L268–L269`):** Prevents the hook/carried box from penetrating the ground (`80`), truck bed (`130`), truck cabin (`170`), barrier top (`210`/`235`), or any `RESTING` box by shortening `cableLen = (PIVOT_Y - minY) / cos(angle)` whenever `HookY() < minY`.
- **Moving Truck Sync (`L214–L223`):** On Level 5, shifting `bedLeft` by `dx` also shifts every `RESTING` box with `delivered[i] == true` and any `FALLING` box over the bed (`boxX[falling] >= bedLeft`) by `dx`.

### Grab, Release, Stacking & Scoring
- **Grab (`GrabBox`, `L123–L131`):** Grabs the first `RESTING`, `!delivered[i]`, `!HasBoxOnTop(i)` box where `|HookX() - boxX[i]| < 22` and `|HookY() - (boxY[i] + 40)| < 12`.
- **Release (`ReleaseBox`, `L133–L175`):**
  - Clamps `x` onto the truck bed `[bedLeft + 20, bedLeft + 170]` if `x >= bedLeft`, or ground `x >= 100` (and `x <= bedLeft - 20` if no barrier).
  - Finds highest supporting `RESTING` box `under` within `|x - boxX[i]| < 40`.
  - **Fall-off (`fellOff = true`):** Triggered if overhang `|x - boxX[under]| > 20`, if `under` is already stacked (`boxY[under] > BaseY(boxX[under])` — **max stack height is 2 boxes**), or if released in the barrier zone `(BARRIER_X - 32, bedLeft)`. Relocates `x` to `FreeSpot(x)`.
  - **Drop Flags:** `hardDrop = (startY - landY > 80)`; `gentle = !fellOff && (startY - landY < 15) && (|angle| < 0.1f)`.
- **Landing & Score (`LandBox`, `L177–L198`):**
  - `fellOff || hardDrop`: `drops++`, `score = max(0, score - 50)`.
  - `boxX[b] >= bedLeft`: marks `delivered[b] = true`, `doneCount++`, `score += 100` (`+50` bonus if `gentle`).
  - `drops >= 3` → `GAME_OVER`.
  - `doneCount == boxCount` → `score += timeLeft * 2`; transitions to `WIN` on Level 5 (`level == 4`) or `LEVEL_DONE` on Levels 1–4.

---

## 7. Function Map (`main.cpp`)

| Function | Lines | Responsibility |
| :--- | :---: | :--- |
| `LoadLevel(int n)` / `NewGame(int n)` | `L51–L75` | Resets level arrays, box positions, truck position, trolley, timers, and optional score reset. |
| `HookX()`, `HookY()`, `BaseY(x)` | `L78–L80` | Polar-to-Cartesian hook coordinates and ground (`80`) vs truck (`130`) base elevation. |
| `SurfaceY(x, reach)` | `L83–L94` | Returns highest solid top `Y` under `x` (ground/bed, cabin, barrier, resting boxes). |
| `HasBoxOnTop(int b)` | `L96–L101` | Returns `true` if another `RESTING` box sits above box `b`. |
| `FreeSpot(float x)` | `L104–L115` | Outward search (`step = 2`) for nearest non-overlapping slot on ground or truck bed. |
| `EndGame(int result)` | `L117–L120` | Sets `gameState` and updates `bestScore`. |
| `GrabBox()`, `ReleaseBox()`, `LandBox()` | `L123–L198` | Pickup check, drop/stack/overhang physics, gravity landing, score & win/loss logic. |
| `UpdateGame()` | `L201–L276` | Per-frame cosmetic anims, 1s timer (`time(0)`), moving truck, trolley easing, pendulum, barrier & surface collision, falling gravity (`0.6 px/frame²`). |
| `DrawRect`, `DrawCircle`, `DrawText` | `L279–L308` | Primitive OpenGL quad, 30-triangle circle, and `GLUT_BITMAP_HELVETICA_18` text helpers. |
| `DrawBackground`, `DrawCrane`, `DrawBarrier`, `DrawTruck`, `DrawCableAndHook`, `DrawBoxes`, `DrawHUD` | `L310–L430` | Painter's-algorithm 2D scene layers (drawn back-to-front in `OnDisplay`). |
| `OnDisplay()` | `L432–L446` | Clears sky (`0.74, 0.88, 0.98`), renders all layers, calls `glutSwapBuffers()`, `UpdateGame()`, and `Sleep(20)`. |
| `OnKeyPress`, `OnSpecialKeyPress` | `L449–L473` | Keyboard & arrow-key controls. |
| `SetTransformations`, `InitGraphics`, `main` | `L476–L501` | `gluOrtho2D(0, 800, 0, 600)`, `GLUT_DOUBLE \| GLUT_RGBA` window setup, `glutMainLoop()`. |

---

## 8. Controls

| Key | Action |
| :--- | :--- |
| `Left` / `Right` Arrow | Move trolley `targetX` by `±30 px` (clamped `[100, 690]`) |
| `Up` / `Down` Arrow | Shorten / lengthen `cableLen` by `±6 px` (clamped `[40, 420]`) |
| `Space` | Grab box under hook / Release carried box |
| `P` | Toggle pause (`PLAYING` state only) |
| `R` | Restart from Level 1 (`NewGame(0)`) |
| `1` – `5` | Jump directly to Level 1–5 (`NewGame(level)`) |
| `Enter` | Advance to next level when `LEVEL_DONE` |
| `Esc` | Exit immediately (`exit(0)`) |

---

## 9. Architectural Notes & Constraints for Future Edits

1. **Frame Pacing:** `OnDisplay()` uses `glutIdleFunc(OnDisplay)` + `Sleep(20)` (~50 FPS target) without delta-time (`dt`). Physics constants (`0.6f` gravity, `0.45f` truck speed, `0.98f` damping) assume ~50 frames/sec.
2. **No Reshape Callback:** `SetTransformations()` sets `gluOrtho2D(0, 800, 0, 600)` once at startup; resizing the window stretches/clips unless `glutReshapeFunc` + `glViewport` is added.
3. **32-Bit ABI Dependency:** Do not switch build platform to `x64` without replacing `glut32.dll`/`glut32.lib` with a 64-bit GLUT/FreeGLUT build.
4. **No `GL_DEPTH_TEST`:** Rendering relies strictly on draw order in `OnDisplay()` (`Background → Crane → Barrier → Truck → CableAndHook → Boxes → HUD`).
