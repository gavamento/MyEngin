# Custom Game Engine Specification

- **Engine Name**: MyEngine
- **Version**: 0.95.4 (エンジンの版 `kEngineVersion`。GitHub Releases の `v0.95.4`、M98 / M106)
- **Author**: Gavament
- **Last Updated**: 2026-11-11

---

## 1. Overview

### 1.1 Purpose

Develop a custom game engine in C++ / DirectX 11 with a Unity-style architecture.

The primary purpose of this engine is to serve as a job-hunting portfolio project and demonstrate the following capabilities to evaluators:

- Game engine architecture design skills (layer separation, dependency management, and data-oriented design)
- Low-level technical expertise (DirectX 11, Compute Shaders, DLL hot reloading, and SIMD)
- Commitment to quality assurance (mechanisms that guarantee consistent behavior between Debug and Release builds)
- Ability to articulate and explain design decisions (through this specification and the Architecture Decision Records)

### 1.2 Concept

> **“Unity’s usability × ECS performance × A development experience that does not break”**

- **Unity-style API**: Provide APIs and editor tools such as GameObject, Component, and Inspector that are intuitive for developers with Unity experience
- **ECS storage**: Store internal data in an archetype-based ECS and process it in cache-efficient batches
- **A development experience that does not break**: Support hot reloading for shaders, assets, C++ code, and scene data, allowing development to continue without restarting the engine. Eliminate behavioral differences between Debug and Release builds

### 1.3 Intended Audience

- Recruiters and technical interviewers (to review design decisions and their rationale)
- The developer (as an implementation reference)

### 1.4 Scope Boundaries

The initial scope deliberately excluded several areas to keep the project completable as a portfolio piece. Two of them were later brought in once the determinism work made them cheap; the rest still stand.

**Still out of scope**

- Cross-platform support (Windows only)
- DirectX 12 / Vulkan support (the abstraction layer is only designed with future extensibility in mind)
- Embedded scripting languages such as Lua — scripts are written in C++ as a logic DLL, with C# (CoreCLR + Roslyn) added later as a second lane that talks to the engine only through the slot table in `EngineAPI.h`

**Originally out of scope, implemented later**

- **Networking** (M52h / M52i) — two-player P2P delay lockstep with predictive rollback (§11.4, ADR-013). Reconsidered because the fixed tick and per-tick world hash built for §11.3 already supply everything rollback netcode needs: the net layer only assembles the input lanes a tick consumes and **writes no simulation state at all**.
- **A custom 3D physics engine** (M59 / M60) — an accumulated-impulse substepping solver with aerodynamics, buoyancy, material assets, joints, ragdolls and vehicles (§10.4, §10.5), plus an XPBD lane for deformables (M60′, partially complete). Integrating an external library was rejected because a third-party solver would have to stay bit-identical across Debug, Release and the CI WARP runner to satisfy §11, which none of the candidates guarantees.

---

## 2. Runtime and Build Environment

| Item | Specification |
|---|---|
| Target OS | Windows 10 / 11 (x64) |
| Development Environment | Visual Studio 2022 |
| Language Standard | C++20 (`<LanguageStandard>stdcpp20` in `build/Common.props`) |
| Graphics API | DirectX 11 (Feature Level 11_0) |
| Shaders | HLSL (Shader Model 5.0, including Compute Shaders) |
| GUI | Dear ImGui (docking branch) |
| Build System | Native Visual Studio solution (`MyEngine.sln` + `build/Common.props`); CMake and Premake rejected (ADR-006) |

### 2.1 Build Configurations

| Configuration | Purpose | Notes |
|---|---|---|
| Debug | Development and debugging | No optimization; all validation enabled |
| Release | Distribution and performance measurement | Optimization enabled |

The behavioral consistency policy for both configurations is defined in “11. Debug/Release Consistency.”

### 2.2 Build Speed Settings

| Setting | Where | Notes |
|---|---|---|
| Precompiled header | `src/Pch/MyePch.h`, `build/Common.props` (`MyeUsePch`) | Standard library + nlohmann/json only, force-included with `/FI`. Opted in by Engine / Editor / Runtime / Server / Launcher; `external\` sources and libvterm / GameLogic do not use it. `Windows.h` / `d3d11.h` stay out so their macros do not reach files that never included them. Build with `/p:MyeUsePch=false` to find missing `#include`s that the PCH hides |
| 64-bit compiler host | `build/Directory.Build.props` (`PreferredToolArchitecture`) | Must be set before `Microsoft.Cpp.Default.props`, so it cannot live in `Common.props` |
| vcpkg integration off | `build/Directory.Build.props` (`VcpkgEnabled=false`) | The repository does not use vcpkg; a machine-wide `vcpkg integrate install` would otherwise add its include path and every `.lib` to all builds |
| Parallel compilation | `build/Common.props` (`MultiProcessorCompilation`) | `/MP` |

Measured on 2026-12-05 (Debug full rebuild, 12 logical cores): 96% of the compiler CPU time was header parsing; the three settings above together cut the wall time from 330 s to 207 s. `/Qpar` (auto-parallelizer) is not used: it parallelizes nothing in this codebase without `#pragma loop(hint_parallel)`, and a parallelized loop would add a `VCOMP140.DLL` dependency.

---

## 3. Architecture

### 3.1 Layer Structure

Higher-level layers may depend only on lower-level layers. Reverse dependencies are prohibited.

```
┌─────────────────────────────────────┐
│ Editor      (ImGui editor and tool windows)      │
├─────────────────────────────────────┤
│ GameLogic   (user scripts — hot-reloadable DLL)  │
├─────────────────────────────────────┤
│ Engine      (scenes, GameObject API, particles,  │
│              asset management, hot-reload control)│
├─────────────────────────────────────┤
│ Renderer    (DX11 abstraction, render passes,    │
│              shader management)                  │
├─────────────────────────────────────┤
│ Core        (ECS, math, memory, jobs, logging,   │
│              file monitoring, serialization)     │
├─────────────────────────────────────┤
│ Platform    (Win32, input, time, DLL loading)    │
└─────────────────────────────────────┘
```

### 3.2 Module and Build Artifact Structure

| Artifact | Type | Contents |
|---|---|---|
| Engine.lib | Static library | Platform / Core / Renderer / Engine layers |
| Editor.exe | Executable | Engine and editor; host process during development |
| GameLogic.dll | Dynamic library | User scripts. **Target of hot reloading** |
| Runtime.exe | Executable | Standalone game runtime without the editor (for distribution). Included; it shares the engine with Editor.exe and is what a packaged build ships (§9, Build Settings) |

**Design Decision**: Keep the engine itself statically linked and restrict hot reloading to GameLogic.dll. Compared with making the entire engine a DLL, this significantly reduces the complexity of preserving state and maintaining vtable compatibility during reloads.

---

## 4. Object Model (Hybrid ECS)

### 4.1 Policy

**Use a Unity-style API as the external interface and an archetype-based ECS as the internal storage layer.**

| Layer | Public Representation | Actual Implementation |
|---|---|---|
| API layer | `GameObject` / `GetComponent<T>()` | Lightweight handle wrapping an EntityID |
| Storage layer | Private | SoA arrays organized by archetype |

**Design Decision**: Combine the development efficiency of a Unity-compatible workflow with the cache efficiency and batch-processing performance of an ECS. Based on experience with the pure ECS implementation used in the previous project, BOMB DRIFT, the handle-based facade addresses usability issues in the API.

### 4.2 EntityID (Generational Handle)

```cpp
struct EntityID {
    uint32_t index;      // Slot index
    uint32_t generation; // Generation number, incremented when the slot is reused
};
```

- Slots belonging to destroyed entities may be reused, but their generation number is incremented, allowing stale handles to be detected as invalid
- `GameObject::operator bool()` can be used to check whether the object is still alive, reproducing Unity-style null checks after `Destroy`
- Access to invalid handles uses the same error handling in both Debug and Release builds. Logic must not branch through Debug-only assertions, in accordance with the consistency policy in Chapter 11

### 4.3 GameObject API (Excerpt)

```cpp
GameObject obj = scene.CreateGameObject("Player");
obj.AddComponent<MeshRenderer>();
Transform* tf = obj.GetComponent<Transform>();
obj.Destroy();                  // Actual deletion is deferred until the end of the frame
if (obj) { /* Check whether the object is alive */ }
```

- `GetComponent<T>` resolution: EntityID → archetype reference → component array offset. Time complexity is O(1) through the entity record table
- Returned pointers are valid **only within the current frame**, because moving an entity between archetypes may invalidate them. EntityID must be used for references retained across frames

### 4.4 Transform Hierarchy

- Parent-child relationships are represented by a `Hierarchy` component containing a parent EntityID and a child list
- World matrices are updated every frame by iterating from the beginning of a **linear array sorted by hierarchy depth**. Recursion is not used, prioritizing cache efficiency
- Parent changes through `SetParent` are applied together during the structural-change phase at the end of the frame

### 4.5 Deferred Structural Changes

Operations that alter archetype composition, including AddComponent, RemoveComponent, Destroy, and SetParent, are queued in a command buffer and applied together at the end of the frame.

- Prevents iterator invalidation during update processing
- Makes the application order deterministic, contributing to Debug/Release consistency and replay reproducibility

---

## 5. Update Model (Two-Layer Structure)

### 5.1 Policy

| Layer | Target | Execution Model |
|---|---|---|
| System layer | Built-in engine features such as Transform updates, particles, rendering, and animation | Each system processes archetypes in batches using a data-oriented approach |
| Script layer | User scripts containing game logic | MonoBehaviour-style lifecycle functions such as `Start()` and `Update()` |

**Design Decision**: A faithful Unity-style implementation in which every component has a virtual `Update()` would undermine the cache efficiency of ECS storage. Therefore, built-in features, which account for most processing, are handled in system-level batches, while only game logic that requires flexible authoring uses a MonoBehaviour-style model.

### 5.2 Script Component Structure (Designed for Hot Reloading)

**Separate data from logic.**

- Script state, equivalent to member variables, is stored as reflection-registered POD data in the **engine-side ECS storage**
- GameLogic.dll contains only logic functions such as Update and does not own state
- As a result, script state does not need to be backed up and restored when the DLL is reloaded (see Section 8.4)

```cpp
// Example code in GameLogic.dll
struct PlayerController : Script<PlayerController> {
    // State stored on the engine side and registered for reflection
    float moveSpeed = 5.0f;
    int   jumpCount = 0;

    void Update(UpdateContext& ctx) {
        // Logic stored in the DLL and replaced during reload
    }
};
REGISTER_SCRIPT(PlayerController, FIELDS(moveSpeed, jumpCount));
```

**Inspector metadata on script fields (v16, M70d).** A field entry may be wrapped to carry a
display name and a range; bare names keep working unchanged, and the two forms mix freely:

```cpp
REGISTER_SCRIPT(PlayerController,
                FIELDS(MYE_F_JP(moveSpeed, "移動速度"),                 // display name only
                       MYE_F_RANGE(jumpPower, "跳躍力", 0.0f, 20.0f),   // display name + range
                       jumpCount));                                     // as before
```

`MyeScriptField` reserved the three trailing members (`displayName`, `rangeMin`, `rangeMax`) in
the v16 ABI bump (M70c) and M70d reads them: `ScriptHost::FieldDescFromScriptField` copies them
into the engine-side `FieldDesc`, and because the Inspector draws built-in, schema and script
components through the same `DrawField`, a script field now renders with a Japanese label and a
clamped drag exactly like `MYE_JP(...)` does for a built-in component. Up to **32** fields may be
listed (raised from 16 in M70d). The metadata is deliberately **excluded from `layoutHash`**, so
renaming a label never triggers the DLL-reload state migration.

**Convention: shared tuning values still belong in a schema component.**
Script metadata covers "this script's own knobs". Anything **several** scripts read, or that an
author wants to edit as data (JSON, source control, per-scene overrides), belongs in a
**schema component** (`assets/schemas/*.component.schema.json`, §10) which additionally supports
`tooltip` / `speed`; scripts then read the value with `MyeGetField`. That keeps data separate from
logic (see [`docs/dogfooding.md`](docs/dogfooding.md), finding 2).

### 5.3 Frame and Tick Phases

A frame and a tick are **not the same thing**. `EngineLoop` accumulates real time and runs the
fixed 60 Hz tick zero or more times before drawing once, so anything that must be deterministic
belongs to the tick and anything that draws belongs to the frame.

```
Frame (EngineLoop)
  1. Update time / acquire input
  2. Detect and apply hot reloads at a safe point
  3. Run 0..5 ticks from the accumulator   ← RunOneTick, below
  4. Rendering through Renderer (IEngineApp::OnRenderViews: the editor's Game View, previews,
     and the Scene View's preparation — camera matrices, RT size, whether the UI board is shown)
  5. Render ImGui / Present
     after the ImGui windows, before ImGui's draw data is submitted: Transform update again,
     then IEngineApp::OnRenderViewsLate (the editor's Scene View draw, M111p)
```

```
Tick (RunOneTick, TickRunner.cpp)
  ·    Tick gate (TimeControl::Advance: pause / hit-stop / slow), feel ages advance (ungated, §10.15)
  ·    CharacterInput → CharacterController moveInput / jumpSpeed (M97a, gated; §11.3)
  3    Script layer: Start for newly created scripts → Update
  3.4  Acoustic propagation, then agent AI that consumes it (M65a / M65f)
  3.5  Animation: resolve LocalTransform before the hierarchy is flattened
  3.6  Physics: integrate rigid bodies, still before the hierarchy update; FeelTrigger reads the contacts (M94)
  4    System layer: SpringFollow (M94) → Transform hierarchy update → collision → particles
  5    Script layer: LateUpdate
  7    Apply all structural changes (end of tick, not end of frame — ADR-005)
  ·    End-of-tick world hash (§11.3)
  ·    Output lanes, after the hash: audio drain, save write, load consume, scene transition
```

The numbering is historical and deliberately preserved, because the source cites it: phases 3.4,
3.5 and 3.6 were inserted between the original 3 and 4 as acoustics, animation and physics
arrived, and `TickRunner.cpp` names them by these numbers.

Three consequences worth stating, because each one has caused a bug:

- **Acoustics runs at 3.4, before animation and physics**, so an agent hears a sound and acts on
  it within the same tick. Moving it to phase 4 would delay every reaction by one tick.
- **`Start()` runs at phase 3, but `TransformSystem` runs at phase 4.** On the first tick after a
  scene load, `WorldMatrixComponent` is not yet resolved, so **spatial queries do not work inside
  `Start()`** — a raycast there hits nothing. The editor hides this (it renders before Play, which
  fills the matrices), so it fails only in `Runtime.exe`. Do the work on the second tick instead.
- **Output lanes run after the hash**, which is what lets audio, saving and scene transitions
  exist at all without entering the simulation state.
- **The Scene View draws after the ImGui windows (M111p).** Gizmos, the Rect Tool and point
  editing write `LocalTransform` / `RectTransform` inside ImGui; drawn in phase 4 the picture lagged
  the gizmo by one frame. The camera is still fixed in phase 4 (the gizmos and the picture use the
  same matrices, and camera input reaches the next frame as before), and the render target is
  resized only there, because the ImGui image of this frame already holds its texture. The second
  Transform update is a pure function of `LocalTransform` and is mostly skipped by the M51c
  comparison (about 0.09 ms for 3,821 entities in Release), so it changes no simulation state.

- **Adopted**: a fixed 60 Hz timestep drives the tick list above, and structural changes are applied at the end of each tick rather than the end of the frame (ADR-005). Replay reproducibility in Section 11.3 depends on it
- Script execution order within the same phase is deterministic and follows registration order. Undefined ordering is not permitted under the consistency policy

### 5.4 Simulation parallelism (M90g, ADR-028)

The job system (`jobs::System().ParallelRanges`, M25) also runs a few simulation systems in parallel, under three conditions that
all have to hold, and only over the **output** dimension (entities / pools / skinned meshes):

1. the system reads nothing another entity wrote this tick (previous-tick values, immutable data and its own row only) and writes only its own row;
2. it uses no shared RNG (`world.Rng()`) — only a stream the unit of work owns, such as a per-emitter seed;
3. shared containers, events, logs, structural changes and "already warned" tables are applied **after** the parallel stage, serially in index order, and the workers never walk the `World`
   (`ForEachArchetype` mutates an iteration depth and a query cache, so it is not safe to call concurrently).

Reductions (stat sums) are stored per unit of work and added serially in index order, so the result does not depend on the number of workers.

| Parallel | Serial on purpose |
|---|---|
| CPU particles (per emitter pool), Perception (per perceiver), PartFollow (per part), TwoBoneIk (per `SkinnedMesh`) | aerodynamics, XPBD and fracture voxelisation (permanently: the summation order is part of the result), BehaviorTree and AgentSystem (shared `world.Rng()`), Crowd (Detour scratch), AnimatorController, rigid-body solver, FootIk (`RaycastWorld` walks the `World`) |

`--no-jobs` runs everything serially. The proof is `tools\replay_verify.bat`'s **jobs A/B**: a `.rep` recorded with `--no-jobs` is verified with
the workers on, in Debug and Release, and the per-tick world hash must match (the header's jobs bit differs, and verify ignores it). The `jobsab` job
covers `--particle-demo --particle-backend cpu` and `--perception-demo`; PartFollow runs inside the `parts` job; `SimParallelSelfTest` covers TwoBoneIk and
PartFollow with 200 bodies. The PASS line of `--replay-verify` is followed by `[jobs] parallel batches N, chunks run by workers M` (both 0 under `--no-jobs`).
Systems outside the table are not parallelised by changing their algorithm: that would change behaviour, not just speed.

---

## 6. Renderer Specification

### 6.1 Scope

Resolved: **both paths are implemented and switchable at runtime** (Project Settings > Rendering, the only switch).
The choice is written at once to `assets\project_settings.json` as `"rendering": {"renderPath": "forward" | "deferred"}`
and the editor and the runtime start with it (missing key, missing or corrupt file, or any other value = Forward; a wrong
value logs one warning). Capture runs (`--screenshot` / `--render-stats-dump`) ignore the saved value and start in Forward,
so goldens do not depend on whoever saved last; `--deferred` still selects Deferred for any run and is never written back.
It is render-only and touches neither the sim nor the hash.
The original Option A / Option B trade-off was settled by sharing the lighting functions
in `common.hlsli` between the two paths, which keeps their output visually identical while
letting the Deferred path carry the effects that need a G-Buffer. See ADR-007.

- **Forward** — opaque + transparent + particles in one pass. Also used as the transparent
  tail of the Deferred path, so the two never diverge in lighting
- **Deferred** — 5 render targets (albedo / world normal / world position /
  metal-roughness-emissive / screen-space velocity, M55c).
  SSAO, screen-space effects and the ray-traced lanes of §6.4 hook in here
  - **Velocity (RT4, `R16G16_FLOAT`)** holds `current UV - previous UV`, so a consumer
    reads history at `uv - velocity`. The previous position comes from a per-view store of
    the world matrix that was **actually drawn last frame** — not the previous *tick*
    snapshot used for render interpolation, which would overshoot by up to one tick.
    The current clip position is jittered (§ TAA), so the jitter is subtracted back out
    before differencing; the stored previous view-projection is jitter-free.
    **Not covered in v1**: there is no previous-frame bone palette, so a skinned mesh
    reports only camera and object-transform motion — the bone deformation itself
    contributes zero velocity. Consumed by TAA (M55d), motion blur (M55e) and the
    ray-traced temporal lane (M55f).
    `View > Rendering > Velocity Buffer` (or `--velocity-debug`) visualizes it
- **Shading models** — each material picks a BRDF with `.mat.json` `"shadingModel"`
  (`Renderer/Device/ShadingModel.h`, mirrored as `MYE_SHADING_*` in `common.hlsli`, checked by
  `check_rules.ps1` rule 9). A missing key is `defaultLit`; an unknown name, a number or any
  other type is `defaultLit` plus one warning.

  | Name | Model | Deferred |
  |---|---|---|
  | `defaultLit` | Cook-Torrance GGX (unchanged) | G-Buffer |
  | `subsurface` | wrap diffuse + back transmission | G-Buffer |
  | `clearCoat` | GGX base under a fixed coat (roughness 0.1, F0 0.04) | G-Buffer |
  | `unlit` | base colour only; emissive and fog still apply | G-Buffer |
  | `cloth` | Charlie sheen + Neubelt visibility | **Forward only** |

  Deferred stores `1 + model` in the G-Buffer position `w`, so the existing "`w >= 0.5` means geometry" tests in SSAO,
  decals and the RT shadow filter still hold. `defaultLit` goes through the unchanged
  `ApplyLighting` code, so existing images stay bit-identical.
  **Forward-only** models skip the G-Buffer and are drawn with `forward_lit` right after the
  opaque surface stage and before water (`DeferredPath::RenderForwardOnlyOpaque`), so they get
  **no SSAO, SSR, decals or TAA velocity**. Skinned meshes are the exception: they stay in the
  G-Buffer because `forward_lit` has no skinning, and the lighting pass evaluates the same BRDF.
  On the ray-traced lighting lane the environment term stays GGX and only direct light follows
  the model, so the clear coat's environment layer is missing there. See ADR-042

**Temporal antialiasing (M55d, default off).** `CameraPostFx.taaOn` — or the global
`View > Rendering > TAA` / `--taa` — turns the camera jitter and the TAA resolve on *together*.
They are deliberately one switch: jittering without resolving is just a frame that shakes by half
a pixel. The resolve runs at the head of the post-processing chain, ahead of depth of field, and
blends the current HDR frame with the previous TAA result reprojected through the velocity buffer
(`prevUv = uv - velocity`, so the jitter is already subtracted out). The reprojected history is
clamped into the colour box formed by the current 3x3 neighbourhood, which is what throws history
away on a pixel whose occluder has just moved. History is keyed by **view key**, not by
resolution, so the Scene view and the Game view cannot eat each other's history at equal sizes;
it is dropped when the draw serial skips or the view resizes, and a dropped history emits the
current frame unchanged (the first frames of a capture therefore behave, rather than needing a
converged history).
**Not covered in v1**: TAA is Deferred-only, since velocity is a G-Buffer target. Asking for it
on the Forward path is a no-op down to the jitter, so that image stays bit-identical.

**Motion blur (M44d, extended in M55e, default off).** `CameraPostFx.motionBlurIntensity` — or the
global `--motion-blur N` — smears each pixel along its screen-space velocity with an 8-tap average,
clamped to `mbMaxPixels`. The velocity source is chosen **per pixel**: a pixel that has G-Buffer
geometry (`depth < 1`) reads the velocity target, which already carries camera *and* object motion,
so a spinning object blurs under a stationary camera; every other pixel — the sky, the background,
and the whole Forward path — falls back to the M44d depth reprojection, which is camera-only.
The fallback is not a leftover: the background never writes the G-Buffer, so its velocity stays
zero, and reading it there would freeze the sky while the camera pans. Both branches use the
jitter-free projection at both ends. Motion blur is forced off in the Scene view, because a smear
that follows the editor camera fights with editing.

**Volumetric fog (froxel, M57, default off).** `CameraPostFx.froxelOn` — or the global
`--froxel` — fills a 160x90x64 view-aligned 3D grid (exponentially distributed slices, jittered
per frame and reprojected against the previous frame) with the participating medium and the
in-scattering of every local light, sampling the same shadow atlas the surfaces do, so a spot
light casts a shadowed shaft. A second pass integrates each Z column front-to-back into
`(accumulated in-scatter, transmittance)` and every surface that has a depth composites it as
`scene * T + inScatter`: the Deferred light pass (opaque, `t15`), the Forward family
(`forward_lit` / `_instanced` / `_skinned` / `_terrain`, `t7` — which is also what the Deferred
transparent tail runs), the skybox, CPU particles (`t3`), GPU particles (`t4` — a different
slot only because the GPU billboard shader already occupies `t3` with the flipbook texture) and
the world-space VFX quads (Sprite / Trail / TextMesh, `t1`). The slot rule is the same for all
three particle-like shaders: take the one after the last texture the shader already binds; the
numbers need not agree because none of them share a bind space.
Additive particles get the
transmittance **only**: the surface behind them already added the in-scatter once, so adding it
again would scale the fog with the number of overlapping billboards. Pixels with no depth at all
(the skybox, and the clear-colour background of a scene without one) sample the far end of the
grid, which is what keeps the horizon from stepping between the fogged ground and an unfogged sky.

**Three separate mechanisms model atmospheric scattering, so M57d split them by range instead
of summing them** — added naively the fog is applied three times over:

| Mechanism | Owns | Behaviour when the froxel volume is on |
|---|---|---|
| Froxel volume (M57) | `[near, grid far]` — the range where beams, local lights and shadowed shafts are actually visible | The only source of fog in that range |
| `ApplyFog` (`common.hlsli`, M29d distance fog + M43a height fog / sun in-scatter) | Everything beyond the grid | Its **origin is pushed out** to the point where the view ray leaves the grid, so the two ranges never overlap. For a surface inside the grid that pushed-out origin *is* the surface, which makes the call exactly the identity |
| God rays (`postfx_godray_*`, M43b) | A screen-space radial blur of a sky-only occlusion mask | **Automatically disabled.** It is the low-spec simplification of the froxel volume — the same phenomenon with a cruder occluder — so running both counts the sun's scattering twice |

The hand-off fraction is a pure function shared by the C++ mirror and the HLSL, and
`RenderSelfTest` asserts that the two ranges add up to the whole ray with neither a gap nor an
overlap; a golden screenshot (`demo_render_froxel`, local-only at tol=0, the same treatment
FXAA and TAA get) pins the composited image.

**The GPU particle backend joined the analytic fog and the volume together (M57追補).** Until
then it applied *no* fog at all — switching the backend to GPU made the particles stop hazing
while everything around them still did, which additive blending makes worse because a billboard
that never dims stays crisp as its surroundings sink into the fog. Both backends now share the
factor (`common.hlsli::FogFactor`, mirrored in `ParticleCurves.h` for the self test) and the
composite (`froxel_common.hlsli::FroxelCompositeParticle`, which keeps the additive/alpha pair in
one place so the "additive gets transmittance only" rule cannot be copied wrong). The GPU vertex
shader carries a real camera distance rather than reusing view depth, because view depth is off by
about 15% at the edge of a 60° frustum and the compare mode puts the two backends side by side.

**`VfxRenderer` moved off its private copy of the fog (M57追補).** Sprite, Trail and TextMesh all
run through one shader, and since M32c that shader carried a **hand-written copy of the distance
fog that never gained the M43a terms** -- no height falloff, no sun in-scatter. A sprite and a mesh
at the same distance in the same scene therefore hazed by different amounts, and nothing in the
repository would have noticed. A VFX quad is a depth-carrying alpha-blended surface, which is
exactly what a transparent mesh is, so the shader now makes the same `ApplyFog` call as
`forward_lit` -- argument for argument, including `FroxelFogOrigin` in the camera-position slot --
and composites the volume with the alpha-side helper (there is no additive path here: one blend
state serves all three kinds). Two details are specific to this renderer. Its `VSOut` had only a
VS-computed `dist`, replaced by `posW` + `viewZ` so the distance is evaluated per pixel like every
other surface, which is visible on a large billboard. And it binds the volume's sampler to **`s1`**
rather than reusing `s0`: `s0` is swapped to POINT for the built-in 8x8 bitmap font's batch, and a
3D volume read with a point sampler bands along the slice boundaries. No new sampler object is
created -- the existing linear one is bound twice.

**Not covered in v1**: an orthographic view skips the grid entirely, because the froxel depth
slices assume a perspective frustum; the analytic fog beyond the grid is *not* applied to the sky (it never was before
M57, and adding it would sink a skybox into flat fog colour as soon as the density rises); and
distortion particles (`blendMode=2`) write UV offsets rather than colour, so there is nothing to
attenuate.

### 6.2 Feature Scope

| Feature | Status | Notes |
|---|---|---|
| Static mesh rendering | Implemented | Frustum culling + instancing |
| Materials / shader variants | Implemented | `.mat.json`, hot-reloadable. glTF materials read the base colour (sRGB), `normalTexture` and `metallicRoughnessTexture` (linear; G = roughness, B = metallic). The last goes to `Material::ormTex` (GBuffer `t2`, Forward `t10`, `MaterialCB.hasOrm`) and the shaders multiply it by the factors as glTF specifies — an omitted factor is 1.0, so without the texture such models rendered fully metallic and black (M110, `kCookVersion` 8). Unnamed embedded images keep the old base-colour key and add `#normal` / `#mr` for the others, so they no longer overwrite each other. Materials with a normal map raise their roughness by geometric specular anti-aliasing (`SpecularAARoughness` in `common.hlsli`, the Kaplanyan-Tokuyoshi / Filament kernel: variance 0.15, threshold 0.2), so fine normal detail on glossy surfaces no longer sparkles pixel by pixel. `.mat.json` has no key for the metallic-roughness texture yet, and ray tracing still uses factors only |
| Textures (2D / mipmaps) | Implemented | GUID-keyed, async decode, BCn cooking |
| Lighting | Implemented | Directional / Point / Spot (max 16) + ambient, Cook-Torrance PBR plus per-material shading models (subsurface / clear coat / unlit / cloth, §6.1) |
| Particle rendering | Implemented | See Chapter 7 |
| Shadow mapping | Implemented | 3-cascade CSM with PCF |
| Post-processing | Implemented | HDR, bloom, tonemap, FXAA, TAA, DoF, motion blur, auto-exposure, LUT |
| Skeletal animation | Implemented | 128-bone palette, glTF / FBX skinning. glTF samplers may be LINEAR / STEP / CUBICSPLINE: tracks are linear only, so STEP becomes paired keys at the same time and CUBICSPLINE is resampled to 60 Hz with the Hermite formula at load (M89p, `ExpandToLinearKeys`; `kCookVersion` 5) |
| Image-based lighting | Implemented | Irradiance + prefiltered specular + BRDF LUT |
| Ray-traced secondary rays | Implemented | See §6.4 (default off) |
| Decals (projector boxes) | Implemented | See §6.6. **Deferred path only** in v1 |
| Hierarchical Z-buffer (min-Z pyramid) | Implemented | See §6.7. **Deferred path only**, built on demand |
| Mesh LOD | Implemented | Opt-in per model through the `.meta` `"lod"` block, generated at cook time with meshoptimizer, screen-size selection with hysteresis. See §6.14 (M90e) |
| GPU occlusion culling | Implemented | Two-phase, max-Z pyramid per view, Deferred and Forward opaque, default on. See §6.14 (M90b / M90c) |
| Shadow caster and skin culling | Implemented | Per-cascade culling that no longer drops off-screen casters, and a conservative skinned AABB. See §6.14 (M90d) |
| Distant animation throttling (URO) | Implemented | Render-side only; far skinned meshes rebuild their bone palette every 2 / 4 / 8 ticks. See §6.14 (M90f) |
| Culling switches, distance and screen-size culling | Implemented | Frustum / occlusion / distance / screen-size culling are separate project settings; per-object distances through `RenderCulling`; frustum tests on GPU particles, trails, billboards, decals and 2D; off-screen casters in the local-light atlas; a frozen culling camera and per-reason debug boxes. Frustum and occlusion default on, distance on (no distance set = nothing dropped), screen size off. See §6.14 (M99) |
| Reflection probe capture | Implemented | See §6.9. Explicit bake only; nothing consumes it until M56f |
| Volumetric fog (froxel) | Implemented | 160x90x64 view grid + local lights + shadow atlas, temporally reprojected. Composited on opaque / transparent / terrain / sky / CPU particles in both paths, default off (§6.1) |

### 6.3 DirectX 11 Abstraction

- The device and context are owned by the Renderer layer (`src/Engine/Renderer/`). Raw DirectX 11 / DXGI types stay inside the **rendering boundary**: the Renderer layer plus the Engine-layer rendering systems that hand it render targets and GPU buffers (`Rendering/RenderSystem`, `Rendering/ProbeBaker`, both particle back ends, `UI/UIRenderer`, `Vfx/VfxRenderer`, `RayTracing/RtScene`, the frame-target clear in `Loop/EngineLoop.cpp`) and the editor's thumbnail / preview path, where ImGui's texture id *is* an `ID3D11ShaderResourceView*` (`Editor/Asset/AssetPreviewCache`, the Asset Browser, the Inspector's material preview, the Animation Preview render target, the AI Changes Before / After comparison window's render targets (`Editor/Windows/Project/ScenePreviewWindow.cpp`, M104s; it only names the RT format, and the pure parts under `Editor/ChangeTracking/` never do), the project manager's back-buffer clear). Everything else — `Core`, the rest of `Engine`, `Editor`, `Runtime`, `GameLogic`, `Shared`, `Server` — never names them. **The exact file list is the allow list of `tools/check_rules.ps1` rule 16 (M93b)**, and it is a ratchet: the rule fails when a file outside the list includes `d3d11*` / `dxgi*` / `d3dcompiler` or names an `ID3D11*` / `IDXGI*` / `D3D11_*` / `DXGI_*` identifier, so the boundary can only shrink unless a design decision adds an entry with its reason and updates this paragraph. (Until M93b this section claimed the Engine layer saw no raw types at all; that was true of the GameObject / scene side and never of the rendering systems, which are written against the device directly — the sentence was corrected rather than the 26 files rewritten, see ADR-007 for why the paths themselves are plain D3D11 code.)
- Rendering follows a “collect render items → sort → submit” model. No immediate-mode rendering API is provided, preserving room for future multithreading and graphics API replacement

### 6.4 Hybrid Ray Tracing (default off)

Primary visibility stays rasterized; the **secondary rays** are replaced by a compute-shader
ray tracer that walks a software BVH. `GraphicsDevice` requires only Feature Level 11_0, so
DXR / `RayQuery` are unavailable — the traversal is written by hand in `cs_5_0`.
Design rationale and measured cost: **ADR-009**.

| Lane | Replaces | Resolution | Denoiser |
|---|---|---|---|
| Diffuse GI (1 spp, cosine-importance + NEE) | The diffuse environment term (IBL irradiance / constant ambient) | 1/2 | Temporal accumulation → variance estimation → A-Trous ×3 |
| Directional shadow (sun cone, 0.265°) | The CSM lookup | Full | Separable spatial filter only (no history — shadows must not ghost) |
| Specular reflection (GGX VNDF, 1 ray) | The prefiltered IBL specular term, fading back to IBL above roughness 0.6 | 1/2 | Same chain as GI, tuned shorter (history 8, A-Trous ×2) |
| **ReSTIR resampling of the reflection lane (M67, default off)** | The 1 spp estimate that feeds the reflection denoiser — same units, same dimension, so the compositing side is untouched. It replaces no *lane*: reuse changes how the estimate is built, not what it estimates | 1/2 | Unchanged. `--rt-restir` enables **temporal reuse (class-capped M)**; **spatial reuse is off by default** and is opted into with `--rt-restir-spatial` |

- **Acceptance criterion**: with every lane off, the output is *bit-identical* to the build
  before the ray tracer existed. Each milestone verified this by comparing screenshots
  with `fc /b` against the previous commit's binary, on both render paths.
  Since M67a the RT lanes carry their own goldens, so the same claim is now *mechanically*
  checked on every run rather than by hand: `demo_render_rtrefl` / `demo_render_rtgi`
  (and `demo_render_rtrefl_restir` for ReSTIR on) are compared at `--tol 0`. **ReSTIR off is
  bit-identical to the pre-M67 build** because those first two goldens did not move across
  M67a-M67g. All three are local-only (`MYE_SHOT_SKIP_RT`) for the same reason SSR is:
  BVH traversal branches discretely on hit/miss, so one ULP throws a pixel from reflected
  colour to the IBL fallback
- **Scene representation**: BLAS reuses the deterministic median-split builder from the
  physics mesh collider; only the TLAS is new. Instances carry `worldToLocal` only and the
  ray direction is deliberately left unnormalized so `t` stays in world units
- **Radiometry**: the GI and reflection buffers hold *demodulated incident radiance*
  (no albedo applied), which puts them in the same units as the IBL terms they replace.
  This is what makes the swap free of brightness steps
- **Emissive surfaces are area lights.** `Material::emissiveIntensity` (a scalar multiplying
  the base color) drives both the raster look — packed into the free `b` channel of the
  metal-roughness G-Buffer, normalized by `kEmissiveMaxIntensity` — and `RtMaterial::emissive`,
  which the path tracer picks up on bounce hits
- **Determinism**: this is a render-only lane. Randomness is a stateless PCG3D hash of
  (pixel, frame index), never read back to the CPU, and never hashed into the world state —
  the same exemption ADR-008 grants GPU particles
- **Reprojection (M55f)**: the temporal lane reads its history at `uv - velocity` (§6.2 RT4),
  which carries camera *and* object motion, so a moving object no longer drags its history
  behind it. Where the velocity target is unavailable — the frame that has no previous-frame
  matrices — it falls back to the original M46d path, projecting the current world position
  through the previous view-projection (camera motion only). The disocclusion test still
  compares the *current* world position's distance to the previous camera, because a 2D
  velocity cannot restore the previous camera distance: an object that changes its distance
  to the camera by more than 5% in one frame drops its history and falls back to 1 spp
- **Which objects get RT (scope)** — two independent lanes per object: *in the BVH* (reflected,
  casts RT shadows) and *receiver* (gets RT GI / shadow / reflection; otherwise keeps CSM / IBL).
  **The default is off** — turning a lane on in View > Rendering changes nothing until objects opt in.
  One rule decides both the picture and the Inspector's "Effective" line
  (`ResolveRtScope`, `Engine/Engine/RayTracing/RtScope.h`), per lane:
  1. the nearest explicit On/Off on the entity or an ancestor — `RayTracing` component (TypeId 66,
     `kComponentNoHash`, fields `inScene` / `receiver` = Inherit / On / Off). Inherit is the default
     so a model root can switch every child mesh while one child still overrides it
  2. tag rules from `project_settings.json` `"rayTracingTags"` (`sceneOn` / `sceneOff` /
     `receiverOn` / `receiverOff`, tag numbers). Tags of ancestors count; **Off beats On**.
     They are evaluated every frame, so a script's `SetTag` takes effect at once. Edited from
     View > Rendering > RT tag rules; `--rt-scene-tags` / `--rt-receiver-tags "0,3"` override only
     the On sets for one run. The pre-2026-09 filter keys (`scene` / `receivers`) are not read
  3. otherwise off.

  With every lane off the scope is never resolved and `rtReceiver` stays 1, so the G-Buffer — and
  the picture — is unchanged. `--render-demo` marks all its meshes On for the RT goldens
- **Not covered in v1**: skinned meshes and transparents are absent from the BVH, secondary
  hits shade from material constants only (no bindless textures), and local lights cast no
  ray-traced shadows

**ReSTIR reflections and `ReflectionClass` (M67, default off).** The reflection lane is 1 spp,
so the A-Trous pass that hides its variance also dissolves the detail of the reflected image in
the roughness 0.3-0.6 band. `--rt-restir` raises the *effective* sample count without tracing
more rays, by resampling (ReSTIR) across time and — optionally — space. Design rationale,
rejected alternatives and measured cost: **ADR-016**.

- **The reservoir stores the hit point, not the direction** (reconnection): `xs` (world position;
  a direction plus a zero-normal sentinel for sky hits), `Ls`, `ns`, the unbiased contribution
  weight `W`, `M`, the class of whatever was hit, and the *receiving* pixel's normal / camera
  distance / world position. Five textures, two sets, 56 B/px per set, allocated lazily per
  viewKey exactly like `RtHistory`. A candidate is only usable because the receiving pixel
  re-derives `L = normalize(xs - P)` and re-evaluates the target function
  `p̂ = lum(Ls) · D_vis(L | V, N, α)` with **its own** V / N / α
- **`ReflectionClass` describes the object that is reflected, not the surface reflecting it.**
  Five steps (`Hero` / `Character` / `Vehicle` / `Prop` / `Default`) sourced from
  `Material::reflectionClass` (`int32`, default 4). The JSON key is read by a single rule
  (`ReflectionClassJson.h`, shared by the loader and the Inspector): a **missing** key is 4 and
  silent, and a value that is not a whole number in `[0, 5)` — a fraction like `1.5`, a
  non-numeric type, or an out-of-range index — falls back to 4 **with one warning line**, never
  clamped, so `-1` never becomes `Hero`. "Whole number" is judged by **value, not by JSON type**,
  so `3.0` written by `jq` or a hand edit reads as 3 (M67h; the type-based check it replaced
  dropped such values silently).
  `RtScene::Update` copies it into `RtInstance.reflectionClass` (the former `pad0`, so the
  80-byte layout is unchanged) and the shader reads it **at the hit point** through
  `gRtInstances[hit.inst]`. The class picks the reuse radius / tap count / `M` cap: a hero is
  conservative (it must not smear or ghost), a prop is aggressive (nobody notices a blurred
  prop, and the noise goes away). The G-Buffer is not touched at all
- **Two passes, not three**: `rt_refl.cs.hlsl` traces, builds the initial reservoir and folds in
  the temporal candidate; `rt_refl_restir_spatial.cs.hlsl` adds neighbour taps and resolves.
  The two sets ping-pong like `RtHistory`, so nothing is ever read and written through the same
  typed UAV (typed UAV load is not guaranteed at Feature Level 11_0 outside single-channel R32).
  **Spatial never writes back into the reservoir** — the history holds only the temporal output
- **Where the estimate cannot be replaced, it is not replaced**: a pixel whose interpolated
  normal has rotated behind the view direction has `p̂ = 0`, so no candidate survives; those
  pixels pass the raw 1 spp `Ls` through instead of going black (950 texels in `--render-demo`
  at frame 3). With `M = 1` the resolve reduces to `Ls · lum/lum`, which is why "ReSTIR on with
  no reuse" reproduces the current image to within one ULP (measured at M67d: maxDiff 1 over
  120 pixels, from the `p̂` round trip inside the spatial pass; run-to-run is still exact)
- **Debug views** (`--rt-debug N`, Deferred only; 12 and 14 force the reflection pass on, so
  `--rt-refl` is not required): **12** = reservoir `M` as a heat map (red 1 → green 32, so a
  class-capped history is visible as flat plateaus), **13** = `ReflectionClass` of the primary
  hit, **14** = `ReflectionClass` of the *reflected* sample held in the reservoir. 13 and 14
  share one colour table, and 14 paints sky hits black
- **Tuning is live and non-persistent** (View → RT Debug → ReSTIR): the 5×3 class table, the
  α reference for the radius, SVGF history / A-Trous count, the visibility-ray toggle and a
  global class override, plus *Reset to defaults*. The single source of the defaults stays
  `RtTypes.h`. `--rt-class-override N` does the same forcing from the command line
- **The default table was measured, not guessed (M67h).** The rule was fixed *before* the
  measurement — raise a class's `mCap` only if flicker improves by 20% or more **and** the
  tracking ratio on a moving reflection drops by less than 0.05 — and **no row met both**.
  Four rows therefore stand as they were; **`Hero`'s `M` cap was raised 8 → 16 by an explicit
  user decision that overrode the rule** (2026-09-08), trading a 35.5–38.9% flicker improvement
  on the moving reflection for a lag increase that **neither metric could resolve** (+0.042 to
  +0.083 by the rule's metric, 0.010 by a motion-isolated control). The rejected numbers are
  kept in ADR-016 so the change can be reverted on evidence. One golden moved
  (`demo_render_rtrefl_restir`, maxDiff 5 over 233 pixels, all of them within 10 px — Chebyshev,
  median 1, p95 4 — of the pixels whose reservoir holds a `Hero` sample, so every one of them
  sits inside the denoiser's ±12 px footprint). Two consequences worth
  knowing: `Hero` (16) now equals `Character` and `Default`, and since the class only selects
  `mCap` while spatial reuse is off, **those three behave identically in the shipping config**;
  and `RtSelfTest` now pins `hero.mCap <= every other class` so raising `Hero` again cannot
  silently invert the table's meaning. The same runs closed M67's one open observation (the
  `J != 1` temporal path: on the rotating body's own surface `M` reaches its candidate class's
  cap, with zero isolated bright pixels) and showed the tracking metric is noise-confounded —
  numbers, regions and what stays unverified are in ADR-016 ("S5 の結論")
- **Known v1 limits**: no visibility ray by default (light leaks through occluders), no MIS
  weights (the estimator is biased by design), and the skinned-mesh limitation above bites
  hardest here — **a skinned protagonist is absent from the BVH and therefore never appears in
  a reflection at all**, so no amount of `ReflectionClass` tuning can improve it

### 6.5 Deliberate Non-Goals of the Rendering Roadmap (M54-M58)

The M54-M58 roadmap (`plans/radiant-shimmering-lumen.md`) adds local-light shadows, TAA,
decals, SSR, reflection probes, froxel volumetrics and terrain. Three neighbouring features
were considered and **deliberately left out**. They are non-goals of v1, not oversights.

| Non-goal | Why it is out |
|---|---|
| **Ray-traced shadows for local lights** | The RT lane is default-off, and when this was written it was also excluded from the screenshot regression altogether (`tools\shot_verify.bat`: "the RT demo is too slow under WARP"), so the feature would have carried permanently zero automated coverage. **M67a showed that premise was half wrong**: the cost belongs to `--rt-demo` (the closed Cornell box, where every ray hits), not to the RT lane as such — `--render-demo --rt-refl` shoots in 11 s under WARP and is bit-identical run to run, so RT *reflection* and *GI* now have goldens. **RT shadows still have zero pixel coverage**, and the reason to leave them out is now the plainer one: the M54 shadow atlas produces the same image on a lane CI already exercises. The §6.4 v1 limitation "local lights cast no ray-traced shadows" therefore stands. |
| **Diffuse SH probe grid** | Two implementations of diffuse ambient already exist (IBL irradiance, and RT diffuse GI + SVGF). An SH grid would be a third, lower in quality than the RT lane, and would require a whole bake infrastructure. M56 ships *specular* reflection probes only. |
| **Terrain collision** | Terrain (M58) is a render-only lane: `TerrainComponent` is `kComponentNoHash` and nothing it does reaches the simulation. A heightfield collider would move terrain into the hashed lane, requiring a fifth scene pair in `tools\replay_verify.bat` and an ABI bump for height/normal queries. Out of scope for M58 only: **M59i shipped it** as the static heightfield collider `collidershape::kTerrain`, which keeps its own copy of the terrain on the physics side. |

### 6.6 Decals (M56a, M56b)

`DecalComponent` projects a texture (or a flat tint) onto whatever the G-Buffer already
holds inside an oriented box. The box is the entity's world matrix applied to the unit cube
`[-0.5, 0.5]^3`, and the **projection direction is local +Z** — the same rule
`LightComponent` uses, so a decal is aimed exactly like a spotlight.

- **Where it runs**: right after the deferred geometry pass (terrain included) and *before*
  SSAO / the ray-traced lane / the light pass. The decal therefore participates in ambient
  occlusion, shadowing and every lighting term, exactly like painted-on albedo.
- **How the surface is found**: G-Buffer RT2 already stores the world position, so no depth
  un-projection is needed. The pixel's world position is pushed through the decal's inverse
  matrix; anything outside `|local| <= 0.5` is discarded, and `RT2.a < 0.5` (no geometry)
  is discarded first — the G-Buffer is zero-cleared, so a box containing the world origin
  would otherwise "catch the sky".
- **Angle fade**: `saturate((dot(N, -projDir) - cos(angleFadeDeg)) / (1 - cos(angleFadeDeg)))`.
  The default 90° collapses to a plain cosine fade, which is what stops a downward decal
  from smearing down the vertical faces of whatever it lands on.
- **Render targets**: the pass binds **RT0 (albedo)** always, plus **RT1 (normal)** and
  **RT3 (material)** on any frame where at least one decal asks for them (M56b). RT2
  (position, the SSAO / RT / SSR input) and RT4 (velocity, the TAA input) are never bound
  and the pixel shader has no `SV_Target2` / `SV_Target4` to write them with.
- **Surface writes (M56b)**: `normalStrength` and `roughnessStrength` are not shader
  branches — **they are the hardware blend factors**, carried as the alpha of each render
  target's own pixel-shader output under `IndependentBlendEnable`. Strength `0` therefore
  degenerates to `src*0 + dst*1` and leaves the G-Buffer *bit-identical*, which is what
  makes the feature free for decals that only paint albedo. RT1 is masked to RGB and RT3 to
  **green only**, so a decal can never turn a surface metallic or emissive by accident.
- **Tangent frame**: `PerturbNormal` (the derivative-based TBN in `common.hlsli`) cannot be
  used here — `ddx/ddy` of the projector box's own surface has nothing to do with the
  receiving surface. The frame comes from the **decal's own OBB basis**: `T` = local +X,
  `B` = local −Y (the UV generator flips `v`), `N` = −projection direction. The three axes
  are normalized on the CPU in `FillDecalTransform`, so the shader never normalizes a basis.
- **Reading RT1 while writing RT1**: the angle fade needs the receiving normal, so on frames
  that bind RT1 as a render target the pass first copies it to an SRV-only scratch texture
  and samples the copy (a resource may not be bound for read and write at once). Frames with
  no surface-writing decal skip the copy entirely.

**v1 limitations:**

| Limitation | Why |
|---|---|
| **Forward path is not supported** | Forward has no G-Buffer, so there is no "already-shaded surface" to overwrite. A forward decal would have to be a second pass over the receiving geometry with its own clip volume, which is a different feature. Decals silently do nothing on the forward path and in asset thumbnails (`AssetPreviewCache` is forward-only). |
| **Metallic and emissive are never touched** | The material target is write-masked to its green (roughness) channel. A "rust" decal that also changes metalness would need a second masked channel and a second blend factor, which the single alpha output per target cannot carry. |
| **Normals blend in encoded space** | The hardware lerps the `*0.5+0.5` encoding, and the light pass renormalizes. This is exact for the endpoints and close enough in between; it is not a slerp. |
| **No decals on transparent surfaces** | Transparent geometry never reaches the G-Buffer, so there is nothing for the projector to land on. |
| **Sampler is LINEAR/CLAMP** | The reservation for M56 adds no new sampler states, and CLAMP is what keeps a decal from bleeding its opposite edge. `uvScale`/`uvOffset` therefore select an atlas sub-rect rather than tiling. |

### 6.7 Hierarchical Z-Buffer (M56c)

`HzbPass` builds a **min-Z pyramid** from the finished scene depth: texel *(x, y)* of level
*n* holds the depth of the **closest** surface anywhere in the screen region it covers. A
ray marcher can then read one texel of a coarse level and, if the ray is in front of that
minimum, skip the whole region in a single step. It exists for the screen-space reflections
of M56d; nothing consumes it yet.

- The pyramid is a **private `ID3D11Texture2D` (`R32_FLOAT`, full mip chain)**, not a
  `RenderTexture`. `RenderTexture` hard-codes `MipLevels = 1` and is shared by the G-Buffer,
  the post-processing intermediates, the SceneView target and the ray-tracing passes;
  teaching it about mips would put every one of those on the same code path for the sake of
  one consumer. The HZB needs neither an RTV nor a DSV — a compute shader writes it through
  a UAV and reads it back through an SRV — so owning the texture outright is both cheaper
  and narrower.
- One compute shader (`hzb_reduce.cs.hlsl`) does every level. Level 0 reads the depth buffer
  with source and destination the same size, which degenerates the reduction footprint to a
  single texel — i.e. a copy — so no separate blit shader is needed.
- **Odd extents are covered by widening, not by rounding.** Folding 15 texels into 7 with a
  plain 2x2 box drops the last row and column, and the only symptom is a ray passing through
  a wall that the HZB claims is empty. The footprint of output *i* is
  `[floor(i*src/dst), ceil((i+1)*src/dst) - 1]`, which overlaps on odd levels; overlap is
  harmless under `min`. `HzbReduceSpan` is the CPU mirror of that formula and `HzbSelfTest`
  checks the no-gap property for every level of a set of awkward resolutions.
- Depth stays **non-linear device depth**. Linearization is the consumer's job
  (`LinearizeDepth` in `common.hlsli`). `min` means "closest" because this engine does not
  use reversed-Z — every `ClearDepthStencilView` clears to 1.0.
- Each level is built with its own single-mip SRV and UAV. Reading through the full-chain
  SRV while writing the next level would bind the same subresource for read and write.
- Build cost is one dispatch per level. Measured at 960x540 (10 levels): **0.078 ms on an
  RTX 3060, 3.3-5.5 ms under WARP** — under the software rasterizer this is a real cost that
  M56d has to weigh against the tracing it saves, and it is the reason the pyramid is only
  built when someone asks for it.

**v1 limitations:**

| Limitation | Why |
|---|---|
| **Deferred path only** | It is built from the deferred depth target, and no forward-path consumer exists. On the forward path and in asset thumbnails (`AssetPreviewCache`, whose `depthSRV` is deliberately null) the pass disables itself. |
| **Built only on demand** | Until SSR lands, the only thing that asks for the pyramid is the debug view (`View > Rendering > HZB` or `--hzb-debug N`, where `N` shows level `N-1`). With it off, nothing is allocated and no dispatch is issued, so the rendered image is bit-identical to the previous milestone. |
| **Whole-screen only** | There is no partial or incremental update; the entire pyramid is rebuilt every frame it is requested. |

### 6.8 Screen-Space Reflections (M56d)

`SsrPass` marches the HZB of §6.7 through screen space and feeds what is already on screen
back into the image as reflections. It runs on the deferred path only, after the light pass
and the skybox, and is **off by default** (`CameraPostFxComponent::ssrOn`, the global
`View > Rendering > SSR` toggle, or `--ssr`). Turning it on is also what makes the HZB get
built at all — the debug view and SSR are the two things that can ask for the pyramid.

- **What is added is a difference, not a reflection.** The light pass has already added a
  specular environment term (`iblPrefiltered * ao * (F0*brdf.x + brdf.y)`). Adding a raw
  reflection on top would count the same light twice, so the pass adds
  `(reflection - iblSpecular) * envBRDF * weight`, which lands on exactly the value
  `ApplyLightingHybrid` would have produced had it lerped the two — the same "swap one
  radiance for another of the same dimension" rule the ray-traced reflection uses. Weight 0
  therefore adds a hard zero, which is why a scene with SSR off is bit-identical.
- **Roughness fade**: `1 - smoothstep(maxRoughness * 2/3, maxRoughness, roughness)`. At the
  default cutoff of 0.6 this is *numerically identical* to `RtReflWeight(roughness)` with
  `kRtReflFadeStart = 0.4`, so a surface never shows a seam between the SSR and the
  ray-traced reflection lane. `SsrSelfTest` pins that equality.
- **Fog**: the light pass fogs the pixel *after* adding the environment term, so the
  difference added afterwards is scaled by the same transmittance `1 - f`. The factor is
  obtained by calling the shared `ApplyFog` with black over white rather than by
  reimplementing the fog curve.
- **Positions come from depth, never from G-Buffer RT2.** RT2 is `R16G16B16A16_FLOAT`; away
  from the origin its steps are coarse enough in world units to make a mirror image
  visibly jitter. The pass un-projects HZB level 0 (which *is* the depth buffer) with the
  inverse of **the jittered `view * proj`** — the very matrix that rasterized the depth. Using
  the un-jittered projection here would displace every reconstructed position by half a pixel.
- **The trace compares against the cell exit, not the cell entry.** For each level the pass
  computes `tCell` (where the ray leaves the current HZB cell) and `tPlane` (where the ray
  reaches that cell's minimum depth). `tPlane > tCell` means the whole segment inside the
  cell is in front of everything there, so the ray jumps to `tCell` and goes one level
  coarser; otherwise it advances to `tPlane` and goes one level finer, and a crossing found
  at level 0 is a hit. Testing only the entry point would let a ray dive through a surface
  inside a coarse cell.
- **Every step advances.** `SsrCellAdvance` clamps its result to at least half a pixel and
  overshoots the cell boundary slightly, and it drops axis-parallel components instead of
  dividing by zero. Without that floor a ray sitting exactly on a cell edge burns its whole
  step budget in one place, and the only symptom is "the reflection is missing".
- **Reading the target it writes to**: the trace samples the light pass' own render target,
  so the pass copies it to an SRV-only scratch texture first (same trick as the RT1 copy in
  §6.6) and then blends the difference additively back into the original. One copy plus one
  full-screen pass is cheaper under WARP than tracing into a second target and compositing.
- Cost at 960x540 with 10 HZB levels: **0.11 ms trace + 0.08 ms HZB on an RTX 3060,
  11.0-12.0 ms trace + 3.2-3.5 ms HZB under WARP**. The screenshot suite pays this on one
  shot (`demo_render_ssr`); every other shot has SSR off and issues no instruction.

**v1 limitations:**

| Limitation | Why |
|---|---|
| **Deferred path only** | The pass needs the G-Buffer (albedo / normal / metallic-roughness) and the HZB, neither of which the forward path has. `--ssr` on the forward path is a no-op, proven by `demo_render_forward` staying bit-identical with the flag set. Asset thumbnails are forward-only too. |
| **Only what is on screen reflects** | A ray that leaves the viewport, or that never crosses a surface, contributes nothing and the pixel keeps its IBL specular. Hits fade out over the outer 12% of the screen so the reflection dissolves instead of being cut off. This is inherent to the technique; the local reflection probes of M56f are the intended fallback. |
| **Transparent surfaces are neither reflected nor reflective** | Transparency is drawn after SSR and writes no G-Buffer, so it cannot receive a reflection and cannot appear in one. |
| **One thickness for the whole scene** | Surfaces are treated as `kSsrThickness` (1 world unit) thick when deciding whether a ray that ended up behind the depth buffer actually hit. Geometry much thinner than that can be missed; geometry much thicker can catch a ray that should have passed behind it. |
| **No roughness-aware blur** | A single mirror ray is traced and the result is faded out by roughness rather than being blurred into a glossy lobe, so surfaces just under the cutoff reflect too sharply. A blurred variant needs its own history and denoiser, which is what the ray-traced reflection lane already provides. |
| **Reflections lag under TAA** | The velocity buffer describes the motion of surfaces, not of what they reflect, so a moving reflection is reprojected as if it were painted on the surface. |

### 6.9 Reflection probe capture (M56e)

`EnvMapBaker` can only bake *the sky*: its source is either a cubemap SRV or an analytic
gradient, and it has no notion of a position. A reflection probe needs "the view from this
point", so `ProbeBaker` (`src\Engine\Engine\ProbeBaker.{h,cpp}`) renders the scene into the
six faces of a 128² HDR cube and hands that cube to the *same* prefilter
(`EnvMapBaker::BakeFrom`). Not one line of the GGX prefilter or of the irradiance integral is
duplicated. Baking is always explicit: the `View > Rendering > Bake Reflection Probe Here`
menu item, or `--probe-bake X,Y,Z` on the command line.

- **Explicit only, never automatic.** A "bake whatever is visible" policy would make the
  result depend on what happened to be loaded and drawn that frame, which breaks the
  deterministic screenshot mode outright. No code path bakes on its own.
- **A dedicated `RenderSystem`.** `RenderSystem::Render` is not re-entrant (the render queue,
  the skin palettes, the per-view draw serials and the previous view-projections all live in
  the instance), so recursing into it six times would advance the temporal serial by six and
  throw away the TAA / RT history of the real view. `ProbeBaker` owns its own instance — the
  same solution `AssetPreviewCache` uses for thumbnails. Faces are drawn with `viewKey = 0`,
  the "no history" slot.
- **Forward path, post-processing off.** Capturing through the deferred path would resize the
  shared 5-target G-Buffer down to 128² and back on every bake, and at 128² neither SSAO nor
  SSR buys anything. With post-processing off the path writes linear radiance straight into
  the `R16G16B16A16_FLOAT` face, which is exactly what the prefilter wants — so the clear
  colour is converted to linear by the baker itself (the main path only does that when it has
  an HDR intermediate).
- **One table for the face basis.** `CubeFace()` in `EnvMapBaker.h` is read both by the bake
  shader (through `BakeCB`) and by `ProbeFaceView()`. Two tables would let the capture and the
  sampling disagree, which shows up as a reflection rotated 90° on some faces and is
  essentially impossible to diagnose from the picture. `ProbeBakerSelfTest` pins the invariant
  by un-projecting through the face camera and comparing against the direction the prefilter
  samples (worst error 1.1e-5 over 6 faces x 81 samples).
- **Seam check.** `--probe-bake` reads the six faces back, writes them to
  `tests\actual\probe_faces.png` as a cross (`+Y` / `-X +Z +X -Z` / `-Y`, so neighbouring faces
  are neighbours in the image too) and reports
  `seam ratio = mean texel step across a seam / mean texel step inside the faces`.
  Normalising against the faces' own texture rather than against scene brightness is what
  makes the number mean anything in a dark scene. Measured on `--render-demo` under WARP:
  **2.66 aligned, 6.06 with one face deliberately rotated 90°**; the CLI fails (exit 5) above
  4.0.
- Cost: **~0.4-0.6 s per bake under WARP** (Debug; 6 faces at 128² plus the 5-mip GGX
  prefilter and the 32² irradiance cube). Nothing pays it unless a bake is requested.

**v1 limitations:**

| Limitation | Why |
|---|---|
| **Ad-hoc captures feed nothing** | `Bake Reflection Probe Here` / `--probe-bake X,Y,Z` capture at an arbitrary point for diagnosis only: the result goes to the `Reflection Probe` preview window and to PNG. What the lighting consumes are the probes placed in the scene — §6.10. |
| **No persistence** | A bake lives in memory for the session; nothing is written to disk. |
| **Probes do not see each other** | A face is captured against whatever environment the scene already has (the sky IBL), so probe-to-probe inter-reflection does not exist. |
| **The seam check is scene-dependent** | Aligned and broken are only 2.3x apart on real content, so the threshold is a coarse tripwire for a gross orientation bug, not a quality metric. The PNG is the authoritative check. |

### 6.10 Local reflection probes (M56f)

`ReflectionProbeComponent` places one of the cubes of §6.9 in the world, and the deferred light
pass blends it into the **specular environment term**, producing the fallback chain
**SSR -> local probe -> global environment**. The component is `kComponentNoHash`, and — like
the capture itself — nothing happens until a bake is explicitly requested
(`View > Rendering > Bake All Reflection Probes`, or `--probe-bake-all`). A scene full of
probes that have never been baked renders bit-identically to one with no probes at all.

- **What is added is a difference, not a reflection** — the same construction as SSR (§6.8).
  The light pass has already added `iblPrefiltered * ao * envBRDF`, so the probe lane adds
  `(probe - ibl) * ao * envBRDF * weight * (1 - rtReflWeight)`, which lands exactly on
  "swap one radiance for another of the same dimension". Weight 0 adds a hard zero, and
  `ApplyLighting` / `ApplyLightingHybrid` keep their signatures — so the three forward shaders
  are untouched by construction.
- **SSR subtracts what the light pass actually added.** `ssr_trace.hlsl` receives the same
  probe array and uses `lerp(iblSpec, probeSpec, weight)` as the value it subtracts. Leaving it
  as the raw IBL would count the probe twice on every pixel where SSR also hit. The visible
  proof is the difference image between "SSR" and "SSR + probe": the reflected pillars — the
  pixels where SSR found a hit — are *black* in that diff, and only the pixels SSR missed move.
- **Box projection.** The reflection vector is extended to the inside wall of the probe's box
  and re-based on the capture point, so the mirror image slides correctly as the viewer moves
  inside the box; `boxProjection = false` selects the infinitely-distant-cubemap behaviour
  instead. `ReflProbeDir` floors the magnitude of each reflection-vector component before
  dividing, because a single NaN from an axis-parallel ray would poison the `min` and blank
  the pixel.
- **One probe per pixel** — the one the pixel is deepest inside, measured in units of that
  probe's blend distance. Ties go to the lower index, and probes are collected in `EntityID`
  order, so the choice never depends on archetype ordering (rule 7).
- **One `TextureCubeArray`**, bound at `t14` in the light pass and `t8` in SSR. The light pass
  has exactly one free SRV slot for this, so the prefiltered cubes are copied slice by slice
  into a single array (`kSpecMips * 6` `CopySubresourceRegion` calls per probe) instead of
  being bound one at a time. No new sampler — `s0` (LINEAR/CLAMP) is reused.
- **`ProbeBaker::Bake` has to unbind the render targets before prefiltering.** The last capture
  face can still be bound as an RTV when the same texture is handed to the prefilter as an SRV,
  and D3D11 responds by silently forcing the *SRV* to NULL. The result is a black cube for that
  probe with nothing in the log. M56e never hit it because it baked once; the second bake in a
  row hits it every time.
- Cost: **~33 ms per probe under WARP** once the IBL shaders are compiled; the first bake in a
  process also pays that compilation (measured 350-450 ms). Nothing pays anything unless a bake
  is requested.

**v1 limitations:**

| Limitation | Why |
|---|---|
| **Deferred path only** | The composition lives in the deferred light pass and in SSR; the forward path has no G-Buffer and nowhere to swap the environment term. Probes are simply absent there, and asset thumbnails (forward, own `RenderSystem`) never see them. |
| **Specular only** | A probe replaces the specular environment radiance, not the irradiance. Diffuse still comes from the sky IBL or the constant ambient, so a probe cannot supply a room's bounce light. |
| **Axis-aligned boxes** | Neither the influence volume nor the parallax box follows the entity's rotation or scale; only `extents` counts. A rotated box would push the parallax correction into box-local space and double the CPU/GPU mirror that has to be kept in step. |
| **No blending between probes** | The strongest probe wins outright, so two overlapping probes pop against each other where their weights cross. Blending needs a weighted sum over several cubes per pixel. |
| **At most `kMaxReflectionProbes` (8)** | The array lives in the light pass' constant buffer. Probes past the eighth are dropped with a warning rather than silently ignored. |
| **The baked state is frozen, and lives only in memory** | Position, box and intensity are captured *at bake time*; moving or editing a probe afterwards does not re-bake it (the picture and the box would then disagree). Nothing is written to disk, so a packaged build has no probes until something bakes them. |
| **Probes do not see each other** | Inherited from §6.9: each capture only sees the sky IBL, never another probe's reflection. |

### 6.11 In-game UI canvas (M70b)

`UIElementComponent` is authored against a **reference resolution of 1920x1080**, and every
consumer resolves rectangles in those *canvas units* rather than in real pixels. The model
follows Unity's Canvas Scaler (`Scale With Screen Size`, `Screen Match Mode = Expand`) and UE5's
UMG DPI scaling: the reference resolution contributes a **uniform scale only**, and the canvas
rectangle itself stretches to the screen's aspect ratio. **There is no letterbox**, so an
edge-anchored element always reaches the real edge of the window.

```
s        = min(w / 1920, h / 1080)          // uilayout::CanvasSize
canvasW  = w / s        canvasH = h / s     // rounded to integers
```

| Client pixels | Canvas | Scale |
|---|---|---|
| 1600x900 (16:9, the default window) | 1920x1080 | 0.8333 |
| 960x540 (16:9, the screenshot regression) | 1920x1080 | 0.5 |
| 3840x2160 (16:9) | 1920x1080 | 2.0 |
| 960x600 (16:10) | 1920x**1200** | 0.5 |
| 2560x1080 (21:9) | **2560**x1080 | 1.0 |

Because `s` is a `min`, **the canvas size is a function of the aspect ratio alone and does not
depend on the pixel count**: every 16:9 window resolves to exactly 1920x1080, which is why the
change moved no existing golden image and no CI result.

**What this fixed.** Before M70b the renderer resolved in real client pixels while `UIHitTest`
and `UIFocusNav` resolved at a hard-coded 1920x1080 (`EngineApiTable.cpp`). No configuration in
this repository runs at 1920x1080 (the default window is 1600x900 and screenshots are 960x540),
so at 960x540 an `anchor=4` (centre) element was drawn around (480,270) and hit-tested around
(960,540): every anchor except `0` (top-left) had "where it looks" and "where it can be pressed"
two times apart. Only `anchor=0` happened to line up.

**Why the canvas is recorded in the input snapshot.** `UIElementComponent` is `kComponentNoHash`,
so nothing about UI geometry reaches the world hash - a hit test that reads the live window size
would change behaviour with the window and **the replay suite would stay green anyway**. So
`Input::CaptureSnapshot` normalises once, and `InputSnapshot` carries `mouseCanvasX/Y` and
`canvasW/H` (lane 0 only, like the mouse). The `.rep` therefore stores post-normalisation values
and replays identically at any window size; `--rep-diff` names all four fields (and, from the
same change, the `mouseDeltaX/Y` pair that M64a had left uncompared). The layout change bumped
`sizeof(InputSnapshot)` 72 -> 88, `kReplayFileVersion` 5 -> 6, `kSimSnapshotVersion` 11 -> 12 and
`kNetProtoVersion` 3 -> 4 together.

**Networking.** The sim reads lane 0's canvas on both peers, so determinism holds by itself; what
does *not* hold is fairness - the joiner would see its own aspect ratio drawn while pressing
against the host's canvas. The handshake fingerprint therefore carries `canvasW/H` and refuses a
mismatch (`NetReject::Canvas`). Two 16:9 machines connect regardless of resolution.

**Deliberately not implemented.** Only the `Expand` (`min`) rule exists. Unity's
`Match Width Or Height` (a lerp in log space, `pow(2, lerp(log2(w/refW), log2(h/refH), match))`)
and `Shrink` (`max`) change how `s` is chosen inside the same "uniform scale + elastic canvas"
frame, so **adding them later breaks no existing scene**; the same goes for moving the reference
resolution into `project_settings.json`. Script-side helpers are also one milestone behind:
`MyeMouseInRect` / `MyeButtonClicked` still test in client pixels because converting them needs a
canvas-space mouse, which is an ABI slot (`MouseCanvasPos`, M70c).

### 6.12 In-game UI interaction (M70c)

Who decides that a button was pressed. Before M70c the answer was "both, separately": the
renderer computed hover/press from the mouse to tint the quad and then **threw the result away**,
and the only working game-side path re-typed the element's rectangle into a script and compared it
against the mouse itself (`UIButtonDemo`). Two rectangles for one button drift apart the moment a
layout changes - and after §6.11 they were in different units as well.

The engine now owns the state. `UIInteractionState` (four `EntityID`s plus an "adopted" flag)
lives on `Scene` next to `TimeControl`, is evaluated once per tick in `TickRunner` **before the
script layer**, and is **part of the world hash**: `UIElementComponent` is `kComponentNoHash`, so
without this nothing about UI interaction would ever reach a replay, and a broken wiring would
stay green. It is in `SimSnapshot` for the same reason - a rollback that forgot which element was
being held would re-simulate differently.

| State | Rule |
|---|---|
| `hovered` | The front-most element under the canvas-space mouse (`uiinteract::HitTest`, the same function the `UIHitTest` ABI slot calls) |
| `pressed` | Captured when the left button goes down and **held until release**: dragging off the element does not move the capture |
| `clicked` | Set for **exactly one tick**, when the release happens over the captured element (Unity semantics), or when `UINavSubmit` is pressed while something is focused |
| `focused` | Moved by the `UINavUp/Down/Left/Right` actions through `uinav::FindNext`; mirrored into `UIElement.focused` every tick for the focus ring |

Because submit and click land in the same `clicked` slot, game code branches once for mouse and
gamepad instead of twice.

**Authored focus.** A scene that ships `focused = 1` on a focusable element is adopted once, on
the first tick after a load (`adoptedAuthored`) - the Unity `EventSystem` "First Selected" idea.
Re-reading it every tick would fight the player: clearing the focus would snap straight back.

**ABI v16 (110 slots).** `UIButtonState`, `UIGetFocused`, `UISetFocused`, `MouseCanvasPos`,
`GetUIRect` and `LoadPersist`. The last one is unrelated to UI and rides along because the house
rule is one ABI bump per milestone: `LoadGame` always jumps to the scene the save was taken in, so
a title screen could not read its own high score (`docs/dogfooding.md` #16); `LoadPersist` reads
the key-value store and leaves the scene alone. The same bump also freezes the layout of
`MyeScriptField`, which gains `displayName` / `rangeMin` / `rangeMax` for M70d to read - adding
those later would let a stale `GameLogic.dll` pass the `apiVersion` check with a different field
layout.

**ABI v17 (111 slots).** `GetSceneName`. Scene transition itself has worked since M19.4 -
`LoadScene` queues a path into `pendingScene` and `RunOneTick` swaps the world at the tick-end
safepoint - but a script had no way to ask *which* scene it was in, so the target of a transition
was always knowledge the script carried from outside. It returns the authored `sceneName`, **not
`Scene::SourcePath()`**: the latter is an absolute path under the assets root, so branching on it
would make the world hash depend on where the repository was checked out. Because the name now
feeds sim branches, `Scene::name_` is captured by **`SimSnapshot` v15** - without it a time-travel
seek or a `.rep` with an embedded snapshot would restore the World but leave the name behind, and
the script would branch on a scene it is no longer in. `FlowTitleDriver` / `FlowGameDriver` mirror
the name hash into a registered field, so the flow replay pair - the only one that crosses scenes -
covers it. As with `UISetFocused` and `LoadPersist`, the C# lane is deliberately left unwrapped.

**ABI v18 (112 slots).** `IsDevelopmentRun`. A game carries debug toggles (a fullbright switch, a
test sound source, auto-input hooks for headless probes) that must keep working in the editor and in
`Runtime --project` verification runs but must not reach players. `GameLogic.dll` is one binary
shared by the editor and the packaged build, and `#ifdef _DEBUG` may not branch logic, so the split
is a runtime value: `EngineConfig::developmentRun`, true by default and overwritten by `Runtime.exe`
after argument parsing with "was `--project` given" - the same `projectRoot` test every other
two-path branch uses. It is a per-process constant and **not sim state**: neither `.rep` nor
`SimSnapshot` carries it. Record and verify must therefore start the same way. A `.rep` recorded by a
packaged build (a crash bundle, say) replays under the packaged `Runtime.exe` without `--project`;
verifying it with `--project` re-enables the debug inputs the packaged build ignored and diverges at
the first one. Carrying the flag in the `.rep` header was rejected for now because it costs a `.rep`
version bump. The C# lane gets the slot but no wrapper, since nothing there uses it yet.

**ABI v19 (114 slots).** `SetWindowMode` / `GetWindowMode`. A settings screen needs to switch between
a framed window and a borderless window that covers the monitor. Exclusive fullscreen is deliberately
not offered - `SwapChain` already disables the Alt+Enter transition for the same reason. `SetWindowMode`
is an output lane like `SetCursorMode`: the script writes a request into `WindowModeState`, and
`EngineLoop` applies it at frame end, then writes `<saveDir>\display.json`. On the next launch the
window is created in that mode **before it is first shown**, so the game does not open windowed and then
jump to full screen. With no `display.json`, `project_settings.json`'s `window.defaultMode` decides, and
without that the window stays framed - the engine default is unchanged for projects that never opt in.
Only `Runtime.exe` sets `EngineConfig::applyWindowMode`, and even then record/verify, `--frames`,
`--screenshot`, net and probe runs keep the request without moving the window: the editor's Game view is
a panel, and an unattended run must not take over the screen. `GetWindowMode` returns the request, which
depends on the previous choice and on how the process was started, so it is **not sim state** and must
not be written back into a registered field. The C# lane gets the slots but no wrapper.

**What was closed.** `MyeScript.cs` no longer exposes `SetUIRect` / `SetUILayout` /
`SetUIFocused`. All three move UI geometry or focus, which now feeds hashed state, and the C# lane
is suspended during rollback and time-travel re-simulation and is outside replay coverage - so a
C# script writing there would produce a world that the replay cannot reproduce. Text, colour, fill
and texture stay open, because they are display only.

**Coverage.** `replay_verify`'s flow pair records with `--synth-input`, whose synthetic D-pad and A
button drive the title screen's two buttons for real: measured at tick 528 the focus moves from
`START` to `CLEAR BEST`, submit clicks it in the same tick, and the driver's registered
`clearClicks` field goes to 1 - all inside the hashed state, verified against Release and through
snapshot round-trips. `kReplayFileVersion` 6 -> 7 and `kSimSnapshotVersion` 12 -> 13 follow from
the hash and blob layout changing.

---

### 6.13 Device loss and recovery (M88)

If the D3D11 device is removed or reset (driver TDR, driver update, an eGPU unplugged), `EngineLoop` detects it at exactly two
points -- the `HRESULT` of `SwapChain::Present` and `GetDeviceRemovedReason()` at the end of the frame -- and stops issuing D3D
calls for the rest of that frame. At the next frame start (the same safe point as hot reload) it releases every GPU owner in
shutdown order, recreates the device with the same driver kind (HARDWARE or WARP, never a silent fall-back to WARP), and rebuilds in
startup order. Assets keep their `AssetID` and CPU-side data (vertices, texture recipes) and only re-upload the GPU side. History that
lives only on the GPU (TAA, froxel and RT temporal history, GPU particle state, compute buffer contents) restarts from its initial state.
Simulation (ECS, RNG, physics, scripts, replay) is untouched, and the world hash is logged before and after.

Before the old device is released, its external reference count must be 0; a non-zero count means some owner still holds a child
object, and the loop stops instead of drawing with stale objects. Recovery gives up (the editor saves the pre-Play edit state under
`crash\device_lost_<time>\` without overwriting the scene file, shows the reason, and exits with code 6) if the device cannot be
created in 10 attempts 500 ms apart, or on the third loss within 60 seconds. `--simulate-device-lost <frame>[,...]`,
`--simulate-device-lost-fatal` and the editor menu item exercise the same path as a real loss. The ABI is unchanged. See
`docs/adr/ADR-026-device-lost-recovery.md`.

### 6.14 Render optimization (M90)

Everything here is a render-side optimisation. None of it enters the simulation state: ABI v28, TypeId 80, SimSnapshot v48, the
`.rep` format and the scene JSON are unchanged, and a frame's draw decisions depend only on the tick and the per-view render history, never on wall-clock
time or the render frame count. The reasoning, rejected alternatives and measurements are in
[docs/adr/ADR-029-render-optimization.md](docs/adr/ADR-029-render-optimization.md); the simulation-side parallelism is §5.4 / ADR-028.
M99 (below) keeps the same promise, with one exception: the new `RenderCulling` component (TypeId 100, SimSnapshot v82, `kComponentNoHash`, so it never enters the world hash); the ABI stays at v35. Its reasoning is in [docs/adr/ADR-038-culling.md](docs/adr/ADR-038-culling.md).

**Measurement (M90a).** `GpuTimer`s cover GBuffer, Forward opaque, CSM, the local-shadow atlas, occlusion and one `RenderSystem::Render` call (one view),
all shown in the ProfilerWindow. `prof::RenderStats` is kept per view (viewKey) as well as cumulative; shadow draws / triangles have their own columns, and there are
columns for the LOD stage distribution, occlusion (phase 1 / phase 2 / culled) and URO (palettes evaluated / reused). `drawCalls` / `triangles`
are the *logical* counts the CPU submitted — what the GPU culled is read back two frames late into the occlusion columns and is used for statistics only, never for a draw decision.
`--render-stats-dump <file>` (with `--shot-frame N`; exit code 6 = could not write) renders `N` frames under the same fixed
conditions as `--screenshot` and writes the last frame's per-view statistics as JSON, split into `counts` (deterministic: identical in Debug, Release and
`--warp`), `gpuMs` and `cpuMs` (reference values). The performance gates are the `counts`. The code-generated `--render-bench-demo` scene (3660 grid
objects, an occluding wall, far spheres, LOD spheres, skinned characters, an off-screen shadow caster) is the bench; `--render-bench-unique-demo` is the
variant with 1500 objects that all differ in mesh and material plus 6 distant skinned characters (no instancing, so CPU submission dominates), and
`--render-bench-cut-frame N` cuts the camera on the render side only.

**Mesh LOD (M90e).** Opt-in per model: a `"lod"` block in the `.meta` (`levels` 0..3 extra stages, `ratio1..3` target triangle ratios 0.01..0.95 with defaults
0.5 / 0.25 / 0.125, optional `screenSize1..3`; without the block the model is unchanged to the bit). Cooking welds the vertices and runs meshoptimizer
(`simplifyWithAttributes` with normals, UVs and, for skins, bone weights, `LockBorder`, error limit 0.05); a stage that cannot get within 1.25× of its target ratio, or does not shrink
beyond the previous stage, is not created. The vertex buffer is shared and the index buffer is LOD0 followed by the other stages, so `MeshVertex` and GPU skinning are untouched,
and colliders, NavMesh, the RT BVH and the CPU mesh copy keep using LOD0. The stage is chosen per entity and view from the world-AABB bounding sphere's screen height
fraction times `lodBias` (> 1 keeps detailed stages longer, as Unity's `QualitySettings.lodBias`) with 10% hysteresis against the previous frame's stage; with no history the
thresholds alone decide. Shadow casters use the same stage as the camera view. CLI `--lod-bias F`, `--lod-force N` (-1 auto; a missing stage falls back to the coarsest); the
Rendering menu has the same two controls and the Inspector edits the `.meta`. Hard-surface meshes (flat faces and sharp edges only) often cannot reach the target under `LockBorder`
and get no stages plus one WARN.

**GPU occlusion culling (M90b, M90c).** Applies to the opaque part of the main pass of views 1-3, in Deferred (GBuffer) and Forward. Two phases: phase 1 draws what was visible
last frame; a max-Z pyramid is built from that depth (plus terrain), and phase 2 tests every instance AABB against it in a compute shader and draws the visible ones that phase 1
did not. The compute stage compacts the visible instance indices with an order-preserving prefix sum and writes `DrawIndexedInstancedIndirect` arguments, so nothing is read back to decide
a draw. The pyramid reuses the min-Z pyramid's reduction footprint (§6.7: odd extents are widened, never rounded away) with `max`, and is a separate instance per view; the SSR pyramid is untouched.
Because phase 2 always judges against the current frame's depth, a camera cut or a disocclusion cannot drop a visible object; it only costs more phase-2 draws. The test is
conservative: boxes crossing the near plane or sticking out of the screen are drawn, and the depth comparison is relaxed by 32 depth steps. Skinned meshes, surface-material objects,
water, shadows and transparents are not tested. Visibility bits are kept per view and entity (`entity.index`); history is dropped when the size changes, the per-view
render serial skips, or the device is lost. If a pyramid or buffer cannot be created, occlusion alone turns off (one log line) and drawing continues.
`--hzb-debug N --hzb-debug-max` shows the max-Z pyramid and draws culled boxes as red lines.

**Shadow casters and skins (M90d).** Casters are no longer limited to what the camera frustum kept: each CSM cascade culls all opaque casters against the light's frustum
(5 planes, without the light-side near plane) and the CSM raster state clamps depth instead of clipping, so an off-screen caster still shadows the screen. The CSM fit is
unchanged. A skinned mesh gets a conservative model-space AABB — per-bone vertex envelopes over every key time of every clip (plus 1/30 s steps and the bind pose), plus a margin of
half the longest side — cached per (model, mesh) and invalidated by registration revision; a ragdoll-driven mesh is always visible. Off-screen skins evaluate their palette only when
a cascade needs them. Since M99 the local-light shadow atlas sees off-screen casters as well (see **Local-light shadow atlas** below).

**URO and palette cache (M90f).** A skinned mesh whose bounding sphere covers less than 5% / 2% / 0.8% of the screen height rebuilds its bone palette every 2 / 4 / 8 ticks instead of every
tick (nearer ones every tick; ragdoll or a blended pose never throttles), and reuses the previous palette in between with no interpolation. The update tick is
`(simTick + fmix32(entity.index)) % interval == 0` — a hash, because model loaders create entities in strides of 20 and a plain index would put every character on the same phase. Palettes are cached across views
(Scene View and Game View evaluate a character once per frame) under the key entity + model + pose inputs + interpolation alpha, and the pose evaluation, LOD choice and
skin culling run in parallel into pre-allocated slots that are joined in index order (the output equals `--no-jobs` pixel for pixel). The simulation's pose evaluation (part follow, IK, ragdoll) is
never throttled. Both LOD hysteresis and the URO window depend on which ticks this run rendered; after a seek, rewind, scene change or device recovery `RenderSystem::ResetRenderHistory()` drops them, and
far characters may then differ from continuous playback by up to `interval - 1` ticks of pose (visual only). `--no-uro`, `enableAnimUro` and the Rendering menu turn it off.

**Switches and the project setting (M90b, M99b).** Four kinds of culling are switched separately. Their settings live in `assets\project_settings.json` under `"rendering"`:

| Kind | Key | Missing key / unreadable file | CLI (this run only, never saved) |
|---|---|---|---|
| Frustum | `frustumCulling` (bool) | on | `--no-frustum-culling` |
| Occlusion | `occlusionCulling` (bool) | on | `--no-occlusion` |
| Distance | `distanceCulling` (bool) | on (with no distance set, nothing is dropped) | `--no-distance-culling` |
| Screen size | `sizeCulling` (bool) | **off** | `--no-size-culling` |
| Screen-size threshold | `minScreenSize` (float, 0 < x <= 1) | 0.005 | `--cull-min-screen-size F` (F in (0, 1]; also turns size culling on for the run) |
| Default max draw distance | `defaultMaxDrawDistance` (float, m, 0 = unlimited) | 0 | `--cull-max-distance D` |
| Per-tag distance | `tagCullDistances` (`[{"tag": 3, "distance": 50.0}]`, tag 0..63, distance > 0) | empty | none |

**Precedence:** the effective value of a switch is *the file's value AND no CLI `--no-*`*. No CLI flag turns a switch on over a file that says `false`, except `--cull-min-screen-size`, which turns size culling on for that run (and `--no-size-culling` still wins when both are given). The CLI numbers override the file's numbers. Nothing from the CLI is written back. One function (`ResolveCullingSettings`) computes this, and the Editor, the Runtime and the self-tests all use it. A value that is out of range or of the wrong type falls back to its default with one log line. An unreadable file is not overwritten, and other keys in `"rendering"` and other sections (for example `rayTracingTags`) are preserved. The Editor and the Runtime read the file at start-up. Changing a switch in the editor (Rendering > Culling, or Project Settings > Rendering > Culling) applies to the running `RenderSystem` at once (Play included, because it is render-only) **and** saves the file immediately, even if the editor was started with a `--no-*` flag; number fields save when the edit ends. URO, `lodBias` and the forced LOD stage are per-launch and not saved. There is no in-game option screen or GameLogic API for any of these (the ABI does not change).

**Frustum switch (M99b).** "There is a camera" (`cameraFound`) and "drop what the frustum rejects" used to be one flag; they are separate now. With frustum culling off, the test is still computed but nothing is dropped, and everything else behaves as when it is on: LOD stages, URO, terrain gathering, light selection, the light-side culling of CSM and the atlas, **the CSM fit AABB** (built only from objects inside the frustum) and the velocity history (an object outside the frustum is not recorded in `prevRender`). The invariant is therefore: **under the same fixed capture conditions, frustum on and off give pixel-identical pictures and only `drawCalls` grows** (`culled` is 0 when off). `tools\cull_verify.bat` runs this as a regression. The switch applies to meshes, the CPU particle pools, tilemap chunks and the paths listed under *Frustum tests on more paths*; **terrain is not covered** (its chunk selection and culling are one step, so it is always tested).

**Distance culling (M99f).** A mesh is dropped when the distance from the camera position to the nearest point of its world AABB (padding included; a skin uses its all-poses box) exceeds its effective maximum distance. The distance is spherical and measured from the camera position even for an orthographic camera (a plane distance would make objects at the screen edge pop in and out as the camera turns); a camera inside the box gives 0. The effective maximum is the **smallest value above 0** among the object's `RenderCulling.maxDrawDistance`, the `tagCullDistances` of every tag it carries and `defaultMaxDrawDistance` (the same rule as overlapping Unreal Cull Distance Volumes); if all are 0 the object is not tested. Tags are read through `Tags::EffectiveMask` (self plus ancestors), and `RenderCulling` is looked up on the entity and then up its ancestors with **the nearest one winning** and both its fields taken as a whole (the same rule as `ResolveRtScope`), because FBX / glTF models split their meshes into descendants. The ancestor walk happens only when the world has a `RenderCulling` or some tag distance is set. An object without a box (`alwaysVisible`, for example a ragdoll-driven skin) is never dropped. A dropped object casts no shadow either: it stays out of the CSM / atlas casters, out of the CSM fit and out of the occlusion test. Distance culling applies to views 1 (Runtime) and 3 (Game View). The Scene View (2) is left alone unless *Rendering > Culling > Apply Game Culling to Scene View* (this session only, not saved) is on, so distant objects stay selectable while editing; view 0 (previews, probe bakes) never gets it. There is no hysteresis (the distance depends only on the camera position).

**`RenderCulling` component (M99f).** `RenderCullingComponent` (TypeId 100, `kComponentNoHash`, SimSnapshot v82, offered in the Inspector's Add Component): `maxDrawDistance` (float 0..100000 m, 0 = no limit from this object) and `exemptFromSizeCulling` (bool). It affects the MeshRenderers of its entity and of its descendants. The renderer is its only reader, so adding it changes no hash, and scenes without it are bit-identical.

**Screen-size culling (M99g).** `s = BoxScreenSize(world AABB, camera position, proj._22, orthographic)` is the bounding-sphere height as a fraction of the screen height: the formula LOD and URO use, but **without `lodBias`**. A mesh with `s < minScreenSize` is dropped. Against flicker, an object dropped for size on the previous frame *in the same view* stays dropped while `s < minScreenSize × 1.1`. The history is per view (1..3), is cleared by `ResetRenderHistory()` (not by a view size change: `s` is a fraction of the screen height, so a resize does not change its value), is written for every candidate whatever reason dropped it, and with no history the threshold alone decides. A threshold of 0 or less tests nothing. Objects with `RenderCulling.exemptFromSizeCulling`, and `alwaysVisible` objects, are never dropped. Views and shadows are handled as for distance. Reasons are tried in the order frustum, distance, screen size, and only the first that fires is counted; with frustum culling off, an object outside the frustum is still counted under distance or screen size if it fails those.

**Frustum tests on more paths (M99d, M99e).** These drop *drawing* only; simulation and particle updates are not stopped. Every dropped item is counted in `culledNonMesh`, which also includes the CPU particle pools and tilemap chunks (terrain chunks are not counted).

| Path | Test |
|---|---|
| GPU particles | per emitter, against an analytic bound from the descriptor: shape extent + `speedMax·T + ½·|g+w|·T²` (T = `lifetimeMax`) + the billboard expansion with `sizeMax` (the formula of `ParticleBillboardExpand`). An emitter whose bound cannot be trusted is **always drawn** and counted in `unculledGpuEmitters`: turbulence, disturbance-field influence, velocity inheritance, depth collision, analytic-floor collision, a bound that changed within the last `ceil(T/dt)+2` ticks (moved, scaled or edited; a brand-new emitter has no old particles and does not wait), and world-space emitters whose origin moved within T. A dropped emitter skips its pre-draw sort and its draw |
| Trails | the point list's AABB widened by half the width |
| SpriteRenderer (3D billboards) | a sphere of radius `0.5·\|size\|·max(1, largest world axis scale)` around the position (the draw uses `size` as it is, so a shrinking scale must not shrink the radius) |
| Decals | the projection box: world matrix × the unit box |
| Sprite2D / Line2D / SpriteShape2D | on the Emit side after Resolve: the item's world rectangle (rotation and scale through the transformed corners / points; SpriteShape adds `profile.height/2 × miter limit`) against `OrthoWorldBounds`, with 1% + `pixelSnapUnit` of margin. The item stays in `items_` and only its vertices are not built, so the draw order of the rest is unchanged. Nothing is dropped when the camera is perspective, there is no matrix, or the item has a Parallax repeat; masks are never dropped |

TextMesh (its extent is known only after layout), water (one huge plane) and 2D masks (an off-screen mask can affect on-screen sprites) have no frustum test.

**Local-light shadow atlas (M99c).** The atlas used to draw on-screen casters only. Now, whenever a shadow-casting point or spot light is selected, the opaque objects dropped by the frustum are collected as off-screen casters (before, only when a sun shadow existed), and each tile draws "on-screen casters + off-screen casters" tested against the tile's own frustum. The face-culling box includes the off-screen casters' boxes (a face is skipped only when it touches neither the scene box nor any off-screen caster), and the CSM fit is unchanged. An off-screen skin evaluates its palette only when a tile or a cascade needs it, through the same palette cache as CSM. Objects dropped by distance or screen size are not added. With this, scenes with local shadows also give frustum on/off pixel identity (`--culling-demo` differed by 12360 pixels before the change).

**Debugging (M99h).** Both options are per session and never saved.

- *Freeze Culling Camera* (Rendering > Culling; CLI `--cull-freeze-frame N` freezes at frame N, normally paired with `--render-bench-cut-frame`). For each view (1..3) the camera of the **first render after it is turned on** is kept (non-jittered view-projection, position, `proj._22`, orthographic or not; a view without a camera keeps nothing), and from then on that view's frustum, distance and screen-size decisions use the kept camera. It also governs the 2D visible-range test, GPU / CPU particles, trails, billboards and decals (the parallax reference stays the current camera). The drawing camera, LOD, URO, light selection, CSM, occlusion and terrain keep using the current camera (the occlusion pyramid is built from the current depth; a second pyramid for the kept viewpoint was judged not worth it, ADR-038 D18). While frozen, the kept frustum is drawn as white lines.
- *Show Culled Objects* (Rendering > Culling; CLI `--cull-debug`): the world AABBs of dropped meshes are drawn as lines coloured by reason: yellow = frustum, blue = distance, green = screen size, red = occlusion. The colours are named constants at the top of `RenderSystem.cpp` and the menu tooltip is the legend. The occlusion boxes come from `OcclusionDebugBoxes` and are collected without `--hzb-debug-max`; they cost a GPU readback while the option is on. At most **4096** boxes are drawn across all reasons; the number beyond that is shown in the menu and logged once.
- *Counts*: `prof::RenderStats` has `culledDistance`, `culledScreenSize`, `culledNonMesh` (non-mesh items dropped by the frustum) and `unculledGpuEmitters`. They are shown in the Profiler (a per-view line that also has `occluded`) and in the `counts` of `--render-stats-dump`. The existing `culled` is still "meshes dropped by the frustum" and its meaning did not change.

**Overlay lines and fill (M99k).** Everything `RenderSystem` draws with its line pass (the culling boxes and the frozen frustum, the `--hzb-debug-max` boxes, the `debugLines` lane = script `DebugDrawLine` and the physics / BT / perception / nav-agent / disturbance / acoustic debug lines, and the nav mesh outline) and the translucent nav mesh fill are drawn **after the post-process resolve, straight into the final LDR target** (`RenderSystem::DrawDebugOverlay`), so a 0xRRGGBBAA constant arrives as that colour. Before, they were drawn into the HDR intermediate and the tone mapper changed them (a measured 0x3399FF came out near (175, 214, 229) with a light background). The target's format is `R8G8B8A8_UNORM` (the tone-map shader applies the sRGB curve itself), so no colour conversion is needed. The depth test still works: the depth buffer is the target's own (`FrameTarget::dsv`, the resolve does not touch it) and has the same size as the target in every configuration, so occluded lines stay hidden. When TAA jitters the scene, the depth was written with the jittered projection and the lines use the non-jittered one (the lines are pulled toward the eye by 0.2%, so a sub-pixel offset does not show). The lines are antialiased 1 px lines blended by coverage, so on a light background a thin line's pixels are a blend of the constant and the scene; it is the *blend* that is constant. The Scene View's own grid / wire / outline passes (`SceneViewWindow`) were already drawn after the resolve and are unchanged.

**Bench scale and the BVH decision (M99a).** `--render-bench-scale K` (1..32) multiplies the bench grid (61 × 60 = 3660 objects) by K for measurement; K = 1 is the old scene entity for entity. The dump's `cpuMs` has `collectTotal` / `collectStage1` / `collectStage2` / `collectFrustum` / `collectStage3` (reference values). A BVH was **not adopted**: at K = 16 (58586 objects) the frustum test is 0.477 ms (3.7% of `CollectDrawables`) and the serial ECS walk (stage 1) is 62%, so the most a BVH could remove is that 0.477 ms (the test exits at the first plane that rejects, so a scene that drops more is cheaper still). Numbers and method: ADR-038.

**Known limits (M99, not fixed).** (a) A frame with no on-screen opaque object at all (`hasScene == false`) builds no local-light atlas, so an off-screen caster's local shadow does not appear either (frustum on and off behave the same). (b) `ShadowAtlas::Render` tests each object with the mesh's *bind-pose* AABB, so a part of a skin that leaves its bind box can be missing from a local shadow (on-screen skins too, since M90); the selection of off-screen casters uses the all-poses box, which contains the bind pose, so it never discards something the atlas would have drawn. Also: terrain, TextMesh, water and 2D masks have no frustum switch; the Scene View is excluded from distance and screen-size culling by default; with a frozen camera the occlusion test still uses the current camera.

**Verification (M99i).** `tools\cull_verify.bat` (Release `Runtime.exe` with `--warp --font-embedded --no-fxaa`, `Editor.exe --img-diff --tol 0`) checks:

- frustum on / off pixel identity for the default bench, `--culling-demo`, `--culling-2d-demo`, `--particle-demo` (CPU and GPU back ends), `--2d-demo` (day and night) and `--render-demo` (Forward and Deferred), and for the default bench that `culled` is 0 and `drawCalls` is higher when off;
- the frozen camera: `--cull-freeze-frame 10 --render-bench-cut-frame 20` gives the same `culled` (and the other culling counts) as the same freeze without the cut, while a cut without the freeze does move `culled`;
- run-to-run pixel identity (tol 0, two captures with identical arguments under `--warp`) for `--render-bench-demo --cull-min-screen-size 0.02 --cull-debug` and `--culling-distance-demo --cull-max-distance 40`, plus `culledScreenSize` / `culledDistance` > 0 so the check cannot pass on an empty set;
- `counts` equality between Release `--warp`, Release and Debug on the real GPU for the default bench, `--culling-demo`, `--culling-2d-demo`, `--culling-distance-demo` and the default bench with `--cull-min-screen-size 0.02` (`tools\cull_counts.ps1` compares the JSON `counts` field by field).

`MYE_CULL_SKIP_CONFIGS=1` skips the multi-configuration part (no GPU or no Debug build); CI runs it with this set, right after the screenshot regression; `MYE_CULL_BASE_ROOT=<dir>` also compares the default bench with a pre-M99 build. Unit tests: `DistanceCullSelfTest` (the decision functions and `RenderCulling`), `EngineCliSelfTest` (CLI and the effective-value rule), `SimSnapshotSelfTest` (v82). Manual items: the M99 section of [docs/test_checklists.md](docs/test_checklists.md).

| Option | Meaning |
|---|---|
| `--render-stats-dump <file>` | write per-view statistics at `--shot-frame` and exit (fixed capture conditions) |
| `--render-bench-demo`, `--render-bench-unique-demo`, `--render-bench-cut-frame N` | the bench scenes and the render-side camera cut |
| `--no-occlusion` | occlusion off for this run (not saved) |
| `--no-frustum-culling`, `--no-distance-culling`, `--no-size-culling` | that kind off for this run (not saved) |
| `--cull-max-distance D`, `--cull-min-screen-size F` | default max draw distance D m (0 = unlimited) / screen-size culling on with threshold F in (0, 1], this run only |
| `--cull-freeze-frame N`, `--cull-debug` | freeze the culling camera at frame N / draw dropped objects' boxes by reason |
| `--render-bench-scale K` | multiply the `--render-bench-demo` grid by K (1..32) |
| `--culling-demo`, `--culling-distance-demo`, `--culling-2d-demo` | code-generated verification scenes (local-light shadows with off-screen casters; distance and screen-size cases; 2D) |
| `--hzb-debug N`, `--hzb-debug-max` | pyramid level view; `-max` shows the occlusion max-Z pyramid and culled boxes |
| `--lod-bias F`, `--lod-force N` | global LOD bias and forced stage |
| `--no-uro` | disable the distant-animation throttle |
| `--no-jobs` | everything serial (render-side and §5.4) — a pixel / hash A/B partner |

### 6.15 2D rendering (M94)

Side-scrolling 2D (the XY plane, +Y up, +Z away from the camera, 1 world unit = `pixelsPerUnit` pixels) drawn by a pass of its own. The rendering components are all
`kComponentNoHash` (they never write simulation state); the ones that feed physics or camera placement are hash-relevant and are in §10.13. TypeIds 81-93, SimSnapshot v65
(ABI is §10.13). Reasons, rejected alternatives and measurements: [docs/adr/ADR-033-2d-lane.md](docs/adr/ADR-033-2d-lane.md). The consolidated limits of this lane are at the end of §10.13.

**Camera.** `Camera.orthographic` / `orthoSize` (half height in world units) switch `RenderSystem::ResolveCamera` to `XMMatrixOrthographicLH(2·orthoSize·aspect, 2·orthoSize, near, far)`; the
projection of world-following UI (`UILayout`) follows the same branch. The default is perspective, so existing scenes are bit-identical. The Scene View has a **2D toggle** next to Ortho (saved
in the editor layout under "Scene 2D", never in the scene): it looks down +Z at the XY plane, the mouse wheel scales `orthoSize`, middle / right drag pans, F frames the selection, the
grid is XY at powers of ten, and the gizmo is limited to XY translation, Z rotation and XY scale.

**Sprite2D.** `Sprite2D` (81) holds `sprite` (an AssetID), `color`, `flipX/Y`, `drawMode` (Simple / Sliced / Tiled), `size`, `sortingLayerId`, `orderInLayer`, `maskInteraction`, `material`, `normalMap`
and `lit`. Sprites are sub-assets of a texture: the `.meta` carries `sprites[]` (§10.13) and a sprite's AssetID is `HashStr(SubAssetKeyPrefix(texPath) + "#sprite" + id)`, so renames and reordering
do not move ids; the texture's own AssetID resolves to "the whole image, pivot centre". An unresolved id draws a 16x16 magenta and the Inspector warns. The pass (`Sprite2DPass`, shader
`assets\shaders\sprite2d.hlsl`) runs just before the VFX renderer into the HDR scene RT with alpha blending (not premultiplied), ZTest LEqual, ZWrite off and no culling, and batches on (texture, filter, stencil, material, lit). It is the
same function for the Scene View, Game View, Runtime and screenshots. Forward and Deferred give the same picture (a sprite never reads the G-buffer, so 2D ignores froxel fog and deferred lighting).

**Sort key.** The order is an **integer** lexicographic key — (sorting-layer position, `orderInLayer`, SortingGroup key, entity index) — and a stable sort; view-space Z is never read, so goldens do not depend on
float ordering. Z is depth only: sprites still depth-test (ZWrite off), so a 3D mesh can hide them. Sorting layers live in `project_settings.json` as `"sortingLayers": [{"id","name"}]`; array order is draw order,
`id` is the lowest unused value in 0..31 (deleting frees it), id 0 "Default" cannot be deleted, and the limit of **32** exists so that a light's `targetLayerMask` stays a `uint32`. An unknown id draws as Default and the Inspector warns.
`SortingGroup2D` (82) gives its descendants the group's key plus their own inner key (the nearest ancestor wins).

**Sliced and Tiled.** Sliced cuts the sprite into nine by `border` (corners keep their pixel size, edges and centre stretch; a zero border is Simple). Tiled repeats at pixel size and clips at the right / top edge
(there is no wrap sampler — vertices are emitted per tile). Point and linear sampling are two samplers in the pass chosen per sprite by the `.meta` `filter`.

**SpriteMask2D** (83) uses the D24S8 stencil: the pass clears stencil to 0 (only when the draw list has a mask, swapping the DSV and restoring it afterwards), a mask writes reference 1, VisibleInside tests Equal 1 and
VisibleOutside Equal 0. A mask affects only sprites drawn **after** it whose `orderInLayer` lies in the range of a mask already drawn; a `maskInteraction` sprite with no such mask is drawn untested
(Unity would hide a VisibleInside sprite with no mask — put the mask at a lower order). Overlapping masks with different ranges cannot be told apart (one stencil bit).

**Colour contract.** Textures keep their `.meta` `srgb = auto` (loaded UNORM, raw pixels into the scene RT) and the 2D camera uses `CameraPostFx.tonemapMode = 0` (Passthrough), so source pixels come out within ±1; ACES (the default) would turn white into 231.
A texture with `srgb = on` used by a Sprite2D looks dark under Passthrough and the Inspector warns. Light2D multiplies the **gamma-encoded** value (the same compromise as Unity's Gamma colour space).

**Light2D** (85). `type` Global / Spot / Freeform / Sprite, `color`, `intensity`, `targetLayerMask`, radii and angles, `falloff`, up to 16 Freeform points, `shadows`, `shadowStrength`, `normalMapDistance`. The light
buffer is an RGBA16F target the size of the scene RT. Walking the layers in draw order, whenever the set of lights that target the layer changes, the buffer is cleared and the Global sum is written, then each shape light is added (SRC_ONE / DEST_ONE); a lit
sprite outputs `colour × texture × lightBuffer[screenUV]`. **Presence gate:** with no light that can make a shape, nothing is built and sprites keep their plain colour (existing goldens do not move). With any light, Tilemap and
Line2D / SpriteShape2D are always lit, and a lit sprite in a layer **no light reaches is black** (add a Global light to lift it). Lights also work in the non-Play Scene View. Spot `falloff` is an exponent along the radius (Unity's 0..1 softness is
a different thing). The buffer is rebuilt every time the target set changes, so 32 layers with 32 different sets cost 32 clears and passes.

**ShadowCaster2D** (86). For each light with `shadows`, an R8 shadow RT is cleared, every caster's edges are extruded away from the light into quads (distance = vertex to screen centre plus the screen diagonal) and drawn as 1,
non-self-shadowing casters are redrawn as 0 over their own polygon, and the light's pixel shader multiplies by `1 − shadow × shadowStrength`. Hard shadows only; a sprite's silhouette casts nothing (give it a caster).
The source is the entity's Collider (Box, Sphere as a 16-gon, Polygon2D) or up to 16 explicit points; a Collider's rotation and centre are honoured for Box / Sphere only, Polygon2D uses its local XY.

**Normal maps.** A `Sprite2D.normalMap` (same rect, sRGB off, green = up) is drawn into an RGBA8 normal RT (clear (0.5, 0.5, 1, 1)) before the light buffer. Lit sprites without a map, and tiles, draw a flat normal, normals turn with flip and
Z rotation, and the normal RT ignores the stencil mask. A shape light multiplies N·L (L = (lightPos − pixel, `normalMapDistance`) normalised); Global does not. **Once any normal RT exists, sprites without a map also get N·L.**

**Parallax2D** (87). Drawn position = `pos + (camera.xy − pos.xy) × (1 − factor)` (`factor` 0 pins to the camera, 1 is normal; the offset moves only the drawn position, never the simulation). `repeatX/Y` tile enough copies to cover the view,
orthographic only, at most 64 along one axis or 8×8 over both (beyond that only the middle is drawn, with one warning).

**Line2D** (88) and **SpriteShape2D** (89). Line2D (up to 32 points, `width`, `loop`, `fill` by ear clipping) emits a mitred strip (bevel past 120°, flat ends, UV u = whole length 0..1, v = 0/1 left/right, clamp sampler) into the Sprite2D pass.
SpriteShape2D lays the profile's edge sprites along the outline (up to 24 points, optional Catmull-Rom with 8 steps a segment) by outward-normal angle (+Y = 0°, counter-clockwise positive; a closed outline is made clockwise, an open
one has "the top on the left-to-right side"), the edge band has world-unit thickness `height` (it does **not** follow entity scale), and the closed fill is triangulated on an origin-based grid of one sprite size (4096 cells at most; 682 edge quads at most).

**Surface shaders for sprites.** `Sprite2D.material` names a `.mat.json` whose `*.surface.hlsl` includes `MyEngineSurfaceSprite.hlsli` and implements `float4 PSMain(MyeSpriteInput i)` (`color`, `uv`, `world`); the engine owns the vertex shader, the
light multiply and the blend. The mesh surface headers are untouched (existing surface cache keys are byte-identical). A source may include both headers (one file, overloaded `PSMain`); the kind is detected by the include name.
`assets\shaders\SpriteFx.surface.hlsl` (flash / outline / dissolve) is the example; `CrtScanline.post.hlsl` is a 2D post-process through `fxstack`. A material that cannot be used is not made ready (the built-in draws and the Inspector says why); a
program broken while running keeps the old one (as M79). The outline stays inside the rectangle; materials affect the colour pass only, not the normal or shadow RT; property names start with `_`.

**Pixel-perfect camera** (`PixelPerfectCamera2D` 93; Camera2DFollow is §10.13). `assetsPPU`, `refResolutionX/Y`, `upscaleRT`, `pixelSnapping`. With the window W×H, `zoom = max(1, min(H / refY, W / refX))` (integer division) and
`viewOrthoSize = H / 2 / (zoom × PPU)`. When `upscaleRT` and zoom > 1, `RenderSystem::Render` draws the scene (3D, sprites **and post-processing**) into a low-resolution RT of **the smallest even size that covers the screen**
(W / zoom rounded up to even) and `sprite2d_blit` (Point) scales it by `zoom` onto the target, centred with the overshoot cut at both edges — never a black border. `orthoSize` is overridden by the effective value (the Inspector shows it; the
`CameraComponent.orthoSize` field is ignored for drawing). TAA jitter and FXAA are off while it is active, post-processing runs at the low resolution (the intended retro look), and **UI Canvas and ImGui are drawn afterwards at full resolution**.
`pixelSnapping` rounds sprite vertices and the camera XY to the 1/PPU grid (drawing only). If the low-resolution RT cannot be created it falls back to full resolution with `orthoSize = viewOrthoSize`. It does not apply to `cameraOverride` (the editor view).
The pure function `pixelperfect2d::Compute` lives in the Renderer layer.

### 6.16 Look window, fxstack v2 and the standard shader set (M109, ADR-043)

The look window (Window > Look) lets an author try, compare and decide how the scene looks — built-in post effects, project / standard post effects and surface overrides — without rebuilding and without touching the real data until *Apply*. Everything here is render-side: **TypeId 102 (`RenderGroupComponent`, `kComponentNoHash`), SimSnapshot stays at v82, `MYE_API_VERSION` stays at 37**, the `Material` POD, `CameraPostFxComponent` and the cooked cache are unchanged, and a scene that uses none of it renders bit-identically (no group-mask pass, no derived material, no second comparison draw; the new skin entries are built only when a skinned mesh uses a surface material). The reasoning and rejected alternatives are in [docs/adr/ADR-043-look-window.md](docs/adr/ADR-043-look-window.md). Author-facing documentation of the standard shaders and the override conventions: [docs/look-window-shaders.md](docs/look-window-shaders.md). No entry was added to the §6.3 raw-D3D allow list (`tools/check_rules.ps1` rule 16): the group-mask pass and composite live in `src/Engine/Renderer/`, `LookOverride` / `FxStackLibrary` hold no D3D types, and the window's thumbnails use the existing preview path.

**`.fxstack.json` v2.** `{"version": 2, "passes": [...]}`. A `post` row gains `group` (0 = whole screen, 1..8) and `maskDilatePx` (0..8, default 1). A new `surface` row has `scope` (`"all"` / `"tag"` / `"group"`), `tag` (0..63), `group` (1..8), `inheritBase` (default true), `includeCustomSurface` (false), `forceTransparent` (false), `boundsPadding` (>= 0), `doubleSided` and `properties`. Missing fields take those defaults; an out-of-range value logs a WARN and makes that row **invalid** (not drawn, not deleted — it is written back). Version 1 files load unchanged, an unknown `version` loads with a WARN, writes are always version 2, an unknown `kind` is kept (`rawJson`) and written back, and an empty or duplicate `id` gets a unique `<shader>#n`. `surface` rows are ordered; **a later row wins**. `post` rows keep ordering by `priority`.

**Surface overrides (derived materials).** When the view draws the scene camera (not `cameraOverride`, `viewKey` 1..3, or a Scene View handed a `look`), item collection resolves each MeshRenderer item (skinned meshes included) with the pure function `ResolveSurfaceOverride` and swaps `item.material` for a **derived material**: an anonymous `Material` registered with `MaterialLibrary::RegisterAnonymous`, keyed by `DerivedSurfaceKey(viewKey, document identity, row id hash, base material)`, carrying the override's shader and Properties plus the inherited `_BaseColor` (= `SrgbToLinear(baseColor)`, converted once) / `_MainTex` / `_NormalMap` when the override shader declares those names and `inheritBase` is on. Forward, the Deferred forward stage, CSM and velocity then run as for any M79 surface. A rebuild happens only when the fingerprint (properties sorted by name + a memcmp of the base `Material`) changes; derived materials not touched by a draw are swept right after collection, per owning view. Items whose base material is itself a custom surface (grass, water) are excluded unless the row's `includeCustomSurface` is on. A failed override shader draws magenta with one console ERROR (not one per base material). Limits: an overridden object does not use its shading model (ADR-042 — the author's shader owns the lighting), and on Deferred it is drawn outside the GBuffer so SSAO / SSR / decals / RT lighting do not apply ([docs/surface-shaders-deferred-limits.md](docs/surface-shaders-deferred-limits.md)). With RT on, the RT instance table sees derived materials as separate materials; applying a whole-scene override does not crash or spam warnings, but RT lighting on overridden objects is not guaranteed.

**Skinned surface materials (sub-10).** The M79 limitation "a surface material on a skinned mesh is not supported" is gone. The generated entries (`MyEngineSurfaceEntries.hlsli`) gain skinned versions for colour / velocity / shadow: they take `BLENDINDICES` / `BLENDWEIGHT` as separate arguments, build `skin = Σ_{i<4} weight_i · bone_i` from the reserved cbuffer `MyEngineBones` (`MYE_MAX_BONES` = `kMaxBones` = 128, checked by `check_rules` rule 9; weights summing to <= 1e-4 give the identity, as the existing skinned shaders) and assign `gWorld = mul(skin, gMyeWorld)` before calling the author's unmodified `VSMain`. Authors must not declare `BLENDINDICES` / `BLENDWEIGHT` in `VSIn` (reserved; the error starts with "Surface convention: BLENDINDICES / BLENDWEIGHT are reserved by the engine") and should use `gWorld` as the object's world matrix. The skinned entries compile lazily the first time a skinned mesh uses the shader, into their own bytecode cache file, so the blob-count freshness check of the main entries is unchanged; a failure turns that item magenta with one ERROR. v1 limits shared with the existing skin path: the previous-frame velocity uses the current bone palette × the previous World, and the local-light shadow atlas draws skins with the plain skinned depth shader (no displacement).

**`RenderGroupComponent` (TypeId 102).** `uint32_t mask`; bit *i* = group *i+1*, only the low 8 bits mean anything. The effective value (`RenderGroups::EffectiveMask`) is the OR of the entity and all its ancestors, so a group on a parent reaches every child mesh. It is `kComponentNoHash` (never in WorldHash or replays) but is saved in the scene JSON. It is **not** the sim `TagComponent` (that one is hashed); tags are only *read* as a scope. `kSimSnapshotVersion` stays 82: the World section writes per archetype the type-id list, element sizes and raw column bytes, so a new type adds not a single byte when nothing carries it, and an older reader meeting a blob that does is rejected by the explicit type-id / element-size check in `World::SnapshotRead`. The Inspector shows eight toggles (a mask of 0 is kept; only the look window's "put selection in group" removes a component it emptied). The ancestor walk runs only when a group-scoped row or group-masked pass is active and `RenderGroups::AnyInWorld` is true. Cost (Debug, WARP): depth 3..5 is under 10 µs per object; 1000 opaque objects is about 10 ms; none of it is paid without a grouped pass.

**Per-object post effects (group mask).** A `post` row with `group` 1..8 affects only the pixels of objects in that group. A view with at least one enabled grouped pass runs the group-mask pass between the main draw and `ResolvePost` (otherwise it does nothing): opaque MeshRenderers and skins whose effective group intersects the groups the passes use are drawn with a **non-jittered** VP into two RGBA8 mask targets (groups 1..4 / 5..8) and a dedicated D24S8 depth (UE's Custom Depth approach). A resolve step compares the dedicated depth with the scene depth in linear view depth with a tolerance of 0.4% × depth + 2 mm into two visibility targets plus an `R32G32_FLOAT` `zLimit`; a dilate step (`maskDilatePx`, separable max filter) spreads the mask **and the nearest dedicated depth** and then re-tests the widened pixels, so the mask grows into the background and onto objects behind but **never over an object in front**; `ProjectEffectRunner` draws the pass into a temporary buffer and composites `lerp(input, effect, dilatedMask[g])`. Limits: a view with TAA jitter (`taaEnabled && jitterPixels != 0` — revisit this condition if another path ever adds jitter) compares against the maximum scene depth of the 3x3 neighbourhood, so the effect can bleed **at most one pixel** onto the edge of an occluder (a view without jitter compares the same pixel: zero bleed); a view without a depth SRV does no depth comparison; translucent objects are not drawn into the mask; the mask ignores vertex displacement (it is the mesh shape); a view that cannot build the mask copies the input instead of falling back to "whole screen". GPU resources, allocated only for views that have a grouped pass, all at view resolution: mask RGBA8 × 2, D24S8, visible mask RGBA8 × 2, `zLimit` and the dilate scratch (`R32G32_FLOAT`). The built-in effects are never per-object.

**`MyEnginePostFrame` (post shaders, b0).** Grown from 16 to 48 bytes by appending, so existing `*.post.hlsl` compile unchanged: offset 16 `gTime` (= `viewFrameIndex / 60` seconds — the same clock as surfaces, advancing in Edit mode and reproducible under deterministic capture, never entering the sim), 20 `gFrameIndex`, 24 `gNearZ` / `gFarZ`, 32 `gOrtho` (1 = orthographic), 36..47 padding. The C++ struct `EnginePostCB` is the source of truth (`static_assert`ed to 48 bytes) and `standardpost` checks it against shader reflection.

**`LookOverride`, `FxStackLibrary` and the policy change.** `FrameTarget::look` (appended) points at a `LookOverride` (`sourceCamera`, `hasPostFx` / `postFx`, `fxStack` + `fxRevision`, `isTrial`); a null `look` is exactly the old path. A non-null `look` replaces the camera's `CameraPostFx` and fxstack document for that view. `FxStackLibrary` (Renderer layer, owned by `RenderResources::fxStacks`, no D3D types) holds fxstack documents in memory: a dirty document is rendered from memory, a clean one is re-read when the file's timestamp changes, and a dirty one is never overwritten by a disk update. Views track the document by `(identity, revision)`. **Policy change (ADR-043 §8):** the M78 rule "the Scene View never injects the user post / fxstack" now has one exception — `ShouldInjectProjectFxStack(cameraOverrideActive, lookRequested)` is true for a Scene View that was handed a `look`, which only happens when Scene View's "Show Look" (default OFF, `EditorSettings::lookInSceneView`, personal setting) is on and the view mode is Lit; Unlit / Wireframe, OFF and "no look target camera" keep the old behaviour bit-identically. While showing the look, the Scene View's TAA / froxel / SSAO / SSR decisions follow the target camera's `CameraPostFx` and motion blur stays 0. Picking and gizmos use the original shapes, so distorting effects can offset click position and appearance. **Which views may erase script overrides (`CameraFxState`):** only a scene-camera view drawing the applied document with `look == nullptr` (`fxMayErase`): the normal Game View, the comparison's left half and Runtime. Trial views and Scene View look display only read them.

**Trial / Apply / Save.** The window edits only a trial copy (`LookSession`), which Game View draws from the next frame (and, when its toggle is on, the Scene View). *Apply* is **one Undo entry**: the camera entity's before/after (CameraPostFx, `fxStack` reference) plus the fxstack document's before/after (`UndoDocOp`, `Kind::FxStack`); the scene serial advances so the existing unsaved marker appears, and Undo / Redo restores both. A new fxstack reserves `<scene folder>\<scene name>.fxstack.json` (`<assetsRoot>\Look.fxstack.json` for an unsaved scene, retargeted by Save As; `NewFxStackPath` also skips path-hash GUIDs already in use) and its `.meta` is written only when the file is saved. Saving (the window's Save, Ctrl+S, the menu) writes all unsaved fxstack documents first and does **not** write the scene if one of them fails. During Play, trial and comparison work but Apply and Save are disabled. If the applied state changes underneath a trial, the window shows a banner with "discard trial and re-read" (no automatic merge). Closing the window, switching scenes or closing the editor with an unapplied trial asks Apply / Discard / Cancel. An fxstack shared by several scenes changes for all of them on save (the window shows its file name). Built-in effects whose "off" is strength 0 are switched with a remembered previous value (defaults: chromatic aberration 0.005, vignette 0.4, godrays 0.5, LUT 1.0, DOF max blur 6 px, motion blur 0.5, SSAO 1.0), because the component's own default of 0 means off. If the camera has no `CameraPostFx`, a trial starts from `RenderSystem::LookBaselinePostFx()` (built from the global settings).

**Comparison (Game View).** With *Compare* on, Game View draws twice: the left image is the applied state (`look = nullptr`, `viewKey` 1), the right the trial (`viewKey` 3). The image is cut at the divider by UV ranges (no composite pass; divider drag 0.05..0.95, remembered for the window session); both halves take their clock from viewKey 3 (`FrameTarget::clockViewKey`, so the left half is drawn first). It borrows `viewKey` 1, which the Editor leaves free (`EngineConfig::renderSceneToBackbuffer = false`, mirrored into `EngineContext`); if that ever becomes true the comparison logs a WARN and stays off. History (TAA, auto-exposure, froxel) lives in per-viewKey slots with "previous serial + 1 == this serial" continuity, so the halves never contaminate each other (`RenderSystem::ResetViewHistory(viewKey)` restarts a slot when comparison starts). A press on the divider's 12 px grab band shrinks `gameArea_` to zero, so the click does not reach the game. Comparison is Editor-only: Runtime keeps `viewKey` 1 for its back buffer, and the Scene View has no comparison.

**Standard shader set.** Nine surface shaders (`StdToon`, `StdRim`, `StdDissolve`, `StdUvScroll`, `StdPulse`, `StdWobble`, `StdTriplanar`, `StdMatcap`, `StdHologram`) and twelve post shaders (`StdPixelate`, `StdPosterize`, `StdDither` (Bayer 8×8), `StdGrayscale` (gray ↔ sepia), `StdOutline` (depth only, linearised with `gNearZ` / `gFarZ` / `gOrtho`), `StdSharpen`, `StdHalftone`, `StdKuwahara`, `StdLensDistortion`, `StdRadialBlur`, `StdHueShift`, `StdFilmGrain`) live directly in the engine's `assets\shaders` and are resolved by name from any project; the window lists them from `LookLibraryStandard.cpp` (names and descriptions are `StrId`s), shows them read-only and offers "duplicate as my own", which copies the file to the project's `assets\shaders` under a unique name and repoints the row. `StdHalftone` prints on white paper with two plates — a colour plate (cell colour normalised by `max(rgb)`, dot area ∝ saturation) and a black plate at `_Angle + 30°` (dot area ∝ `1 − max(rgb)`), multiplied — so a dark scene stays dark and keeps its hue; `_Monochrome = 1` is a single luminance plate. Its dot-radius bisection cost has **not been measured**. Quality bar: with defaults, over a dark scene such as `flow_game`, each shader must still make a picture (shading shaders follow the main light's colour / strength and ambient and do not lift a dark scene; Matcap and Hologram are stylistic and exempt but must still be visibly different). `StdWobble` suggests a `boundsPadding` from its amplitude; `StdDissolve`'s clipped part still casts a CSM shadow (alpha-clip shadows are future work); `StdHologram` is drawn in the transparent pass after lights even on Deferred (no SSAO / SSR).

**Known limits (v1).** Deferred screen-space effects on overridden objects; translucent objects in the group mask; skin velocity (previous World with the current palette); the local-light shadow atlas has no displacement; no Sprite2D / terrain / water / particle overrides; no scripting access to groups or overrides; no named presets; no comparison in the Scene View. Verification: SelfTests `fxstack`, `surfaceoverride`, `surfaceoverriderender`, `groupmask`, `groupmaskrender`, `surfaceskin`, `look`, `standardpost`, `standardsurface`, `simsnapshot`; manual steps in [docs/test_checklists.md](docs/test_checklists.md) ("M109").

### 6.17 UI text, input and events (M111, ADR-044)

M111 added a text pipeline (font assets, SDF, one shared layout function), the InputField with its clipboard / IME paths, and Inspector-wired UI events. Numbers: **TypeId 103 `UITextStyle`** (`kComponentNoHash | kComponentUiAux`), **104 `UIInputField`** (hashed, `kComponentUiAux`), **105 `UIEvents`** (`kComponentNoHash | kComponentUiAux`); **SimSnapshot stays at v82** (a new type that nobody carries adds no bytes); `kReplayFileVersion` 9 and `kNetProtoVersion` 6 are unchanged (`InputSnapshot` did not change); **`MYE_API_VERSION` 38 = 212 slots**. Every new type must carry `kComponentUiAux`, otherwise `IsUiOnlyEntity` turns false and the UI falls into the world-follow path and disappears. The reasoning and the rejected alternatives are in [docs/adr/ADR-044-ugui-editing-text-events.md](docs/adr/ADR-044-ugui-editing-text-events.md); author-facing documentation is [docs/ui-authoring.md](docs/ui-authoring.md). No entry was added to the §6.3 raw-D3D allow list: the board composite (`UiBoardPass`) and the SDF atlas (`SdfFontAtlas`) live in `src/Engine/Renderer/`.

**Text.** `UITextStyle` (font asset, bold, character / line spacing, outline, shadow, Auto Size, Overflow, rich text) opts a UIElement of kind 1 / 2 into the new path; an element without it is drawn and measured exactly as before (the four UI goldens `ui_probe`, `ui_probe_720p`, `ui_probe_16x10` and `flow_title` stay at `--tol 0`). **One layout function** (`uitext::`, scalar, integer advances per mille of the line height, no transcendental functions) is called by both the simulation (`Measure` → Layout Group preferred size) and the renderer, so a box and its text, an Auto Size result and an InputField caret agree. Advance widths of a font asset are derived from the file with the cook's formula `ceil(adv × 1000 / (asc − desc + gap))` (checked against `--cook-font-metrics` for every code point); the default font keeps the old table, and the one remaining asymmetry is that the renderer may use real-glyph advances when the table does not match the drawing font (one WARN). Glyphs are baked on demand into a per-font R8 SDF atlas (1024² doubling to 4096²; 24 glyphs per frame, but a loaded scene's styled text is pre-baked without a cap) and drawn by `assets/shaders/ui_sdf.hlsl` in one pass (face / outline / shadow, screen-space-derivative anti-aliasing). The built-in 8×8 font stays a bitmap: outline = 8 copies, shadow = 1 copy, bold = a shifted double strike, with the advance increment and shift fixed at 5/100 of the line height so that the simulation never needs to know which renderer is active. Rich text (`<color>` `<b>` `<size>`) is parsed inside the layout function; an unrecognised tag is printed as text. `NetIdentity.fontMetricsHash` now also folds in every font asset under `assets` (sorted by normalised path, FNV over path and bytes); with no font asset the value is unchanged. The test font is `assets/ui/fonts/MPLUS1p-Regular.ttf` (OFL 1.1, with `OFL.txt`).

**InputField.** `UIInputField` holds `text` / `originalText` (String256, UTF-8, **zero-filled tail** because `WorldHasher` folds all 256 bytes), caret and selection (code point positions), `editing`, limits and the content / line types, plus `idleTicks` (hashed, cycles at 60) that makes the caret blink a function of ticks. Editing is simulated inside `uiwidgets::Update` from lane 0's `InputSnapshot` (`chars`, key edges with a 30-tick delay then 3-tick repeat). The display is a **render override** (the Dropdown way): `UIElement.text` is never written. Clipboard and IME are deliberately outside the simulation (a value the replay cannot reproduce must not be read by the simulation):
- *Paste*: Platform reads the clipboard on Ctrl+V's `WM_CHAR` (0x16) and pushes the characters into the character queue (capacity 264, so one paste is at most 256 characters; `CaptureSnapshot` writes the first 8 per tick and carries the rest over), so a paste travels as ordinary typing through `InputSnapshot` into the `.rep`. The clipboard is read only when **both** `Input::TextInputActive()` (an InputField was editing at the end of the previous frame; `EngineLoop` sets it at the start of the frame from `uiinput::AnyEditing`) and `IEngineApp::GameOwnsKeyboard()` (the editor returns `!ImGui::GetIO().WantTextInput`) hold. Without this gate a game with no input field would copy the clipboard into the `.rep` and the network by pressing Ctrl+V.
- *Copy / cut*: the simulation hands the selected UTF-8 out through `TickEvents::clipboardOut` → `EngineContext::uiClipboardOut`, and `EngineLoop` writes it at the end of the frame. It is **not written** in verification, network, client and screenshot runs, when `GameOwnsKeyboard()` is false, and during a re-simulation (the output of a re-sim tick is discarded). A password field neither copies nor cuts.
- *IME*: Platform handles `WM_IME_STARTCOMPOSITION / COMPOSITION / ENDCOMPOSITION` and keeps the uncommitted UTF-16 string; the renderer shows it **display-only**, underlined at the caret (it never enters `text`, so nothing about it is hashed). A committed character arrives through the ordinary `WM_CHAR` path. The IME is enabled only while `uiEditingAtFrameEnd || !GameOwnsKeyboard()` — outside editing it is detached so that game keys are not swallowed, and in the editor it stays on while an ImGui text field is active (`ImGuiSetGameOwnsIme` stops the ImGui bridge from competing while the game owns the IME; the Scene View board never shows a candidate window).
- *InputField font (review-1 #1, D28)*: the caret position comes from the simulation's text layout, the drawing uses the render-side advance source. With a font asset both use the same derived table. With font 0 the simulation uses `ActiveFontMetrics()` and the renderer draws real glyphs when the default font has no table, so the click position drifts from the glyphs. The creation paths therefore assign a font asset: the `--ui-demo` fields use the test font, and Create > UI > Input Field uses the first font asset of the project in ascending normalised-path order (`AssetDatabase::FirstGuidOfType`; 0 when there is none). A font-0 field drawn in the mismatching configuration logs one WARN per element per session and shows a yellow note in the Inspector (`uitext::InputFieldAdvanceMismatch`, shared); the simulation is unchanged.
- *Known limits*: (R10) an InputField whose Text / Placeholder `UITextStyle.font` is 0 still drifts in the mismatching configuration (default font without a table, drawn from a TTF); the fix is to assign a font asset. (R9, behaviour from before M111) in the editor the game still receives key edges (Ctrl+A, Delete, arrows) while an ImGui field has focus, so an editing InputField in the Game View can be rewritten; there is no API for a game to ask for the IME without an InputField; the IME is enabled for every `contentType` (like uGUI), so an integer field drops committed full-width characters by its acceptance rule; no per-clause highlight.

**Events and ABI v38.** `UIEvents` (up to 4 bindings: `event` OnClick / OnValueChanged / OnSubmit / OnEndEdit, `target` EntityRef (0 = itself), `message` String64, `value` int32) is fired in the same gate as `uiwidgets::Update` (`simulateScripts`) and queued into the existing `SendScriptMessage` queue as `(from = the UI element, target, MyeNameHash(message), value)`; delivery is the same-tick point after the script Update (C++ before C#), capped by the same queue limit. Order inside one tick: clicked → changed → submitted → endEdited, bindings in slot order within an element. `UI_MESSAGES(T, "A", "B")` declares the names a script accepts (`MyeScriptDesc.messageNameCount / messageNames`, rebound on hot reload like `kernelNames`); it feeds the Inspector's candidates only — **delivery never depends on it**. The "no receiver" WARN (once per element, editor only, never in `HeadlessSim`) is suppressed only when the target carries a C# script (its `OnMessage` is invisible). ABI v38 appends three slots after `WasCameraFxPassDrawn` (209 → 212): `GetInputText(engine, id, buf, cap)` (returns the real byte length, -1 and an empty buffer for a non-InputField), `SetInputText(engine, id, utf8)` (honours `characterLimit`, caret to the end, no `OnValueChanged`, 0 on failure) and `UIEditingInput(engine)` (the lowest-index editing field, or a null id). The C# lane gets wrappers for Get and `UIEditingInput` only; `SetInputText` writes hashed state and stays closed to NoHash lanes (§6.12). `check_rules.ps1` carries `38 = 212`; `Interop.cs` mirrors the table by position; an old v37 `GameLogic.dll` is refused, so external projects need *Rebuild Scripts*.

**Verification.** Self tests (the `ui` suite: layout and widgets, Rect Tool geometry, text layout, InputField, UIEvents), `tools\shot_verify.bat` (33 goldens: `ui_text` (`--ui-text-demo`, 960×540) was added and `ui_widgets` (`--ui-demo`) was extended with the input fields and the wired button), and `tools\replay_verify.bat` (the `ui` pair now types into the name field and clicks the wired button; the handler's registered fields are hashed, so a Debug / Release difference in delivery shows up). `ui_text` is also shot on CI (WARP); if a runner differs, set `MYE_SHOT_SKIP_UI_TEXT=1` to move it to local-only (`ui_widgets` is already local-only through `MYE_SHOT_SKIP_UI_WIDGETS`). IME and the clipboard against the real OS cannot be automated; the manual items are in [docs/test_checklists.md](docs/test_checklists.md) ("M111").

## 7. Particle System Specification

### 7.1 Requirements

- Provide **both GPU and CPU implementations**, switchable at runtime through the editor GUI
- Both implementations must interpret the same emitter-definition data

### 7.2 Structure

```
ParticleEmitterComponent (data stored in ECS)
  └─ EmitterDesc (shared definition data)
       ├─ Emission: rate, bursts, shape (point/sphere/cone/box)
       ├─ Initial values: lifetime, velocity, size, color, rotation (all specified as ranges)
       ├─ Over-lifetime changes: size/color/velocity curves (keyframe arrays)
       ├─ Forces: gravity, constant wind, simple turbulence
       └─ Rendering: texture, blend mode, soft-particle option, lighting mode (M63d)

IParticleBackend (switchable interface)
  ├─ CpuParticleBackend: SoA batch update using SIMD (SSE/AVX) → dynamic vertex buffer
  └─ GpuParticleBackend: update using Compute Shader → structured buffer + instanced rendering
```

### 7.3 Backend Specifications

| Item | CPU Implementation | GPU Implementation |
|---|---|---|
| Update | SoA layout + SIMD | Compute Shader (`Dispatch`) |
| Random numbers | Engine-provided deterministic RNG, as defined in Chapter 11 | Pre-generate a seed array and supply it through a buffer. Do not generate random numbers on the GPU, to preserve determinism |
| Alive-particle management | swap-and-pop | **Both**: a dead list (append / consume) hands out slots and an alive list A/B ping-pong compacts the survivors (`GpuParticleBackend.h`) |
| Initial maximum count | 100,000 per emitter (`ParticleEmitterComponent::maxParticles` default) | GPU pool capacity is `maxParticles` clamped to [1,024, 1,000,000] (`GpuEmitterCapacityFor`) |
| Sorting for blended draw order | CPU sorting (`std::sort`) | Bitonic sort on the GPU (M42追補). Both back ends use the same key on every emitter except distortion: view-space z descending, ties by ascending index |

### 7.4 Switching Behavior

- Select the backend using radio buttons in the editor’s Particle Settings window. The selection is saved as a project setting
- `--particle-backend <cpu|gpu>` and `--particle-compare` (M57追補) force the choice from the command line for a single run. They take precedence over the project setting and are **deliberately not written back**, so a screenshot run cannot silently change what the editor opens with next time. An unrecognised value is rejected rather than defaulting, because a silent fallback to CPU would quietly turn a "GPU" golden into a CPU one. Before these existed the GPU backend was reachable only from the editor GUI, which is why its draw path had no pixel coverage at all
- On switching, **discard all living particles and restart the emitter**
  - **Decided: not supported.** Carrying living particles across a switch would need a GPU-to-CPU readback, which ADR-008 forbids outright. The emitter restarts instead, and because both back ends draw from the same deterministic RNG stream the restarted run is reproducible
- Provide a comparison mode that runs the same emitter on both backends in parallel, displays them side by side, and shows update time in milliseconds. This will serve as a portfolio showcase feature

### 7.5 Consistency

- Both backends should produce **logically equivalent results** from the same seed and input. Floating-point rounding differences are acceptable within a formally defined tolerance
- **Draw order (M42追補)**: every emitter except distortion (`blendMode == 2`) is drawn
  back-to-front, ordered by **view-space z descending with ties broken by ascending index**.
  The CPU backend sorts its SoA order with `std::sort`; the GPU backend runs a bitonic sorting
  network over the alive list (`particle_sort_*.cs.hlsl`, mirrored by `ParticleCurves.h`).
  Before this existed the GPU order came from the compaction pass' `IncrementCounter()`, which is
  neither view-dependent nor reproducible, and alpha emitters differed by 604 pixels on the fog
  showcase. **Additive emitters are sorted too, and this is not redundant**: additive blending is
  order-independent in exact arithmetic, but the blend unit rounds to the render target's precision
  once per quad, so the accumulated result *is* order-dependent at the bit level. Leaving additive
  unsorted left 8 pixels at `maxDiff=1` on the fog showcase's fire; sorting both back ends with the
  same key takes the whole showcase to a **0-pixel** difference. Distortion is excluded because the
  GPU backend does not draw it at all, so there is no order to agree with.
  **The residual tie-break domain differs**: the CPU breaks ties on the SoA index, the GPU on the
  pool slot. Two particles at exactly the same view-space depth may therefore still swap; every
  other ordering is identical.
- **Over-lifetime curves and prewarm (M42追補)**: colour/size **mid keys**, the `1/lifetime` that
  normalises `age`, and emitter **prewarm** are mirrored on the GPU backend, so none of them is an
  exception any more. Before this the GPU constant buffer had no slots for the mid keys at all and
  silently collapsed every gradient to a two-point `begin → end` lerp — including its alpha channel;
  the emit compute shader rebuilt `invLife` from the already-advanced `life`, shifting the age curve
  by up to one tick whenever `subframeEmission` was on; and prewarm was skipped entirely, so a
  prewarmed emitter was born empty on the GPU. `ParticleCurves.h`'s `EvalParticleColor` /
  `EvalParticleSizeScale` are the source of truth and `particle_render_gpu.hlsl` carries a
  comment-synchronised HLSL mirror of both — the mirror is **not** machine-checked, so change the two
  together. With every key disabled (`T` outside `(0,1)`) the mirror degrades bit-for-bit to the old
  two-point lerp, which is what keeps existing content byte-identical
- **Billboard transform (M63a / M63b)**: per-particle rotation and velocity stretch are applied by a
  single shared helper, `assets/shaders/particle_billboard.hlsli`, which both draw paths call
  (`particle_render.hlsl` for the CPU instances, `particle_render_gpu.hlsl` for the GPU pool), with
  `ParticleCurves.h` carrying the C++ mirror. The rotation angle is **derived in closed form**
  (`rot0 + rotVel * elapsed`) instead of being integrated, so neither the CPU SIMD path nor
  `particle_sim.cs.hlsl` is touched by it. Velocity stretch scales the billboard's **local X axis**
  and aims it by *adding* the velocity's screen-space angle to that same rotation, which is why one
  angle slot is enough: the CPU folds the three velocity components into the two scalars
  (`rot`, `stretch`) it already sends, so `ParticleInstance` stays 48 bytes. The stretch factor comes
  from the **screen-projected** speed, not the 3-D speed — a particle flying straight at the camera
  would otherwise get a long streak whose direction comes from `atan2` of two near-zero components
  and spins randomly every frame. In local simulation space both back ends rotate the velocity by the
  emitter's world matrix first, exactly as they already do for the position. Both transforms are
  gated, and with rotation and stretch off the vertex shader passes the corner through untouched —
  that gate is what keeps existing content bit-identical, since `rot = 0, stretch = 1` would still
  round through `x * 1` and `cos(0)`. Pool-level frustum culling widens its bounds by `stretchMax`
  **only** once stretching is on; applying the 4.0 default unconditionally would pull previously
  culled pools back into view. Distortion particles (`blendMode == 2`) take no part in either
  transform — see the M42d exception below
- **Flipbook playback (M63c)**: the atlas frame is a **continuous position** (integer part selects
  the tile, fraction blends into the next one) produced by `ParticleFlipFrameAt`, whose HLSL mirror
  lives beside the billboard helpers in `particle_billboard.hlsli` together with the tile-UV split
  (`ParticleFlipTileUV` / `SampleFlipTile`) that both pixel shaders had been carrying by hand since
  M42c. Three fields drive it: `flipFps` (> 0 advances at a fixed rate, so two particles with
  different lifetimes show the same frame at the same elapsed time — the old `age * flipCycles *
  tiles` form could not), `flipRandomStart` (adds `flipU * tiles`, a **phase** and not a rate, which
  is what stops every particle spawned on the same tick from showing the same frame), and `flipBlend`
  (samples the neighbouring tile and lerps by the fraction). The blend target **wraps to the first
  tile**, the same rule the non-blended path already had through `frame % tiles`, so turning
  interpolation on or off never changes which frames are shown. Where the position is computed is the
  one asymmetry between the back ends: the CPU folds it into `ParticleInstance.flipFrame` in the
  fill loop (it has no room for a per-particle phase otherwise), while the GPU vertex shader builds
  it from the pool's `flipU`. With all three fields off the pixel shader ignores that value entirely
  and re-evaluates the legacy expression itself — **the gate, not the arithmetic, is what keeps
  existing content bit-identical**, because a value that came through the rasterizer's interpolation
  is not the same value the CPU held. Measured: the showcase's CPU and GPU shots differ by the same
  221 pixels as before this feature, all of them in M63a's rotation region
- **Lighting (M63d)**: particles were completely unlit through M63c — no particle shader referenced
  a light, a shadow map or an IBL probe, so a smoke plume looked identical standing next to a lamp
  and standing inside a box's shadow. `lightingMode` opens two paths that share one helper,
  `assets/shaders/particle_light.hlsli`: **1 = per particle**, where the vertex shader evaluates the
  lighting once at the particle's centre with the billboard's camera-facing normal and folds the
  result into the interpolated colour, and **2 = per pixel**, where the pixel shader builds a
  *spherical* normal from the quad's UV (treating the billboard as a camera-facing sphere) and
  shades every pixel. Diffuse only, with a **wrap** term (`(n·l + wrap) / (1 + wrap)`, degrading
  to plain Lambert at `wrap = 0`) because smoke and dust transmit light and a hard terminator makes
  a billboard read as a flat card. The direct term reuses `common.hlsli`'s `LightSample` — extracted
  from `ApplyLighting`'s loop in this milestone and **verified bit-identical across all 17 golden
  shots** — so distance falloff and the squared spot cone cannot drift between meshes and particles.
  The sun's CSM shadow goes through the same `SampleShadowCSM` the surfaces use, which is what makes
  the shadow boundary line up between the ground and the smoke crossing it.
  Deliberately excluded: **specular and prefiltered IBL** (a billboard has neither roughness nor F0,
  so Cook-Torrance would be arithmetic without meaning — only the diffuse irradiance cube is
  sampled) and the **local-light shadow atlas** (a local light's shaft is already the froxel volume's
  job; the +1.5 KB of constant buffer buys hard local shadows on a smoke blob).
  There is **no double counting** with the fog: `ApplyFog` and the froxel volume carry the scattering
  and transmittance of the medium *between the camera and the particle*, while this is the particle's
  own albedo times its incident irradiance — a different quantity in a different place, which is why
  the insertion point is immediately after the colour is resolved and **before** the existing
  `fog → froxel → soft fade` chain, and why `FroxelCompositeParticle`'s "never add in-scatter to an
  additive blend" rule is untouched. The one side effect is that god rays are screen-space, so a
  brighter particle also makes a stronger shaft — amplification, not double counting.
  The light array lives in its own per-view constant buffer (`particlelight::ParticleLightCB`,
  1264 B, uploaded **once outside the emitter loop**) and deliberately *not* in `GpuParticleCB`,
  which is re-uploaded per emitter per tick. `particle_light.hlsli` is the one particle `.hlsli` that
  **does** declare registers — the CB and light-array layout would otherwise be hand-copied into two
  shaders — and the slot numbers differ between the two back ends (CPU `b1/t4/t5/s1`, GPU
  `b2/t5/t6/s1`, since the GPU shader has already spent `t3` and `t4`), so the includer passes them
  in as macros with no defaults; `check_rules.ps1` machine-checks all seven against the C++ constants.
  Measured on the showcase, which carries **both** modes under mirrored lamps and shadow casters so
  the two are an A/B of the mode alone: the lit regions are **pixel-identical between the two back
  ends**, and the whole-frame CPU/GPU difference stays confined to M63a's rotation region and M42e's
  collision region
- **Known divergence (emission cap under saturation)**: the CPU backend clamps a tick's emission with
  `min(emit, maxParticles - alive)`, while the GPU backend clamps with `ClampGpuEmitCount(emit, capacity)`
  because it never reads the alive count back (see ADR-008). Once a pool saturates, the CPU stops
  drawing from its PCG32 stream while the GPU keeps drawing and discards the surplus in the emit
  shader's dead-list guard, so the two streams — and therefore the two particle sets — diverge
  permanently from that tick on. Closing this would require a GPU→CPU readback, which the
  determinism design forbids. It cannot affect the world hash (the GPU pool is excluded), only the picture
- **Exception (M42e / M63e)**: depth-buffer collision (`ParticleEmitter.depthCollision`) is a
  **GPU-backend-only visual effect**; the CPU backend does not implement it and particles pass
  through geometry. This does not violate determinism: the GPU particle pool is not part of the
  world hash and is never read back to the CPU. M63e made the contact itself usable rather than
  merely detectable: the surface normal is rebuilt from **five taps**, choosing per axis the
  neighbour with the smaller depth delta, because the old fixed `+1/+1` pair straddles a silhouette
  and returns a normal tilted along the view direction. That choice is the one rule here a golden
  shot cannot guard, and it is mirrored as a pure function (`ParticlePickPlusTap`) covered by the
  self-test instead: measured, reverting the shader to two taps moved **43 pixels** with one
  silhouette block in the showcase's landing zone and **zero** with a slightly smaller one, because
  it only shows when a particle happens to sit on the boundary pixel at the captured frame.
  `collisionFriction` damps the tangential
  component (`ReflectWithFriction`, mirrored in `ParticleCurves.h`, which **early-returns into the
  plain reflection at `friction <= 0`** — algebraically the same expression, but not the same
  sequence of float operations, and the golden shot is what pays for the difference); and
  `collisionLifeLoss` subtracts a fraction of the original lifetime per contact, with `1.0` meaning
  kill-on-collide, collected by the dead-list branch that was already a few lines below.
  `collisionFloor` adds an **analytic ground plane** evaluated after the depth block and gated
  independently of it: it is the only contact that still works off-screen, behind the camera and
  against sky pixels — and it is a **proxy, not a substitute**, since a horizontal plane cannot
  stand in for arbitrary geometry. Like depth collision it is disabled in local simulation space,
  where comparing a local-space Y against a world floor height is meaningless. The `GpuAliveEstimator`
  now over-estimates when particles die early on contact; that is the safe direction, because an
  over-estimate only *delays* `StepGpuIdleSkip` (an early skip is the one failure that matters) and
  the death buckets still mature on their scheduled tick, so nothing leaks
- **Not implemented — collision events for scripts**: reporting a GPU-side particle collision back to
  gameplay would require a GPU→CPU readback, which ADR-008 forbids outright. Even if it were allowed,
  the signal would arrive one to three frames late and a script callback **writes world state, which
  is hashed** — a GPU-produced, latency-variable, driver-dependent value would flow into the world
  hash, replays would stop reproducing, and merely switching back ends would split the world. That is
  strictly worse than today's silence. The coherent version of this feature is a different one:
  testing *gameplay* particles against the CPU physics broadphase, on the CPU, inside the tick
- **Exception (M42d)**: distortion particles (`blendMode == 2`) are **CPU-backend-only**; the GPU backend skips drawing them entirely. They emit no colour, so they are outside the alpha-parity contract

---

## 8. Hot-Reloading Specification

As a shared foundation for all hot-reload targets, the Core layer provides **file monitoring through directory watching and change detection**. Detection occurs on a worker thread, while application occurs during Phase 2 of the main loop defined in Section 5.3.

### 8.1 Shaders

- Monitored path: `assets/shaders/*.hlsl`
- Detect an update → recompile in the background → replace the shader only if compilation succeeds
- **If compilation fails, retain the previous shader** and display the error in the Console window without stopping the engine
- When an included file changes, recompile every dependent shader using a maintained dependency graph

### 8.2 Assets (Textures / Models)

- Monitored paths: `assets/textures/`, `assets/models/`
- Detect an update → load the new resource → replace the object referenced by its AssetID handle
- References must access assets only through AssetID. Retaining raw pointers is prohibited so replacement remains transparent

### 8.3 Parameters / Scene Data

- Monitor scene files, prefabs, and project settings, all stored as **JSON** (`.scene.json` / `.actor.json` / `project_settings.json`). A custom binary format was rejected: JSON diffs in review and merges in source control (§14), and the per-entity `fileId` already gives the stable identity a binary format would have provided
- Detect edits made in an external editor and apply the differences to the running scene
- **Outside changes to the open scene can be held (M104n).** `ReloadHub::SetSceneApplyGate` takes a callback (true = apply now, false = hold) that is asked at the phase-2 safe point, never inside a sim tick; with no callback the change is applied as before (`Runtime.exe` / `Server.exe` set none). The Editor holds the change while the scene has unsaved edits, while playing, and during actor edit mode. A held change is a single entry per scene (`PendingScenePath`); applying it reads the current disk content, not the content at hold time. While it is held the live scene and the file differ, and the Editor shows a confirm (Load / Keep my edits) once the scene is editable; if it is not unsaved at that point it is applied without asking. Keep drops the entry, and the next save overwrites the file. Saving, switching or closing the scene also drops it. The batch path (`BeginBatch` / `EndBatch`, used by git operations) never asks the gate: its caller has already blocked unsaved scenes, play and actor edit
- Inspector changes are applied immediately and are treated as normal editing rather than hot reloading
- **Loading is lossless (M70a).** A component whose type is not in the registry is parked on the scene as raw JSON (`Scene::unknownComps_`, keyed by `fileId`) and written back verbatim on save, rather than being dropped. Before M70a, loading discarded it and saving rebuilt `components` from the live archetype alone, so opening a scene whose types could not be resolved and pressing Ctrl+S **deleted the data on disk** - and not only for schema types: the engine keeps running when `GameLogic.dll` fails to load, so the same save wiped every C++ script component. The side table sits outside the ECS, is excluded from the world hash, and is deliberately **not** part of `SimSnapshot` (it never changes during a tick). A type that becomes registered later loses to the live archetype, so nothing is written twice. `Scene::kDocVersion` stays 3: a document with no unknown components is byte-identical to before

### 8.4 C++ Code (GameLogic.dll) — Core Engine Feature

**Procedure:**

```
1. Detect build completion by monitoring the DLL timestamp
2. Begin applying the update at a frame boundary during Phase 2
3. Invalidate the old DLL function table
4. Copy the new DLL under a unique name and load it as GameLogic_{counter}.dll
   Also copy the PDB under the same name to avoid debugger file locks and preserve breakpoints
5. Compare REGISTER_SCRIPT metadata and rebind the function table
6. Unload the old DLL
```

**State Preservation:**

- Script state is already stored in the engine-side ECS, as described in Section 5.2, so **backup and restoration are generally unnecessary**
- If the script’s field layout changes through additions, removals, or type changes, compare old and new reflection metadata. Preserve only fields whose names and types match, and initialize new fields to their default values

**DLL Boundary Rules:**

- Only C-style function tables declared with `extern "C"` may cross the DLL boundary. C++ class vtables, STL types, and exceptions must not cross the boundary
- Memory allocation and deallocation must always use the engine-side allocator and must not depend on the DLL-side CRT heap

**Explicit Limitations:**

- Only logic is reloadable. Values of unregistered global and static variables are not guaranteed to persist; project rules prohibit their use

---

## 9. Editor GUI Specification (ImGui)

### 9.0 Startup splash (interactive `--project` launch)

When `Editor.exe` is started with `--project <dir>` and no automation flags (`--selftest`,
`--frames`, `--screenshot`, replay/net/probe flags, etc.), a **separate borderless splash window**
(Direct2D on a dedicated thread) is shown while the main window is created hidden. `EngineLoop`
reports `StartupStage` values through `EngineConfig::startupObserver` and logs
`[startup] <stage> <ms>` for each phase. The main window is shown after the first successful
`Present`, then the splash closes. Optional branding: `<project>/assets/editor/splash.png`
(replaces the default Möbius-strip wireframe in the center). Layout coordinates are fixed at 640×360 DIP; the
borderless window’s client size scales with the primary monitor’s effective DPI and is clamped to the monitor
work area, with matching Direct2D render-target DPI so the full footer and progress bar stay visible on high-DPI
displays. Hub / CI / headless paths are unchanged.

| Window | Functionality |
|---|---|
| Hierarchy | Display the scene’s GameObject tree; select objects; modify parent-child relationships; create and delete objects |
| Inspector | Display and edit components on the selected GameObject; generated automatically through reflection |
| Scene View | Render the scene and provide translation, rotation, and scale gizmos (ImGuizmo, with configurable translate / rotate / scale snapping). Camera authoring: the **selected** camera draws a frustum wire (aspect fixed at 16:9, far clipped for legibility by a toolbar slider) and a small preview of what it sees in the bottom-right corner; the Camera component has a **Pilot** button that redirects the scene view's fly controls (RMB look + WASDQE / wheel dolly / MMB pan) to that camera entity while the viewpoint stays put. Piloting rotates the pose as a quaternion delta — yaw about world up, pitch about the camera's own right axis — so an authored roll survives; decomposing to yaw/pitch would silently flatten it (`CameraPilotSelfTest`) |
| Game View | Display the game camera view |
| Console | Display logs, shader compilation errors, and hot-reload notifications |
| Profiler | A fixed header (frame time split into CPU / GPU / present / other, pause, averaging window, filter) over tabs: Overview (stacked per-frame graph of the wall-clock phases, items over budget, the heaviest CPU scopes and GPU passes), CPU (scope tree with now / average / max / self / calls / budget, plus per-script and per-entity cost from `prof::ItemScope` when item timing is on), GPU (per-pass times reported by `RenderSystem::ReportGpuTimings`; passes that did not run are dimmed), Rendering (draw / culling / shadow / LOD counts, per view), Memory (allocations per frame by `prof::MemTag`, live bytes, and GPU memory from `gpumem`: tracked resources by kind, the largest ones, and the DXGI process total), Assets (recent loads with their time from `prof::AssetLoadScope`, async queue lengths), Jobs (per-worker busy time and the caller's wait from `JobSystem::GetTimingStats`), Systems (live per-feature values), Captures (frames slower than a threshold, kept whole; selecting one shows it in every tab). It reads only sealed frames from the 240-frame history in `prof` (`prof::History`), so the values in one view belong to the same frame; pausing stops the history itself. Script and entity timing is measured on the host side, so the script ABI is unchanged |
| Feel Monitor | View of game feel (§10.15): time effects, the playing feel table, the current camera / rumble / screen outputs and the input buffer; holds the per-user "mute camera shake in the editor" setting. Its **Tuning** section lists Inspector fields pinned with the field's right-click **Add to Feel Monitor** (numbers, bools and colors; per document, stored per user in `editor_settings.json` as `feelPins`) and edits them in place with the same widget, range and undo grouping as the Inspector |
| Particle Settings | **Switch particle backends between GPU and CPU**, launch comparison mode, and configure maximum particle counts |
| Asset Browser | List files under `assets/` and display reload status. Each entry also carries its git state as a badge (§14); a folder shows the heaviest state it contains |
| Source Control | Git for the project repository (§14), in three tabs — **Changes** (pair-aware working tree, stage / unstage / revert, commit message, "save and commit"; selecting a file opens the read-only **Diff** window. A **folder row is selectable too** — clicking it selects every changed row beneath it, so stage / unstage / discard act on a whole folder without picking files one by one, and ctrl+click on a fully selected folder removes it again. **Stage all / Unstage all** ignore the selection and move the entire list), **Branches** (list / create / switch, with the A/B/C reload stage decided before the checkout runs) and **History** (the last 100 commits). Conflicts take over the Changes list while a merge is in progress. Write operations are greyed out with the full list of reasons whenever the gate is closed (§14.3). When the feature cannot run at all, the window states which of the eight reasons applies (`NoProject` on a bare start, no `MyeCollab.dll`, protocol mismatch, no git, git < 2.11, not a repository, project root is not the repository top, service died) rather than collapsing them into one message |
| Build Settings | One-stop staged packaging (M51j): 1) script rebuild (C++ GameLogic + C# Roslyn, opt-out) → 2) asset cook warm-up → 3) package copy (Runtime.exe + GameLogic.dll + C# host + assets + `assets/boot_scene.json` naming the boot scene + **sealed cooked cache**, §10.2; scenes keep their own file names — the boot scene is no longer copied over `main.scene.json`, and a packaged Runtime resolves its start scene as project manifest → `boot_scene.json` → `scenes/main.scene.json`. The boot scene defaults to the project manifest's `bootScene`) → 4) batch DDS texture cook (opt-in) → 5) zip (opt-in). Child processes (script build / `tar.exe`) are polled per frame so the UI stays live; each stage reports OK/NG in a list. The same pipeline runs from the CLI for CI: `Editor.exe --package <dir> [--package-dds] [--package-zip]` |

- Provide Play / Pause / Step controls. **Editing during Play mode is discarded, as in Unity**: `PlayModeController` snapshots the scene to JSON on Play and restores it on Stop. The persistent store and pause state are snapshotted separately, because otherwise values written during Play leak into the editing state after Stop. **Play starts a fresh simulation session, like a Runtime launch**: the toolbar sets `EngineContext::simSessionResetRequested`, and at the next frame head (before the first Play tick) `EngineLoop` drops the engine-side carry state through `ResetSimCarryState` — the same function a script `LoadScene` uses (previous-tick contact pairs, particles, acoustics, AI / nav / BT, …) — and sets `tickIndex` back to 0. Without it `tickIndex` keeps counting through Edit mode, and contact pairs (keyed by entity index only) left from the previous Play suppress the first `OnTriggerEnter`. Ignored while recording, verifying or networked, where the tick sequence is the contract

#### 9.0.1 Start content of a project (`startContent`)

`project.mye.json` records how a project opens when it has no scene file yet. `CreateProject`
writes it from the chosen template; the Editor (`EditorApp::OnStart`) and the Runtime
(`PrepareStartScene`) share one decision, `ProjectUsesDemoContent`.

| `startContent` | Written by | Behavior |
|---|---|---|
| `"demo"` | the 3D Demo template | Registers the demo and showcase materials. Without a scene file the demo scene is built in code |
| `"empty"` | the Empty template | Registers no demo or showcase material. Without a scene file the project opens with `BuildEmptyStartScene`: a Main Camera and a Sun, nothing else |
| missing | projects created before this key | Treated as `"empty"` only when the scene to open does not exist **and** the demo ground texture (`assets/textures/test.png`, or its cooked `.dds`) is absent. Otherwise `"demo"` — a saved scene may reference the demo materials by name, so they stay registered. The manifest is never rewritten |

Launching without `--project` (the repository demo, tests) and any `--*-demo` showcase always use
the demo content. `formatVersion` stays 1: readers take every key with a default.

A project with no C++ script source (`<project>/src/GameLogic/Scripts/*.cpp`) has no
`cache/GameLogic.dll`, and that is its normal state: `LoadGameLogic` logs one info line. A missing
DLL is still an error when script sources exist, and when launching without a project.

### 9.1 Localization

The editor ships in **Japanese by default** and can be switched to English at runtime from
*View > Language*. See [ADR-010](docs/adr/ADR-010-editor-localization.md).

- Every UI string lives in `src/Engine/Core/Localization/LocalizationTable.inl`, one line per string. The
  `StrId` enum and both language tables are generated from that single file by the preprocessor,
  so a missing translation is a compile error rather than a runtime fallback
- Window and modal titles use the `"display###stable-id"` form. `ImHashStr` resets the hash at
  `###`, so the ImGui ID — and therefore `imgui.ini`, `DockBuilderDockWindow` and the saved
  layouts — stays identical across languages
- Inspector field labels come from `FieldDesc::displayName`, component labels from
  `EditorComponentCatalog`. The English `name` is a serialization key, a world-hash input and a
  DLL-reload migration key, and is never translated
- Only user-facing log messages are translated. Diagnostic logs and self-test output stay in
  English so they read alongside D3D debug-layer output and `HRESULT` values
- Rule 10 in §11.2 is enforced by `tools\check_rules.ps1`

### 9.2 AI Changes window (M104k)

*Window > AI Changes* shows what the AI Change Tracking service (`mye_track.exe`, [ADR-039](docs/adr/ADR-039-ai-change-tracking.md),
`docs/ai-change-tracking/`) recorded for the open project. It is closed by default, docks in the centre tab group when
the layout is rebuilt. Looking and reviewing (below) never write to the project; the restore buttons (below) write only after an explicit
confirmation.

- **Off by default.** Tracking runs only when `changeTrackingEnabled` is true in the project's editor settings **and** the
  editor was started interactively (`--selftest`, `--screenshot`, replay and other automated launches never connect to or
  start the service; the window then shows the switch disabled with one line saying why). The window's check box
  turns it on or off. Turning it **on** asks once: the first baseline scan copies the contents of the project's files into
  `.mye\ai_changes\blobs\` (the real total appears in the window once tracking runs); a background service keeps recording even
  after the editor closes. Turning it **off** only closes the editor's connection — the running service is not stopped.
- **Open-scene overlay (M104m).** While the window is open (or the Hierarchy highlight is on), the editor keeps a table of the structural changes
  (made by an AI or an unknown writer — not by the editor user or a restore) that apply to the open scene / prefab / actor file. The service
  folds them per entity (`scene_overlay`); the editor never re-derives the folding or the document id. The table is display-only: it adds no ECS
  component or event, never calls `EnsureFileId`, and toggling it cannot change `HashWorld`. The **Hierarchy** draws a small badge at the right of a row
  (green = added, blue = modified; a faint blue dot on a row whose descendants changed, e.g. a collapsed parent) in both the tree and the search view, with a
  tooltip naming up to three component / field names. A band at the top of this window has the highlight switch, the added / modified / removed counts,
  *Mark as seen up to here* (a display-only mark kept in `editor_settings.json`; it records nothing and is not a review) and *Show everything again*.
  The detail column lists the selected revision's structural changes (`scene_diff`; the three prefab kinds — the prefab file, the instance's source,
  an override — have distinct labels); clicking a row selects that entity in the open scene when the row belongs to the open scene and the entity exists.
- **Field diff, Scene view boxes and colors (M104m2).** The **Inspector** puts a small dot at the right of a changed field's row (blue; hover shows the
  before / after values verbatim, clipped when long, and says so when the change is a prefab override) and at the right end of the component header
  (green = added, blue = modified). A C# component has no per-field hook, so it gets the header dot only, whose tooltip lists the changed field names with
  their before values. The **Scene view** overlays a wire box (the mesh AABB; a small sphere when there is no mesh) on each changed entity — green = added,
  blue = modified, red is reserved for conflicts, which nothing produces yet. Only visible entities are drawn, nearest first, at most 256 per frame; when more
  are visible the band here shows how many were left out. The band's gear opens the four colors (added / modified / removed / conflict) with *Reset to
  default*; they and the highlight switch are saved in `editor_settings.json`, and the Hierarchy badges, the Inspector dots, the boxes and the band's counts
  all read the same values. None of this touches the world: drawing never writes a component and never calls `EnsureFileId`.
- **Integrated-terminal origin (M106f).** A session row whose `hostTerminal` is set (the service stored the `MYE_TERMINAL_ID` the hook read from the environment, schema v4) shows
  "Integrated terminal" after its state; when the id's `<editor PID>-<start time>-` prefix is this editor's own (§9.4, `TerminalIdBelongsToEditor`) it reads
  "Integrated terminal (this editor)". The id is never parsed beyond that prefix, `source` stays `terminal`, and sessions recorded before v4 or outside the terminal show nothing extra.
- **State banner.** One sentence per connection state (off / no project / connecting / running / service not found / protocol
  version mismatch / another project's service / database unavailable / reconnecting). While running it also shows the
  baseline progress, tracked files, stored content (size and count), gaps in coverage, and whether watching fell back to one
  root.
- **Three columns.** Sessions (provider, start time, state, number of changes; plus *All changes* and *Without a session*),
  changes (path, kind, attribution, marks for `coalesced` / `gap` / `no_before` and `superseded`, time; lazily paged, filters
  for path / kind / attribution), and details (attribution with **every piece of evidence** and the candidate sessions, a
  one-line meaning for any `completeness` other than `complete`, the diff-mode reason, and the diff).
- **Unknown / Inferred are separate by default.** They get their own section in the change list; a check box mixes them into
  one list ([attribution-rules.md](docs/ai-change-tracking/attribution-rules.md) §8). The *Without a session* item asks the
  service for `attribution = [unknown, inferred]` (it does not pick them out of the rows already loaded).
- **Editor saves are not AI changes (M104k2).** While tracking is connected, every file the editor saves is reported to the
  service (`editor_saved`: path + SHA-256 of what is on disk right after the save, from one place,
  `EditorApp::NoteFileSaved`). When the service then observes the same content it marks the change `editor_user`
  (verified). Those changes (and restores) are kept out of both the AI section and the unknown / inferred section; a check
  box shows them in their own *Editor / restore changes* section. The list of save paths that report, and those that do not,
  is [editor-save-routes.md](docs/ai-change-tracking/editor-save-routes.md).
- **Diff view** (`src/Editor/Widgets/DiffView.h`, class `DiffViewer`): read-only, inline or side by side, old / new line numbers,
  hunk headers, `eolOnly` hunks marked as line-ending-only (no add / delete colours), a mark on lines whose ending changed
  (LF / CRLF / none), hunk selection for later milestones. It draws only the visible rows (`ImGuiListClipper`) and scans the text
  once when the input arrives. It does not depend on the tracking code. Lines longer than 4096 bytes are cut with an ellipsis.
- **Review (M104o).** Each AI / unknown change can be *Approved*, *Rejected*, marked *Needs review* or *Reopened*, as a whole, per hunk
  (select a hunk header in the diff), or per scene-change row (field / component / entity / whole change). Approving only records
  that you checked the change: it stages, commits and pushes nothing and writes no file, and rejecting does not remove the change
  (restoring is a separate operation). The service keeps an append-only record and computes the state: the newest record
  that covers a leaf (hunk / structural change / the revision itself) wins, not the widest scope; a revision, a file, an operation
  and a session show the aggregate (Pending / Approved / Rejected / Needs review / Partially approved / Partially rejected) and counts.
  Your own saves and restores are not reviewed. A session or several selected rows (Ctrl / Shift click) can be reviewed at once after one
  confirmation that shows the count. The screen changes only after the service answers (a failure or a time-out is shown, nothing is
  changed optimistically). Approved structural changes drop out of the Hierarchy / Inspector / Scene view highlight; rejected and needs-review
  ones stay. Only the Editor role may record a review (the MCP tools and hooks cannot). Spec: [ipc-contract.md](docs/ai-change-tracking/ipc-contract.md) §4.6,
  [db-schema.md](docs/ai-change-tracking/db-schema.md) §3.4.
- **Restore (M104p / p2 / q).** A change by an AI or an unknown writer can be put back: a whole file or selected hunks (the preview checks the current
  file against the recorded After and lists what would be written; the files are written only after a recovery journal holds a copy of each,
  and a failure rolls back), or, for the scene that is open, one field / component / entity / the whole revision (*Restore scene changes...*).
  A scene restore never writes a file: it changes the live scene in one Undo entry (Ctrl+Z puts it back), the scene becomes unsaved, and you save it.
  Values are compared by the field's own type (`1.0` equals `1`), not by their spelling, and nothing is applied if any item no longer matches.
  Restoring is blocked while playing, in a network session, while editing a mini scene, while the tracking service is not connected, and while an
  external change to the open scene is waiting for your decision. Scenes that are not open are restored with the file / hunk restore.
  Spec: [restore-safety.md](docs/ai-change-tracking/restore-safety.md) §3.3, §8.3.
- **Deleted-entity ghosts and the read-only Before (M104r).** An entity an AI or an unknown writer deleted from the open scene has no body any more, so
  the **Scene view** draws a *ghost* of it from the recorded Before JSON alone: a translucent copy of the mesh it used (only if that mesh is loaded right
  now — nothing is loaded for the ghost, and it shows today's mesh, not the one at the time of the deletion), a wire box when the mesh cannot be found or
  the entity draws something else (skinned mesh, sprite, particles, light, UI), and a small sphere when it has nothing to draw. The world matrix is composed
  from the recorded LocalTransform up the parent chain (parents deleted in the same change first, then the live parent's current matrix; when no parent
  can be found it is drawn at its local transform and the window says so). **No entity is created in the world**, no `fileId` is assigned, and `HashWorld`
  does not change; at most 64 ghosts are drawn per frame (nearest first, the band shows how many were left out and how many could not be shown because the
  record is missing, too large or unreadable). The band has a switch for the ghosts (saved in `editor_settings.json`), and nothing is drawn while the highlight
  is off or the tracking service is not connected. Clicking a ghost (when no live entity is under the cursor) or a *deleted entity* row in the list opens
  its recorded content — name, parent, components and field values — in this window, **read only** (no edit control exists, and the `Selection` is never
  changed); *Restore this entity...* from there opens the scene restore preview for that deletion. A change whose attribution is not confirmed
  (*unknown* or *inferred*) carries a small question-mark icon — beside the Hierarchy badge and above the Scene view box or ghost — and a confirmed
  one (*verified*, *claimed*) does not.
- **Before / After preview (M104s).** *View Before / After...* in the details of a scene change (`*.scene.json`) opens a window that loads the change's
  recorded **Before** and **After** (both are Blobs of the tracking service, read with `blob_get` in 512 KiB pieces) — or, instead of the After, **the file on disk
  now** — into **preview-only scenes** (at most two alive) and draws them into their own render targets: **Before**, **After**, **Overlay** (the After with a marker
  for every changed entity in the overlay colors; a deleted entity is marked at its Before position with a slash) and **Side by side** (two images, one shared camera:
  left-drag orbits, right / middle drag pans, the wheel zooms; the camera starts on the changed entities' bounds). It never touches the live scene, Undo, the
  selection, the hot-reload hub or any project file (no `.meta` is created), it does not appear in the Game view, screenshots or the runtime, and opening it during Play
  does not change the simulation. **Only the recorded content and the file on disk are compared; unsaved edits in the editor are not.** **Assets are drawn with their current
  content** (nothing is loaded for the preview; an asset that is not loaded now is not drawn) and the window says so; it also lists how many of the scene's referenced assets
  have a recorded change after this change (names of the first 8; "cannot be checked" when the history cannot be asked). **C# components are not loaded** (the count skipped is shown).
  A document over 32 MiB or 10000 entities, from a newer engine version, that is broken, or whose Blob is missing is reported per side without stopping the other side.
  Prefab and actor documents are not previewed. The window's render targets are the only raw D3D use (`ScenePreviewWindow.cpp`, on the rule 16 allow list); a device loss
  releases them and the next draw re-creates them.
- **Prefab propagation (M104t).** When a prefab or actor file changes a field (or an entity's name / tag mask), the service records a `PrefabPropagation`
  row for every instance member in the scenes that reference that prefab and have **not** overridden the field (the instance's `overrides` list does not name it).
  The scene file on disk does not change, so these rows describe what the load / hot-reload propagation will do in memory; the before / after values are the
  prefab's, not the instance's live values. The rows belong to the prefab's change (the cause), they are not reviewable and not restorable. The Hierarchy shows
  such an entity with a **hollow ring** instead of the solid dot of a direct edit (and the Inspector does the same on the component heading and the field), the tooltip
  names the cause prefab, and in the details list *Go to the cause* selects the prefab-side row; *Restore...* on a propagated row only explains that the prefab's own
  change is the one to restore. Limits (shown as a summary row, not hidden): scenes that are unreadable or beyond the read limits, instances saved without an
  `overrides` list, nested prefabs beyond the instance roots written in the scene.
- The window asks the model for only the parts it shows (`ChangeModel::SetInterest`); while it is closed nothing is fetched.
- *Open file* uses the existing external-editor path (`externalEditorCmd`) at the first line of the selected hunk; *Show in Explorer*
  opens the folder.

### 9.3 Browser window (M105)

*Window > Browser* hosts a browser that is **already installed** (Chrome, Edge, Brave, Vivaldi, Opera GX, Firefox, ...) inside a dockable panel, so the
user's own profile, extensions, logins and IME work as usual ([ADR-040](docs/adr/ADR-040-embedded-browser.md)). The browser is an ordinary separate
process; the editor makes its top-level window a child of the editor's main window (`SetParent`) and keeps it on the panel's content rectangle.
It is closed by default and an Editor-layer feature only (`src/Editor/Tools/Browser/`, `src/Editor/Windows/Project/BrowserWindow.*`; `check_rules` rule 20).
Runtime / GameLogic / Server never see it and the simulation, replay and `SimSnapshot` are untouched.

- **Choosing and starting.** The combo lists the installed browsers found under `StartMenuInternet` (HKCU, HKLM, HKLM\WOW6432Node; de-duplicated by exe path, `iexplore.exe`
  excluded, the default browser marked) plus *Other (choose exe)...*. Detection runs when the panel opens and on *Re-detect*, never per frame.
  *Launch* starts the browser in a new window with the normal profile (`--new-window` [+ start URL] for Chromium-family, `-new-window` for Firefox-family) and
  finds the new window by diffing the top-level windows before and after the launch (the exe of the window's process must have the registered exe's file name
  under the registered exe's directory — for *Other* any file name under that directory, so launcher-type exes such as portable builds work; 15 s limit).
  Closing the panel while it is still waiting only cancels the wait; the browser window that appears later stays an ordinary window. Nothing is ever started automatically, and automated launches (`--selftest`, `--screenshot`, replay) never start a browser.
- **Attach existing window...** (from Idle / Closed / Lost / TimedOut / Failed) lists the selected browser's current windows as "title (PID)" — enumerated only when the
  button is pressed — and embeds the chosen one. It is the way out when the automatic search times out (for example a single-instance window such as Chrome's
  profile picker swallows `--new-window`).
- **Following the dock.** The child follows moving, resizing, tab switching (hidden while the tab is not selected), minimizing and floating. Because a child HWND is always drawn above
  everything ImGui draws, the child is **hidden while anything overlaps it**: menus, popups, combos, context menus, floating windows over the panel, a modal,
  or an ImGui window / docking drag in progress (toast notifications are ignored). A frame and one line mark the hidden panel.
  If the browser resizes itself (full screen, maximize) the editor puts it back, at most 10 times per second.
- **Focus.** Clicking the browser gives it the keyboard: editor shortcuts do not work while it has focus. A mouse press anywhere else in the editor window takes the focus back
  (only when the browser had it), and hiding the child also returns it.
- **Detach / Close / × / exit.** *Detach*, the panel's × and a normal editor exit return the window to an ordinary top-level window with its original style at its current screen position, moved (and if needed shrunk) into the work area of the monitor it lands on (tabs are kept).
  *Close* posts `WM_CLOSE` to the browser. After a crash of the editor the child window dies with it (tabs lost) — nothing on the editor side can prevent that.
- **Failures never stop the editor.** One result line is shown with the *Launch* / *Attach existing window...* buttons: the browser window was closed (Closed), the browser exited (Lost: window gone and the process
  exited with a non-zero code), no window was found in time (TimedOut), or it could not be embedded (Failed: DPI awareness differs, `SetParent` refused — for example a permission
  difference — or the browser took the window back out; the window is then left as an ordinary window). While the browser does not respond the toolbar shows *Not responding*, the
  editor stops touching the window (no repositioning, *Detach* disabled), and an editor exit in that state skips the detach and only logs it.
- **Settings** (`%LOCALAPPDATA%\MyEngine\editor_global.json`, written only when changed): `browserId` (the chosen browser's id, `"custom"` for *Other*), `browserCustomExe`, `browserStartUrl`.
- **Limits.** Only a browser with the editor's DPI awareness (Per-Monitor V2) and the editor's privilege level can be embedded. Browser full screen is not supported; new windows and tabs dragged out
  stay outside (use *Attach existing window...*). Parent and child share one input queue, so while the editor frame is long (synchronous scene load, shader compile) the browser's input also pauses.
  Opera GX is best effort (the browser may take its window back, which is detected and reported as Failed). Whether raw mouse input reaches the editor while the child has focus (Play-mode mouse look) is unverified.
- **Verification hooks.** `--browser-list`, `--browser-window` (open the panel, start nothing), `--browser-embed-probe <id>` (`dummy` / `dummy-hang` use the editor itself as a stand-in window; the dummy exits by itself after 120 s),
  `--browser-dummy-window`; self tests `browserembed` (fast) and `browserembedproc` (full). The embedded browser is not in `--screenshot` output (child HWND); use a desktop capture.

### 9.4 Terminal window (M106)

*Window > Terminal* is a dockable window that runs a real shell (PowerShell, `git`, build tools, interactive CLIs such as the Claude Code CLI) inside the editor.
The child runs on a **ConPTY** pseudo console; the editor parses its VT output with **libvterm 0.3.3** (MIT, `external/libvterm/`, unmodified) and draws the cells itself with the ImGui draw list.
It is an Editor-layer feature only (`src/Editor/Tools/Terminal/`, `src/Editor/Windows/Project/TerminalWindow.*`; `check_rules` rule 21 forbids including `Editor/Tools/Terminal/` from `Engine` / `Runtime` / `GameLogic` / `Shared` / `Server`).
It names no D3D / DXGI type (ImGui draw list only, so the §6.3 allow list is unchanged) and never touches the simulation, replay or `SimSnapshot`. Full-screen editors such as vim are not a goal (the alternate screen is parsed, but nothing is promised).

- **Layers.** `TerminalScreen` (libvterm owner: cells, cursor, scrollback, modes, answers such as DA), `TerminalInput` (keys / paste to VT bytes), `TerminalShellResolve`, `TerminalEnvironment` (environment block rules) are Win32-free. `TerminalHost` is the one door to the child process; `TerminalConPtyHost.cpp` is the only file that includes `Windows.h`.
  `TerminalSession` joins one screen and one host. `TerminalLayout` holds the window's pure computations (cells to draw runs, selection to text, pixels to rows and columns, scroll, chord routing). `TerminalWindow` owns one session (one panel, one shell) and only wires ImGui to these.
- **Frame order.** `TerminalWindow::Pump` runs every frame **even when the window is closed or its tab is hidden** (it feeds at most 256 KB of the reader thread's queue to libvterm and writes the screen's answers back; without it the 4 MB queue fills and the child stalls). `OnImGui` runs only while the panel is drawn. The shell starts lazily when the panel is first drawn; closing the window keeps the session, and `EditorApp::OnShutdown` destroys it (the job object ends all descendants).
  libvterm and the screen are touched by the UI thread only; the reader thread only pushes bytes into the queue.
- **Shell.** The setting `terminalShell` (empty = auto-detect `pwsh.exe`, `powershell.exe`, `cmd.exe` in that order). A configured shell that is not found is an error shown in the panel (it never falls back to auto-detection). The working directory is the project root. *Restart* re-reads the settings.
- **Drawing.** Dark theme background, 16 / 256 / truecolor, bold (drawn twice, 1 px apart), underline, strike, reverse; a block cursor (filled when the panel has focus, outline otherwise; no blinking). Wide characters take two cells and are placed at the cell column; background rectangles of equal color are merged per row.
  The font is **Cascadia Mono → Consolas** (`C:\Windows\Fonts`, then `%LOCALAPPDATA%\Microsoft\Windows\Fonts` for Cascadia) loaded at runtime by `SetupEditorFonts` (`EditorMonospaceFont()` in `ImGuiTheme`, Renderer layer, no D3D type) with the same Japanese merge chain as the base font. With neither installed the default font is used and every cell is placed at its column individually.
- **Input.** While the window has focus: keys and text go to the shell, `io.WantTextInput` is raised so `EditorApp::HandleShortcuts` stays quiet (Ctrl+S, Delete, F ... do not reach the editor), and the window has `NoNavInputs` so ImGui navigation does not consume arrows / Tab / Enter. Control characters that ImGui queues as text are dropped (the key path sends them). Ctrl+C copies when a selection exists, otherwise sends ^C; Ctrl+Shift+C copies; Ctrl+V / Ctrl+Shift+V paste (bracketed paste when the child enabled DECSET 2004; CRLF / LF become CR). The pasted text is always sanitized by `SanitizeTerminalPaste`, whether or not bracketed paste is on: C0 controls except HT / CR (ESC included), DEL and UTF-8 C1 controls (U+0080-U+009F) are removed, so an `ESC[201~` in the text cannot close the paste early. Right click pastes, or opens a Copy / Paste menu when a selection exists. Shift+PageUp / PageDown scroll the history.
  **IME: only committed characters are sent**; the OS IME candidate window is placed at the cursor, there is no inline composition. Alt+letter is built from the key (the Win32 backend does not queue `WM_SYSCHAR`).
- **Selection and history.** Left drag selects in reading order (not a rectangle) and copies as UTF-8 (trailing blanks dropped, LF between rows). The wheel scrolls the scrollback (3 lines per notch) on the main screen; **the view follows new output only while it is at the bottom**; while history is being read it stays on the same text (`FollowTerminalViewOnOutput` shifts the offset by the lines pushed into the scrollback, so a spinner redraw does not move it), and typing or pasting returns it to the bottom. Scrollback lines come from the setting `terminalScrollback` (clamped 100..100000) and change only for a shell started afterwards; *Clear scrollback* only discards the editor's copy (CSI 3 J on its own screen, nothing is sent to the child).
- **Environment (M106e, [ADR-041](docs/adr/ADR-041-integrated-terminal.md)).** The child gets the editor's environment, plus the **Visual Studio developer environment**, plus the engine's variables (`BuildTerminalLaunchEnvironment`, then `BuildTerminalEnvironment` for the sorted block).
  The Visual Studio part is read **once per editor run on a worker thread** (`TerminalVsEnvLoader`): vswhere (`FindLatestVsInstallPath`, shared with `VisualStudioLauncher`) finds the install, `cmd /s /c "chcp 65001>nul && "<VsDevCmd.bat>" -arch=x64 -no_logo && echo <marker> && set"` runs hidden inside a kill-on-close job, the output after the marker is parsed (`ParseTerminalSetOutput`) and only the variables that differ from the editor's own environment are kept.
  **The shell start waits for it** (the panel shows a loading line and the toolbar *VS environment:* shows Loading / Loaded / Not available / Off); after 30 s, or when Visual Studio is missing or the script fails, the shell starts with the plain environment and a warning line. A decided result (including a failure) is not retried until the editor restarts.
  Engine variables: `MYE_PROJECT_ROOT`, `MYE_TERMINAL_ID` = `<editor PID>-<editor start, UNIX seconds>-<serial of shell starts>`, `TERM_PROGRAM=MyEngine`, `COLORTERM=truecolor` (only when the parent has none) and `<project root>\tools` in front of `PATH`. `MYE_*` and `TERM_PROGRAM` replace inherited values so a parent terminal's identity never leaks into the child. The AI change-tracking hook (`mye_track.exe hook`) forwards `MYE_TERMINAL_ID` as `hostTerminal` of `session_begin` (§9.2, schema v4), which is how a Claude Code session started in this terminal is told apart.
- **Resize.** columns x rows = panel size / cell size (minimum 20 x 5), applied to libvterm and `ResizePseudoConsole` only when it changes.
- **Failures never stop the editor.** No ConPTY (Windows before 10 1809: the three functions are resolved from kernel32 at run time), shell not found, start failure and child exit each show one status line (the exit line has the exit code and *Restart*); the rest of the editor is unaffected.
- **Settings** (`%LOCALAPPDATA%\MyEngine\editor_global.json`, written only when changed): `terminalShell`, `terminalFontSize` (default 14, 8..32), `terminalScrollback` (default 5000), `terminalLoadVsDevEnv` (default true; false skips the Visual Studio environment, applied from the next restart). A missing key takes the default (old files load unchanged).
- **Known limits.** (1) Environment variable names are sorted case-insensitively by ASCII folding only (`CompareTerminalEnvName`), so a block containing non-ASCII names may not be in the exact order the OS uses; Windows still accepts it, but the order is not guaranteed to match. (2) If creating the job object fails the child still runs and a warning is logged; after an abnormal editor exit descendants can then remain (with the job they end with the editor). (3) Pasting is a synchronous write: a very large paste into a child that does not read its input blocks the UI until the child reads. (4) Not supported: mouse reporting (DECSET 1000 family), OSC 8 link clicks, OSC 133, DECSET 2026 synchronized output (ignored by libvterm 0.3.3; flicker is reduced by feeding one frame's queue before drawing), italic and faint rendering, inline IME composition, a scrollbar. (5) When the scrollback is at its limit and drops its oldest line, an existing selection drifts up by one row per dropped line.
- **Verification hooks.** Self tests `terminalcore`, `terminalsession`, `terminalwindow` (fast; covers the pure functions behind the window, including the scroll-follow rule), `terminalvsenv` (fast; `set` parsing, environment diff, launch environment, the async loader with a fake fetch) and `terminalconpty` (full, runs `cmd /c echo` over a real ConPTY); `tools\check_rules.ps1` rule 21 and its self check `tools\check_rules_selftest.ps1`. Manual items are in the M106 section of [`docs/test_checklists.md`](docs/test_checklists.md).

### 9.5 Scene View UI editing (M111)

The Scene View can show and edit the in-game UI (editor only; Runtime never draws the board). Author-facing description: [docs/ui-authoring.md](docs/ui-authoring.md) §1.

- **Board.** The *UI* toggle (`EditorSettings::sceneViewShowUi`, default on) draws the default canvas as a board in the world XY plane: bottom-left is the origin, 1 canvas unit = 1 world unit, the aspect follows the last Game View render target (the reference resolution if the Game View never drew). `UIRenderer::Render` draws the UI into a board RT with the same arguments as the Game View (same World, same `UIInteractionState`), and `UiBoardPass` composites it into the Scene View colour target (premultiplied over, depth `LESS_EQUAL`, no depth write; the grid is under the board). The RT is 1× or 2× with hysteresis (above 1.5 px per canvas unit → 2×, below 1.3 → 1×, otherwise keep), long side ≤ 8192, mipmapped. The far plane is extended only for frames that draw a board. The outline is a thin white line; a world without any UI element draws nothing.
- **Selection.** Click picks the front-most UI element at the cursor (`uiinteract::HitTestAll`, compared against the mesh pick; icons win over both); repeated clicks within 4 px cycle backwards through the stack; Ctrl adds / removes; **F** frames the selected rect; W / E / R gizmos are suppressed for a screen-UI primary selection (`IsUiOnlyEntity` and a UI component). The selection outline is orange (2 px primary, 1 px others).
- **Rect Tool.** Shown for a UI primary selection regardless of the active tool. Move, 4 corners + 4 edges (Shift = keep the aspect, Alt = symmetric around the pivot), rotation outside a corner (Ctrl = 15°), pivot drag; all of it goes through the pure function `uilayout::RectToTransform` (round trip with `RectFromTransform` within 1e-3) and writes `RectTransform`; one drag = one Undo entry, Escape cancels. A layout-driven axis has no handle; an element whose position is driven (Layout Group child, Slider / Scrollbar / ScrollRect descendant) gets no handles and a dotted outline with the "driven by layout" tooltip.
- **Anchors.** Four triangles on the parent rect; dragging keeps the rect (Shift = the matching edge follows); each triangle can be grabbed separately and splits the anchor; snapping to the parent's 0 / 0.5 / 1, sibling anchors and the element's own edges within 6 px (Ctrl disables).
- **Anchor presets.** The Inspector's 4×4 picker keeps the resolved rect (resolved on the board's canvas, i.e. the Game View aspect); Shift also sets the pivot, Alt also sets the position. This is a behaviour change from M75 ([docs/dogfooding.md](docs/dogfooding.md) #21). *Set Native Size* is a button on kind-0 UIElements.
- **Navigation display.** `EditorSettings::uiNavVisualize` (default off; Inspector button and Scene View toolbar share it) draws one yellow arrow per focus transition, using `uiinteract::FindNextFocus` so it matches the simulation.
- **Game View resolution.** Free / ratios / fixed resolutions / user-defined entries, saved in `EditorSettings`. A fixed resolution creates the RT at that size and shows it scaled down (never up) with the aspect kept; the mouse maps through the display area, so hit positions agree with the picture.
- **CLI.** `--scene-view-ui` (Editor.exe) raises the Scene tab, switches to 2D and fits the default canvas; it combines with `--select` / `--screenshot`. `--ui-text-demo` (Editor.exe / Runtime.exe) loads the text showcase (`cache\ui_text_showcase.scene.json`); `--ui-demo` now also carries three InputFields and the wired button.
- **Hand check.** The 1× / 2× board RT hysteresis on zooming, the Rect Tool feel and the IME are manual items in [docs/test_checklists.md](docs/test_checklists.md).

---

## 10. Asset Pipeline

| Asset Type | Source Format | Runtime Format |
|---|---|---|
| Textures | png, tga, jpg, dds | Direct loading (stb / DDS); manual DDS cook in the Asset Browser (M39b). Batch DDS cook at packaging time (M51j, opt-in): images inside the package are cooked to `.dds` with their `.meta` import settings and the sources removed; `TextureLibrary::LoadFile` falls back to a same-stem `.dds` **only when the source image is missing**, under the same AssetID — development behavior is untouched |
| Models | fbx (ufbx), glTF/glb (cgltf) | Cooked binary cache `cache/cooked/*.mmdl` (M51b, §10.2); cold start parses and cooks |
| Audio | wav, ogg | wav decodes directly (near-memcpy); ogg decodes to a cooked PCM cache `cache/cooked/*.mpcm` (M51b) |
| Shaders | hlsl | Runtime compilation during development / precompiled for distribution |
| Scenes / Prefabs | Text format defined in Section 8.3 | Same as source |

- glTF is recommended because it avoids FBX SDK licensing and redistribution issues, while a custom parser can also demonstrate technical ability

### 10.1 Compose assets (`.actor.json`) — prefab 2.0

Implemented as an **extension of the M13 prefab**, not a parallel system; `.prefab.json` is read as
the subset with a single root, no parts and no override list. See
[ADR-011](docs/adr/ADR-011-compose-assets.md) for the reasoning and the v1 limits.

| Concept | Where it lives |
|---|---|
| Asset | `.actor.json` (`"actor": 1`) / `.prefab.json` (`"prefab": 1`), flat expanded subtree with local `fileId` |
| Identity | 64-bit path hash + `.meta` GUID (no UUIDs) |
| Placement | Expanded values **plus** a saved `"overrides"` key; non-overridden fields are refreshed from the base once at load |
| Structural overrides | `"+Component"` / `"-Component"` override keys (M50c). Scene document v3: a component missing without `-C` is re-added from the base at load. See [ADR-012](docs/adr/ADR-012-structural-overrides.md) |
| Part (socket) | `PartComponent { tag, joint, source }` on a child entity — no special syntax |
| Part lookup | `FindPart(root, "Hips/HandR")` / `FindPartsByTag(root, tag)` (ABI v9); attaching reuses `SetParent` |
| Part volumes | `PartBoundsComponent` (box/sphere) + `RaycastParts(root, tag, ray)` (ABI v10, M49); same function drives editor click-selection and the script lane |
| Bone following | `PartFollowSystem`, inserted after skinning and before physics/transform in the fixed tick |
| Schema components | `assets/schemas/*.component.schema.json` registered at startup, **after built-ins and before script types** |
| Generic field access | `GetComponentField` / `SetComponentField` by FNV-1a name hashes (ABI v11, M50d). Value copies only; the NoHash (C#) lane is blocked both ways for replay safety |
| Schema codegen | Generated from the runtime registry (no re-parse): `<project>/cache/Generated/SchemaComponents.gen.h` (layout mirror + typed accessors + `static_assert`s) and `assets/scripts/Generated/Schema.gen.cs` (constants + typed accessors). Name hashes are baked, TypeIds never are |
| Asset editing | Mini-scene edit mode: the asset is expanded into a private `Scene`; only `EditorApp::OnImGui`/`OnRenderViews`/`OnRenderViewsLate` swap `ctx.scene`, so the tick path is untouched |

### 10.2 Cooked asset cache (`cache/cooked/`, M51b)

Startup used to re-parse every FBX/glTF and re-decode every ogg on each launch. The cooked cache
persists the parse results so warm starts skip the parsers entirely.

| Concept | Decision |
|---|---|
| Files | `<project>/cache/cooked/<guid 16hex>.mmdl` (models) / `.mpcm` (ogg PCM). Legacy launch and distributed builds use `<exeDir>/cache/cooked/` — the branch is on `projectRoot`, never on `assetsRoot` |
| Blob contents | The raw bytes handed to the resource libraries (vertices / indices / materials / skins / clips, and texture sources). Float bit patterns are preserved; replaying registers content bit-identical to a fresh parse (`CookedCacheSelfTest` enforces this, `replay_verify` records cold and verifies warm) |
| Insertion point | `RegisterAssets` (the startup scan via `RegisterAssetLibraries`, shared by Editor/Runtime) and the ogg branch of `LoadAudioFile`. `ModelLoader::Load` (drag & drop placement) always parses fresh. wav files are not cooked — their decode is near-memcpy |
| Invalidation | Header `{magic, kCookVersion, guid, srcSize, srcMtime, srcContentHash, srcPathKey, deps}`. size+mtime match → valid; mtime mismatch → re-hash the source, and if the content is unchanged the header mtime self-heals; content change → recook. A moved source recooks, because the blob records external texture paths as resolved absolute paths (before M74a the sub-asset AssetIDs themselves derived from the normalized path, which was the main reason). Recorded external texture paths (`deps`) are existence-checked; texture *content* stays live because replay re-reads the files. **`kCookVersion` reached 3 in M74a** (it is **8** since M110; the later bumps are 4 = FBX inheritance-mode correction, 5 = M89p glTF STEP / CUBICSPLINE, 6 = mesh LOD, see the LOD row below, 7 = FBX skinned meshes linked to their skin so hulls / mesh colliders / modal maps use the bind pose, §"Compound colliders and convex hulls", 8 = M110 glTF normal / metallic-roughness textures, `Material` 64 → 72 bytes with `ormTex`), where sub-asset registration names changed from `"<normalized absolute path>#…"` to `"guid://<16hex>#…"` (§10.2.1) — the blob stores key strings verbatim and header validation never looks at them, so only the version can reject an old-format cache. Version 2 came from M67b, where `Material` grew 56 → 64 bytes (`reflectionClass` plus an explicit tail pad, because the `AssetID` alignment would otherwise round 60 → 64 with *implicit* padding and make the blob's bytes differ run to run). **Any change to a `Material` layout must bump it** — the blob `memcpy`s the struct, so an unbumped cache is read four bytes short and every field after it silently shifts. `ModelCook.cpp`'s `static_assert(sizeof(Material) == 72)` is the gate that makes the mistake a compile error rather than corrupt geometry |
| Textures | Embedded images are stored encoded and re-decoded on replay (so `.meta` import settings keep working); external files are re-loaded from the recorded resolved path |
| Mesh LOD (M90e, `kCookVersion` 6) | The blob starts with the model's LOD settings (`ModelLodSettings`, 28 bytes: level count, three target ratios, three screen-sizes) and each mesh carries its LOD1+ index list plus a level table. The settings live in the `.meta`, which the header check never looks at, so `ModelCook::TryReplayFromCache` compares the settings recorded in the blob with the current `.meta` and recooks on any difference — no manual cache deletion. A sealed cache does not compare. A model without `"lod"` in its `.meta` has no levels and its vertex / index bytes are identical to version 5. Details: §6.14 and ADR-029 |
| Escape hatch | `--no-cook-cache` (mirrors `--no-jobs` / `--no-sim-cache`): parse everything fresh, never read or write the cache |
| Startup texture decode | A cache hit still has to decode the external textures of every model. `RegisterAssetLibraries` wraps its scan in a `TextureLoadBatch`: `TextureLibrary::LoadFile` calls made inside the scope hand the image decode to the decode workers (`min(8, max(1, cores - 2))` threads) and return the AssetID at once, and leaving the outermost scope waits until every texture is published. The result is the same as the synchronous load (same AssetID, sRGB decision and mip generation; the sRGB hint is passed through `RequestLoadFileAsync(path, srgbHint)`). DDS files, files whose source image is missing (the sealed-bundle `.dds` fallback) and headless runs stay synchronous. Inside the scope a caller must not read the size or contents of a texture right after `LoadFile` — it is the shared 1x1 white placeholder until the scope ends. A corrupt image stays a white placeholder instead of returning a null id. One log line reports count, workers, wall time, total decode time and total GPU upload time |
| Sealed bundle (M51j) | A `.sealed` marker inside `cache/cooked/` (written only by Build Settings into the package) makes `ReadValidated` skip the pathKey / stat / content-hash / deps checks (magic / version / guid still apply). A relocated package always misses pathKey and mtime, and after the batch DDS cook its source images no longer exist, so replaying the sealed registrations avoids a full re-parse that could not even find its textures. When M51j introduced it, this was also the only thing keeping scene references intact — sub-asset AssetIDs derived from the packaging machine's absolute paths. Since M74a they derive from `.meta` GUIDs (§10.2.1), so the IDs no longer depend on sealing. External texture paths recorded in the blob are remapped onto the package's `assets/` root when missing (`ModelCook::Replay`). A sealed cache still checks the version, so **packages are rebuilt with the new exe** whenever `kCookVersion` moves — the exe and the cache are always shipped together, so this is a rebuild, not a migration |

#### 10.2.1 Sub-asset keys (M74a / M74b)

Meshes, materials, skinned models and embedded textures that come out of a model file are
registered under a name, and their AssetID is `HashStr(name)`. That AssetID is what scenes, prefabs
and actors store. See [ADR-019](docs/adr/ADR-019-guid-subasset-keys.md).

| Concept | Decision |
|---|---|
| Name format | `"guid://<16hex>#mesh3#part0"` (FBX), `#mesh%u#skin%u`, `#mat%u`, `#defaultmat`, `#tex:%u`; glTF uses `#mesh%zu#prim%zu`, `#mat%zd`, `#skin%zu`, `#img:…`. The 16hex is `assetkey::Resolve(NormalizePathKey(modelPath))` = the model's `.meta` GUID |
| Single producer | `assetkey::SubAssetKeyPrefix` (Core). Both loaders store it in `LoadContext::keyPrefix`; nothing else builds a prefix |
| Why not the path | Before M74a the prefix was the normalized **absolute** path. Two machines with different clone paths each saw only the models the other had not placed, with no log line (unresolved AssetIDs are skipped by the draw loop). A `.meta` GUID is committed with the model, so the ID is the same on every checkout and survives moving the model inside the project |
| Why not an assets-relative path | Moving a model would still change every ID, the loaders would need the root passed in, and files outside the root have no relative form |
| Fallback | A model without a `.meta`, or any load while no resolver is installed (`--selftest`), gets the legacy path-hash as its 16hex. Such IDs are checkout-dependent again, so `.meta` files for models must be committed |
| Reverse lookup | `ConvexCookSourcePath` parses the GUID with `assetkey::ParseSubAssetKey` and resolves the current path through `assetguid::ResolvePath`; unresolved means "build in place" |
| Migration | `Editor.exe --migrate-subasset-ids [--project DIR] [--legacy-root OLD]... [--dry-run]` scans and registers every model headlessly, rebuilds the legacy name for each current name under every legacy root (the current checkout is always included), and rewrites matching integers in `*.scene.json` / `*.prefab.json` / `*.actor.json` as text, so a diff touches only the ID digits. A legacy ID can only be recomputed if the absolute root that produced it is known, and a model that has since moved inside the project cannot be mapped |
| Versions | `kCookVersion` 3. The scene document, `.rep` and snapshot versions are unchanged: layouts did not change, and no committed replay or hash depends on these values |
| Tests | `SubAssetKeySelfTest`: the same model at two absolute paths registers identical names and IDs; without a `.meta` they diverge (control); convex source lookup; legacy recomputation for this and another checkout; text rewrite; end-to-end migration |

#### 10.2.2 Shader bytecode cache and prewarm

`ShaderManager` keeps the compiled bytecode of every program in `<project>/cache/shaders/`
(`<exeDir>/cache/shaders/` without a project — the same two-path rule as the cooked cache).
The bytecode is the compile result itself, so rendering is identical with and without the cache.

| Concept | Decision |
|---|---|
| Freshness | Content hashes, never mtime: the source, the compile configuration (entry points, targets, flags, compiler version) and every `#include` (requested name, resolved path and content). A mismatch recompiles and overwrites |
| Writes | `<file>.<pid>.tmp` then rename, so parallel processes never leave a half-written entry |
| Prewarm | `ShaderManager::PrewarmCache()` runs once, right after `SetCacheDir` and before the render paths load anything. It compiles the shaders that have **no cache file yet** on up to `min(16, cores)` threads (the calling thread included) and writes their cache entries; it registers no program. The later `Load` / `LoadCompute` / `LoadSurface` calls stay sequential on the main thread and hit the cache, so no call site depends on the prewarm |
| Prewarm candidates | `*.hlsl` directly under each shader root plus the project shader index, minus `.kernel` files and anything that already has a cache file. `ShaderManager::ClassifyForPrewarm` picks the kind: `.cs` = compute; `.surface`, or a source that includes `MyEngineSurface.hlsli` / `MyEngineSurfaceSprite.hlsli` (the same test `CompileSurfaceProgram` uses — `surface_error.hlsl` has no suffix), = surface; anything else = vertex + pixel. Entry points may live in an `#include`, so files are not filtered by their text; an include-only `.hlsl` simply fails to compile, silently |
| Prewarm logging | Compile **errors** are suppressed (a failed shader leaves no cache entry, so the real `Load` reports it once); compile **warnings** are still logged. One summary line reports candidates, compiled count, threads and time |
| Known limit | A cache file that exists but is stale (an edited shared `.hlsli`, an engine update) is not prewarmed; those shaders recompile one at a time in `Load`, as before. A `.hlsl` that never compiles (broken, or include-only) never gets a cache file, so it is tried again on every launch |
| Escape hatch | `--no-shader-cache`: compile on every launch; the prewarm does nothing |

### 10.3 Physics material assets (`.physmat.json`, M59a1/M59a2)

Material properties for the rigid-body solver, stored as assets (`PhysMatLibrary`, SI units).
Schema: `density` / `staticFriction` / `dynamicFriction` / `restitution` / `rollingResistance` /
`dragCoefficient` (static friction, rolling resistance and Cd are parsed and stored but not
consumed until M59f2/M59b), plus `adhesion` appended in M60d and
`acousticLoudness` / `acousticRadiusM` / `acousticTone` appended in M65c (§10.6). Values are sanitized on load
(non-finite → default, finite but out of range → clamp) so NaN can never reach the
pair-combination rules. Material values are **not**
world-hashed (same class as mesh collider data: replay assumes the same assets are present).

| Concept | Decision |
|---|---|
| Assignment | `Collider.physMaterial` (AssetRef). Empty = unassigned = the legacy component fields are read through the exact same code path — existing scenes stay bit-identical |
| Resolution priority | Per property: `Collider.materialOverrideBits` bit set → legacy component field / material assigned → material value / unassigned → legacy field. Resolution is a pure value selection at solver collection time (no fp arithmetic), shared by the solver and the script ABI (`SelectFriction` / `SelectRestitution` / `ResolveBodyMass` in `PhysicsSystem.h`) |
| Pair combination | Unchanged from M28b: `μ = sqrt(μa·μb)`, `e = min(ea, eb)`. The acoustic properties combine as **max** instead: a wooden crate landing on a steel plate makes the steel's noise, not an average of the two, and the tie goes to the lower entity index |
| Acoustic properties | `acousticLoudness` **0 = silent**, which is what every preset written before M65c parses as — so footsteps and impacts are gated by the material assignment itself. No override bit exists (there is no legacy component field to fall back to), exactly as with `adhesion` |
| Static restitution | **New capability in M59a2**: a static collider used to be structurally `e = 0` (no Rigidbody to store the field, so `e = min` killed every bounce off static geometry). A material assigned to a static collider now supplies its `e`. Unassigned static colliders keep `e = 0` |
| Mass from density | `Rigidbody.useDensity` (opt-in): mass = material `density` × world-scaled collider volume (sphere/box/capsule; scaling rules identical to `shapes::ApplyScaledExtents`). Falls back to the `mass` field when there is no material, no collider, a mesh collider (shape 3), or a degenerate volume. The ABI entry points (`AddForce` / `AddImpulse` / `AddTorque`) resolve mass through the same function, so mass is never two different values |

### 10.4 Physics environment, isotropic aerodynamics and buoyancy (M59b / M59b2)

Two opt-in components extend the rigid-body solver with a scene-wide environment and per-body air
forces. Both are world-hashed (they drive `velocity` / `angularVelocity`) and both are appended at
the end of the component registration order, so existing scenes are untouched.

| Concept | Decision |
|---|---|
| `PhysicsEnvironment` (TypeId 36) | `gravity` (vector) / `airDensity` / `windVelocity` / `waterPlaneY` / `waterDensity`. Consumed as the **active component with the lowest `entity.index`**, the same rule as Skybox and Fog |
| `Aero` (TypeId 37) | `enableDrag` / `enableAngularDrag` / `enableMagnus` plus `dragCoefficient` (≤ 0 = fall back to the physics material's Cd, else 0.47) / `areaScale` / `angularDragCoefficient` / `magnusCoefficient` |
| **Presence gate, not value gate** | A scene without `PhysicsEnvironment` runs the legacy `vy += kGravity * gravityScale * dt` statement unchanged; a body without `Aero` costs one component lookup and zero fp operations. Setting `gravity = (0, -9.81, 0)` is **not** promised to be bit-neutral — `-0.0f + 0.0f` is `+0.0f`, so an unconditional vector add can move the world hash of a body whose `vx` happens to be negative zero. **Attaching the component is opting in to the new formula.** Boolean fields inside `Aero` are a second, finer gate: an off flag skips the term rather than multiplying by zero (an all-off `Aero` is bit-neutral, and the self test asserts it) |
| Reference area | **Cauchy's mean projected area (convex surface area / 4)** — the only orientation-independent representative area with a physical basis. It reproduces `πr²` for a sphere and `1.5a²` for a cube of side `a`. `MeanProjectedAreaWorld` in `PhysicsSystem.h` is the single source; a missing or mesh collider falls back to the same "radius 0.5 sphere" default the inertia derivation uses. Orientation-aware integration (lift, stall, weathercock stability) is M59c/M59d |
| Drag | `F = ½ρ·Cd·A·|v_rel|·v_rel` solved in **closed-form implicit** shape `v ← v / (1 + (k|v|/m)·dt)`. Division only, so no coefficient can flip the sign or diverge. `v_rel` is measured against `windVelocity`, and the wind is added back after the update. Terminal speed converges to `sqrt(mg/k)`; the discrete fixed point `v(v + g·dt) = g/k` sits slightly below it (measured 6.5057 vs 6.5870 for a 1 kg, r = 0.5 sphere) |
| Angular drag | The same implicit form applied to `ω`, with the isotropic reading of the inverse inertia tensor (mean of the `invI` diagonal) as the scalar inertia. `freezeRotation` and kinematic bodies have a zero inverse tensor, so the term disables itself. Without this an object spun up by Magnus never slows down; `angularDamping` remains for compatibility but is a non-physical fixed rate and should be set to 0 on bodies that use `Aero` |
| Magnus | `F = S·(ω × v_rel)`, `S = magnusCoefficient · ½ρ·A·r`. This is the only explicit, direction-changing term, so it carries the same deterministic per-tick Δv clamp `SpringJoint` uses (100 m/s) as a divergence guard. Because the force stays perpendicular to velocity, explicit integration adds a small amount of energy per tick; in practice drag and angular drag absorb it |
| Wind | Uniform and steady in M59. Turbulence is reserved as "a dedicated PCG32 stream evaluated as a pure function of tick and cell coordinates" (rule 8) and is out of scope for M59 |
| `CharacterController` | **Does not follow the environment in M59.** It reads the `kGravity` constant directly and its ground test assumes the Y axis; an arbitrary gravity vector would break the controller's semantics rather than generalize it |
| `Buoyancy` (TypeId 38, M59b2) | Upward force `ρ_water · V_submerged · |g|` plus water drag, gated on the same opt-in rule. `volumeScale` ≤ 0 disables it; a body entirely above the surface is bit-identical to having no component at all. Without a `PhysicsEnvironment` the defaults (surface at y = 0, 1000 kg/m³) apply, matching how `Aero` treats air |
| Submerged volume | Spheres use the **spherical cap closed form** `V = π(R²t − t³/3 + 2R³/3)`, `M = π(R²t²/2 − t⁴/4 − R⁴/4)` with `t = planeY − centreY` — polynomials only, no trigonometry anywhere in the determinism-critical path. Boxes and capsules use the height ratio of the conservative AABB. `SubmergedFractionWorld` in `PhysicsSystem.h` is the single source |
| Water drag | Linear and prorated by the submerged fraction, in the same closed-form implicit shape as air drag. Note this makes a lightly-submerged floating body **very lightly damped** (measured: default drag 2 with 5 % submersion gives a damping ratio of ≈ 0.004) — that is the correct physics, not a bug |
| **No righting moment in v1** | The height-ratio approximation cannot see the horizontal shift of the centre of buoyancy, so a tilted raft keeps its tilt forever (only the angular water drag acts on it). The force is nonetheless applied *at the buoyancy centre* via `ApplyImpulse`, so the torque is provably zero today and starts working by itself once M59f1 adds a centre-of-mass offset. A true righting moment needs per-face pressure integration — that is M59c |
| Buoyancy direction | Always **+Y**, magnitude scaled by `|gravity|`. The water surface is an axis-aligned Y plane in M59, so tilting the gravity vector while keeping a horizontal surface has no coherent reading |

#### Continuous collision detection (M59j)

`Rigidbody.ccd` opts a single body into sweeping. It is off by default, and a scene where no body
has it set does not execute one extra floating-point operation — the pass is skipped wholesale on a
single boolean scan taken once per tick.

CCD here is an **insurance policy that only holds while the body is fast**, not a replacement for
the discrete solver. That handover is the whole design, and every threshold exists to make it work:

| Concept | Decision |
|---|---|
| When it arms | Only when the displacement in one substep exceeds **half the body's bounding-sphere radius**, and again — after a hit is found — only when the *normal-direction* approach in that substep exceeds the same amount. The second gate is not an optimisation: a body sliding along a face it is already touching is a hair above the surface and sinking imperceptibly, so the sweep happily reports a touch at `TOI ≈ 0` and the clamp would delete its **tangential** motion. Tunnelling is a normal-direction phenomenon, so the test is too |
| Stopping is not enough | On a hit the body is moved to the time of impact **and given a one-shot normal impulse** (pair restitution, same micro-bounce threshold as the solver). Clamping the position alone leaves the velocity intact, so the next substep arms again and stops at the same place; no penetration is ever produced, so no contact is ever generated, and the body **hovers in front of the wall forever**. With the impulse the speed drops below the arming threshold and the discrete solver takes over friction, stacking and contact persistence from there |
| The target is immovable | In the sweep and in the response. The sweep already looks at frozen targets, so making only the response a two-body constraint would not be coherent. Two CCD bodies meeting head-on each stop themselves; momentum is not conserved in that one impulse, and the discrete solver resolves them correctly from the next substep |
| Swept shape | The moving body's **bounding sphere**. For boxes and capsules that is larger than the true swept volume, so the time of impact comes out early — the error is on the "does not tunnel" side. Measured: a sphere bullet stops at the wall face minus its radius, a box of half-extent 0.2 stops one circumradius (0.346 m) short |
| Sweep kernel | Sphere and capsule targets use the analytic radius-inflated ray; box, mesh and terrain targets use fixed-count conservative advancement — the same two-branch split as `SphereCastWorld`, but **re-implemented against the solver's `bodies[]` poses**. `SphereCastWorld` itself cannot be called: it reads `WorldMatrixComponent`, which is a tick stale at this point in the frame, and it has no notion of triggers, sleep or kinematic bodies |
| Where it runs | After position correction and before position integration — the only point at which the substep's final pose is settled and nobody has advanced yet. Sweeping inside the integration loop would mix already-integrated and not-yet-integrated targets, putting the body scan order into the result |
| Contact reporting | CCD hits are emitted as `SolidContact` like any other pair. A bullet that bounces off never produces penetration, so without this `OnCollisionEnter` would never fire for it |

#### Terrain asset source and editor brushes

`.terrain.json` is the authored recipe; brush edits live in the sibling `.terrain.edit` sidecar and
override cooked pixels when resolutions still match. Optional **`flatHeight`** (normalized 0..1,
no `heightmap` / `splatmap`) fills a constant height field and a layer-0-only splat map — the
editor's **Create → 3D Object → Terrain** path uses this for an immediately paintable flat template
under `assets/terrain/`. `TerrainComponent.source` and terrain colliders (`shape = 4`, `meshAsset`
GUID) pick assets from an assets-tree picker (`.terrain.json` enumeration), not free typing.

Editor brush modes (deterministic, sidecar + cache via `TerrainEdit::SaveEdits`): **Raise**, **Lower**,
**Smooth**, **Flatten** (stroke-start height target), **Noise** (seeded value noise), **Terrace**
(step height), **Paint** (splat layer). Ctrl temporarily swaps Raise/Lower; Shift temporarily forces
Smooth.

#### Terrain heightfield collider (M59i)

`Collider.shape = 4` makes the terrain a solid surface. Rigid bodies rest, roll and slide on it, the
character controller walks on it, and raycasts hit it.

| Concept | Decision |
|---|---|
| A separate cache from the renderer | The physics lane loads its own `TerrainData` through `terraincol::`. Reading the render-side `TerrainSystem` cache would make the simulation depend on whether anything was drawn — headless self-tests, `--warp`, replays and a minimised window all have to agree. This is different from the mesh collider, which borrows CPU vertices because those are the asset's own content, not a rendering system's working set |
| A triangle soup, not a new shape | Mesh and heightfield differ in only two places: how candidates are gathered, and how a triangle number turns into a world triangle. Those two are now dispatched on `shape`, and collision, manifold generation and closest-point are the same code as M41 |
| Numbering | `tri = (iz·tilesX + ix)·2 + half`. No BVH: the candidate set is a rectangle of cells derived directly from the other shape's AABB, and scanning `iz` outer / `ix` inner yields ascending triangle numbers for free |
| Vertices match the drawn mesh | Position, winding and the centre origin are the same formulas as `BuildChunkMesh` at LOD 0. Diverging would make "the ground you see" and "the ground you hit" different surfaces |
| **Never call `HeightAtTexel` directly** | Its parameters are `uint32_t`, so a negative texel wraps to `0xFFFFFFFF` and the internal clamp lands on the **opposite edge** of the terrain. Every access goes through a signed clamp, the same rule `TerrainSystem.cpp` already follows. A test fires a ray just inside the left edge of a field whose right half is 100 m higher and asserts it hits at the left edge's own height |
| Raycast walks cells | A DDA across the XZ grid rather than one AABB gather. A long diagonal ray covers a rectangle containing most of the terrain, and the candidate cap would silently drop the hit — the mesh path does not have this problem because it has a BVH to prune with |
| Closest point looks at one cell | A heightfield is single-valued in Y, so the nearest point to a query is always in the cell under it or its immediate neighbours; there is no "the back face is closer" case a mesh can produce |
| Height range is measured once | `TerrainCollisionData` stores min/max height at load, so `ComputeAabb` does not rescan `W·H` texels every broadphase pass |
| Unresolved is not fatal | A `shape = 4` collider whose asset cannot be resolved collides with nothing, exactly like an unresolved mesh collider. A negative cache stops the loader retrying every tick |
| Measured | A sphere settles at 2.9995 on a field of constant height 3.0, rolls to −12.6 m down a 20 m slope, and a box slides to the floor of a parabolic valley. A vertical ray reports `t = 19.9998` where 20 is exact; a character controller lands, reports grounded, and walks 5 m across |

#### Sleep and islands (M59h)

Bodies that have been quiet for a while stop being simulated. The thresholds live on
`PhysicsEnvironment`, so a scene without one never sleeps and takes exactly the M59f2 path.

| Concept | Decision |
|---|---|
| State on the `Rigidbody` | `sleepTicks` and `isSleeping` are ordinary fields, so the world hash, scene JSON, `SimSnapshot` and the DLL-reload migration all cover them through the existing field table. Nothing new had to be taught about sleep — that is the whole reason the state does not live in a side table |
| Integer counter | The quiet run is counted in ticks, never in accumulated seconds: a float accumulator would depend on addition order |
| Exact zeros on falling asleep | Velocity and angular velocity are written as literal `0.0f`. The world hash then stops moving completely while the body sleeps, which makes "asleep" cheap to verify and leaves no residual bits to carry a configuration difference |
| The counter is clamped | `sleepTicks` stops at the threshold. Letting it keep counting would move the hash every tick and destroy the property above |
| Immobile, not absent | A sleeping body keeps its place in the body array with `invMass = 0`. It stays in the broadphase (otherwise awake bodies fall through it) and drops out of gravity, integration and writeback through the `invMass == 0` branches that were already there |
| Waking is one pass | The candidate pairs are swept once in `(small, large)` order and a sleeping body touched by a **moving** body wakes on the spot. A chain that needs more than one hop finishes next tick. Iterating to convergence would make the sweep cost depend on the shape of the scene |
| Static neighbours never wake | The wake test is `invMass > 0`, which only an awake dynamic body satisfies, so a box asleep on the floor is not woken by the floor |
| Islands decide together | Union-find over the candidate pairs, roots normalised to the smallest index so the labelling does not depend on the order pairs are processed. Static and kinematic bodies are not united — through the floor everything would become one island. A body sleeps only when the **minimum** counter in its island reaches the threshold; otherwise a base would fall asleep under a box that is still moving and be woken again the next tick |
| Sleeping pairs are still reported | A pair where both sides are immobile is normally dropped before the manifold is built, which would remove it from the contact list and fire a spurious `OnCollisionExit`. Sleeping pairs instead get a manifold on the last substep and are reported with **zero impulse** — no impulse really was exchanged. The plan had `CollisionSystem` carry the pair forward from the previous tick instead; reporting it needs no liveness bookkeeping and re-checks the overlap every tick rather than asserting it from memory |
| Waking from script | `AddForce`, `AddImpulse`, `AddTorque` and `SetVelocity` clear the flag. Writing a velocity onto a sleeping body without waking it would look like the write was ignored |
| Measured | A resting box sleeps at tick 59 with a 60-tick threshold and its world hash is then bit-identical for 120 ticks. A 3-high stack sleeps on **the same tick for all three**. `sleepDelayTicks <= 0` disables the feature outright |
| Warm starting | Deferred. The M59g1 gate asked whether stacks needed it; M59g2 showed that 8 substeps hold the jittered 10-high tower that collapses at 1 and 4, so the stateful-backend box stays closed |

#### Static friction and rolling resistance (M59f2)

The solver finally consumes the two `.physmat` fields that have been in the schema since M59a1.
Both are reachable **only through a material**, which is what keeps material-less scenes bit-identical.

| Concept | Decision |
|---|---|
| Fallback is the identity | Without a material, `SelectStaticFriction` returns the same `Collider.friction` that `SelectFriction` returns. The pair coefficients `μs = sqrt(μsa·μsb)` and `μd = sqrt(μda·μdb)` are then the same expression over the same inputs, so they agree bit for bit and the new branch folds back into the single clamp the solver has always had |
| One override bit for two coefficients | `kPhysMatOverrideFriction` covers `μs` and `μd` together. The collider has one `friction` field to fall back to, so restoring only half of the pair has no meaning |
| Hysteresis | The tangential bound starts at `μs·ΣJn`; if the accumulated impulse would exceed it the contact is deemed to be sliding and the bound drops to `μd·ΣJn`. Measured on a 26.6° slope (`tanθ = 0.5`) with `μs = 0.9, μd = 0.2`: a block with only the dynamic coefficient slides 1.19 m in one second, the same block with the material **holds at 1.8 mm**, and a push of 1 m/s makes it keep sliding for 2.09 m |
| Rolling resistance combines with `max`, not `sqrt` | Rolling resistance comes from hysteresis in *either* surface, so a rubber ball on a plain floor should still slow down. `sqrt(μa·μb)` would zero it the moment one side is unauthored, which is the wrong default for the one property most likely to be set on a single body |
| Rolling axis fixed at generation | Like the friction tangents, the axis is the relative angular velocity direction captured once when the manifold is built. An accumulated impulse cannot chase a rotating axis. Contacts that are not rotating have no axis and are skipped |
| Pure angular impulse | The bound is `Crr · ΣJn · R`, with `R` the longer of the two contact arms, matching the textbook `τ = Crr·N·R`. Nothing is added to the linear velocity: rolling resistance drains `ω`, the resulting slip is picked up by friction, and the body decelerates through the contact rather than by a fictitious drag. Measured: a ball launched at 3 m/s with `Crr = 0.05` reaches **exactly zero** linear and angular velocity, where the same ball with `Crr = 0` still carries 2.14 m/s. This is the mechanism M59h's sleep needs — without it a rolling body never actually stops |
| An override bit for rolling | `kPhysMatOverrideRolling` means "use 0", since there is no legacy field to return to. It lets a shared material stay attached while one collider opts out |

#### Gyroscopic term and centre of mass (M59f1)

Two opt-in fields on `Rigidbody`. With their defaults (`gyroscopic = false`, `centerOfMass =
(0,0,0)`) the wiring is **bit-neutral** — verified by building the field additions alone, recording
the physics log, then building the wiring and diffing: every pre-existing measurement, including the
four scene hashes, is identical.

| Concept | Decision |
|---|---|
| The missing term | The rotational equation of motion is `I ω̇ + ω × Iω = τ`. The solver had always dropped the second term, so an asymmetric body spun about a fixed axis forever. `gyroscopic` restores it |
| Why implicit | Adding `ω × Iω` explicitly injects energy every step and diverges. The solve runs in the body's principal frame, where `I` is diagonal, with a fixed Newton count and no convergence test |
| **Implicit midpoint, not backward Euler** | The first Newton iteration is identical for both (`ω̄ = ω₀`), so the difference only appears from the second iteration on. It is worth paying for: backward Euler conserves nothing and lost **7.3 % of \|L\| in 4 s** and 23 % in 15 s on a torque-free tumbling box. The midpoint rule conserves this system's quadratic invariants, and the same box drifts **0.006 % over 15 s**. A symplectic scheme lets the energy *oscillate* rather than decay, so the test asserts a bounded energy, not a monotone one |
| Spheres | `J` is diagonal and `f` is identically zero when the three principal moments are equal, so a sphere is unaffected by construction — not by a special case. Measured drift over 240 ticks: under 1e-5 rad/s, which is pure float rounding |
| Tennis racket | Spinning a `(0.15, 0.5, 1.0)` box about its intermediate axis with a 0.2 % perturbation flips it; with the flag off it does not. The observable is `ω` **in the body frame** — in world space `L` is fixed, so the world-space components barely change sign |
| COM as a branch, not a value | `centerOfMass` selects a different integration path rather than adding a zero. `p + 0.0f` turns `-0.0f` into `+0.0f`, so "adding zero is neutral" is never safe here (the same reason the environment is an existence gate). Lever arms use `p − pose.p − com` with `com` pinned to `+0.0f` while unused, because subtracting positive zero *is* bit-preserving |
| Rotation centre | Bodies rotate about the centre of mass, so the shape origin is recovered from it after the attitude update: advance the COM by `v·h`, integrate `q`, then place the origin at `com − R·comLocal` |
| Inertia convention | The tensor derived from the shape is taken to be **about the declared centre of mass** (Unity / PhysX convention). Offsetting the COM is a statement that the mass distribution differs from the shape, so there is nothing to apply the parallel-axis theorem to |
| Where the arm now bites | Contact constraints, wing panels, buoyancy, and surface-sampling aerodynamics all measure `r` from the COM. For the surface kernel that means passing `v − ω×com` in and moving the returned torque by `τ − com×F` |
| What stays central | Gravity, `ConstantForce`, `SpringJoint`, and the isotropic drag / Magnus terms act through the centre of mass and produce no moment. The isotropic model has no centre of pressure to separate from the COM — that is what the surface model is for |
| Cashed promises | M59b2 noted that buoyancy could not produce a righting moment because `r` and the force were both `+Y`. Lowering the COM makes `r` horizontal and the raft self-rights: a 20° tilt decays to zero, while a centred raft holds the tilt **exactly**. M59c noted that a symmetric body gets no aerodynamic torque; offsetting the COM gives the plate a moment arm and equal-and-opposite weathercock moments fore and aft |

#### Substepping (M59g2)

`PhysicsEnvironment.substeps` splits one tick into N repetitions of *integrate → generate → solve →
position-correct → advance*. It is a component field rather than a constant because vehicles (M60)
want a different value from ragdolls, and it lives **inside the existence gate**: a scene with no
`PhysicsEnvironment` runs at 1 and takes the M59g1 path unchanged.

| Concept | Decision |
|---|---|
| Range | Clamped to `[1, kMaxSubsteps = 16]`. The clamp is in the solver, not the setter, so a scene file with a nonsense value still loads and still simulates identically everywhere |
| What scales with `h` | Everything that consumes a step: gravity, aerodynamic and buoyancy impulses, springs, constraint bias, integration, and the broadphase sweep margin |
| What does **not** | `linearDamping` / `angularDamping` are documented as **per-tick rates**. Applying them per substep would raise them to the Nth power, so damping runs once, in the first substep |
| Restitution threshold | `kRestitutionVelThreshold` is designed as "about twice the speed gravity adds in one step". It is scaled by `h/dt`, otherwise raising the substep count would make the world *less* bouncy |
| Contact reporting | The per-substep contact lists are merged by `MergeSubstepContacts`: impulses **sum**, geometry comes from the later substep, and the reported set is the **union**. Summing is what keeps "the normal impulse this tick" equal to `m·g·dt` for a resting body at any substep count — averaging would divide the reported value by N and silently change what the number means |
| Measured — elastic bounce | Dropping an `e = 1` sphere 1.5 m and reading the apex: **108.1 % at 1 substep, 102.7 % at 4, 100.6 % at 16**. The discrete solver **gains** energy at `e = 1`, because the approach speed frozen at manifold generation already includes one step of extra gravity. Finer steps shrink the excess; they do not merely reduce a loss |
| Measured — stiff springs | Explicit integration is stable while `h·ω < 2`. A `k = 20000, m = 1` spring (`ω = 141`) sits at `h·ω = 2.36` at 60 Hz and swings to **30.6 m** from a 0.1 m displacement; at 4 substeps it stays at **0.105 m**. This is the cheapest way to raise the stiffness ceiling without a stiffness-aware integrator |
| Measured — stacks | The 1 cm zigzag 10-high tower that M59g1 flagged for warm starting **stands at 8 substeps** (top at 9.483 of 9.5, drift 0.73) where it collapses at 1 and 4. An aligned 10-high tower settles slightly higher too (9.494 vs 9.416) because less penetration accumulates. Warm starting is still the right answer for cost, but it is no longer the *only* answer |

#### Surface-sampling aerodynamics (M59c)

`Aero.surfaceModel` switches how drag is computed — from the orientation-blind representative area
of M59b to a per-face pressure integral (`Physics/AeroSampling.h`). The kernel is one pure function
over a **surface element** (point, outward normal, area, the velocity of that point); the shape
emitters that feed it are the only part that knows about boxes and capsules, and M60′ cloth is
expected to become its second caller by emitting its own elements.

| Concept | Decision |
|---|---|
| Element force | Newtonian flat plate: a windward face (`n·u > 0`) gets `F = −Cn·ρ·A·(n·u)²·n`, plus skin friction `−Ct·ρ·A·\|u_t\|·u_t` on every face. Because the pressure force is along `−n` rather than along the flow, an inclined surface produces a component perpendicular to the flow — **lift falls out of the same expression**, with `sin²α` appearing as `(n·u)²` and `sin α cos α` as a product of dot products. **No trigonometric function is called anywhere in the kernel** |
| Coefficient mapping | `Cn = Cd / 2`, so a plate square to the flow reproduces the textbook `½ρ·Cd·A·u²`. Integrating the same `Cn` over a sphere yields an effective `Cd = Cn` — half the plate's. That is the Newtonian model's own answer to "the same frontal area resists less when it is round", and it tracks the measured ratio (sphere 0.47 vs plate 1.28 ≈ 0.37) |
| Fixed order | Boxes emit six faces in basis order (+X, −X, +Y, −Y, +Z, −Z); capsules emit eight azimuthal side strips from a **constant table** (`std::cos`/`std::sin` are CRT-dependent) followed by the +Y and −Y ends; spheres use the closed form. **Float addition is not associative, so this order is part of the result — parallelising the element loop is permanently forbidden** |
| Capsule ends | Each hemisphere is replaced by a disk of area `πR²/2`, which reproduces the hemisphere's pressure integral exactly for axial flow (asserted against the analytic sphere in the self test). Lateral force on an inclined end is lost |
| **Symmetric bodies produce no torque** | Pressure on a flat face is uniform, so its resultant passes through the face centre, which lies on the normal axis (`r ∥ n ∥ F`). A symmetric convex body in uniform flow therefore has **exactly zero torque about its geometric centre at any angle of attack** — that is the correct physics, not a coarseness artefact. Real weathercock stability comes from the centre of pressure being offset from the centre of mass, which in this engine means M59d's wing panels on child entities or M59f1's centre-of-mass offset. The self test pins both the zero and the mechanism (a fin behind the reference point restores, the same fin in front destabilises) |
| Stability | The surface force is explicit, so the per-tick Δv and Δω are clamped with the same deterministic guard the isotropic Magnus term uses |

#### Accumulated-impulse contact solver (M59g1)

The contact solver keeps the three-stage shape it has had since M28b — a central normal impulse at
the manifold centroid, a per-point Jacobi pass for the rotational imbalance, then Coulomb friction
at the centroid — but each stage now carries an **accumulated λ that is clamped rather than
recomputed from scratch**, and the manifold is built **once per tick** instead of once per
iteration.

| Concept | Decision |
|---|---|
| Why accumulate | Clamping the running total is what makes "contacts only push" (`λn ≥ 0`) and the Coulomb bound (`|λt| ≤ μ·Σλn`) structural rather than incidental. It is also the prerequisite for warm starting (M59h) and for the constraint rows M60 needs |
| Manifold once | Accumulation requires the contact points to be the same across iterations — regenerating them each iteration leaves nowhere to carry "how much impulse this point has already taken" |
| Model unchanged | `μ = sqrt(μa·μb)`, `e = min(ea, eb)`, `kRestitutionVelThreshold`, `kPenetrationSlop` and the iteration count are all exactly as in M28b. Only the structure changed — but the solution does move, so **existing physics scenes stop being bit-identical from here** (M59 ledger 8) |
| Restitution | The bias velocity is computed **once at manifold generation**. Measuring the approach speed each iteration would let the solver's own impulses erase it, making restitution double-apply or vanish |
| Fixed tangents | Friction uses two tangents derived deterministically from the normal instead of the instantaneous slip direction, because an accumulated impulse cannot follow a rotating axis |
| **No relaxation on the per-point pass** | M28b scaled the per-point Jacobi correction by `1/count`, which is correct when each iteration re-solves from scratch. With accumulation that relaxation becomes the **convergence bottleneck** — a four-point manifold advances a quarter per iteration, and eight iterations left a two-box tower bouncing at 88 % of the load it should carry. Removing it (accumulation plus the `λ ≥ 0` clamp already prevent overshoot) brings the bottom contact to `m·g·dt` within 0.01 %. Simultaneous application is kept: applying the points in sequence leaves the sweep order as a residual torque and symmetric stacks start to walk |
| Position correction | Split into its own pass after the velocity solve. Moving bodies mid-solve contradicts the contact points, normals and effective masses that were fixed at generation; interleaving them left a two-box tower hopping with 2.3× the correct impulse. This pass is the one place that still calls `CollideManifold` per iteration, since depenetration needs the true current overlap |
| Measured | Perfectly aligned towers are unchanged from M28b — 5 and 10 high both settle with **exactly zero** drift after 1200 ticks. A 1 cm zigzag topples them in both solvers, but M28b **fell through the floor** (top box at −455 m) where the new solver leaves the rubble on the ground. Fixing the topple itself needs warm starting, which is the M59h gate |

#### Wing panels (M59d)

`AeroSurface` (TypeId 39) is a single lifting surface with a stall-aware CL curve. Force and torque
go to the **nearest Rigidbody ancestor**, so the intended authoring is one panel per child entity —
and that is the whole point: M59c established that a symmetric body has zero aerodynamic torque
about its own centre, so the lever arm has to be authored, and `LocalTransform` is where it lives.

| Concept | Decision |
|---|---|
| Angle of attack | Carried as `sin α = −(n·û)` rather than the angle itself. The lift slope is therefore `dCL/d(sin α)` — identical to `dCL/dα` at small angles, and it means **no inverse trigonometric function is ever called** |
| CL curve | `CL = liftSlope · sin α` up to the stall angle, then blended over a window of half the stall angle into the bare flat-plate value `2 sin α cos α`. **The flat-plate branch must not be renormalised to be continuous at the stall point** — `2 sin α cos α` peaks at 45°, so renormalising makes CL *rise* to twice CLmax after the stall and inverts the meaning of stalling. The bare value is below CLmax at the stall point, and falling toward it is the lift collapse |
| CD | `CD0 + k·CL² + stalledDrag·sin²α`, so drag rises to roughly a flat plate's as the panel turns broadside |
| Lift direction | The component of the panel normal perpendicular to the relative wind. Because lift is perpendicular to the flow, a descending craft gets a **forward** component out of it — that is gliding, and it means forward speed can rise even with drag present. What cannot rise is the speed: lift does no work, so `F·v = −q·A·CD·|v| < 0` (asserted in the self test) |
| Ownership | Walks self → ancestors for the first dynamic rigid body, so a panel nested any number of levels down still drives the craft. Panels are processed in `entity.index` order |

#### Contact reporting and physics debug draw (M59e)

`SolidContact` — the per-tick, stateless output of `PhysicsSystem::Update` — carries a
**representative contact point** (the manifold centroid the solver actually applies the central
normal impulse and friction at) and the **accumulated normal impulse** for the pair, in addition to
the pair key and normal it has had since M28c. The impulse is summed across all eight solver
iterations, not taken from the last one: a settled contact is resolved almost entirely on the first
iteration, so the last iteration's value is near zero and does not represent the load being carried.
Summed, a body of mass `m` resting on the ground reports exactly `m·g·dt`. The intended consumers
are the debug draw below, the contact query in the M59k ABI, the stress input for M61 fracture, and
impact sound. Collecting contacts is read-only — the self test asserts hash-identity against a
parallel run that passes `nullptr`.

`PhysicsDebugFlags` / `BuildPhysicsDebugLines` (`Physics/PhysicsDebugDraw.h`) turn those contacts
and the rigid-body velocities into debug lines. The flags are a process-wide global rather than sim
state, which is sound precisely because the collection is read-only and the output is one-way into
the `debugLines` lane shared with the script `DebugDrawLine` — so the lines appear in the Game View
as well as the Scene View (drawn after the post-process resolve in their own colours: §6.14 *Overlay lines and fill*). `TickRunner` calls it after `TransformSystem` (the velocity arrows need
the current tick's world matrices) and suppresses it while re-simulating, so a time-travel seek does
not pile every intermediate tick's lines into one frame.

#### Script-facing physics API (ABI v14, M59k)

The M59 physics work is bundled into the script ABI in one version bump, per the "one ABI bump per
milestone" rule: v13 (94 slots) → **v14 (102 slots)**.

| Slot | Contract |
|---|---|
| `RemoveComponentByName` / `HasComponentByName` | The structural half of the two-level on/off switch (ledger 10): every M59 feature is presence-gated on a component, so this is how a script turns one on or off. Base components (`Name` / `LocalTransform` / `WorldMatrix` / `Hierarchy`) return 0 — they are structurally unremovable (`World::IsBaseComponent`) |
| `AddForceAtPosition` | `AddForce`'s one-tick convention plus `Δω = I⁻¹(r×F)dt`, with `r` measured from `Rigidbody.centerOfMass`. A dedicated slot rather than caller-side `AddForce` + `AddTorque` because mass and inertia must be resolved exactly once — the same reason the solver and the ABI share `EffectiveMassWorld` |
| `GetContactInfo` | Looks the pair up in the key-ordered `SolidContact` list and returns the representative point, the normal oriented **other → self**, and the accumulated normal impulse |
| `SampleWind` | The environment's uniform wind. The unused `point` argument is reserved for turbulence so that adding it later does not force another bump |
| `SampleTerrainHeight` | Sweeps `shape=4` colliders in ascending index order and fires a downward ray from each one's AABB ceiling, so the answer is the surface **physics collides with** — unaffected by render LOD or skirts, and correct for rotated or scaled terrain |
| `WakeRigidbody` / `IsSleeping` | The M59h sleep flag. Waking does not touch velocity; the force/velocity slots wake bodies on their own |

Two constraints are worth stating because they are structural rather than stylistic:

- **`GetContactInfo` only reads the contact list the current tick's physics produced.** `TickRunner`
  detaches the pointer at the head of every tick and re-attaches it right after `PhysicsSystem::Update`,
  so a call from `Update` (phase 3, before physics) always reports nothing, and only `LateUpdate` and
  the `OnCollision*` callbacks see data. The list is a per-tick scratch buffer that is **not** covered
  by `SimSnapshot`; letting a script read the previous tick's contacts would diverge on the first
  time-travel restore or network rollback. The gate is the pointer's presence, not a tick-number
  comparison, so a rollback that lands on a tick number physics already visited cannot alias.
- **A script's `AddComponentByName` / `RemoveComponentByName` both land at the end of the tick.**
  The script lane runs inside archetype iteration, so both go through the ADR-005 command buffer, and
  `HasComponentByName` therefore always answers with the state as of the start of the tick.

---

### 10.5 Joints and constraint solver (M60)

M59 made a *single* rigid body believable. M60 adds the layer that ties several of them together: a
general constraint solver, five joint presets carried on one component, compound and convex shapes
to build bodies out of, and two authored mechanisms — ragdolls and vehicles — that exercise the
whole stack. It is a separate track from §10.4 rather than another `####` under it because nothing
here is an equation applied to one body.

Everything in this section sits behind an **existence gate**: a scene carrying none of the new
components simulates bit-identically to the way it did before M60. Three things keep that honest —
the `--joint-demo` replay pair (Debug against Release over 600 ticks), the `joints` golden
screenshot at frame 120, and a two-stage build per sub-milestone comparing the whole `[phys]` log
between "fields present but unwired" and "wired". Comparing a hash against the previous commit
proves nothing: adding a field always moves the byte string. The behaviour lines are what must not
move.

**No ABI slots were added — `MYE_API_VERSION` stays at 14.** Everything a script needs is already
reachable through the generic `Add`/`Remove`/`HasComponentByName` and `Get`/`SetComponentField`
slots M59k introduced, and `EngineAPI.h` states in its own header comment that per-feature slots are
not to be added. `SetComponentField(Vehicle.throttle)` driving the showcase car is the working
proof rather than an argument.

#### Constraint blocks, not constraint rows (M60a)

The obvious internal representation — one Jacobian row per degree of freedom, each with its own
accumulated λ, solved Gauss-Seidel — **does not work**. When the anchor is far from the centre of
mass the 3×3 effective-mass matrix `K` becomes ill-conditioned and solving its rows independently
barely converges: measured on a 1 kg sphere hung 2 m from its own centre, the Gauss-Seidel
contraction factor of `K`'s 2×2 minor was **0.967**, so eight iterations left 76 % of the error and
the pendulum anchor slipped **37 mm** in a single step. The solver therefore works in
`ConstraintBlock`s of one to three degrees of freedom and applies `K⁻¹` to the whole block at once.
The same scene then drifts **42 µm**, and the pendulum period lands on 170.0 ticks against an
analytic 170.2.

| Concept | Decision |
|---|---|
| Block, not row | 1–3 DOF per block with a precomputed `K⁻¹` (`Invert3x3`, next to M59f1's `Solve3x3`). Equality blocks carry effectively infinite bounds so the clamp never touches the result; **the `lo`/`hi` clamp is only meaningful at `count == 1`**, which is exactly the shape a limit (one-sided inequality) or a motor (one driven axis) needs. Limits and motors therefore reuse the same box with no new machinery |
| Solve order | **Joints first, contacts second, inside every one of the eight velocity iterations**, and the same order again in the position-correction pass. Penetration is the more visible failure — a joint a few millimetres off reads as nothing, a box sinking into the floor reads as broken |
| Position correction | Kept in its own pass after the velocity solve, as M59g1 established for contacts. For a ball joint it is **exact**: the anchor's world position is "shape origin plus local offset rotated by the pose", so moving the shape origin by the error zeroes it. That is why no Baumgarte bias appears in any velocity row. Angular degrees of freedom have no such property, so M60b added a rotation stage that runs **before** the translation stage — rotating moves the anchors, so translating afterwards settles in one pass |
| Immovable anchors | A single **guardian body** with `invMass = 0` and a zero inverse inertia tensor stands in whenever `ai`/`bi` is −1. Effective mass and impulse application both degrade to "nothing happens" on their own, so the −1 case never has to be branched on inside the solver stages |
| Anchor convention | `anchor` is in the owner's local space, `connectedAnchor` in the connected body's local space. The one asymmetry: **when `connectedEntity` is null, `connectedAnchor` is world space**. There is no auto-configure — that would put editor-time logic outside the simulation contract |
| Islands and waking | Joints are added to `islandPairs` and to the wake sweep explicitly, in two places. A jointed system therefore falls asleep together and wakes together, and waking propagates through a joint in one tick even to a body it is not touching |
| Visualisation | One bit in `PhysicsDebugFlags`. Anchor A green, anchor B yellow, and **a red line between them that is the constraint error itself**. `DebugLineCmd` carries no text, so there are no labels; the Scene View also draws an authoring-time gizmo, since no ticks run before Play and the debug lines would otherwise be empty |

#### One `JointComponent`, five types (M60b, M60c)

A joint is a single component with a `type` field (Ball / Hinge / Fixed / Slider / Cone), not five
component types. The internal representation is the same set of blocks in every case, so separate
types would differ only in what the Inspector draws. Because the ECS stores one component of a type
per entity, the authoring rule is **the joint lives on the child side**; a case needing two goes
through an intermediate entity.

| Concept | Decision |
|---|---|
| `restRotation` | Angular degrees of freedom need a **reference relative pose**, which M60a's schema did not have. `restRotation` is defined as `conj(qOwner) ⊗ qConnected` ("this is rest"), identity by default — so two bodies authored unrotated are already correct. One field covers Hinge, Fixed, Slider and Cone: the hinge axis in the connected body's frame is derivable as `conj(restRotation) ⊗ axis`, so no second axis is stored |
| Sign convention | The joint angle is "how far the **owner** turned relative to the connected body". The raw error quaternion `qE = qB ⊗ conj(qA ⊗ qRest)` measures how far *B* is ahead, which with a null connected body would report a door opened +30° as −30°. The vector part is negated to land on the owner's frame, and motor target velocity, limit bounds and slider displacement all follow that convention |
| No inverse trigonometry | Neither `acos` nor `atan2` is called anywhere in the joint code. Comparing θ is equivalent to comparing θ/2 once `w` is forced positive, so thresholds are converted to a half-angle sin/cos pair **once at tick head** and the comparison becomes `s·cosHi − c·sinHi > 0` — multiplies and a subtraction. The position correction pushes back by `2·sin(overshoot/2)`, which is always an **under**-estimate and therefore cannot overshoot |
| Limits need the position pass too | A velocity row alone cannot recover: a joint sitting outside its range at rest has `ċ == 0`, no λ is generated, and it stays outside forever. Overshoot before the row engages is `velocity × h` and is structural to the branch gate — a hinge limited at −30° reached −31.85° at `substeps = 1` and −30.00° at 4. **Stiffness is bought with substeps** (M59g2), and that applies to limits as much as to springs |
| Motor before limit | Gauss-Seidel gives the last row the final say, so blocks are pushed in **motor → limit** order. Reversed, the motor's target velocity survives and drives straight through the range of motion |
| `maxForce` is an impulse bound | λ is an impulse, so the clamp is `maxForce · h` with `h` the **substep** length. Only then does the authored number mean "at most N" (or N·m) |
| Degenerate axes | A hinge or slider authored with `axis = (0,0,0)` falls back to Ball, keeping the linear rows. Silently dropping the joint would let the body fly away with no visible cause |
| Known limit | Angles are recovered from a quaternion, so θ folds into [−180°, 180°] and **revolutions are not counted**. A freely spinning motor combined with a limit is out of scope (crossing the fold needs roughly 140 rad/s) |
| `SpringJoint` | **Left alone as the legacy form.** It is a stateless single impulse at velocity level from M29a. Migrating it onto the constraint solver would move every existing scene that uses one, and bit-identity of existing scenes outranks tidiness |

#### Breaking and adhesion (M60d)

| Concept | Decision |
|---|---|
| What counts toward breaking | **Reaction only.** Equality rows and limit rows are the joint holding something up; a motor row is drive. Counting the motor would mean *strengthening a motor breaks its own joint*, so motor blocks are excluded from the sum |
| The measured quantity | Impulse accumulated over the **whole tick, divided by `dt`** — a mean reaction force. Dividing by the substep `h` would silently change what a threshold means the moment `substeps` changed. Impulse **vectors** are summed, not magnitudes: `Σλ·d` over an orthonormal block is the impulse, whereas summing `|λ|` overestimates whenever a push and a pull cancel |
| When | λ is read **once, outside the iteration loop**, and the verdict is taken at the **end of the tick**. A joint that breaks still did its work that tick; its rows disappear from the next one. Removing it mid-tick would contradict the λ already solved |
| Representation | A hashed `broken` flag, not a component removal — structural changes belong in the tick-end command buffer (§4.5). Because the flag is hashed, `SimSnapshot` and the replay file follow it with no bespoke save path at all |
| Adhesion units | The plan called for `adhesion · area`, but **the solver has no contact area** — a manifold is at most four points. `adhesion` is therefore a force in newtons, "how hard this pair can be pulled before it lets go", and the normal impulse's lower bound opens to `−adhesion · h`. The combination rule is **min** (the weaker surface wins), matching restitution |
| Only the central impulse | The lower bound opens for the manifold-centroid normal impulse alone. The per-point rows only distribute rotational imbalance; letting them go negative would make a hanging object spin according to how the manifold happened to be sampled. A side effect is that **friction is inactive while an object hangs by adhesion alone**, since the friction budget is gated on `totalJn > 0` |
| Coverage | `assets\physmats\glue.physmat.json` (adhesion 60 N) is the one versioned preset that uses it, and `--joint-demo` hangs a 4 kg and a 14 kg box from the same glued ceiling. The light one stays, the heavy one falls — so the feature is covered by the replay pair and the golden shot, not only by the self test |

#### Compound colliders and convex hulls (M60e, M60f)

| Concept | Decision |
|---|---|
| Compound is opt-in | `Rigidbody.compoundColliders` (default false). Putting the marker on the parent keeps the gate in one place and consumes no TypeId |
| Broad phase | One **union AABB per body**, not one entry per child shape, so the pair key stays body-based and `SolidContact` and every consumer of it are untouched. The candidate list only has to be a superset of the true contact set |
| Narrow phase | One `ContactConstraint` per shape pair — normals differ per shape, so they cannot be folded into a single manifold. Adjacent identical keys are merged **on output**: impulses add, and the geometry of the child that pushed hardest represents the pair |
| Inertia | Composed with the parallel-axis theorem into a **full 3×3 tensor**, deliberately asymmetric against M59f1's decision not to shift inertia for a single shape: in a compound the mass distribution is actually known. An L-shape has off-diagonal terms, so the diagonal-only `InvInertiaWorld` cannot express it; `invILocal` is inverted once and rotated per substep as `B·I⁻¹·Bᵀ` |
| Child order | Fixed at (parent index, child index) ascending. Floating-point summation is order-dependent, so this must never be left to archetype traversal order |
| Convex hulls carry no new field | `Collider.shape = 5` reuses `meshAsset` as a third tagged variant alongside mesh and terrain. **Existing scenes therefore do not even change their hash byte string** — a stronger form of existence gate than M60e's "bytes move, behaviour does not" |
| Hull generation | Incremental insertion, not QuickHull: QuickHull's face adjacency is hard to repair when the horizon degenerates, and it fails by returning a quietly wrong hull. Incremental insertion recounts visible faces and the horizon each time, so a bad point can simply be dropped. Coplanar triangles **must** be merged into polygonal faces — without that a box's hull stays 12 triangles and reference-face clipping tops out at three contact points instead of four. `−0.0` is folded to `+0.0` on input through a branch gate, so deduplication cannot depend on input order |
| Edge-edge separation | Measured with **projected intervals**, not the textbook `dot(axis, p2 − p1)`. That formula assumes the axis is a face normal of the Minkowski difference; a triangle is a degenerate two-sided solid whose adjacent normals are opposite, `cross(n1, n0)` vanishes, and the Gauss-map cull cannot decide. Dropping the cull (the safe direction) then fed invalid axes to the specialised formula, which answered "separated" at the moment of contact and let hulls **fall through a triangle floor** |
| Spheres and capsules are not on SAT | A round shape's separating axis can pass through a vertex, which enumerating face normals and edge cross products misses. They are solved as a signed distance to the hull plus the closest surface point; capsules use a fixed 32-step golden-section search along the spine, the same device capsule-box already used |
| Cooking | `.mcvx` sits beside `.mmdl` and `.mpcm` in `CookedCache`, keyed by walking `MeshLibrary`'s registered name back to the source path (`"guid://<16hex>#mesh0#prim0"` → `assetguid::ResolvePath`, §10.2.1). Procedural meshes have no `guid://` prefix, so no source path is found and they build at runtime with **no special-case code**. Sealed caches are never appended to |
| Skinned meshes (FBX) | The shape is the **bind pose as the renderer draws it**, not the raw vertices. An FBX skinned mesh entity sits under the model root with an identity transform and its vertices stay in geometry space (cm for Mixamo rigs); the cm→m `0.01` lives in the bone palette. Building from `Mesh::positions` therefore made hulls 100× too large. The loader records the mesh's skin in `Mesh::skinModel` (`MeshLibrary::SetSkinModel`, and `CookedMesh::skinKey` so a cache replay links it too), and `MeshShapePositions` (`Renderer/Mesh/MeshShape.h`) applies the `clip -1` palette with the shader's weighting before `ConvexColliderLibrary`, `MeshColliderLibrary` and `ModalSoundLibrary` build anything. The link lives on the asset, not on `ColliderComponent`, because an FBX mesh has exactly one skin — no ABI, snapshot or scene change. A linked mesh whose skin is not registered yet builds nothing and caches nothing. The shape does **not** follow animation: the pose is render-only and unhashed, so following it would put render state into the simulation. glTF meshes are not linked (one mesh may be shared by several skins, and the entity carries the non-joint ancestors), so their shapes are unchanged. Introduced with `kCookVersion` 7 |
| Shared consequence | Both compounds and convex hulls need the full inertia tensor (`Body::fullInertia`), and **the M59f1 gyroscopic term does not apply to either** — it is solved in principal-axis local space and cannot take a full tensor. Approximating with the diagonal would be quietly wrong, so it is switched off instead |

#### Ragdolls (M60g)

A ragdoll is not a new subsystem: it is `PartComponent` (already able to name a bone, resolve a
source and offer an Inspector combo) plus a collider, a rigid body and a Cone joint, with one new
`RagdollComponent` tag on the `SkinnedMesh` entity. The v1 part rule `partLocal == jointGlobal` is
simply read in the other direction, so **not one inverse matrix was written**.

| Concept | Decision |
|---|---|
| Which way the data flows | While `active`, the bones are driven by the bodies and the **bone palette is rebuilt on the render side**. The hashed state stays the parts' `LocalTransform`, so the deterministic surface does not grow. The override palette walks the parent chain and stops at an overridden ancestor, so with no overrides present it is bit-identical to `ComputeBonePalette` |
| Held mode | `active = false` freezes the bones and the parts follow the animation exactly as before — and the switch to `true` needs **no initialisation code**, because the part's `LocalTransform` already holds the animated pose. The measured jump at the switch is 2.725 mm, exactly one tick of free fall |
| Held bones | A held part is treated as kinematic, but `Rigidbody.isKinematic` is **never written** — that would clobber an Inspector value, and the solver writing components is not the house style. `rb->velocity` itself must be zeroed while held: a kinematic body skips write-back, so a stale velocity would otherwise shove whatever it touched and fling the ragdoll the moment it was reactivated |
| Capsules are two entities deep | `ColliderComponent` has neither a centre nor a rotation — the shape is always centred on the entity origin along local Y — and the part's own `LocalTransform` belongs to `PartFollowSystem`. So the part carries `Rigidbody(compoundColliders = true)` and a `_Shape` child holds "translate to the bone midpoint, rotate Y onto the bone". This is the first place M60e's compound colliders became load-bearing |
| The generator drops short bones | `minBoneRatio` (0.25 of the rig's longest bone) and `minRadiusRatio` are **not** cosmetic. A very short, very light bone caught between a contact and a joint vibrates forever, and since an island sleeps only when every member is quiet, one such bone keeps the **whole ragdoll awake permanently**. Removing either the joint or the contact stops it, so it appears only when the two interact. The result matches Unity's ragdoll wizard skipping hands and fingers, arrived at from sleep behaviour rather than from looks |
| It needs `substeps = 16` | Measured on a generated rig: at 4 and 8 substeps the parts touching the floor while hanging from joints never settle. 16 is the environment maximum and the showcase uses it. Disabling adjacent-bone contacts (below) brings the settle from tick 395 to 241 but **does not lower the substep tier** — the cause is "touching the floor while suspended", not bones intersecting |
| Bone direction | Extends to the **first child with non-zero length in index order**. Taking simply the lowest-index child lets a zero-length helper joint (an IK target or an orientation nub) delete the parent bone entirely |
| v1 limits | Parts must be **direct children** of the `SkinnedMesh`; two parts naming the same bone resolve **first wins** (sibling order is not hashed, so last-wins could produce "same hash, different picture"); and **no blending between physics and animation is promised**. Turning a generated ragdoll into a prefab locks the structure — `Parts::IsStructureLocked` then blocks renaming, deleting or reparenting the parts |

#### Vehicles (M60h)

A vehicle is not a constraint. `WheelComponent` raycasts, applies a suspension force and a tyre
force; `VehicleComponent` holds throttle, brake and steer as ordinary hashed fields — which is why
driving one from a script needed no new ABI.

| Concept | Decision |
|---|---|
| Jacobi, not Gauss-Seidel | Wheel forces are measured for **all** wheels against the same substep velocity in pass one and applied together in pass two. Applied sequentially, later wheels read a chassis that earlier wheels already moved: measured 13 % load spread and 0.2 m of lateral drift over ten seconds on a symmetric car. Applied together, left and right torques cancel **bit-exactly** (equal and opposite floating-point addends) and the drift is 0.000000. **Contacts are constraints and belong sequential; suspension is a force and belongs simultaneous** — the two conventions coexist inside the same solver on purpose |
| Implicit damper | An explicit damper does not settle at `mg/k`. Gravity enters velocity before suspension does, so at rest the damper still reads `g·h` of compression and pushes back by `c·|g|·h`: measured 18 % shallow at 8 substeps and 97 % shallow at 1. The implicit form (denominator `1 + c·h·kEff`, as `SpringJoint` already used) moves the equilibrium to where velocity is zero, and the error then falls **in proportion to the step** — 15.51 / 3.88 / 1.95 / 0.99 % at 1 / 4 / 8 / 16 substeps. The self test fixes the *order of convergence*, not a threshold |
| Its own raycast loop | Not `RaycastWorld`: that works from `WorldMatrix`, which is one tick stale while the solver runs (the same trap M59j documents). The wheel fires `shapes::Raycast` straight at `bodies[].pose`, excluding its own chassis body — one `j == i` line, which also excludes every child shape of a compound chassis because they share the body |
| Output fields freeze when asleep | A car floating on suspension alone touches nothing, so it sleeps as an island with zero contacts. Because a sleeping body has `invMass = 0` the suspension measures nothing, so the outputs are carried over rather than cleared and `isGrounded` does not flip to false the instant the car falls asleep. This is also what preserves M59h's "a sleeping world hashes identically" |
| Saturating limits | Braking, rolling resistance and lateral force all need a cap of `|v| / kEff` — the impulse that brings that component of velocity to exactly zero. Without it, **a stationary car drives backwards under braking** |
| Friction circle | Longitudinal and lateral force are clamped together to `μN`. Clamping each axis separately (a friction *box*) lets full braking and full cornering coexist at the limit, inventing √2 of grip. The circle gives "you cannot brake and turn at the same time" for free |
| Slip angle floor | `kTireSlipRefSpeed = 2 m/s` is not merely a divide-by-zero guard. Near standstill the slip angle pins to 90°, lateral force saturates at `μN` and only its direction thrashes, which makes **the car shiver in place**. Below that speed the model is proportional to lateral velocity rather than to the angle |
| Contact normal | Taken from the surface actually hit, not from the suspension axis. That is why braking works on a 15° slope; substituting the axis lets tyre forces lift off the surface as the chassis rolls |
| Wheel visuals | Roll angle and steer angle are hashed fields; `LocalTransform` is **not** written. The renderer reads the fields and pre-multiplies roll (X) → steer (Y) → suspension extension (−Y) into the world matrix. Pre-multiplying means it acts *before* scale, so a non-uniformly scaled wheel is distorted, and it **does not propagate to child entities** (that would need the parent's inverse world matrix). Both are v1 limits — author wheels unrotated and unscaled |
| v1 model | Force is proportional to throttle: no engine speed, no gearbox, no differential. Suspension **pushes and never pulls**, does not return reaction to whatever it stands on, and bottoming out only caps the spring force rather than hardening like a bump stop. Roll angle is back-computed from rolling, so a locked wheel still appears to spin at road speed and an airborne wheel stops turning. `substeps = 8` is the recommended floor |

#### Joint-pair collision filtering (M60j)

`JointComponent.disableCollision` (default false) drops the contact between the two bodies a joint
connects. **Where the filter sits is the specification**, not an implementation detail:

| Concept | Decision |
|---|---|
| Right after the layer filter | The exclusion applies to the **broad-phase candidate list only**. Filtering with the layer `mask` instead would take effect earlier and would also cut `islandPairs` and the wake sweep — two jointed bodies would then fall asleep separately, and a half-stopped mechanism is broken. Islands and waking stay on the joint pairs M60a added explicitly |
| It does not propagate | Only the directly connected pair is dropped; in an A–B–C chain, A and C still collide. This matters: cutting self-collision *wholesale* on a ragdoll made it **worse** (angular velocity 3–5×), because contact is a damping source as well as a cause of thrashing. Keeping the cut minimal is the point |
| CCD reads the same table | Excluding only in the broad phase would leave "a fast bone kicks its neighbour, but only through CCD" — behaviour with no explanation. The continuous sweep consults the same sorted table |
| `broken` removes both at once | The collection loop skips broken joints, so a broken joint loses its rows and its exclusion together. A snapped arm should not pass through things |
| Static bodies are included | Static colliders live in `bodies` too, so "a deck hinged to a tower" can stop intersecting the tower |
| Who turns it on | The **ragdoll generator turns it on by default** (adjacent bones share their joint point, so their capsules must intersect at some poses), and the showcase's rope links and welded arm use it instead of the geometric dodge of shrinking colliders below their visible size. `Options::lengthRatio` stays at 0.8 regardless — the gap and the exclusion fix different problems |

#### Deliberate non-goals of the joint track (M60)

| Non-goal | Why it is out |
|---|---|
| **A full D6 joint (per-axis free / limited / locked)** | The five presets cover every mechanism the showcase needs, and the internal representation is already a set of blocks, so a D6 would fit the same component with no solver change. Shipping it now would double the Inspector surface for authoring cases nobody has |
| **Migrating `SpringJoint` onto the constraint solver** | Existing scenes stay bit-identical. Two spring implementations is the price, and the spec names the old one as legacy so nobody mistakes it for the recommended path |
| **Soft constraints / compliance (XPBD)** | Deferred to M60′. Young's modulus at float precision diverges when fed straight to an impulse solver, which is the same reason §10.3 keeps GPa-scale stiffness out of `.physmat.json` |
| **Gyroscopic torque on compound and convex bodies** | The M59f1 implementation solves in principal-axis space and cannot accept a full 3×3 tensor. Approximating with the diagonal would be wrong without being visibly wrong, so it is disabled for those bodies instead |
| **Physics/animation blending on ragdolls** | v1 is a binary `active` switch. Blending needs a per-bone weight and a rule for whose pose wins during the crossfade, which is a feature in its own right, not a parameter |
| **A drivetrain model for vehicles** | No engine curve, gearbox or differential; force is proportional to throttle with a friction-circle saturation. That is enough for a vehicle that drives, steers and brakes deterministically, which is what the replay pair exists to prove |
| **Suspension reaction on the surface it stands on** | The wheel raycast is one-directional. Returning the reaction would need the hit body resolved back to a solver index and would make suspension a two-body constraint — at which point it should be a constraint, not a force |
| **Wheel visuals that survive non-uniform scale or reach child entities** | Roll, steer and suspension travel are pre-multiplied into the wheel's world matrix, which is what keeps them out of the hashed state. Pre-multiplication acts before scale, so a non-uniformly scaled wheel shears, and propagating to children would require the parent's inverse world matrix — a per-entity inverse in the collection stage, for a case the authoring rule ("wheels are unrotated, unscaled, childless") already avoids |

#### 2D physics on the 3D solver (M94)

There is no second solver. A side-scrolling game uses the same Rigidbody, Collider, joints and CharacterController, constrained to the XY plane; Rigidbody2D / Collider2D / Joint2D are not separate components (ADR-033).

**Plane constraint.** `Rigidbody.plane2D` (hash-relevant, appended; off adds not one operation) holds a body to the plane at three points: (A) at collection the inverse inertia keeps only its Z-axis component, so a contact or a joint
cannot inject X / Y rotation; (B) right after the velocity solver, before the position-correction pass, `vz = wx = wy = 0.0f`; (D) after position and orientation integration (CCD included) `position.z = z0`, `rotation.x = rotation.y = 0.0f` and the velocities are zeroed again.
**Invariant, bit for bit at the end of every tick:** `position.z == z0` (the body's z at the start of the tick), `velocity.z == 0.0f`, `angularVelocity.x == angularVelocity.y == 0.0f`, `rotation.x == rotation.y == 0.0f`; it holds with sleep, CCD, compound
colliders, joints and held ragdolls. z is **kept at its initial value, not forced to 0**, so a body placed behind the plane does not jump; the price is that **plane2D bodies at different z never collide** (unlike Unity). `AddForce` / `AddImpulse` / `AddTorque`
drop the Z force and the X / Y torque. A kinematic plane2D body is integrated by the physics from its `velocity` / `angularVelocity.z` (a kinematic body without plane2D is untouched, as before) — that is how a moving platform is driven, and a script should set the
velocity rather than move the Transform.

**One-way platforms.** `Collider.oneWay` (appended). A contact is taken only when the normal (platform to body) points up (`ny > 0`) **and** the body's lowest point at the start of the tick is at least (platform top − `kOneWaySlop` 0.05), **or** the body is descending faster than
`kOneWayLandingSpeed` 0.5 m/s (otherwise a fast fall lands deeper than the slop in one tick and tunnels). One function, `RejectOneWayContact`, is called from contact generation, the position-correction pass, the sleeping-pair report and the CCD sweep. A dynamic oneWay body makes ordinary contacts, and a `oneWay` on a
compound collider's child is ignored (v1).

**CharacterController 2D mode.** Appended, all hash-relevant: `plane2D` (ignores `moveInput.z`, pins z to z0, enables the rest), `ignoreOneWay` (true: pass through platforms, e.g. on a down input), `pushPower` (> 0: an impulse `pushPower × moveInput.x` into a non-kinematic plane2D body
touched with |nx| > 0.5 in the travelling direction; one body one push per tick, at most 8 bodies, the pushed body is woken), and read-only reports `wallContact` (−1 left / 0 / 1 right / 2 both; set while touching at |nx| > 0.9, pressing is not required), `ticksSinceGrounded` (0 grounded, saturates at 32767),
`groundEntity` and `groundVelocity` (the floor's Rigidbody velocity at `SolveCharacters` time; kinematic = start of tick, dynamic = after solving). While grounded, `groundVelocity × dt` (y included) is added to the displacement and `cc->velocity.x` is relative to the floor. A one-way platform pushes
the capsule only if its lowest point at tick start is above the top − slop, `velocity.y <= 0` and `!ignoreOneWay`. The capsule shape is kept (the existing push-out, step and slope code is reused; there is no box CC).

**2D shapes** (`collidershape::kPolygon2D = 6`, `kEdge2D = 7`, `.shape2d.json`, §10.13). A static polygon becomes a prism triangle soup (concave allowed), a dynamic one the prism's convex hull (a concave outline fills in; the Inspector says so), a kinematic one the soup;
an edge chain becomes thin boxes with half thickness `edgeRadius`, extended by it at both ends (no gap at a corner), `closed` only with 3 or more points. A dynamic / kinematic Edge2D is warned about and disabled. Points are capped at 512. Static shapes reach the solver through
`PhysicsSystem::AddStaticShapeSource` (`StaticShapeSource::Collect`), the same supplier used by tiles and SpriteShape2D.

**2D joints.** None are new: with plane2D, `Hinge(axis = (0,0,1))` is a 2D revolute joint, `Slider(axis in XY)` a 2D slider, `Fixed` a 2D weld and `SpringJoint` a distance spring; the invariant holds unchanged. The Inspector's JointComponent has a "2D (Z axis)" button. A wheel is a Hinge plus the existing motor.

**Effector2D** (90, hash-relevant). One component, four types, using the same entity's Collider as the region: **Area** (constant force), **Point** (force toward / away from the centre), **Surface** (conveyor: the contact surface velocity, needs a solid non-trigger static or kinematic Collider, acts on plane2D dynamic bodies only) and **Buoyancy**
(the region top is the water surface; depth fraction × density, the volume is the 3D `ShapeVolumeWorld` including z thickness, so the default density 1000 floats anything lighter). It applies to plane2D bodies overlapping the region every substep. Defaults: surfaceSpeed 2.0, density 1000, drag 1.0, magnitude 10, mask all bits.
The region pose and the Surface direction (+X turned by the entity's Z rotation) are those of the start of the tick. A plane2D body inside an **active** region is woken and kept awake that tick, island by island (active = force ≠ 0 / magnitude ≠ 0 / submerged fraction > 0 / surfaceSpeed ≠ 0 with a candidate in the face AABB + 0.05),
so a buoyant body at equilibrium or a body held against a wall by wind never sleeps. Shapes that cannot be a region: kMesh, kTerrain, kEdge2D.

**Queries.** `OverlapBoxWorld` already took a mask; `BoxCastWorld(world, center, half, dir, maxDist, out, mask, skip, skipUser)` is an **approximation**: it casts rays from 27 points of the box (8 vertices, 12 edge midpoints, 6 face centres, the centre) and returns the shortest, distance 0 and normal −dir
if it starts overlapping — a thin tip that falls between the 27 points can be missed. Raycast / Overlap* / SphereCast / BoxCast and Perception's line of sight also see tile and SpriteShape boxes (`physicsquery::Install`, the supplier's `Collect` with no narrowing), which includes the existing consumers (acoustic field, foot IK ground ray).

---

### 10.6 Acoustic propagation (M65)

A voxel field that spreads sound through open space, folds around corners, and is read by both
the enemy AI and the renderer. Opt-in: with no `AcousticVolume` in the scene the system returns
from its first archetype walk and allocates nothing.

**One wavefront serves three consumers.** A sound event advances one *ring* per tick across the
grid. The same frontier is (a) the thin shell the renderer lights, (b) the moment a listener
learns the direction and loudness of an arrival, and (c) what the afterglow volume accumulates.
Deriving the picture and the AI from one field is what makes "what you can see" and "what the
enemy can hear" agree structurally rather than by convention. A shadow map cannot do this: it
occludes in straight lines and so never folds around a corner.

**The metric is an integer chamfer distance, not a plain BFS.** 26 neighbours with the Borgefors
weights `<11, 16, 19>` (face / edge / corner). Plain 6-neighbour BFS gives a diamond and equal-cost
26-neighbour BFS gives a cube; both are 40 %+ off a sphere and do not read as a wave. At its best
scale `<11,16,19>` stays within 2 % of a sphere. **The weights being integers is the determinism
argument, not an optimisation**: physics can absorb a 1 ulp difference as a body twitching, but a
1 ulp difference in a propagation *ordering* swaps the visit order, changes the parent link, and
changes the direction the AI hears. The rule for this layer is that everything deciding an order
is an integer, and the only float is the one expression converting a chamfer distance to metres.

**Only the wave slot table is sim state.** The occupancy grid, the per-wave distance fields, the
navigation flow field and the afterglow volume are all derived and are hashed and snapshotted
nowhere. That holds because arrival energy is a pure function of the integer chamfer distance —
material only sets a wave's amplitude and its ring limit at the moment it is emitted, never
attenuating mid-flight. Attenuating mid-flight would make energy path-dependent, which drops the
cell arrays themselves into sim state and takes the snapshot from under a kilobyte to megabytes.
After a restore the field is invalidated and every live wave is redrawn from ring 0; **"grown
incrementally" and "redrawn from scratch" being bit-identical is the invariant the whole design
rests on**, and it is the one the self test pins.

The grid is axis-aligned and sized in *integer* cells, with the extent derived as
`dim * cellSize`. Deriving it the other way round would put a float-to-int rounding step in the
grid's shape, where a rounding change of one shifts every cell a wave reaches.

**Propagation is Dial's algorithm, one ring per tick.** A ring is exactly the face weight (11)
wide, so a relaxation from a cell in the current ring always lands in a *later* bucket and no
processed bucket is ever written again — that width is why the ring boundary needs no fixup.
Each reached cell keeps the neighbour index pointing back at its parent, so "which way did this
arrival come from" is one byte that is already correct around a corner. Diagonal steps do not
inspect the cells they pass between, so a convex corner is cut at cost 16 rather than 11+11 —
that reads as diffraction, keeps the inner loop at 26 occupancy probes instead of up to 74, and
never leaks through an axis-aligned wall (walls voxelise at least one cell thick on some axis).

Emission takes the lowest free slot and **refuses when the table is full rather than evicting the
oldest** — evicting would make behaviour under load depend on arrival order. An origin inside a
collider is nudged to the first open neighbour in table order.

**What makes a sound (M65c).** Three sources, all funnelled through the same emitter request so
that cooldown and slot assignment cannot diverge between them:

| Source | Trigger | Amplitude / reach |
|---|---|---|
| Script | writes `AcousticEmitter.pending*` through the generic field ABI | whatever it wrote |
| Footstep | `AcousticEmitter.autoFootstep` + a `CharacterController`: horizontal travel accumulates, and each `stepDistanceM` of it probes straight down for the floor's `.physmat` | the material's `acousticLoudness` / `acousticRadiusM` / `acousticTone` |
| Impact | a solid contact whose normal impulse exceeds what the contact is merely *supporting* | the louder material of the pair, scaled by the excess impulse |

Distance, not time, drives footsteps: pacing them by a tick count would make walking and running
equally loud and delete the trade the game is built on. Travel does not accumulate off the ground,
so a landing is an impact rather than a doubled footstep.

An impact subtracts `mass × g × dt × 2` — the impulse a contact holding that weight up would
carry anyway — before testing the threshold, with `g` taken from the scene's `PhysicsEnvironment`.
A flat threshold instead would let any sufficiently heavy resting box ring forever. At most four
impacts become waves per tick, taken in contact-key order rather than by loudness, because a
float ordering has no place in this layer.

Contacts reach the acoustic phase (3.4) one tick stale, since physics (3.6) runs after it. Some
consumer has to be a tick behind; the choice was to delay impact audio rather than the agent
steering that phase 3.4 will write in M65f.

**The afterglow volume (M65d).** One byte per cell, written by `max` **inside the ring-advance
loop itself**, at the instant a cell's distance is settled. Splitting that into a second pass is
the one refactor this system must never accept: the moment "what was heard" and "what was lit"
come from two traversals, they are free to disagree, and §3-1 of the design — you see exactly
what the enemy hears — stops being structural.

The buffer is **draw-lane data**: it is not hashed, not snapshotted, and not allocated until a
wave first lights something. Rewinding is therefore the consumer's call, exactly as it is for
GPU particles and trails — a time-travel seek clears it (a map lit by a discarded future is
worse than none) while a network rollback keeps it (eight ticks of staleness beats a flicker
every rollback).

Storage is gamma-encoded rather than linear. Arrival energy is inverse-square, so a linear byte
is zero a few metres out and the far walls of a room never appear at all; the encode is
`sqrt(sqrt(e))` — gamma 1/4 built from the one correctly-rounded operation in IEEE-754, so the
bytes are identical across Debug, Release and WARP even though nothing forces them to be.
Decay is multiplicative per *tick* (never per frame — a frame-paced fade would make the same
`.rep` look different at 60 and 300 fps). Truncation guarantees the fade always reaches exactly
zero, and equally caps the afterglow at 255 ticks: the byte is the time constant's ceiling.

Transfer is a whole-volume `UpdateSubresource` into an `R8_UNORM` `Texture3D` created **without a
UAV** — R8_UNORM is outside the FL11_0 typed-UAV list, so asking for one fails view creation
outright, and the GPU never writes this volume anyway. The upload is skipped whenever the
content serial is unchanged, since the simulation advances at 60 Hz while the renderer does not.
`--acoustic-dump N` reads the volume back and compares it to the CPU array byte for byte, which
is the only way to catch a `RowPitch`/`SysMemSlicePitch` mix-up — that particular error still
draws a picture, just one shifted in Z.

**Lighting injection (M65e).** The volume is read at `t13` in the deferred light pass and at `t8`
in the four forward shaders, and the composite is one additive term placed *before* fog — the
afterglow is radiance leaving a surface, so it belongs on the side of the atmosphere that gets
attenuated. `t13` was the slot SSR reserved and then never took, and choosing it means the
deferred SRV array stays exactly sixteen entries long: the failure this engine has actually hit
three times is a stale SRV left bound, and not changing a count is the way not to hit it again.
Forward does grow from seven to eight, so all four sites — two that bind and two that unbind —
move together.

Both gates are structural. The CPU side emits an all-zero constant block whenever the view has no
volume bound, and every shader touches the texture only *inside* `params.w != 0`, so a scene
without acoustics compiles to the same instructions it did before. The measured consequence is
that all seventeen pre-existing golden images stay bit-identical across this change.

The sampling geometry is the part worth stating plainly: solid cells are never visited by a wave,
so a wall's afterglow lives entirely in the open cell next to it, and sampling the wall surface
itself returns zero. Every sample is therefore pushed 0.75 cells along the surface normal. Outside
the grid the sample is forced to zero rather than left to the clamping sampler, which would
otherwise smear the boundary value across the rest of the world.

Brightness is `sqrt(energy)`, halfway between the stored gamma-1/4 byte (too flat to locate a
source) and raw inverse-square energy (black within a few metres). Colour is a ramp from cold blue
at low values to near-white at high ones. **The material's tone is deliberately not in the light**
in v1 — one byte per cell only carries strength. Tone survives in the debug lines and in the
listener mirror the AI reads; putting it in the picture needs either a second volume or an RGBA8
one, and neither is worth a fourfold memory cost for a hue.

Two goldens cover this, one per path, taken at frame 120. They are judged in CI at the standard
tolerance rather than exiled to the local-only set: the wave metric is integer, the encode is
`sqrt`, and the composite is a lerp and a multiply — none of the threshold branching or temporal
accumulation that forced FXAA, TAA, SSR, froxel and the GPU-particle shots out of CI exists here.
The demo carries a weak sun and one placed point light for a reason that has nothing to do with
art direction: an all-black reference image agrees with a completely broken feature. Deliberately
killing the composite moves 49,315 pixels by up to 170 levels, and that number is the real measure
of what these two images protect.

**Hearing and navigation (M65f).** A listener's mirror is written inside the same per-wave loop
that advances the ring, from the very `dist` array the afterglow was written from and through the
same `EnergyAt`. That is what makes "what the player sees" and "what the enemy hears" the same
statement rather than two implementations that happen to agree. A cell counts as *newly* heard
when its chamfer distance falls in `[(ring-1)·11, ring·11)` — the bucket width being exactly the
face cost means the edge is detectable without storing anything. The reported source position is
found by walking the parent links back to the origin, so it is the end of the path the sound
actually travelled, and walking it also proves the chain is intact. A wave never reaches the
listener that emitted it; skip that check and every agent hears its own footsteps and stays
alerted forever.

Navigation is a second Dijkstra with the *same* weights over a grid decimated by `navCellRatio`,
where a coarse cell is open when a majority of its sub-cells are. Same occupancy, same metric —
so the route an enemy walks is the route the sound took, without a second data structure that
could disagree. Gradient descent picks the strictly-smaller neighbour, ties broken by the
neighbour table's order; interpolating for a smoother heading would put a float back in an
ordering decision.

**The flow field is rebuilt every tick and never cached.** That is the design, not an
optimisation left undone. Any cache — LRU, lazy build, a per-frame budget — makes "was the field
ready" an input to `moveInput`, which is hashed, and a derived value that was quietly promoted to
simulation state fails only when something rewinds. Recomputed each tick, the field is a pure
function of occupancy and target cell and has no history at all. When it costs too much the only
direction to retreat in is resolution.

Five states, fixed: patrol, alert, search, chase, return. What differs between the design's two
enemies is which sensor component they carry, not the graph — `AcousticListener` for one,
`LightSeeker` for the other, and the FSM never asks which it is. Carrying both, sound wins: a
sound is an event with a decay window, while a light is simply present, so letting light win
would mean walking past a placed lamp deafens the agent. **Alert is where the design's central
trade lives** — an alerted agent stops and emits nothing, so making noise costs the player the
enemy's position too. The self test counts waves by source and birth tick rather than watching the
active total, because a wave expiring in the same tick would otherwise hide one being born.

Randomness is drawn only when agents exist, and only for patrol and search wander targets. One
draw in a scene without agents shifts every existing replay's random stream.

**The game skin (M65g).** First-person look, placing and retrieving lights, and throwing decoys are
three C++ scripts in GameLogic.dll. They add nothing to the engine: the view comes from v15's
`GetMouseDelta` / `SetCursorMode`, movement from v5's `CharacterMove`, footsteps from M65c's
automatic emitter, and every field write goes through v11's generic `SetComponentField`. The API
version stays at v15 / 104 slots.

The look angles live in registered script fields, which is what puts them in the world hash, and the
acoustic replay pair now records with `--synth-input` so that the recorded raw mouse deltas drive
them. Without that, a headless run leaves every input at a constant zero and a miswiring would fail
identically on both sides of the comparison — the same hole the local-multiplayer pair was built to
close.

Two things that look like implementation detail are actually the design. **Components added from a
script do not exist until the end of the tick**, so the lights are three entities the scene builds
up front and the tool moves and dims; creating a light at runtime would leave one frame in which a
default *directional* light at full intensity floods a game whose whole premise is darkness. And
**the camera is untouched until the player asks for it** with a dedicated key: the two acoustic
reference images are overhead shots, so a view that snapped to first person the moment a mouse
crossed the window would make screenshot regression depend on where someone left the cursor.

What the scripts express of the design document is the loop, not the content: speed chooses stride
length so a run scatters more waves than a walk (loudness itself stays the floor material's to
decide); standing still emits a breath small enough to light your own feet and nothing else;
placing takes 150 ticks during which the light itself is the only progress indicator, moving
cancels it, and a cancelled placement costs time but never a light; being caught costs one light
and returns you to the start.

**Audible output (M68).** The wavefront now serves a fourth consumer: the mixer. A *listener
probe* runs the same Dial a third time — after the wave and the navigation flow field — this time
outward from the ear and run to completion in one call rather than one ring per tick, so every
audible source can ask "how long is the path from you to me, and which way does it arrive". Every
voice with `spatialBlend > 0` is then shaped into one of four classes: `Direct` (the detour over
the straight line is under a cell), `Detour` (folded around a corner), `Occluded` (unreachable, or
past the probe's ring limit) and `Bypass` (no usable probe — the listener stands outside the
grid). Sharing the field rather than adding an occlusion ray is the whole point: what the renderer
lights, what the enemy hears and what attenuates in the speakers are then the same number by
construction, and none of them can drift apart as the level changes.

A `Detour` source is not attenuated in place, it is **moved**: the voice is positioned at
`L + dir · dPath`, where `dir` is the last step of the parent chain into the listener's cell and
`dPath` the chamfer path length. A 3D panner that knows nothing about walls then pans the sound
towards the doorway it actually comes through, and the extra length `dPath − dLine` drives the
one-pole low-pass — muffled *and* mislocated is what a corner does to a sound. Doppler is pinned
to zero while a source is virtually positioned, because that position moves in cell-sized jumps
and a velocity derived from it would be a chirp rather than a doppler shift. Only the last step is
used for the direction: the virtual position is already smoothed by a half-life in ticks, and
averaging several steps points into the wall right after a corner.

One conversion is easy to get backwards and silences everything. `RolloffGain` and the afterglow
work in **energy**, while a voice volume is an **amplitude**, and amplitude is the square root of
energy — feeding an inverse-square curve straight into a volume gives `(0.5/10)² = −52 dB` at ten
metres, which is not "distant" but "absent". The wave lane therefore defaults to the logarithmic
curve and the relation `gain² · amplitude == EnergyAt` is what the self test pins, rather than any
particular curve. Reach is still exactly the wave's own: `maxDistance = maxRing · cellSize`, and
`RolloffGain` is identically zero at and beyond `maxDistance` for every curve, so "you hear it
where the wave reaches, and nowhere else" holds structurally instead of by tuning.

Room reverberation comes from the same probe. Openness — reached cells over free-space cells
within `roomProbeM` — is smoothstepped between two anchors and used to interpolate **two I3DL2
presets continuously**, so walking a corridor into a hall changes the tail without a step. The
choice between the interpolated parameters and the mixer asset's preset is made in
`ApplyReverbParams` and nowhere else, which is what keeps the override a layer: `reverbPreset_`,
the mixer window's combo and the `.mixer.json` round trip all keep reporting the asset's value,
and a hot reload of the mixer re-applies the override on its own.

Waves that sound are handed over as a `PendingWaveShot` POD, **pushed from the tick and drained
from the audio update**. Pushed from the tick because a frame runs up to five ticks and a wave
that lives four would otherwise never be seen; pushed from inside the `!ts.resim` block because a
rollback or a time-travel seek must not fire the same footstep twice; drained from the update
because the shot has to be shaped by a probe that was rebuilt this frame. The queue is emptied
unconditionally at the top of the update, ahead of the `IsReady` / `IsSuspended` return, so a
recording session does not save up an hour of footsteps and play them all at once when it ends.

**None of this is simulation state.** `AcousticAudio` is registered `kComponentNoHash`; the probe,
the per-voice smoothing state and the shot queue are side tables next to `SourceState`; the lane
never touches `world.Rng()`; `.rep`, the snapshot version and API v15 are untouched. The evidence
is the ordinary one — all seven replay pairs and all twenty-two golden images stayed bit-identical
across M68. Because ears are not a test, `--acoustic-audio-log N` prints one line per shaped voice
and per shot (class, path length, straight-line distance, LPF, gain, openness, room blend) plus a
closing summary, and two runs of the same command under `--synth-input` produce byte-identical
lines. With `--no-audio` the lane costs nothing at all: the update returns on `IsReady()` before
the probe is even considered, which is why a GPU-less, sound-less CI runner never pays for it.

### 10.7 Deep-Modal impact synthesis (M76)

A learned 3D-CNN replaces recorded impact SE with a sound synthesised from the actual colliding
shapes: a modal model (a small set of damped sinusoids) baked once per mesh and rendered fresh for
every collision from the real contact point, force and material. This touches only the *ear*
side of audio — the wave field of §10.6 (what the AI hears) and sim state are untouched by
construction; a mesh with no `ModalSound` component behaves exactly as before.

**Two pipelines share one voxelizer and nothing else.** Offline (Python, `tools/deepmodal/`,
outside the `.sln` like `tools/collab`) turns meshes into training data and a trained network;
online (C++) turns a trained network into cell features once per mesh and a contact into a clip
every collision. The single point of contact between them is the voxelizer itself
(`Voxelizer.h`): a 32³ grid, `h = L/28` with `L` the mesh's longest AABB extent, surface cells by
Akenine-Möller SAT and interior cells by a 6-neighbour flood-fill from a padded ring. Python has
no voxelizer of its own — `tools/deepmodal/voxelize.py` shells out to
`Editor.exe --modal-voxelize` (a GUI-subsystem exe, so always through `cmd /c`) precisely so that
training data and runtime baking can never disagree about what a given mesh's grid looks like.

**Offline: mesh → `.mvox` → hex8 FEM → eigenmodes → Mel-compressed feature map → `.dmnet`.** For
every voxel grid, `tools/deepmodal/fem.py` assembles a hex8 stiffness/mass pair at a **reference
size**, not the mesh's real size — `h_ref = L_ref / 28` for every mesh, aluminium-equivalent
material (`E=7.0e10, ρ=2700, ν=0.33`). This is not a simplification, it is load-bearing: the
voxelization step already normalises by the longest edge, so the *input* grid is scale-invariant,
and a network trained on scale-invariant inputs must see scale-invariant targets or it cannot
converge — an earlier revision fed the mesh's true size into the FEM assembly and produced three
byte-identical voxel grids (`cylinder_0/3/5`, occupancy 1305) with feature vectors differing by up
to 7.0, an un-learnable contradiction. The real size re-enters purely as a runtime rescale
(`BuildModes` step 6 below), exactly as the source paper's §5.1 prescribes. `modal.py` solves the
generalised eigenproblem `Kx=λMx` with shift-invert `eigsh` up to `MAX_OCCUPIED_EXACT=9000`
occupied voxels and falls back to an incomplete-LU-preconditioned LOBPCG above that (complete LU
fill-in grows faster than quadratically — 6.2× at 1305 occupied voxels, 57× at 15979). Which
solver ran is recorded as metadata only; **acceptance is decided by the per-mode relative residual**
`‖Kx̂−λMx̂‖/‖λMx̂‖` (M-normalised), not by solver name — modes above `RESIDUAL_DROP=1e-3` are
dropped from the amplitude sum, `RESIDUAL_ACCEPT=1e-5` and below pass untagged, and a calibration
job (`calibrate.py`) cross-checks LOBPCG against the direct solver on a shared mode budget to
confirm the threshold separates good modes from bad ones rather than one solver from the other.
`contact.py` picks, per 16³ cell, the occupied node nearest the cell centre and reads off each
mode's response to a unit force there; `compact.py` folds the mode list into 32 Mel bands (100 Hz
– 10 kHz) × 3 force axes, records a boolean mask per band and takes the log of the summed
amplitude, filling empty bands from the nearest non-empty one (a trick from the source paper that
keeps interpolation well-defined at the mesh edges of feature space). The resulting per-cell
192-channel target — plus solver metadata, per-mode residuals and **Mel-band coverage**
(`coverage_ratio` / `coverage_high` for the top eight bands / a per-cell breakdown) — is what
`model.py`'s U-Net (Conv3d / ConvTranspose3d / ReLU / Add only, so the same graph interpreter
trains it and re-executes it in `export.py`'s fp16 pass) is trained against. Training and export
share one op list on purpose: a second hand-written inference path is exactly the kind of
"the same rule written twice" this codebase treats as a defect waiting to happen.

**The overfit gate is the one thing that has to pass before any real data generation starts.**
`train.py --overfit N --epochs 300` (LBFGS, not Adam — an empirical choice, Adam plateaus an order
of magnitude higher) must clear **mask accuracy > 99% and amplitude R² ≥ 0.90** before `dataset.py`
is allowed to touch ModelNet-scale data; two data bugs (the size leak above, and an unseeded
`eigsh` initial vector that made degenerate eigenvectors non-reproducible run to run) held the
gate at R²≈0.85 until both were fixed, so the gate is deliberately positioned to catch a repeat of
either. Data grows in four stages — primitives (procedural shapes, `dataset.py --stage
primitives`), a small hand-picked set of real meshes (`--stage small --list FILE`, this project's
own `assets/models`), then ModelNet10 and ModelNet40 (same `--stage small` path, pointed at a
generated file list — one mechanism for "any curated set of real meshes", not a fourth code path)
— and each later stage requires the previous stage's gate evidence to exist before it may run
(documented, not machine-enforced: the door is a paragraph in `tools/deepmodal/README.md`, not a
CLI flag that can be argued with).

**`refSizeL` is a free training knob, not a physical constant, and picking it well matters.** It
only ever appears as a ratio (`σ3 = L_obj / refSizeL` below), so any positive value is
"physically correct" — but a value that puts most training shapes' modes above 10 kHz produces
degenerate training data. Measured directly on two representative primitives at `refSizeL ∈
{0.3, 0.6, 1.0}` m: coverage-ratio at 0.3 m was 0.28 for both, rising to 0.56 / 0.47 at 0.6 m and
0.66 / 0.66 at 1.0 m, and top-band coverage saturated at 1.0 already at 0.6 m. M76h moved the
reference size from the original guess of 0.3 m to **0.6 m** on this evidence (`layout.py` and the
`.dmnet` header's `refSizeL` are the two places this value lives; they must move together, which
means a `refSizeL` change is always paired with a full stage regeneration since every mesh's
supervised target was solved at the old reference size).

**Runtime: cell features are baked once, a clip is synthesised on every collision.**
`ModalSoundLibrary` bakes a mesh asynchronously the first time a `ModalSound` (TypeId 61, appended
after M75's UIToggleGroup; Cloth/SoftBody's reservation moves to 62/63) references it: voxelize on
the worker thread always, run inference on the worker thread if the backend reports
`RunsOnWorkerThread()` (the CPU backend does) or one job per frame on the main thread otherwise
(the pump exists so a future GPU backend, which must own the render thread, has somewhere to live
without blocking `Update`), then cache the 192-channel feature map to `.msfm` keyed by
`weightsHash` so a mismatched network forces a re-bake instead of silently serving stale features.
`ModalInferenceBackend` is the seam: `CpuModalBackend` runs AVX2 GEMM with a runtime CPUID check
and a scalar fallback, threaded by splitting the **output** dimension only — the reduction (input
channels) is never split across threads, and SIMD/scalar chunk boundaries are quantised to the
SIMD width regardless of thread count, both specifically so `.msfm` is byte-identical whether it
was baked on 1, 3, 4, 5 or 8 threads (measured: SIMD (FMA, one rounding) and scalar (multiply then
add, two roundings) disagree in their last bit, so a thread count that moves the SIMD/scalar
boundary moves the file). A `D3d11ModalBackend` is deliberately not built — only the seam and its
fixture test are — because the CPU path already lands the full-size network at 580 ms/mesh average
against a 600 ms target, once per mesh, on a worker thread, before the first frame such a mesh is
ever heard.

**What gets baked is resolved by one rule, and it follows the model hierarchy (M76j).**
`ResolveModalMesh` (`Audio/ModalAudio.cpp`) is the only place that decides which geometry an entity
sounds like, and the collision path, the audio drain, the wave-muting check (§10.6) and the
Inspector preview all call it: (1) a non-empty `ModalSound.mesh` is baked as-is; (2) if no
descendant has a `MeshRenderer`, the entity's own `MeshRenderer.mesh` is baked as-is — this is the
pre-M76j behaviour and its asset ID, cache key and `[modal] t=` log lines are byte-identical to it;
(3) otherwise the entity's own mesh and every descendant `MeshRenderer` are **merged into one
triangle soup in the entity's local space** and that is voxelized. Case (3) exists because FBX and
glTF models are instantiated as `root (no MeshRenderer) → node → partN`, and the root is where a
Rigidbody, a Collider and a `ModalSound` naturally go — before M76j that combination resolved to an
empty mesh and every contact was dropped without a log line. Subtrees that carry their own
`ModalSound` (another sound source), their own `Rigidbody` (an independently moving body) or
`Active.enabled == 0` are left out. Each part's placement is composed from the **LocalTransform
chain** up to (not including) the entity, never from inverted world matrices: the merged shape's
key is a hash of the sorted `(mesh id, matrix bits)` list, and world-matrix round-off would change
that key frame to frame and re-bake forever. Because the merged shape lives in the entity's local
space, the contact point (already brought into that space by the entity's inverse world matrix) and
`σ3`'s `L_obj` (longest local edge × the entity's world scale) need no further correction — a
measured check dropped a 0.5-scale builtin cube as a single entity and as a scale-1 root with a
0.5-scale child, and both chose the same cell and the same modes. The merged map is stored in the
first part's model `.msfm` under `guid://<16hex>#modal#<hash>` (no format change); a merge whose
parts have no GUID (builtin meshes) is baked per run and never written. `--modal-bake` does not
pre-bake merges — they depend on scene placement, not on an asset — so the first contact bakes one
asynchronously (or synchronously with `--modal-sync-bake`). Skinned parts are merged in bind pose.

On a real collision (`TickRunner.cpp`'s `!ts.resim` block, the same tick-local window §10.6's wave
emission uses), `CollectModalImpacts` turns each `SolidContact` touching a `ModalSound` entity into
a `PendingModalImpact`: the excess impulse over what static support alone would produce
(`RestingImpulse`, the *identical* function §10.6's `DrainImpacts` calls — one rule shared by wave
and modal impacts, not a rule and its lookalike), run through the compression curve `C(J)`
(M76i, §10.7.2 below) and projected onto the entity's local axes. Below `kImpactMinImpulse=0.35`
the touch is treated as a scrape and produces no sound (this gate runs on the *raw*, uncompressed
impulse — `excessImpulse` on `PendingModalImpact` always carries the raw value, for logging and
for this threshold; `k[]` carries `C(J)` times the local normal). `BuildModes`
turns one cell's 192 raw channels plus the three per-axis impulse components into a small list of
(frequency, amplitude, decay) triples, in a fixed order: unpack fp16 → invert the log-amp
normalisation → threshold each band's mask logit → sum `|k_j| · mask · amp` **across axes** (a
deliberate departure from the source paper's signed sum, §10.7.1) → convert each surviving band's
centre frequency to an undamped eigenvalue against the reference material's own Rayleigh damping →
rescale by material and size (`σ1 = E/E_ref`, `σ2 = ρ/ρ_ref`, `σ3 = L_obj/refSizeL`; `λ *=
σ1/(σ2·σ3²)`, `a *= σ2^-½·σ3^-3/2`) → apply the *target* material's own damping and drop anything
over-damped or past 0.45× the sample rate. `ModalSynthRender` sums up to 32 second-order recursive
resonators (double precision state, zero phase, a 1 ms linear attack, no randomness) into a mono
44.1 kHz buffer, `tanh`-soft-clipped only past `|x|>0.8`, for a length derived from how long the
slowest-decaying mode takes to reach `kModalTailAmp = 1/32768`, clamped to `[0.05, 2.0]` s. Volume
is **absolute** — a hard departure from the usual "normalise then let the user turn it up",
because "a harder hit is louder" is exactly the property the source paper's Checkpoint J calls out
as the point of the whole exercise, and normalising erases it. That property survives compression
because `C(J)` is monotonic: it reshapes *how much* louder a harder hit sounds, not *whether* it
does.

Clips are registered round-robin into `kModalClipSlots=32` id slots
(`HashStr("modal://slot#k")`), refusing to steal a slot that is still audibly playing rather than
clip live sound, rate-limited to `kMaxModalShotsPerTick=4` and a per-entity `cooldownTicks`
(default 3) so a fast rattle cannot flood the mixer. `ResolveWaveShotSound` mutes the legacy wave
one-shot for any entity whose mesh is already `Ready` (`ModalSound.muteWave`, default on) — a
staged rollout, not a hard cutover: a mesh that has not finished baking yet keeps making its old
sound so a level never falls briefly silent while the worker catches up.

**10.7.1 Where this deliberately disagrees with the source paper.** The paper (Jin et al., ACM MM
2020) sums *signed* per-mode coefficients before taking a magnitude; this project sums
*magnitudes* directly (`Σ|k_j|·mask·amp`, not `|Σ k_j·mask·amp|`), because the Mel compression
step folds many modes into one band and a signed sum lets modes cancel across a threshold the
mask/amplitude split was never designed to represent — the visible cost is that two opposed modes
in the same band read louder than either alone, which is judged to matter far less than a band
silently vanishing depending on force direction. Volume is absolute rather than peak-normalised
(above). `poissonRatio` is carried on `PhysMat` end to end (FEM input, `.dmnet` header metadata)
but **`BuildModes` never reads it** — a live decision, not an oversight, reversing an earlier
"don't add it" call once it became clear the field earns its keep as reference-material metadata
for a future Poisson-aware model even though nothing consumes it today.

**10.7.2 Volume calibration and a known coverage gap (M76i).** Amplitude inside `BuildModes` is
exactly linear in the force magnitude it is handed (`a += |k_j|·mask·amp`, per axis, per band) —
which is exactly the problem a first cut (`ampScale=1.0`, `k = J_excess · n̂`) ran into: the linear
scale that keeps `--modal-demo`'s heaviest hit (a 7.85 t metal box, `J≈10⁵`) inside the tanh
softclip makes a light, realistic hit (a 1 kg object dropped 0.5 m, `J≈3`) round to **all-zero
PCM** — int16's one LSB needs `J≈11–27` at that scale, depending on material. `CollectModalImpacts`
now runs the raw excess impulse through
`C(J) = kImpactRefImpulse · (J / kImpactRefImpulse)^kModalImpulseExponent`
(`ModalAudio.h`; `kImpactRefImpulse=6.0` is the existing "a solid hit" constant from §10.6, reused
rather than duplicated) before building `k[]` — `C(J)` is a fixed point at `J=kImpactRefImpulse`
for *any* exponent, which is what makes the anchor below independent of how hard the curve bends
elsewhere. `MakeModalShotPlay`'s two other callers (the Inspector's face-tap preview and
`--modal-face-probe`) apply the identical `ModalImpulseCurve()` before constructing their own
synthetic `PendingModalImpact` — a compressed-but-forked curve in one of the three would silently
put the Inspector's preview and the runtime out of step with each other.

The calibration anchor is **`ampScale` such that `J = kImpactRefImpulse` (6.0 N·s) produces a
median peak of −12 dBFS ± 3 dB**, measured across a mesh's six AABB faces via
`--modal-face-probe` (a face varies which cell and which mask/amplitude pair gets read, so a
single face is not representative). The shipped exponent is **`kModalImpulseExponent = 0.5`**.
An earlier pass picked `p=0.18` after observing that `p=0.5` made `--modal-demo`'s own bounce
range sit within a fraction of a dB of full scale for every impact — but that demo range was
itself the bug: the demo's boxes used `RigidbodyComponent::useDensity` on a 1 m³ collider, so a
"box" was actually 700–7,850 kg of solid material (`J≈161`–`102164`), nothing like a real prop.
**The demo's mass is not allowed to decide the exponent.** The right basis is the impulse range
the engine already treats as "realistic": `kImpactMinImpulse=0.35` up to a "hard, deliberate hit"
around `100` N·s. The engine's existing *wave* lane (`acoustic::ImpactGain = min(1, J/6)`,
§10.6) assigns **24.7 dB** of gain range to the *narrower* span `J=0.35→6`; if the modal lane were
flatter than that over a *wider* span, the same collision would read as "hard" on the wave side
and indistinguishable on the modal side, which is Checkpoint J failing in practice even though the
code technically satisfies it. Because `C(kImpactRefImpulse)` is `p`-independent (`C(R) =
R·(R/R)^p = R` for any `p`), the −12 dBFS anchor and `ampScale=11478` do not move when `p`
changes — only the slope away from the anchor does. The dB span from `kImpactMinImpulse` (0.35) to
100 is `20·p·log10(100/0.35) ≈ 49.1·p`: **24.6 dB at `p=0.5`** (matching the wave lane), 19.6 dB at
`p=0.4` (just under the ≥20 dB floor), 8.8 dB at the rejected `p=0.18`. `p=0.5` is therefore the
smallest exponent that keeps the modal lane's "harder hit is louder" as legible as the wave lane's,
and it is also the value this project started with — measured on the shipped `.dmnet`
(`ampScale=11478`, unchanged; `--modal-wav-dump`, real PCM peaks, not the log's clamped `peakDb`
which floors at −80 dBFS for exact silence):

| `J` [N·s] | source | peak¹ |
|---|---|---|
| 0.35 (`kImpactMinImpulse`) | `--modal-face-probe`, six faces | −24.3 dBFS |
| 1 | same | −19.8 dBFS |
| 3 | same | −15.0 dBFS |
| 6 (`kImpactRefImpulse`, the anchor) | same | **−12.0 dBFS** |
| 30 | same | −5.0 dBFS |
| 100 | same | −0.3 dBFS |

¹ The 4th-loudest of the 6 faces sorted ascending (Python's `statistics.median_high`, index 3 of
0..5) — not the textbook median (average of indices 2 and 3), which measures about 1.8 dB lower at
every row (e.g. −13.8 dBFS at the anchor instead of −12.0). The anchor is unaffected either way (it
sits within the ±3 dB tolerance under both definitions); this is a reporting/reproducibility note,
not a calibration correction.

`J=3` (a 1 kg drop from 0.5 m) is comfortably audible and nowhere near all-zero PCM; the realistic
range (0.35–100) spans **24.0 dB** measured (24.6 dB predicted by the formula above), matching the
wave lane. `100` N·s is roughly where a hit starts to reach the softclip knee, not a hard ceiling
below it: at `J=30` essentially nothing is compressed (~0.02% of a face's samples), and at `J=100`
the loudest face's peak (0.9998) implies a pre-clip amplitude of ≈1.55 — about 3.8 dB of gain
reduction on roughly 1% of that face's samples. Genuinely undistorted playback lives below that;
what `100` N·s buys is that only the loudest face of the hardest realistic hit brushes the knee, not
that nothing does. A harder blow than that is exactly what the `|x|>0.8` `tanh` softclip in
`ModalSynthRender` exists for, and 3D `RolloffGain` distance attenuation means only a very close,
very hard impact ever reaches it in practice. Re-anchoring at `J=1` (the number this project used before M76i) was rejected: `J=1` has
no physical grounding (it is not "one drop of anything" in particular), and combined with a linear
law it implied clipping the *entire* usable range, which is exactly the failure mode above.

**The anchor is measured on one mesh, not the asset population — and that gap is deliberately not
normalised away.** The −12 dBFS anchor above comes from a single mesh (the builtin cube) across its
six faces. Evaluating all 382 baked `.msfm` entries under the same conditions (reference material,
1 m real size, `k = C(kImpactRefImpulse)`) shows how far that one number generalises: **41 of 382
are silent at every band** (the same 41 `--modal-bake` already reports as `silent=`), and among the
rest the summed amplitude spans p10=0.569, median=1.925, p90=14.13, max=85.36 — a **27.9 dB**
p10-to-p90 spread. Direct probes agree: the cube (wood, `J=21.86`, −9.97 dBFS) and the M76i sphere
(tile, `J=15.21`, −5.47 dBFS) differ by **6.08 dB** once `C(J)` is divided out, and the *same* cube's
own six faces already span **16.3 dB** at `J=6`. Two things are true about this spread and both
matter: (a) part of it is physically correct — a different shape genuinely projects energy
differently toward a given face, which is the entire reason this feature map is conditioned on the
mesh in the first place, so a mesh that legitimately couples harder into a probed face *should* read
louder than one that does not; (b) **that is exactly why there is no per-mesh amplitude
normalisation** — flattening every mesh to the anchor's loudness would erase "the shape changes the
sound," which is the property §10.7 exists to produce. The rest of the spread, and especially the
41-mesh silent tail, is the same stage1 generalisation gap described two paragraphs above, not a
calibration defect to chase mesh-by-mesh; it is expected to shrink with ModelNet10, at which point
the anchor should be re-measured (README, "音量較正") rather than patched per mesh now.

**The demo's objects were fixed to have realistic mass, not to fit a chosen `p`.** `BuildModalShowcaseScene`
(`DemoContentAudio.cpp`; part of `DemoContent.cpp` until the M93g split) now sets each body's `RigidbodyComponent::mass` directly (wood 2 kg, metal 4 kg,
glass 1 kg, the M76i sphere 1.5 kg) instead of deriving 700–7,850 kg from `useDensity` on a solid
1 m³ collider — order matters: `p` was fixed first from the realistic-range argument above, *then*
the demo was made to actually produce realistic impulses, not the reverse. The resulting 20-impact
run (`--modal-demo --modal-wav-dump`, three decaying bounce sequences plus the sphere's single
landing) spans `J = 0.438` to `52.058` N·s and peaks from −33.4 to −5.5 dBFS — comfortably below
the softclip knee (`|x|>0.8`, ≈−1.9 dBFS; nothing pins to full scale) while each of the three
per-entity bounce sequences
is still strictly monotonic in peak dBFS as `J` decays. (The exact impact count is a fine-grained
consequence of the bounce physics — mass, restitution, and where each bounce crosses
`kImpactMinImpulse` — and is not itself an invariant; what the accept condition actually checks is
that every registered impact plays, which it does: 20/20, `belowMin=0`, `playFailed=0`.)

`ampScale` and `kModalImpulseExponent` are the only two knobs this calibration touches, and both
live outside the trained weights: `ampScale` is a `.dmnet` header field written by
`export.py --amp-scale`, and the weights-only FNV-1a hash that gates `.msfm` reuse
(`weightsHash`, computed over the weight+bias blob *before* the header is assembled) does not
change when only the header changes — confirmed by hash equality between the pre- and
post-calibration `.dmnet` and by `--modal-bake` reusing every `.msfm` entry (`bakeMsAvg` drops
from hundreds of ms to well under 1 ms on the second run) after `ampScale` moved. **No re-bake is
required after a pure calibration change.**

**Calibration cannot fix a mesh whose features never turn on.** `ampScale` is applied *after* the
mask gate in `BuildModes` (unpack → threshold mask logit → **only then** accumulate amplitude and
scale by `ampScale`), so a mesh whose learned feature map has every mask channel below threshold
in every band, every axis, every cell stays silent at any `ampScale` or any impulse. On the
shipped stage1 `.dmnet` this is not rare: **35 of 382 baked sub-meshes (9.2%)** are fully masked
off. This is a model generalisation gap — the network saw 124 training shapes — not a calibration
bug, and it is out of scope for M76i to fix (that is ModelNet10's job, §10.7 above). What M76i
does do is make the gap visible instead of silent: `--modal-bake` reports `silent=N` in its
summary line and tags each fully-masked-off mesh's per-line output with `silent`
(`ModalFeatureMapAllMaskOff()`, `ModalFeatureMap.h`, using the same mask-logit threshold as
`BuildModes`). `ModalSound.maskThreshold` (default from the `.dmnet` header, 0.5) is the mitigation
knob — lowering it admits more borderline mask channels — but it is a knob, not a fix: a mesh with
literally nothing above the raw logit floor stays silent regardless of where the threshold sits.

**None of this is simulation state.** `ModalSound` is `kComponentNoHash`; baking, the clip pool
and the cooldown table are side tables the tick never touches. `--modal-audio-log N` prints one
line per shaped voice and one per one-shot ("shot") for `tick < N`, plus a closing summary, and two
`--synth-input` runs produce byte-identical `[modal] t=` lines — the ordinary evidence, since ears
are not a test. `--no-audio` costs nothing (the update returns before the library is even asked).

| Format | Layout | Notes |
|---|---|---|
| `.mvox` | 72 B field-by-field header (magic/version/n/pad, origin/voxelSize/aabbMin/aabbMax/longestEdge, surfaceCount/interiorCount/reserved) + 32768 B occupancy | Written only by the C++ voxelizer; Python only ever reads it (`meshio.py`) |
| `.msfm` | Cooked-cache-style `vector<pair<meshName, ModalFeatureMap>>`, key order; `validCount` + `cellSlot[4096]` (nearest-valid-cell routing) + `feat` (fp16, valid cells only) | `kCookVersion` stays at 3 — this is an internal cache version bump, not a cooked-blob layout change |
| `.dmnet` | 256 B field-by-field header (dims, Mel range, log-amp/mask/ampScale calibration, reference material incl. `refSizeL`, 32 band centres, `weightsHash`, `paramCount`) + op table (Conv3d/ConvTranspose3d/ReLU/Add, 48 B/entry) + fp16 weights + fp32 biases | `assets/deepmodal/deepmodal.dmnet`, ≤ 4 MB, committed; resolved project-then-engine like shaders (`FindEngineDeepModalDir`) |

| CLI | Purpose |
|---|---|
| `--modal-voxelize --list FILE --out DIR` | Batch-voxelize a list of `builtin://` / `.off` / `.obj` / `.fbx` / `.glb` / `.gltf` sources into `.mvox` (the tool `tools/deepmodal/voxelize.py` shells out to) |
| `--modal-bake [--project DIR] [--modal-backend cpu\|d3d11cs]` | Headless: register every model under `assets`, bake every mesh through the installed backend, print one line per mesh (tagged `silent` if every mask channel is below threshold, §10.7.2) plus a `bakeMsAvg`/`silent=N` summary. `--modal-backend` is honoured here too (M76i; it used to be silently ignored and hard-coded to `cpu`) |
| `--modal-backend cpu\|d3d11cs` | Force a backend; an unbuilt `d3d11cs` warns once and falls back to `cpu` rather than leaving the library silently empty |
| `--modal-sync-bake` | Bake synchronously instead of through the worker/pump — verification runs need a deterministic "is it Ready yet" |
| `--modal-audio-log N` | Print shaped voices and one-shots for `tick < N`, plus a summary; the only way to inspect the pipeline without ears |
| `--modal-demo` | A scene with `ModalSound` boxes of three materials plus a fourth-material sphere (M76i, so the showcase can show a shape difference too — the three boxes alone are all the same cube mesh) for manual and `--modal-audio-log` verification |
| `--modal-wav-dump DIR` | Write every synthesised clip to `DIR\shot_*.wav` — the way to check "does it sound right" with numbers instead of ears |
| `--modal-face-probe` | With `--modal-wav-dump`: re-synthesise the first source's six faces (a real drop only ever lands on one) into `DIR\probe_<mesh>_<face>.wav`, the only way to measure "a different face sounds different" without a GUI. The probe impulse (`kModalPreviewDefaultImpulse`, shared with the Inspector's preview slider default) can be overridden with the `MYE_MODAL_PROBE_IMPULSE` environment variable for calibration sweeps (§10.7.2); unset, it costs nothing (only read inside the already-`--modal-face-probe`-gated branch) |

### 10.8 Destructible fracture (M80)

**What it does.** A designer selects a mesh, presses "Generate pieces" on `Destructible`, and gets a
Voronoi-split mesh that renders and collides as one rigidbody until something hits it hard enough,
at which point the struck cluster separates and falls apart as its own rigidbody. Full design
history (rejected alternatives, load-bearing decisions, per-sub verdicts) lives in
`plans\m80-destruction\spec.md` — this section only records the parts that are load-bearing for
future work on the engine.

**Pipeline.** Baking is a pure function (`FractureBake.h`): weld-and-check closedness → (reject, or
voxelize with `openMeshMode=1` and re-extract a closed surface via surface nets) → place `pieceCount`
interior seeds with the engine's `Pcg32` → cut a Voronoi cell per seed → clip the source mesh into
outer faces per cell, cut the shared bisector plane once per seed pair for the cap (mirrored, never
re-cut) → split disconnected shells into separate pieces → merge slivers below `minVolumeRatio` into
their largest-shared-face neighbour → convex-hull each piece → build the adjacency graph (shared
cap area). The result is a deterministic byte stream (`.mfrac`, assets-side with a `.meta`, `ByteWriter`/
`ByteReader`, magic `MFRC`) registered into `MeshLibrary` and `ConvexColliderLibrary` under
`guid://<mfracGuid>#frag<i>` / `#frag<i>#cap` / `#frag<i>#hull`. **`ConvexColliderLibrary::Clear()`
must be paired with `FractureLibrary::ReregisterAll()`** — `Clear()` drops shape=5 registrations and
a piece that resolves to null silently stops colliding (no error, just a piece the ball passes
through). `--fracture-demo` skips the file and bakes straight into memory (`fracture://demo_*`);
Debug and Release baking independently and still producing a bit-identical replay *is* the executable
proof that the split core is construction-order-independent.

**Runtime shape — root proxy.** `Destructible` (TypeId 64) lives on the source mesh's entity and
gets a `Rigidbody(compoundColliders=true)` if it doesn't have one; its own `Collider` (if any) is
removed. `BuildFracturePieces` creates, per baked piece, a child `Frag<i>` (`FracturePiece`, TypeId
65, `Collider(shape=5)` against the convex hull) and a grandchild `_cap` (inner-material
`MeshRenderer`, no collider). Before the first break `RenderSystem` draws only the root's original
mesh (`ShouldHideUnbrokenFracturePiece`); after `Destructible.broken` flips true it draws only the
pieces, permanently — the switch reads one hashed bool, so it costs nothing extra to check every
frame and can't disagree between Debug and Release.

**Load model and breaking (`FractureSystem`, tick order: after `CollisionSystem`, before the
structural-change flush).** Each piece's load is `L_i = C_i + damage_i`, where `C_i` is this tick's
summed shape-level contact impulse divided by `dt` (a per-shape breakout of the existing solid-contact
impulse, gated so physics only computes it when a `Destructible` exists in the world) and `damage_i`
is a permanent accumulator that only `ApplyFractureDamage` writes. An adhesion edge `(i,j)` snaps
when `max(L_i, L_j) >= strength * clamp(area_ij / avgArea, 0.25, 4)`. Snapped edges are re-run
through a union-find over the surviving graph; a cluster (the root, or a previously promoted leader)
that splits into two or more components keeps its largest-volume component in place (root) or the
component containing the existing leader (leader), and promotes the lowest-index piece of every
other component to a fresh `Rigidbody` reparented under the root's own parent (world pose preserved).
Mass follows `total_mass * component_volume / total_volume`; velocity follows the rigid-body field
`v + ω × (r_new − r_old)`. A kinematic root (e.g. a wall bolted to the world) keeps whatever stays
behind kinematic and always spawns dynamic leaders — this is how "shoot a hole in the wall, the rest
stays standing" is represented without a separate anchor system. Jobs (one per `Destructible`) are
processed **root-`EntityID.index` ascending** specifically so that the `onBreak` script event below
has a deterministic cross-object order; within one root, newly promoted leaders are delivered
**leader-piece-index ascending**.

**The six after-break behaviours** (`Destructible.afterBreak`, ticked per leader via
`FracturePiece.releaseTicks`, never applied to whatever stayed on the root): 0 keep forever; 1
destroy after `afterBreakTicks`; 2 zero every collider's `mask` after `afterBreakTicks` then destroy
after `fadeTicks` more (sinks through the floor, then vanishes); 3 linearly scale the leader to
(nearly) zero over `fadeTicks` then destroy; 4 drop the `Rigidbody` once `isSleeping` (the cluster
becomes static geometry); 5 destroy the oldest leaders (by `releaseTicks` descending, ties by index)
once this `Destructible`'s live-leader count exceeds `maxDebris`. All of it runs on tick counts, never
wall-clock time, so it replays identically regardless of frame rate.

**Scripting (ABI v22, M80l).** `ApplyFractureDamage(entity, point, radius, amount)` accepts either
the root or a piece; with `radius <= 0` it adds `amount` to the nearest piece's `damage`, otherwise it
distributes `amount * (1 - d/radius)` to every piece within `radius`. It writes synchronously at
call time, so calling it from `Update` breaks pieces that same tick and calling it from `LateUpdate`
defers the break to the next tick's `FractureSystem::Update`. `onBreak(state, ctx, piece, point,
impulse)` (new `MyeScriptDesc` field, both C++ `Script<T>::OnBreak` via `ScriptAPI.h`'s
`GetBreakFn<T>` and C# `MyeScript.OnBreak`) fires once per newly-promoted leader, to every script
component that already lives on the **root** entity; `piece` is the new leader, `point`/`impulse`
are the origin and load of whichever piece in that cluster carried the highest load (usually, but
not always, the one that was actually hit). Reading state (`broken`, `detachedCount`) needs no new
slot — the existing generic `GetComponentField` already covers it (decision ledger: don't grow the
ABI for things the generic accessor already reaches).

**Determinism and existence gates.** The split core, `.mfrac` round-trip, adhesion/union-find math
and the six after-break behaviours are all driven exclusively by hashed component fields and tick
counts — no wall-clock time, no hash-container iteration order, no floating-point path that isn't
`/fp:precise`. Physics only computes the per-shape impulse breakout, and `FractureSystem` only runs
at all, when at least one `Destructible` exists in the world — a scene with none is bit-identical to
the pre-M80 engine.

**Budget (measured, `plans\m80-destruction\bench.md`).** A single `Destructible` should stay at or
under **64 pieces** for the recommended default; the hard structural cap is **256 pieces / 32
neighbours** (silently trimmed at bake time, count recorded in the bake result). Because the whole
scene's destructibles share one 60 Hz tick budget, **multiple simultaneous breaks add up**: 8 objects
breaking in the same tick at 32 pieces each measured **16.4 ms** of physics + `FractureSystem` time
on the reference machine — comparable to the entire frame budget on its own. A gameplay system that
can trigger many breaks at once (an explosion hitting a wall of destructibles) needs to budget for
this the same way it would budget for any other O(pieces²) burst, e.g. by staggering triggers across
ticks rather than firing them all in `Update` of the same frame.

**Non-goals / v1 limits** (tracked in `plans\m80-destruction\spec.md` §3 "back-burner", carried
forward here so they don't get silently assumed fixed): a concave piece is approximated by **one**
convex hull, not a convex decomposition, so its collision volume is slightly larger than its visual
mesh; pieces are only **geometrically** closed (volume-preserving, near-zero vector area), not
**topologically** welded, so a fracture's seams can show a few-ULP gap under extreme close-up and
mid-simulation re-splitting (a "B" feature) isn't supported yet; a non-uniform scale on the
*destructible's own parent* combined with rotation is not guaranteed to separate correctly (the
piece-local math assumes the root's own rotation/scale, not an ancestor's); a broken skinned mesh
never regains bone-driven motion — once any piece separates, the whole model switches to rigid-body
pieces following their last bound bone permanently, and the pre-break bone *velocity* is not
transferred to the first tick of physical motion (v1 uses the root's velocity only); mid-tick
punch-through is not modelled — the tick that breaks a static wall resolves the incoming collision
against the wall's pre-break (in a kinematic case, infinite) mass, so a bullet stops or bounces on
the same tick the wall starts to come apart, and the departing pieces start from that tick's
rest/kinematic velocity rather than inheriting a share of the impact.

### 10.9 NavMesh (M82, extended in M84)

**What it does.** A designer drops a `NavMeshSurface` over the level, presses Bake, and `NavMeshAgent`s walk to a
destination over steps and slopes, around obstacles and each other, and across jump points. Recast Navigation
v1.6.0 is vendored under `external\recastnavigation\` (patches in its `PATCHES.md`). The decisions, the rejected
alternatives and the measurements are in [docs/adr/ADR-023-navmesh.md](docs/adr/ADR-023-navmesh.md); this
section records what future work needs to know.

**Components** (TypeIds 71-75, appended at the end of the registry; all hash-relevant except the debug flags):

| Component | Role |
|---|---|
| `NavMeshSurface` (71) | Bake box, agent size (`agentRadius`, `agentHeight`, `maxClimb` 0.3, `maxSlopeDeg` 45), `autoCellSize` (on by default), `tileSize` 48, `areaCosts[16]`, `navAsset` (`.mnav` GUID), link generation (`generateLinks`, `dropHeight`, `jumpDistance`, and the traversal / speed / jump height used by the generated links). All enabled Surfaces with the same `agentTypeId` form one group baked into one `dtNavMesh` (M84b) |
| `NavMeshAgent` (72) | `destination`, `speed`, `areaMask`, `navFilter` (`.navfilter.json`), `avoidanceQuality` 0-3, `isStopped`, `autoBraking`, `avoidancePriority`, `separationWeight`, `updatePosition`, `updateRotation`; runtime `status` (Idle / Moving / Arrived / NoPath / OnLink / Inactive / Stuck), `remainingDistance`, `pathPartial`, `desiredVelocity`, `nextPosition`. Requires a `CharacterController` (else `Inactive`) |
| `NavMeshObstacle` (73) | Box / Cylinder carved out of the mesh in the same tick. `carve = false` does nothing |
| `NavMeshModifier` (74) | Box that repaints the area at run time (not baked) |
| `NavMeshLink` (75) | Off-Mesh Link: Linear / Jump / Manual traversal; not baked into the `.mnav` |

**Agent Types and Surface groups (M84a / M84b).** `project_settings.json` holds `navAgentTypes` (name, radius, height,
max climb, max slope, drop height, jump distance; up to 16, id 0 fixed), edited in Project Settings. The simulation
never reads it: the editor copies the sizes into the Surface when the type is picked and again on Bake, and the
Inspector warns when they differ. Surfaces of one type are grouped UE-style: the leader (lowest entity key) supplies
cell / tile / cost settings and the `navAsset`, the bake covers the union of the boxes, and walkable cells are clipped
to the boxes (`kNavBakeVersion` 2). Only the leader's `.mnav` is loaded at run time; Obstacles, Modifiers and Links
apply when they are inside any box of the group.

**Query filters (M84c).** A `.navfilter.json` asset overrides the per-area cost (0 = keep the Surface cost, 1..1000)
and can exclude areas, like UE's NavigationQueryFilter. An Agent references one by `navFilter`; `dtCrowd` filters are
allocated per (areaMask, navFilter) pair, up to 16 (the last is shared beyond that). The file content is outside the
world hash and protected by the provenance content hash, like `.physmat.json`.

**Agent control (M84d).** `isStopped` keeps the path and decelerates to speed 0 (not counted as Stuck);
`autoBraking = false` and `avoidancePriority` (a weighting of the separation / avoidance share; equal priorities
match upstream bit for bit) are Recast patches 5 and 6. `updatePosition = false` stops writing `moveInput` and the
crowd re-reads the real position every tick. `NavSystem::Warp` moves the Transform and the crowd agent in place;
`CalculatePath` returns a fixed-size path (256 polygons + 256 corners) and `SetPath` installs it without re-planning,
refusing stale or foreign paths and paths during a crossing.

**Link generation (M84e).** With `generateLinks` on, the bake walks the boundary edges of the baked mesh and adds
one-way drop links (a lower surface below the edge, deeper than `maxClimb` and within `dropHeight`) and two-way jump
links (a surface across a gap of at most `jumpDistance`, edge to edge, within `maxClimb` in height). Candidates
blocked by input geometry at waist height, or reachable on foot within twice the link length, are dropped; nearby
candidates are merged; at most 4096 per bake. Generated links are stored in the `.mnav` (format 2; format 1 still
loads) and marked by the top bit of `key` / `userId`; `NavSystem` appends them to the hand-placed links every tick,
so they share the TileCache, snapshot and hash path. Their traversal is read from the leader Surface when a crossing
starts (no re-bake needed). With generation off, the bake input hash is unchanged.

**Tick position.** `NavSystem::Update` runs in the fixed-tick loop after acoustics + `AgentSystem` and before
animation (own `if (stepSim)` block): (1) lazy-load `.mnav` when a Surface's (entity, asset) changes (2) apply
Obstacle / Modifier / Link diffs to the TileCache and `Commit` synchronously (3) sync Agents into `dtCrowd` in entity-key
order (4) `dtCrowd::update(1/60)` (5) write the desired velocity into `CC.moveInput` and the state into the Agent.
`NavSystem::PostPhysics` runs after physics (3.6) and overwrites the position of Agents that are crossing a Link.
A scene with no NavMesh component leaves the RNG, the world hash and the snapshot Nav section unchanged.

**Snapshot.** `SimSnapshot` has a Nav section (`kSimSnapshotVersion` 29 when it was added; 33 after M84): `NavTileStore` state (replaced layers,
obstacles / modifiers / links, slot table, per-slot salts; state version 4), every `dtCrowd` agent including its
`dtLocalBoundary`, and the Link-crossing state in `NavAgentSlot`. Restoring rebuilds `dtNavMesh` from the layers and
re-adds every tile in key order, because `dtNavMesh` link order depends on `addTile` / `removeTile` history. Path
requests finish inside one `dtCrowd::update` (Recast patch 1), so no half-finished `dtPathQueue` exists at a tick
boundary. Debug, Release and `Server.exe` produce identical hashes (`--nav-demo` in `replay_verify`).

**Character step-up.** `CharacterController.stepOffset` (default 0.3, multiplied by `|scale.y|`) climbs a step of up to
that height regardless of speed. The Surface picks `cellSize` / `cellHeight` from the agent size and slope limit so
`maxSlopeDeg` and `maxClimb` take effect as written; the NavMesh step limit can still exceed `maxClimb` by less than
one cell, and the remaining mismatch is shown as `Stuck` (no progress for 60 ticks). `Stuck` is a display and a one-time
WARN only: the Agent keeps pushing and returns to `Moving` when progress resumes. An Agent whose progress has stopped
becomes `Arrived` when it is within max(`stoppingDistance`, 2 x `radius`) of the destination, or touches an Agent that
already `Arrived` at the same destination (chained in entity-key order), so a crowd sent to one point all arrives.
An Agent that touches (within 3 x the sum of radii) a nearer Agent heading to the same destination stays `Moving` and logs no WARN;
only the head of a blocked queue becomes `Stuck`.

**Display.** The mesh is drawn as a translucent area-coloured fill plus outline by `NavDebugView` on the render-frame
side, so it appears while editing and while playing through one path. Fill and outline follow the walkable surface
(the baked layer cell heights), not the polygon plane, so the top of a 0.3 m step and a slope are painted at their
real height; the triangles are split only where the plane and the layer differ by more than 0.04 m. Fill and outline are
drawn after the post-process resolve, so the area colours and the outline colour reach the screen unchanged by the tone
mapper (§6.14 *Overlay lines and fill*). Golden `nav`
(`--nav-demo`, frame 120) is in `shot_verify`.

**Scripting (ABI v24).** `NavSetDestination`, `NavStop`, `NavGetAgentState` (agent state); `NavFindPath` (corner list,
`outPartial`), `NavSamplePosition`, `NavRaycast`, `NavFindRandomPoint` (uniform in the circle via the world `Pcg32`, up to
16 tries, snapped to the nearest polygon; consumes no RNG when there is no Surface or `radius <= 0`; the point is
not guaranteed to be connected to the centre); `NavCompleteLink` (finishes a Manual Link). ABI v26 (M84d2) adds
`NavWarp`, `NavCalculatePath`, `NavSetPath` (POD `MyeNavPath`, 4112 bytes) and `NavFindPathFiltered` /
`NavSamplePositionFiltered` / `NavRaycastFiltered` / `NavFindRandomPointFiltered`, which take a `navFilter` GUID (0 =
none, same result as the v24 slot). Warp and SetPath change the crowd immediately. Queries read the state
confirmed by the previous tick's `NavSystem::Update`, so the first tick after loading a scene returns 0. The `y` of
`NavSamplePosition`, the `NavFindPath` corners, the `NavRaycast` hit point and `NavFindRandomPoint` is the walkable surface
height from the baked layers (`NavTileStore::SampleSurfaceHeight`), within 0.1 m on steps and slopes up to 45 degrees at the
default cell size; the polygon plane alone is off by 0.4 m. The polygon is still a plane, so Detour's own values (the
`dtCrowd` agent position y) are not corrected (ADR-023 decision 13).

**Future run-time re-bake.** Not implemented. `NavCollectTriangles` + `NavBakeTile` (Editor-independent) and
`NavTileStore::ReplaceTileLayers` + `Commit` are the insertion points; the call order and the open items are in
ADR-023 ("将来の実行時再ベイクの足し方").

**Known limits.** Static geometry is baked in the editor only (a breakable wall is an Obstacle). A partial path
reports `Arrived` 60 ticks late. The translucent fill is unverified on the CI WARP adapter. Generated links only
cover a drop straight below an edge and a jump to the same height (no jump-then-drop), and cannot be excluded per
object. `CalculatePath` paths longer than 256 polygons are cut.

**GridAgent2D (M94u, TypeId 91).** The 2D counterpart of `NavMeshAgent`, on a Tilemap instead of a NavMesh (no Recast). It has the same `destination` / `hasDestination` / `status` names and values (`navagentstatus`: Idle / Moving / Arrived / NoPath / Stuck / Inactive),
and the behaviour tree's `MoveTo` falls back to it when the entity has no `NavMeshAgent` (distance to arrival is measured in XY). `GridNavSystem` runs at the NavSystem phase, right after it. A walkable cell is empty in the collision layer with solid ground (one-way included) directly below. Edges: walk left / right (cost 10),
fall (10 + height), jump (rise ≤ `maxJumpHeight`, run ≤ `maxJumpLength`, the cells on the way empty, cost 20 + run + |dy|; a hop that could simply be walked is not an edge). A* uses a binary heap with the total order (f, g, cellKey), so ties are deterministic. At most **4096 expansions a tick**; past that the agent follows a partial
path to the reached node nearest the goal (smallest h, g, cellKey) and status stays Moving (NoPath only when the open list runs dry). Output is `CharacterController.moveInput.x = ±speed` and, on a jump edge, `jumpSpeed`; without a CC the agent is Inactive. It keeps only the next cell and a few follow-up fields (all hashed), replans when it reaches the next cell, the goal cell changes,
`replanInterval` (30) ticks pass or an edge stops holding, and never in the air. A goal or start cell that is not walkable moves to the nearest within Chebyshev distance 2.

### 10.10 AI Perception (M83)

**What it does.** A character with `AIPerception` sees, hears, feels damage and touch, remembers what it perceived and
predicts where a lost target went. Targets carry `AIStimulusSource`. Decisions and measurements are in
[docs/adr/ADR-024-ai-perception.md](docs/adr/ADR-024-ai-perception.md).

**Components** (TypeIds 76-77, appended; hash-relevant except `drawDebug`):

| Component | Role |
|---|---|
| `AIPerception` (76) | Sight (`sightRadius`, `loseSightRadius`, `fovDeg` full angle, `eyeHeight` world metres above the entity, `autoSuccessRange`, `losLayerMask`), hearing (`hearingMode` Distance / Acoustic, `hearingRange`, `hearingThreshold`), damage / touch switches, faction (`faction` 0-31, `hostileMask`, detect enemies / neutrals / friendlies), `forgetTicks`, `predictionTicks`. Results: up to 8 `percepts` (target, current and last senses, last position and tick, strength, velocity, predicted position) sorted by target entity key, plus `perceivedCount` / `seenCount`. Pending noise / damage reports are also fields |
| `AIStimulusSource` (77) | `faction`, the height of the point that is seen, and whether it can be seen / heard / touched. Entities without it are never seen |

**Rules.** Forward is the world matrix +Z; the eye is the position + (0, `eyeHeight`, 0). Faction attitude: same faction =
friendly, a set bit in `hostileMask` = hostile, otherwise neutral. A target already seen last tick is kept until
`loseSightRadius`. Line of sight casts one ray from the eye to the target point against non-trigger colliders on
`losLayerMask`, ignoring the observer's own body (itself, ancestors, descendants) and the target's body; at most 16 rays
per observer per tick, nearest first (count-based so every machine gives the same result). Distance hearing judges
`PerceptionReportNoise` at the call by `loudness * (1 - distance / range)`; Acoustic hearing reads the same entity's
`AcousticListener` for sounds the acoustic field delivered this tick. Damage (`PerceptionReportDamage`) is not filtered
by faction. Touch = the previous tick's solid contacts between the two bodies, or overlapping CharacterController
capsules. One noise and one damage per observer per tick are kept (the strongest, earliest on ties). Velocity comes from
two sightings at most 10 ticks apart; `predictedPos = lastSensedPos + velocity * min(age, predictionTicks) * dt`.

**Tick position and state.** `PerceptionSystem::Update` runs at phase 3.4a (after acoustics, before NavMesh), reading the
previous tick's world matrices, gated only by `stepSim`. The system holds no state: results and pending reports live in
the component, so the World section of `SimSnapshot` (version 30) carries everything and no extra section exists. A
scene with no `AIPerception` leaves the RNG and the world hash unchanged. `--perception-demo` is covered by
`replay_verify` (Debug / Release / `Server.exe`, snapshot stress) and the golden `perception`.

**Scripting (ABI v25).** `PerceptionReportNoise`, `PerceptionReportDamage`, `PerceptionGetCount`, `PerceptionGet`
(`MyePercept`, same 64-byte layout as `AIPercept`), `PerceptionCanSee` (immediate check, writes nothing). Scripts read
the results written by the previous tick's perception phase.

**2D (M94u).** `AIPerception.forwardAxis` (appended, hash-relevant; 0 = +Z as above, 1 = +X, turned by the entity's Z rotation) makes sight work in a side view; `eyeHeight` stays on Y, and the gizmo draws the cone in XY. Line of sight also sees tile and SpriteShape2D boxes.

**Known limits.** Sight is a cone with one ray to one point (no partial visibility). Prediction is a straight line. The
SceneView gizmo draws the cone on the horizontal plane at eye height. `AgentBrain` still uses its own sensors.

### 10.11 Behavior Tree (M85)

**What it does.** A `BehaviorTree` component runs a `.bt.json` tree against a `.bb.json` Blackboard, in the shape of Unreal's
Behavior Tree: the running node is kept between ticks and Decorators with an Abort mode interrupt it. Decisions, the
differences from Unreal and the list of known limits and unverified points are in
[docs/adr/ADR-025-behavior-tree.md](docs/adr/ADR-025-behavior-tree.md).

**Assets.** `.bt.json` (nodes, parameters, Decorators, children, and each node's editor position) and `.bb.json` (keys of type
Bool / Int / Float / Vector / Entity, optional initial value and `eventName`, up to 64 keys). A tree references one
Blackboard by GUID. Because positions live in the tree file, a layout-only edit also changes the provenance content hash.

**Nodes.** Composite: Selector, Sequence, SimpleParallel (Immediate / Delayed). Decorator (stacked on a node, up to 8):
BlackboardCondition (Abort None / Self / LowerPriority / Both; the last two only under a Selector), Invert, Cooldown, Repeat,
Timeout. Task: MoveTo (`failOnStuck`), Wait, RotateTo, SetBlackboard, ClearBlackboard. AI: FindRandomPoint, FindNearestTarget,
SearchArea, FindTarget. Gameplay: PlayAnimation, SendEvent. Tree: SubTree. Patrol. Custom: CppTask, CsTask. A tree has up to
1024 nodes and depth 64.

**Components** (TypeIds 78-79, appended): `BehaviorTree` (78: `tree`, `enabled`, `drawDebug`, four Entity-key initial values,
read-only `status`, `activeNodeId`, `lastAbortTick`) and `PatrolRoute` (79: up to 32 local-space points with a wait time each,
mode Loop / PingPong / Once). `activeNodeId` is the id in the **executed tree after SubTrees are expanded**, which equals the
asset id only for trees without SubTree.

**Tick position and state.** `BehaviorTreeSystem::Update` runs at phase 3.4a2 (after perception, before NavMesh), entities in
key order. A tree that finishes restarts on the next tick. At most 256 node visits per entity per tick
(`kBtMaxStepsPerTick`, a count rather than time so every machine agrees). Abort conditions are polled at the start of each
tick instead of reacting to Blackboard writes. Runtime state is a system table, carried by the `'BT01'` section of
`SimSnapshot` (`kSimSnapshotVersion` 34 when added, 39 after M85), included in the hash only when a BT exists, so scenes
without one are unchanged. `AgentBrain` is untouched and may coexist (the Inspector warns).

**Event queue.** An event sent at tick N (BT `SendEvent` node or `BtSendEvent`) is delivered at the start of tick N+1, ordered
by sender entity key then send order, at most 256 per tick; a Blackboard key with `eventName` receives it, and scripts read
it with `BtEventCount` / `BtGetEvent`.

**Tasks from code.** C++: `REGISTER_BT_TASK(T, FIELDS(...))` with a POD state of up to 112 bytes held in the BT table (inside
the snapshot, hash and replay coverage). C#: a class marked `[BtTask]`; it is outside the determinism guarantee, runs only
on the C# lane (never in record / verify / Net / re-simulation, where it returns Failure) and the editor says so.

**Scripting (ABI v27).** See the ABI section: Blackboard read / write by name hash, event send / read, `AnimatorPlay`
(force an Animator state, optionally blended over a number of ticks), `BtRestart`.

**Editor.** The Behavior Tree window (opened by double-clicking a `.bt.json`): node palette, canvas with pan and zoom, a
Blackboard panel, an Undo stack of its own, validation errors on the nodes, and a live view while playing or scrubbing the
timeline (running path, last Abort arrow, Blackboard values). With `drawDebug`, SceneView shows MoveTo destinations,
SearchArea points and the running task name. The demo is `--bt-demo` (patrol, spot, chase, search, return), covered by the
`bt` job of `replay_verify` (Debug / Release / `Server.exe`, snapshot stress) and the golden `bt`.

**Known limits.** SubTree is expanded flat (1024-node limit, same Blackboard required), Patrol always resumes at the nearest
point, the Unreal rules the design follows were written from memory and not checked against the documentation, and the
full list is in ADR-025.

### 10.12 Compute.ForEach (M91, ADR-030)

One kernel source, `assets/shaders/kernels/<Name>.kernel.hlsl`, runs on the GPU (cs_5_0), as a C++ CPU function and as a C# CPU function. Buffers carry a **kind**:
**State** is simulation state and always runs on the CPU, synchronously; **Fx** is presentation state and may run on the GPU. The call looks the same from C++ (`Compute::ForEach(ctx, ...)`) and C# (`Compute.ForEach(...)`).
The bit-for-bit Debug / Release / CI (WARP) contract (§11) is the reason: on a real GPU (RTX 3060) `a*x+y` differs from the CPU by up to 64 ULP (fused multiply-add), while WARP gives 0 ULP.

**Kernel file.** `#include "kernel_common.hlsli"`, optional `KERNEL_PARAMS(P) { ... }`, then `KERNEL(Name, P, RW(T,a) RO(U,b)) { ... }` — one kernel per file, file name = kernel name, **no comma between `RW(...)` / `RO(...)`** (FXC has no variadic macros).
The first argument is `RW` and its length is the range of `id`. `params` is a one-element `StructuredBuffer<P>` (4-byte packing, so the C++ / C# struct layouts agree). `id` is a `KernelId`; `RW` is indexed by `id` only, `RO` returns a zeroed `T` out of range.
The count must equal the kernel's argument count; the C# helpers are hand-written overloads for 1–4 buffers, the C++ `Compute::ForEach` is variadic with no fixed cap (5 or more is untested). The kernel must write only its own element, read no other element's current write, and not touch engine APIs, RNG or logging; randomness comes from `HashU32(seed, id)`.

**HLSL subset** (`KernelLint`, rules KL001–KL028, errors read `file(line): error KL005 [swizzle]: ...`; a violating kernel fails on every target). Types `float` / `int` / `uint`, their 2–4 vectors and structs of them; components `.x .y .z .w` only; float literals need `f`;
no arrays, matrices, `bool` variables, swizzles, `double` / `half`, `groupshared`, barriers, atomics, textures, attributes, `out` / `inout`, assignments inside expressions, `#define`; integer `/` `%` only by a non-zero literal; float → int only through `FloatToInt` / `FloatToUint`
(NaN → 0, saturating, truncating). Functions: `min max clamp abs saturate lerp step smoothstep floor ceil frac sqrt rsqrt rcp dot cross length normalize distance sign sin cos`, plus `HashU32` / `HashToUnitFloat`.
`rsqrt` / `rcp` are approximate on the GPU and exact on the CPU. Signed-integer overflow is the author's responsibility (use `uint`).

**C# CPU version.** The engine converts the subset to C# (`assets/scripts/Generated/Kernels.gen.cs`, namespace `MyeKernels.<Name>`) and Roslyn compiles it with the scripts, so a C#-only project needs no MSVC. A C# call always uses the C# version and a C++ call the C++ version.
The C# output is **byte-identical** to the C++ CPU version for every whitelisted function across six JIT configurations (ADR-030 D24 has the list and how to rerun it).

**Declaration.** A script must declare the kernels it calls: `COMPUTE_KERNELS(Swarm, "ParticleUpdate");` (C++) or `[ComputeKernels("ParticleUpdate")]` (C#). A call to an undeclared kernel — or from outside a script callback, such as a behaviour-tree task — **fails without running**.
The declaration table is swapped together with the module on DLL load / hot reload, so it is the same generation as the code.

**Where it runs** (`DecideExecution`; an undeclared caller is rejected before every row):

| Buffers | Execution | Result |
|---|---|---|
| any State | Auto / Cpu | CPU, synchronous, if the kernel passes the subset check, a CPU version exists and the source hash matches; otherwise fails (returns 0 and logs) |
| any State | Gpu | refused |
| State in an `RW` slot with any Fx argument | any | **fails** (MixedKinds): Fx data must not leak into simulation state. A State read (`RO`) feeding an Fx write is allowed |
| all Fx | Auto | GPU (asynchronous) when the device exists, count ≥ `gpuMinElements` and the per-tick budget allows; else the CPU version; with no CPU version the GPU regardless of the thresholds; on a hash mismatch the GPU plus a warning |
| all Fx | Cpu | CPU, or fails |
| all Fx | Gpu | GPU; with no device the CPU version stands in (one warning), or fails |
| all Fx | any | during a resim: nothing, returns Skipped |
| any | any | `--compute-force-cpu`: Fx runs on the CPU too. A `kernelOverrides` entry `"cpu"` turns Auto into Cpu for that kernel |

The budgets (`gpuMinElements`, the per-tick dispatch count and upload bytes) apply to Auto only. No wall-clock time is used in a decision. WARP is never used. A failed GPU dispatch falls back to the CPU version (one warning).
Job handles: 0 = failed, 1 = finished synchronously, 2 = Skipped, `0x100 + n` = an asynchronous GPU job. **An Fx job handle, `Status()` / `Target()`, `Read` result or buffer handle must not be stored in a field or used to branch simulation** (State and Fx have separate slot tables and numbering, so Fx never moves a State handle; compute A/B detects violations).

**Buffers.** `CreateBuffer(count, kind)` returns a 64-bit handle (generation + slot, lowest free slot of its own State / Fx table; one bit of the generation marks the kind). It returns 0 when `count` is 0 or above 4,194,240 elements, `stride` is not a multiple of 4 or exceeds 2048, one buffer exceeds 128 MiB, 1024 slots of that kind are taken, or the State total exceeds `stateTotalBytes`.
A buffer belongs to the entity of the script that created it and is freed when that entity is destroyed; everything is freed on Play stop and scene load. State lives only in a CPU array; Fx has a CPU mirror plus a GPU buffer uploaded when dirty. `Read` of an Fx buffer returns the latest
completed result (a few frames old, three staging buffers); `Wait` stalls on purpose. Recovery from device loss (§6.13) rebuilds the Fx GPU buffers from the CPU mirrors.
The engine keeps two stores: the game store (State is in the snapshot and hash) and a C# store (no hash, not snapshotted, like every C# component).

**Source hash.** FNV-1a 64-bit of the kernel text with one BOM and the CR of each CRLF removed. The GameLogic build embeds it in `Kernels.gen.cpp`, the engine compares it with the file on disk, and C# embeds the hash it converted from. A mismatch makes State refuse to run (data untouched)
and the inspector says "CPU version is stale — rebuild GameLogic" (C++) or "waiting for C# recompile". Saving a `.kernel.hlsl` recompiles the GPU shader and the C# scripts automatically; C++ needs a GameLogic rebuild.
External projects get their C++ kernel table generated from `<project>/assets/shaders/kernels` by [Rebuild Scripts]; the engine's own kernels are not visible to them.

**Simulation integration.** State enters `SimSnapshot` as the CMP section (v50, after BT and before World; State table only, Fx is never captured or restored) and `WorldHash` as a source (slot order; generation, owner, shape and contents, hashed as 8-byte words in 4 lanes). An empty store adds nothing, so scenes without State keep their old hashes.
`tools\replay_verify.bat` has a `compute` job (Debug stress, Release, Server) and **compute A/B** (`computeab`: recorded with Auto, verified with `--compute-force-cpu`; `kCfgComputeForceCpu = 1u << 5`). An Fx leak into State fails at tick 0.

**Settings** (`project_settings.json`; a missing key is the default, an invalid value is the default plus a warning):
`"compute": { "gpuMinElements": 4096, "cpuMaxChunks": 0, "fxUploadBytesPerTick": 8388608, "fxDispatchPerTick": 64, "stateTotalBytes": 8388608, "kernelOverrides": { "<Name>": "cpu" } }`.
`stateTotalBytes` (8 MiB) is read once at startup because it decides whether an allocation succeeds. At 8 MiB the State hash costs 5.7 % of a tick in Release (16 MiB: 8.8–11.1 %). `cpuMaxChunks` 0 = unlimited.

**Inspector.** A script's inspector has a **Compute** fold-out (C++ and C#): for each declared or observed kernel it shows the state (not run / ran / failed: undeclared / declared but no kernel / subset violation), the last target, element count, upload / readback bytes, CPU ms (GPU: count), version agreement and an Auto / CPU override. The override is per kernel
and applies to every script using it; Project Settings has "save as project default". Observation is display-only data, outside the snapshot and the hash.

**Numbers.** ABI **v29** (164 → 174 slots, appended after `AnimatorGetState`: `ComputeCreateBuffer`, `ComputeReleaseBuffer`, `ComputeWriteBuffer`, `ComputeReadBuffer`, `ComputeForEach`, `ComputeJobStatus`, `ComputeJobTarget`, `ComputeJobWait`, `ComputeRegisterManagedKernels`, `ComputeSetManagedDeclarations`;
`MyeScriptDesc` gains `kernelNameCount` / `kernelNames`, `MyeScriptModule` gains `kernelCount` / `kernels`; the v21 compute ABI is unchanged), **SimSnapshot v49** (v50 after review round 1: State table only), configBits bit 5. A `GameLogic.dll` built for `apiVersion` 28 is refused; external projects must rebuild.
Demo: `--compute-demo` (a C++ State flock, a C++ Fx spark field drawn with `DebugDrawLine`, and a C# State flock).

**Known limits.** `ReloadHub` calls `CompileScripts` synchronously, so Roslyn stalls the frame for a few seconds after a kernel save. On a real GPU the Fx results differ from the CPU (up to 64 ULP in the measured case) — by design, since only Fx may use the GPU. The C# lane is outside replay coverage.

### 10.13 2D assets, simulation state and limits (M94, ADR-033)

Rendering is §6.15 and the physics / AI are the end of §10.5, §10.9 and §10.10; this section holds what the lane stores, what of it is simulation state, how to run it, and everything it does not do in v1.

**Assets.** All are appended to `AssetType`, classified by longest suffix, registered in `RegisterAssetLibraries`, watched by `ReloadHub` (the `.meta` is the exception) and created from the Project window's Create menu.

| File | Content | Library | Reload |
|---|---|---|---|
| `.meta` `tex.sprites[]` (plus `filter`, `pixelsPerUnit`) | slices, pivot, border | `SpriteLibrary` | explicit: the Sprite Editor / Inspector Apply call `SpriteLibrary::Register` (a `.meta` alone is not watched) |
| `.spriteanim.json` | frame list | `SpriteAnimLibrary` | ReloadHub |
| `.tilepalette.json` | tile definitions | `TilePaletteLibrary` | ReloadHub |
| `.tilemap.json` | grid, layers, cells | `TilemapLibrary` | ReloadHub (all chunks dirty, overrides kept) |
| `.shape2d.json` | polygon / edge points | `ShapeLibrary2D` | ReloadHub (static collection cache dropped) |
| `.spriteshape.json` | edge / fill profile | `SpriteShapeLibrary` | ReloadHub |

**Sprites in the `.meta`.** `tex` gains `filter` (0 auto = linear / 1 linear / 2 point), `pixelsPerUnit` (default 100) and `sprites`: `{ "id", "name", "rect": [x,y,w,h] (px, top-left origin), "pivot": [0..1] (bottom-left origin), "border": [l,b,r,t] }`. Defaults are not written, so a texture with no sprite settings has a byte-identical `.meta`.
`id` is 1 or more, unique in the texture, assigned as maximum + 1 and never reused, even by "Delete Existing" re-slicing (an old `Sprite2D.sprite` shows magenta rather than another picture). A rect with w = h = 0 means the whole image. A duplicate id in a hand-edited `.meta` is "last wins" with a warning.
The **Sprite Editor** (double-click a texture; formats stb cannot read, such as `.dds`, still open the OS default) has grid slicing, automatic slicing (connected components of alpha > 0), rect add / delete / drag, nine pivot presets plus custom, borders, names, PPU and filter, a Point-sampled canvas, its own 128-step Undo and Ctrl+S / Apply.

**Sprite animation.** `.spriteanim.json` is `{ "spriteanim":1, "name", "frames":[{"sprite": AssetID, "ticks": ≥1}] }`; length = Σticks. A controller state may carry `"sprite": <AssetID of the .spriteanim.json>` (exclusive with `"skel"`, which loses with a warning; `"clip"` may coexist), so transitions, typed parameters, `hasExitTime` / `loop` / `speed`, `AnimatorPlay`
and the BT's PlayAnimation all work unchanged. **The current frame is derived** — a binary search of `stateTimeTicks` in the cumulative ticks — so no new simulation state exists. During a transition the destination's frame is shown once `transitionTick × 2 >= transitionDuration` (no blending; duration 0 is recommended). It is written to the controller entity's own
`Sprite2D.sprite`, otherwise the first descendant that has one (depth first, not entering a subtree with another Animator), **every tick**, so a script that sets `sprite` is overwritten next tick. `clipEvents` are keyed by the `.spriteanim.json` `name` and fire by the same `(old, new]` rule as skeletal clips (kinds script / sound / effect / noise; the position is the controller entity). Blend trees are not available for sprites.

**Tilemap data.** `.tilepalette.json` tiles: `id` (1..65535), `name`, `sprite`, `collider` (0 none / 1 grid), `oneWay`, `hp` (0 = unbreakable), `destroyedTile`, `destroyEffect` (a prefab), and optional `rule` (variants with an 8-character `neighbors` string of `x` same tile / `o` empty / `.` any, in the order NW N NE W E SW S SE, N = +y; first match wins) and `anim`
(`ticksPerFrame`, `frames`). `.tilemap.json` has `palette`, `cellSize`, and up to 8 layers (`name`, `sortingLayerId`, `orderInLayer`, `collision`, `chunks`) of 16×16-cell chunks (empty chunks are not written). A cell is a `uint32`: bits 0-15 `tileId` (0 = empty), 16 flipX, 17 flipY, 18-19 rotation (0/90/180/270), 24-31 damage.
Row 0 is the bottom; coordinates run −32768..32767 (outside returns false). `Tilemap` (84, hash-relevant) holds the asset, a collision `layer` and `mask`, `friction`, `physMaterial` and `showCollision`; the origin is the entity's world position (cell (0,0) left-bottom corner) and **world scale is ignored**.

**Tile drawing.** The sprite's rect is stretched over the whole cell (not the Unity original-size-plus-pivot placement; identical for 16 px art in a 1-unit cell). Flip first, then 90° counter-clockwise rotation, by swapping UV corners. Chunks are baked into vertex lists per chunk and only re-baked when dirty (`DirtyEpoch` over the Tilemap, palette and `SpriteLibrary` epochs); under an orthographic camera chunks outside the view are not submitted.
Evaluation order **anim > rule > sprite**; neighbours are the effective cells of the same layer (overrides included, reading into adjacent chunks) and "same" compares the tile id only. Animation is `(simTick / ticksPerFrame) % frames`, so **in Edit mode (the sim tick does not advance) an animated tile stays on frame 0**. Rules and animation are derived at draw time and never touch the simulation, collision does not depend on the variant.

**Tile collision.** For each collision layer, cells with `collider != 0` are merged along rows into boxes (one-way tiles into a separate set), cached per chunk. The boxes are handed to `PhysicsSystem` through `AddStaticShapeSource` with a **narrowing** step (`CollectWithin`): only chunks within (2 ticks of velocity + 2 m) of anything moving (bodies including sleeping ones but not kinematic, compound children, XPBD particles, characters), and the broadphase drops static-static pairs. Order is owner index → layer → chunk (cy, cx) → normal → one-way. A 100×50 floor is 350 boxes; one physics tick was 0.82× the `--physics-demo` figure (4.6× before narrowing).

**Tile simulation state.** The asset is the initial value; the only simulation state is the table of cells written since: `TilemapSystem::OverrideStore`, a sorted array of `(entity index, generation, layer, cellKey) → uint32` (cellKey packs each axis + 32768 into 16 bits, cy in the upper half). `SetCell` / `FillRect` / `DamageCell` (script ABI and C++) write it; a write equal to the asset value removes the entry. It is in `WorldHash` as a
content-gated SimSources source and in `SimSnapshot` as the 'TM2D' section (after Compute, before World); **a scene with no Tilemap changes neither one by a single byte** (presence gate). After a restore every chunk is re-baked and the collision cache dropped; entries of a destroyed Tilemap entity are discarded at the end of the tick. Changing a tile id wakes the sleeping bodies near it (a floor that vanishes drops its ball). `DamageCell`
adds to the damage byte; at `hp` the cell becomes `destroyedTile` (flip / rotation kept, damage 0) and `destroyEffect` is queued for the tick-end effect spawn at the cell centre; `hp == 0` does nothing. Edits made in the editor (Tile Palette window) go through `TilemapLayer::SetCell` + `TilemapLibrary::Register`, never the override table, and are disabled while playing.

**Tile Palette window.** Tools Select (range + Delete only, no move / copy), Brush, Erase, Fill (4-connected; over the limit nothing is written and a warning shows; rectangle limit 262144), Rect and Pick; flip / rotate; layer list; adding tiles (from a sprite, in bulk from a sliced texture, delete) and rule / animation editing; two Undo histories (map and palette) with Ctrl+Z going to whichever changed last. While open, a
left click in the 2D Scene View paints ("Paint in Scene View", default on); keys S B D G U I act when the window is focused or the cursor is over the Scene View, Ctrl+S / Z / Y only with the window focused. The Scene View is shown through the editor camera's ACES, so its colours look pale (the colour contract applies to the game camera).

**Shapes and profiles.** `.shape2d.json` is `{ "shape2d":1, "points", "closed", "edgeRadius", "depth" }`. `.spriteshape.json` is `{ "spriteshape":1, "fill", "edges":[{"angleFrom","angleTo","sprite"}], "height" }`. `SpriteShape2D` (89, hash-relevant) adds `points[24]`, `closed`, `smooth`, `collider` (an edge chain of thin boxes, half thickness 0.1, z thickness 1, layer 0 / mask all, through the same supplier,
rebuilt from the world pose each tick and cached by a content hash of the points), `oneWay`, and the sorting fields. A change of points does **not** wake sleeping bodies (the cache is derived and is not in the snapshot; a wake decided from its diff would differ after a restore). Point editing for Line2D / SpriteShape2D / Shape2D is shared (`EditPointList`): drag, click an edge to add, Delete to remove the selected point, Esc to deselect.

**Camera2DFollow** (92, hash-relevant; runs in the PostPhysics phase, after physics and before Transform, composing the target position through the `LocalTransform` chain so there is no lag). `target`, `offset`, `deadZone`, `damping` (0..1, the fraction of the gap closed per tick, default 0.15), `lookAheadX` (sign of the target's Rigidbody / CC velocity.x), `useBounds`, `boundsMin/Max`, `boundsAspect` (default 16/9) and `boundsFromTilemap` (the collision-layer AABB).
`camPos += (desired − camPos) × damping`, written to `position.xy` only. **The bounds use `CameraComponent.orthoSize` and `boundsAspect`, never the window size** (no screen dimension may enter the simulation), so Create → 2D → Camera 2D sets `orthoSize = refResolutionY / (2 × assetsPPU)` and the Inspector reminds you to keep it equal to PixelPerfect's effective value. A non-orthographic camera has half extents 0.

**Scripting.** ABI **v31 = 188 slots** (178 → 188, appended after v30's slots; `PartSelfTest` fixes the version, `check_rules.ps1` the slot table, rule 11-a checks `Interop.cs` by position): `OverlapBoxMasked`, `BoxCast`, `SpriteByName` (a `texturePath` without ':' is prefixed with the assets root, as `PlayEffect`), `TilemapGetCell`, `TilemapSetCell`, `TilemapFillRect` (returns cells written), `TilemapDamageCell` (0 unharmed / 1 damaged / 2 destroyed / −1 not applicable),
`TilemapWorldToCell`, `TilemapCellToWorld` (cell centre, an out pointer because a struct return is an unverified C# path) and `TilemapGetBounds` (rectangle of effective non-empty cells, ends inclusive). Everything else (Sprite2D.sprite, the CC's 2D fields, `GridAgent2D.destination`, `Camera2DFollow.target`, Light2D) goes through `Get/SetComponentField`; sprite animation through `AnimatorPlay`. C# has `MyeScript.cs` sugar (`Tilemap.GetCell(...)` …) and C++ `ScriptAPI.h`.
A `GameLogic.dll` built for an older `apiVersion` is refused. TypeIds: Sprite2D 81, SortingGroup2D 82, SpriteMask2D 83, Tilemap 84, Light2D 85, ShadowCaster2D 86, Parallax2D 87, Line2D 88, SpriteShape2D 89, Effector2D 90, GridAgent2D 91, Camera2DFollow 92, PixelPerfectCamera2D 93. Hash-relevant: Tilemap, SpriteShape2D, Effector2D, GridAgent2D, Camera2DFollow and the appended fields on Rigidbody, Collider, Camera, CharacterController and AIPerception; the rest is `kComponentNoHash`.
SimSnapshot is v65 (the version went up with every sub-milestone that changed a sim type or section); Scene `kDocVersion` stays 4 and `kCookVersion` 6. Existing goldens did not move.

**Demo, verification and measurements.** `--2d-demo` builds a one-level side scroller: a 3-layer 60×20 tilemap (rule tiles, an animated tile, breakable blocks, one-way boards), a hero (CC plane2D with `.spriteanim.json` Idle / Walk through the controller, a `ZTwoDHero` script driven by `--synth-input`), three plane2D boxes, a kinematic moving platform (`ZTwoDMover`), a
`GridAgent2D` enemy chasing with the BT's MoveTo, Camera2DFollow, a 320×180 PPU 16 PixelPerfect camera with `tonemapMode 0`, two parallax layers, Global + 2 Spot lights with shadow casters and a normal-mapped hero, a Line2D rope and a SpriteShape2D hill. Art is generated by `python -I tools\gen_2d_assets.py` into `assets\2d\` (fixed seed and GUIDs; no outside material). `--2d-night` turns the lights on and
`--2d-stress` adds 2000 sprites and 100×50×3 tile layers inside the view for timing (neither affects the goldens or the replay). Goldens `2d` (frame 3) and `2d_lights` (`--2d-night`, frame 120); the `replay_verify` job `2d` (Debug record → Debug stress → Release → `Server.exe`); `TwoDDemoSelfTest` checks the plane invariants of every plane2D body and CC for 3000 ticks and pins `WorldHash` `55DEACAD78012785` (Debug == Release; the
tile layout changes it, and the goldens). Measured in Release at 960×540 under WARP: the demo costs 0.88-1.39 ms a frame, the stress scene 4.43-4.60 ms (both within the 16 ms target), a simulation tick 0.21 ms (Debug 2.6 ms), and one supplier-backed query Raycast 12.7 µs / BoxCast 67.5 µs over 86 static boxes — so the supplier's `Collect` is called without a per-tick cache. With `--froxel --deferred` the scene is not black or NaN and equals the forward picture pixel for pixel: those lanes do not reach the 2D path.

#### v1 limits of the 2D lane (consolidated)

Physics
- A plane2D body with a parent (non-identity parent frame) is unverified: Rigidbody assumes a root, z0 is world z and the write-back goes through the parent's inverse. A parented plane2D CC and a parented kinematic plane2D body are also unverified; so are parented polygons / edges and Effector regions, and a rotating Effector belt.
- A compound collider child's `oneWay` is ignored and a child `kPolygon2D` stays a triangle soup (not a convex hull). A kinematic Edge2D and a dynamic Edge2D are disabled.
- A CC standing on a **rotating** kinematic platform is not carried (`groundVelocity` is translation only). A CC pushes at most 8 bodies a tick; `wallContact = 2` and multi-body pushes are covered only by the demo.
- A one-way platform also lifts a body that is more than half sunk and descending fast (a landing rule); a body rising from below passes.
- `BoxCast` is a 27-point approximation (a thin tip between the points is missed). The narrowing of tile boxes (2 ticks of speed + 2 m, by chunk) means a probe inside the physics step that reaches farther (a vehicle suspension ray; a 2D game does not use wheels) does not see the tiles; script queries go through the unnarrowed supplier. A tile run is split at every 16-cell chunk border, so a capsule can catch on a seam.
- An Effector region is judged on the start-of-tick pose, Surface needs a solid collider and acts on plane2D dynamic bodies only, a plane2D body in an active region never sleeps. A one-way platform is a horizontal one only (a tilted or rotated one-way floor is not supported), and while a PixelPerfectCamera2D is active TAA and FXAA are always off.
- plane2D bodies at different z do not collide; a changed SpriteShape2D outline does not wake sleepers; a tile id change near a sleeper does.

Rendering
- SpriteMask2D acts only on sprites drawn after it whose order falls in a mask's range (not Unity's rule), and masks with different ranges cannot be told apart. The normal RT ignores the stencil mask.
- Shadows are hard, a sprite silhouette casts none, the shadow RT is rebuilt per light; Freeform lights overlap additively at a concave outline; a Spot's `falloff` is an exponent; a perspective camera misplaces light planes and shadows. Layers with no light are black. Normals make all lit sprites take N·L once a normal RT exists.
- SpriteShape2D `height` is in world units, vertex z is the entity origin, corner sprites and an open shape's fill do not exist; the Scene View click-pick does not hit a Line2D (select it in the Hierarchy or by a point handle); a Line2D is limited to 32 points with flat ends (no round caps, dashes or repeated texture) and its translucent bands double up inside a sharp bend.
- Surface shader sprites affect the colour pass only; Parallax2D `repeat` is orthographic only; perspective parallax, a parent with rotation / scale and heavy mixed batches were not checked.
- PixelPerfect: UI / ImGui are full resolution while post-processing is low resolution; it ignores the editor's `cameraOverride`; the Inspector's effective value follows the last game-camera draw; the `GetCollisionBounds` gizmo is an asset-based approximation.
- An animated tile does not advance in Edit mode (Play and Runtime do). `froxel` fog and deferred lighting have no effect on the 2D path.

AI and tools
- `GridAgent2D` sees only tiles: **a moving platform, a rigid body or a SpriteShape2D is not a floor** for it and is not an obstacle, nothing above the head is checked, there is no crowd avoidance, whether the CC's `jumpSpeed` really clears `maxJumpHeight` / `maxJumpLength` is not verified, and only the next cell is remembered (no whole-path gizmo). The demo enemy can therefore be held up by a box wall.
- The synthetic input of the demo leans left, so the hero collects at the left wall and hill during a replay (coverage of the middle of the level is thinner than of the left).
- Not done by design: 2D skeletal animation, top-down (Y-sort / XZ) play, a dedicated 2D solver, black borders, wrap samplers and atlas packing, World Space Canvas, Platform Effector's variable surface arc, Collider Type = Sprite, isometric / hex grids, and network play (M81 / M93) for 2D (it is simulation, so it should work, but only `replay_verify` is claimed).

### 10.14 Action combat foundations (M95, ADR-034)

Six small engine facilities for action games (hit stop, hit-box queries on parts, interruptible transitions, character-vs-character contacts, vertical root motion, event times in seconds or frames). **Every one is opt-in with a default of 0 / false: a scene that uses none of them keeps its simulation results bit-identical** (the new fields are written into the World section, so `WorldHash` values do change; the simulation does not). Decision record: [`docs/adr/ADR-034-character-contacts.md`](docs/adr/ADR-034-character-contacts.md).

**A. Hit stop.** `AnimatorControllerComponent.pauseTicks` (hash-relevant, read-only in the Inspector). While it is above 0 the Animator freezes the driven skinned mesh the same way an inactive entity is frozen, advances no time, phase, transition counter or `stateEntered`, fires no events, leaves sprite frames as they are, zeroes `rootMotionVelocity` (so a CC's `moveInput.xz` and a non-kinematic Rigidbody's `velocity.xz` become 0) and decrements the counter. An inactive entity does not decrement it (the freeze wins). `AnimatorSetPause(entity, ticks)` overwrites (no accumulation, negative = 0; returns 1, or 0 with no Animator); `AnimatorGetPause` returns the remaining ticks (-1 with no Animator). Speed scaling is not supported (this is a stop, not a slow-motion). **Vertical while paused:** if the entity has a `rootMotionY` layer the CC / Rigidbody keeps its height (it stops in mid-air, no gravity, no vertical drift); with no such layer gravity acts as usual. **Two hit stops (merged 2026-11-05).** This is the *per-character* hit stop: only the Animators that are told to pause stop (the attacker and the one hit), while physics, other characters and the camera keep running. The *global* hit stop of §10.15 (`TimeControl` freeze, played by a feel) closes the tick gate, so nothing gated runs — including the Animator update — and `pauseTicks` neither counts down nor is cleared during it; it resumes counting after the gate opens (AnimatorController self test).

**B. Part overlap and sweep.** `Parts::OverlapSphereParts`, `Parts::OverlapCapsuleParts` (end points `p0` / `p1` are the hemisphere centres) and `Parts::SphereCastParts` visit the parts of a root with a tag in ascending entity-index order, so results are deterministic. `SphereCastParts` uses the same two-way scheme and constants as `SphereCastWorld` (sphere parts: a ray against the inflated shape; box parts: 32 conservative marching steps); the capsule is an overlap only (no capsule sweep). They read `WorldMatrix` from the previous tick's TransformSystem, like `RaycastParts`, so they are not usable from `Start()`. **`RaycastParts` / `SphereCastParts` expect a normalised `dir` from the caller** (`SphereCastWorld` normalises itself).

**C. Interruptible transitions.** `ControllerTransition.canInterrupt` (JSON `"canInterrupt": 1`, default 0). While a transition is running, the first transition with `canInterrupt == 1`, no exit time, `from` in {any, the current state, the target state}, a different target and all conditions met is taken: the running transition is settled to whichever side is nearer (`transitionTick * 2 >= transitionDuration` settles to the target), then the new one starts. The tick of an interruption ends with **`stateEntered = 0`** (it overrides the `stateEntered = 1` of the `AnimatorPlay(0)` just before it). A settle that would return to the new transition's own target is not taken. `AnimatorPlay(duration > 0)` called during a transition follows the same settle rule; `duration <= 0` still switches at once. A controller with no `canInterrupt` behaves as before.

**D. Contacts between CharacterControllers.** `CharacterControllerComponent.collideCharacters`, `pushPriority`, `reportContacts` (hash-relevant). Two CCs that both have `collideCharacters` push out of each other from the **start-of-tick capsule** of the other, so the result does not depend on the scan order; a CC whose partner has a higher `pushPriority` is the only one pushed (equal priorities stop each other). **Pushing against an obstacle:** the push-out is cut by a sweep of the pushed CC against obstacles (floors, walls, kinematic and dynamic bodies), so a CC pressed into a thin wall by a higher-priority one does not pass through it; the pusher advances only as far as the pushed CC can move (`room`) and keeps pushing in front of it. Known limits: (1) the sweep considers obstacles only, not other CCs: with boss -> A -> B -> wall, B does not pass the wall, but the boss is not stopped by B and keeps pressing A into B, so A and B can overlap; (2) the pushed CC is not slid along a wall; (3) the pusher's own movement is not swept, so at high speed (one tick's step approaching the gap to the partner, roughly 20-30 m/s at r 0.3 m) the pusher can end up beyond the partner. The pushed CC never passes a wall regardless of speed. Because the partner's pose is the start-of-tick pose, **two CCs of equal priority walking toward each other can overlap by at most one step (speed x dt) for a tick**. A `reportContacts` CC's contacts (floor, kinematic, dynamic body, other CC) are merged into the `SolidContact` list with `impulse = 0` and reach `OnCollisionEnter/Stay/Exit` and `GetContactInfo`; on an equal key the rigid-body solver's entry wins (no double delivery). **The CC exchanges no momentum and does not push rigid bodies** (ADR-034).

**E. Vertical root motion.** A controller state with `"skel": {"clip": "Jump", "rootMotionY": 1}` lets the clip decide height. The Animator derives `rootMotionVelocity.y` from the layers that have the flag (the horizontal chain is unchanged); `SkinningSystem::StripRootMotion` removes the same vertical share from the pose. `ApplyRootMotion` writes it only on a tick where such a layer actually advanced (an empty sample interval, for example a non-looping clip stuck on its last frame, counts as not driving, and gravity returns): a CC and a non-kinematic Rigidbody get `useVerticalInput = true; verticalInput = velocity.y` (new hash-relevant fields, consumed like `jumpSpeed`; the Rigidbody skips the y gravity integration of all sub-steps for that tick), a kinematic body and a plain LocalTransform get y added directly. While the flag state drives the bones, gravity does not act (a clip with y = 0 floats), so use it only on states whose clip decides height (a lunge, a back-hop), never on walk or idle. During a transition y is blended linearly with the other layer. **During hit stop (`pauseTicks` above 0) the height is kept** (see A). **The one-way platform pass test looks at the previous tick's `velocity.y`, so on the first tick of a vertical input the pass is one tick late** (the same one-tick lag as `jumpSpeed`).

**F. Event times in seconds or frames.** In `clipEvents` a clip may be the old array or `{"fps": 30, "events": [...]}` (`fps` positive, default 60; 0 or less / non-numeric warns and uses 60). An event position is `tick`, else `time` (seconds, `llround(time * 60)`), else `frame` (`llround(frame * 60 / fps)`), else 0. The conversion is in `ClipEventTickFromJson`. Saving writes `tick` only (hand-written `time` / `frame` become ticks). The `AnimationPreviewWindow` event strip shows `= 0.500 s` beside the tick slider.

**Not supported (v1).** Speed multipliers and slow-motion; re-mixing of a mixed pose when a transition is interrupted (the settle is a pick, not a blend of blends); a capsule sweep; a vertical input for a kinematic Rigidbody (it is written straight to its LocalTransform, with no gravity-skip mark); momentum exchange between a CC and a body.

**Numbers.** ABI **v32 = 193 slots** (188 -> 193, appended in the order `AnimatorSetPause`, `AnimatorGetPause`, `OverlapSphereParts`, `SphereCastParts`, `OverlapCapsuleParts`; `check_rules.ps1` slot table `32 = 193`, `Interop.cs` by position; a `GameLogic.dll` built for v31 is refused and must be rebuilt). SimSnapshot **v66** (`pauseTicks`), **v67** (CC contact fields), **v68** (vertical-input fields, `PoseLayer.rootMotionY`). Controller asset **v3** (`"controller": 3`; v1 / v2 still load, saving writes v3). No new TypeId (the last one stays PixelPerfectCamera2D 93). Example:

```json
{ "controller": 3,
  "states": [ { "name": "Lunge", "skel": { "clip": "Lunge", "rootMotionY": 1 } } ],
  "transitions": [ { "from": -1, "to": 0, "duration": 6, "canInterrupt": 1 } ],
  "clipEvents": { "Lunge": { "fps": 30, "events": [ { "frame": 12, "name": "hit" }, { "time": 0.5, "name": "end" } ] } } }
```

**Verification.** The selftest has three layers (see 11.3). Related suites: `MYE_SELFTEST_ONLY=m95` (alias for `physics,animatorcontroller,skeleton,part,twodabi,simsnapshot,worldhasher`). A manual checklist is the M95 section of [`docs/test_checklists.md`](docs/test_checklists.md).

### 10.15 Game feel (M94 game feel, GitHub side; ADR-035)

Hit-stop, timed slow motion, camera shake and kick, decaying pad rumble, a screen pulse, easing / curves, springs, an input
buffer and stick response curves, authored as data and tunable while playing.

**One rule.** The simulation stores only *what was played and when*. Everything a player sees or feels is a pure function of that
state and the render interpolation factor, evaluated every frame. Time travel, What-if branches and rollback therefore rewind
shake and rumble with everything else, and nothing presentation-only lives in an output lane that would not rewind.

| Piece | Where it lives | Notes |
|---|---|---|
| Shared math | `Shared/FeelMath.h` | 29 eases (`MYE_EASE_*`), `MyeCurve` (preset: ease + from / to / overshoot; custom: up to 8 Hermite keys), implicit-Euler spring, `MyeSmoothDamp`, integer-hash value noise, `MyeFeelDesc`. Polynomials only (no CRT `sin` / `pow` / `exp`), because scripts may call them in the simulation |
| Time effects | `TimeControl` (`GameFlow.h`) | `freezeTicks` (hit-stop) and a timed slow (`slowPercent`, hold, eased recovery). Both ride the existing tick gate. Freeze keeps the max of the remaining ticks; the slower slow wins, ties go to the longer one; the slow counts after the freeze; the effective speed is `min(scalePercent, slow)`. A request made in tick N takes effect from tick N+1 |
| Playing feels | `FeelState` (`Scene::Feel`) | Up to 16 instances, each a **copy** of the desc taken when it was played, plus intensity and age. A full table replaces the instance with the least remaining time. Ages advance at the head of every simulated tick and are **not gated**, so the frozen world keeps shaking |
| Presentation | `EvaluateFeel` → `EngineLoop` → `RenderSystem::feel` | Camera-local rotation + translation applied after interpolation and before the inverse in `ResolveCamera` (scene camera only, never a `CameraOverride`); FOV kick; screen pulse added to the merged post settings (vignette, chromatic aberration, exposure ratio, saturation, flash colour); rumble merged with `SetPadVibration` by per-motor max under the existing output-lane suppression. Output scales per channel (camera / rumble / flash) are an output lane for accessibility settings |
| Presets | `.feel.json`, `FeelLibrary` | Keyed by asset id and by name hash (the file name without `.feel.json`; duplicates resolve to the smallest path). Installed as a sim library in both `EngineLoop` and `HeadlessSim`, like `.physmat.json`. Hot reload affects the next play |
| No-code trigger | `FeelTrigger` (TypeId 81) | Plays its preset when a contact's normal impulse reaches `minImpulse`, with intensity `impulse / fullImpulse` clamped to `maxIntensity`, then waits `cooldownTicks`. Evaluated right after physics (phase 3.6) in contact-key order |
| Springs | `SpringFollow` (TypeId 82) | Pulls `LocalTransform` toward a target pose (+ offset in the target's space). The target pose is built from the `LocalTransform` parent chain, not `WorldMatrix`, which is also refreshed at render time. Phase 4, before the Transform update, entity-index order, gated like physics |
| Input | `actions.json`, `InputBufferState` (`Scene::InputBuffer`) | Optional `bufferTicks` per action (first 32 actions), `response` curve and `outerDeadzone` per axis (pad component only, skipped when identity). The buffer window is simulation state; `kActionBuffered` (bit 3) is derived from it at query time, so a consumed press is gone for the rest of the tick. Files without the new keys load and save unchanged |

**Hash and snapshot.** All three states are content-gated in the world hash: the six `TimeControl` words fold only while an effect
remains, `FeelState` once anything was played, the input buffer while any window is open. Scenes that do not use feel keep their
pre-M94 hash streams. SimSnapshot v51 always writes all of them in the Scene section. Scene transitions and Play / Stop clear
feel, the buffer and the time effects (pause and `scalePercent` still cross scenes, as before).

**Scripting (ABI v31).** `MyePlayFeel(ctx, "HeavyHit")` plays a preset; `MyeHitStop`, `MyeSlowMotion`, `MyeCameraShake`,
`MyeCameraKick` and `MyeRumble` build a desc in code; `MyeActionBuffered` / `MyeConsumeAction` use the input buffer;
`MyeIsSimStepping` tells a script whether gated systems advance this tick; `MyeTickWindowMark` / `MyeTickWindowOpen` are a
coyote-time helper. Intensity scales presentation only. Playing, stopping and consuming write hashed state, so the C# lane is
refused (same rule as `SendScriptMessage`); C# can use `IsSimStepping` and `SetFeelOutputScale`.

**Editor.** The asset inspector edits the registered preset in place (live: the next play uses it), with Save / Revert, an
unsaved marker, a Play-only preview and document-level Undo (`UndoDocOp::Kind::Feel`). The preview never touches simulation
state: it plays the desc without its time effects (`PresentationOnly`) into a render-only table owned by `EngineLoop`
(`EngineContext::feelPreview`), which `EvaluateFeel` adds to the scene's table — so recording, verification and time-travel
re-simulation are unaffected. `CurveEditorWidget` edits both curve modes
(drag / double-click to add / right-click to delete keys, tangents, smooth tangents) and is reused for stick response curves in
Project Settings > Input. **Feel Monitor** shows time effects, the playing table, the current outputs and the input buffer, and
holds the per-user "mute camera shake in the editor" setting (render-only). Its Tuning section edits Inspector fields pinned by
right-click (**Add to Feel Monitor**): a pin is (document path, entity fileId, component name, field name), so it survives a
GameLogic.dll rebuild, and a pin whose target is gone stays listed as "not found" until removed. Editing writes the component
exactly like the Inspector does (one undo entry per drag; edits made during Play are rolled back by Stop).

**Coverage.** `FeelMathSelfTest`, `FeelSystemSelfTest`, `FeelLibrarySelfTest`, `SpringFollowSelfTest`, additions to
`GameFlowSelfTest` / `SimSnapshotSelfTest` / `InputActionsSelfTest` / `UndoSelfTest`, and the replay job `feel` (`--feel-demo`:
scripted preset / hit-stop / slow / shake-and-stop, a bouncing `FeelTrigger` ball, a `SpringFollow` camera).

**Known limits.** Low-percentage slow motion steps visibly (gated systems advance on alternate ticks; smoothing it would disagree
with ungated script-driven objects). Hit-stop is global (for a per-character stop use `AnimatorSetPause`, §10.14 A; the two compose: a global freeze holds `pauseTicks`). No fast-forward. The C# lane cannot play feels. The input buffer is
covered by self tests, not by a replay job. Visuals and real rumble need the manual checklist (`docs/test_checklists.md`, M94).

### 10.16 Disturbance field (M96, ADR-036)

A grid field that the player's steps, attacks, explosions, enemies and wind actually disturb, and that fog, grass, water ripples, particles and snow / sand trails read. One field carries four channels: **flow** (always), **density**, **trail** (2D only) and **ripple** (2D only). Decision record: [`docs/adr/ADR-036-disturbance-field.md`](docs/adr/ADR-036-disturbance-field.md). Usage: [`docs/engine-feature-guide.md`](docs/engine-feature-guide.md).

**State and ownership.** `Scene::Disturbance()` owns a `DisturbanceState` (at most **4 slots**, one per field, in ascending entity-index order; a 5th field is not simulated and warns once). The computation lives in stateless functions under `src/Engine/Engine/Disturbance/`. A field is a `DisturbanceFieldComponent` (TypeId 96, hash-relevant) with `shape` = `GroundLayer` (2D, a slab `[baseY, baseY + thickness]`, `cellsY` fixed at 1) or `Volume` (3D). Sources are `DisturbanceSourceComponent` (TypeId 97): `Moving` takes the velocity from a CharacterController, then a non-kinematic Rigidbody, then the position difference; `Constant` is a fan or smoke vent. Only entities that carry the component are sources (nothing becomes a source implicitly). The grid origin is an integer cell (`originCell × cellSize`); `followTarget` shifts it by whole cells once the target is `followMargin` cells away (cells that come in are at rest). A 2D layer with `followTerrain` stores a per-column base height (`columnBaseY`), baked from `SampleTerrainHeightWorld` when the field is (re)built and for the columns that enter on a follow shift; it is state, so a restore never re-bakes.

**Where it runs (contract).** Phase 4 of the tick, after Fracture and before particles, only on a `stepSim` tick (so hit stop freezes it, like particles). Per field in entity-index order: sweep and initialise, follow shift, source injection (serial), queued impulses (serial; the queue is emptied after all fields were injected), velocity advection, relaxation toward the wind target, speed clamp, pressure projection (Jacobi, fixed `pressureIterations` from zero each tick), density advection, density / trail restore, one ripple step, range enforcement. Advection, projection, restore and ripple read the previous array and write only their own cell, and are split by rows with `jobs::ParallelRanges` (jobs on / off give the same hash). Injection of Radial impulses is treated as a divergence source in the projection. Arithmetic is `+ - × ÷ sqrt floor min max` only (decay is a keep rate per tick); `check_rules.ps1` rule 18 enforces it.

**Queue rule.** `FieldAddImpulse` (C++ script ABI) and the animation event `"kind": "disturb"` push onto a queue of 256. Whatever is queued is consumed by the first field step after it was queued: from `Update` the same tick, from `LateUpdate` the next. A scene with no field drops the queue in that step. The queue is hash and snapshot state.

**Hash and snapshot.** Content-gated: no slot and an empty queue fold nothing, so scenes without a field keep their hash streams. The `'DFLD'` section (after TM2D, before World) is always written (SimSnapshot **v77** now; v70 added the section and the two types, v71 solver fields, v72 Volume, v73 follow, v74 particles, v75 terrain-following layers, v76 terrain trails, v77 the fog-noise fields at the end of `DisturbanceFieldComponent`). Flow-y (Volume) and `columnBaseY` fold only when non-empty. Play start / stop and scene changes clear the state. `--hash-dump` prints a per-field subtotal.

**Reading.** `FieldSample` (C++ and C#) interpolates bilinearly (trilinearly in 3D) at the call time: from `Update` the previous tick's result, from `LateUpdate` this tick's. Outside the grid it returns the rest state (flow = the field's wind target). 2D density includes the height profile `p(y)` used by the renderer. C# cannot write (`FieldAddImpulse` returns 0).

**Handing to the renderer.** The Renderer layer receives a POD (`DisturbanceFieldUpload`) and never the state. 2D layers go into a `Texture2DArray` (`RGBA16F` = vx, vz, density, trail + `RG16F` = ripple height, column base-height offset); Volumes are up to four `Texture3D` (`RGBA16F`). The upload is skipped when the sequence number is unchanged. Constants shared with HLSL are covered by rule 9 (including the particle compute's aux slot `kParticleFieldAuxSrvSlot` = `MYE_DFLD_SRV_AUX` = 8).

| Reader | How |
|---|---|
| Ground fog (2D) | Per pixel ray-march of the slab at fixed steps (`GroundFogComposite`, 10 composition sites); self-lit, optional per-field sun light (`fogSunLight`, no shadow) and local lights (`fogLocalLights`, at most 8, no shadow). Needs no froxel. Forward without a skybox gets a background-only full-screen pass |
| Volume fog (3D) | Froxel injection of up to 4 Volumes. A view with the froxel off and an `autoFroxel` fog Volume runs a field-only mode (no global medium, analytic fog over the full range, god rays stay) |
| Grass | `MyEngineSurface.hlsli` reserved textures + `MyeFieldSample`; `GrassField.surface.hlsl` bends along the flow |
| Water | `water_surface.hlsl` and `WaterGerstner.surface.hlsl` add the ripple gradient to the normal; buoyancy is untouched |
| Particles | `fieldInfluence × (flow − velocity)` as acceleration. CPU reads the state directly; GPU reads the last uploaded textures (one frame late); local-space emitters do not read |
| Terrain trails | `forward_terrain` / `deferred_terrain` darken / tint by the trail and bend the normal; the collider is unchanged. Colour and strength live on `TerrainComponent` |

**Fog noise (looks only, ADR-036 D18).** `DisturbanceFieldComponent` carries `noiseStrength / noiseScale / noiseOctaves / noiseEvolve / noiseScroll` (procedural 3D value-noise fBm) and `noiseMapStrength / noiseMap / noiseMapScale / noiseMapScroll` (a texture's R channel laid over world xz, wrapped). Both multiply the fog extinction by `1 + strength × (2n − 1)` and can be combined; the ground fog and the Volume froxel injection share `disturbance_noise.hlsli`. The simulation and `FieldSample` ignore them. The clock is the sim tick (`(simTick − 1 + alpha) / 60`); the CPU wraps `scroll × time` by the period (256 lattice cells / 1 UV) before it reaches the CB (`PackDisturbanceNoise`). A strength of 0 packs zeros and the shaders skip the noise, so the default picture is bit-identical. Maps bind at PS `t34–t37` / `s9` (wrap) for the ground fog and CS `t7–t10` / `s2` for the froxel injection (rule 9). Demo: `--fog-noise-demo` (map: `assets/textures/fog_noise.png`, made by `tools/gen_fog_noise.py`).

**Fog mass (ADR-036 D19).** Channel bit 8 (`kDisturbanceChannelMass`, ground layer only; a Volume drops it) adds a mass m per cell (rest 1, clamped to [0, `kMaxFogMass` = 4]); the column's layer thickness is `thickness × m`. Each tick, after the density advection, m is advected in flux form (donor cell, face velocity = mean of the two cells' flow, outflow scaled so a cell never sends more than it holds; outside the grid m = 1) and then spread by gravity as a thin heavy film (face flux `massGravity × mean(m) × Δm`, `massGravity` clamped to `kMaxMassGravity` = 0.0625 so the explicit step stays monotone). There is no keep-rate term: holes close only by gravity. Both passes are row-parallel double-buffered (bit-identical with jobs on / off). `massGravity` reuses the former `pad3` (component stays 160 B); the DFLD slot gains `mass` (SimSnapshot v78); the hash folds it only for fields that have it. The 2D aux texture becomes RGBA16F with m in B (1 for layers without the channel); `DfldLayerSigma` and `DisturbanceSampleAt` use the column thickness (floor `kMinColumnThickness` = 0.001 m, `MYE_DFLD_MIN_COLUMN_THICKNESS`), and `texScale.w` holds the max of `offset + thickness × (m − 1)` to bound the slab. Grass, water, particles and trails keep using `extent.z`. No ABI change: a kick is `MyeFieldRadial` repeated for a few ticks. Colliders also push mass: unless the field sets `ignoreColliders` (former `pad2[0]`, default false), every non-trigger sphere / box / capsule / convex collider and every character-controller capsule whose shape contains one of three probe points of a column (0.25 / 0.5 / 0.75 of the thickness, tested with `shapes::DistanceToShape`) makes that cell solid; solid cells push their mass outward from the shape centre at one cell per tick (flux form), and faces touching a solid cell are closed to the flow advection and the gravity spread. The solid mask is rebuilt from the colliders every step (scratch, not state). Meshes, terrain, 2D shapes and triggers never push. How far and how hard: the field's `pushMargin` (extra distance beyond the shape, [0, 4] m) and `pushStrength` (fraction pushed out; a solid cell keeps `1 − strength`, 0 = no push), overridden per object by `DisturbancePusherComponent` (TypeId 98: `margin`, `strength`). How long a trough stays is `massGravity`. The field grew to 168 B (SimSnapshot v79). Demo: `--fog-kick-demo` (`ZZFogKickDriver`; walking carves a trough).

**Not supported / limits.** Nothing is pushed physically (rigid bodies, cloth, ropes, aerodynamics, buoyancy and `SampleWind` are untouched). Sun light and local lights have no shadows. The trail is not advected. Base heights do not follow a collider that moves at run time. The slope does not steer the flow. Animation-event positions come from the previous tick's WorldMatrix (one tick late). A field that is 128² with all channels costs about 0.4 MB per snapshot (see ADR-036 for the time-travel effect).

**Numbers.** ABI **v35 = 202 slots** (`FieldAddImpulse`, `FieldSample` appended after `SetFeelOutputScale`; `MyeFieldImpulse` 52 B, `MyeFieldSample` 32 B). SimSnapshot **v77**. TypeId **96 / 97**. check_rules **rule 18**.

**Verification.** `MYE_SELFTEST_ONLY=disturbance` (fast) and `disturbancelong` (full), `Editor.exe --field-bench` (best-window timing and baked final hash), `--field-demo` (the fog plaza), `--fog-noise-demo` (fog noise side by side), `--fog-kick-demo` (fog mass: kick, rim, refill), the replay job `field` and jobs A/B, `tools\check_rules_selftest.ps1`. Manual items are in the M96 section of [`docs/test_checklists.md`](docs/test_checklists.md).

---

### 10.17 Distribution and updates (M98, ADR-037)

The engine is published on GitHub Releases and installed by a dedicated launcher; the editor only checks and hands over.

- **Publishing.** Pushing the tag `v<kEngineVersion>` runs `.github/workflows/release.yml`: Release build, the fast selftest tier and `MyEngineLauncher.exe --selftest`, `tools/make_dist.ps1 -SkipBuild -Version <v> -Release`, then `gh release create` with four assets: `MyEngine-<v>-win64.zip`, its `.sha256`, `MyEngineLauncher.exe` and its `.sha256`. A tag that differs from `kEngineVersion` stops the run; a suffixed tag (`-rc1`) becomes a prerelease that the launcher and the editor ignore by default. The workflow does not depend on `ci.yml`. Procedure: [`docs/release.md`](docs/release.md).
- **Install layout.** `%LOCALAPPDATA%\MyEngine\Engine\<v>\` (or `<chosen folder>\<v>\`: the install button asks for a folder each time, defaulting to the last one; every folder used is recorded in `%LOCALAPPDATA%\MyEngine\engine_dirs.json` before the install starts and all of them are listed, existing versions are never moved, `--update` from the editor reuses the last folder, ADR-037 D11) holds the zip's contents in the repository layout (so `FindAssetsRoot` / `FindEngineRepoRoot` work unchanged) plus `install.json`. Versions sit side by side. Install = fetch `.sha256` → download to `Downloads\*.part` → SHA-256 check → extract into `<v>.staging-<pid>` (zip entry names are all validated first: no `..`, absolute paths, drive letters, `:`, control characters, reserved device names) → `install.json` → one rename. Uninstall renames to `<v>.deleting-<pid>` first, so a version whose editor is running is left untouched. Folders without `install.json` are never touched.
- **Launcher** (`src/Launcher`, a single static-CRT exe that imports only Windows DLLs). Shows the latest release and its notes, installs it, lists installed versions (launch / open folder / run `Setup.ps1` / delete), records where it was started (`launcher_location.json`, so the editor can find it) without copying itself, copies itself to `%LOCALAPPDATA%\MyEngine\Launcher\` with a Start menu entry only when the user presses "Add to Start menu", and replaces itself in place when the release carries a newer launcher (the running exe is renamed to `.old.exe`). `--update --launch-project <dir>` installs the latest release and reopens the editor on that project.
- **Editor.** Help → Check for Updates / About MyEngine. At interactive startup (never in automation runs) it checks at most once a day (`editor_global.json`: `autoUpdateCheck`, `lastUpdateCheckUnix`) on a worker thread and shows a toast; a failed automatic check is silent. "Update and restart" goes through the unsaved-changes prompt (`PendingAction::UpdateAndRestart`), starts the launcher with `--update` and exits. Editors not installed by the launcher (source builds) check but cannot update.
- **Download trust (0.86.1).** Every file fetched over https goes through the Windows Attachment Manager (`IAttachmentExecute::Save`): it gets the Mark-of-the-Web and is scanned by the registered antivirus, as a browser download would be; the mark is copied to every extracted file, as Explorer's zip extraction does, and `Setup.ps1 -NoUnblock` keeps it. The 0.86 launcher, which wrote downloaded executables without the mark and copied itself, was stopped by Windows Defender as `Behavior:Win32/DefenseEvasion.A!ml`. The release zip no longer contains the launcher. Consequence: an unsigned editor from a fresh install shows SmartScreen's "unknown publisher" prompt on its first start.
- **Test seams.** `--release-source <dir>` / `MYE_RELEASE_SOURCE` read a GitHub-shaped `release.json` from a folder; `--install-root` / `MYE_INSTALL_ROOT` move the install root. The selftests `update` and `editorupdate` and the launcher's `--selftest` run the whole path without network access.
- **Not touched.** ABI, SimSnapshot and TypeIds are unchanged; the update check is editor-only and never reaches simulation state. Runtime.exe and Server.exe get neither the update feature nor the icon. Release packages never contain the online SDK DLL.
- **Icon.** `tools/gen_app_icon.ps1` renders the startup splash's Möbius strip (black background, light grey lines) into `build/res/MyEngine.ico`, embedded in Editor.exe and the launcher and used by their window classes.

## 11. Debug/Release Consistency Policy

### 11.1 Purpose

Eliminate cases in which the engine works in Debug but fails in Release, or vice versa, through enforceable mechanisms. As a portfolio feature, the project will include not only rules but also an **automated verification system**.

### 11.2 Coding Rules and Prohibited Practices

| # | Rule |
|---|---|
| 1 | Logic branches based on `#ifdef _DEBUG` or `NDEBUG` are prohibited. Logging, visualization, and other behavior that does not affect state is permitted |
| 2 | Expressions with side effects inside `assert` are prohibited because the entire expression disappears in Release builds |
| 3 | Variables must always be initialized at declaration because uninitialized memory patterns differ between Debug and Release builds |
| 4 | Floating-point settings must use `/fp:precise` in all configurations. `/fp:fast` is prohibited |
| 5 | Container operations whose behavior changes because of `_ITERATOR_DEBUG_LEVEL`, such as using invalidated iterators, are prohibited. Compliance is enforced through static analysis and the boundary rules in Section 8.4 |
| 6 | Code that depends on unspecified evaluation order, such as multiple side effects in function arguments, is prohibited |
| 7 | Non-deterministic values such as pointer addresses and hash iteration order must not influence game logic. Sort order must use explicit deterministic keys |
| 8 | Only the engine-provided deterministic RNG with managed seeds may be used. Direct use of `rand()` or `std::random_device` is prohibited |
| 9 | Constants shared between C++ and HLSL must hold the same value on both sides. A mismatch corrupts constant buffers or traversal state and fails silently, so the values are compared by static analysis |
| 10 | UI strings live in `LocalizationTable.inl` and are read through `Tr()`. `Tr()` must never be the sole argument of a printf-style call, because a `%` inside a translation would then be read as a conversion specifier. Both languages of an entry must be non-empty, must agree on the identifier after `###`, and must use the same conversion specifiers in the same order — MSVC's `printf` does not support positional arguments, so word order cannot differ between languages |
| 11 | The script ABI mirror is compared mechanically. `src/Scripting/Interop.cs` mirrors `src/Shared/EngineAPI.h` **by position**, so a difference in order, count, name or argument count makes every slot call a different function, silently. The static check compares the two slot lists, requires `EngineApiTable.cpp` to fill every slot, requires `MYE_API_VERSION` and the slot count to be bumped together, and (11-e, M93a) requires the mirror's `kExpectedApiVersion` to equal `MYE_API_VERSION`. At load time `Bootstrap.Initialize` compares that constant with the table's `version` and refuses a `MyeScripting.dll` built for another version (return code 3; the native host logs both versions and runs without the C# lane) — the static check catches source drift, the runtime check catches a stale binary |
| 12 | Source control (§14) stays inside the Editor layer: `src/Engine`, `src/Runtime`, `src/GameLogic` and `src/Shared` must not include `Editor/SourceControl/`. The claim that the feature cannot affect the world hash rests on that boundary, and a violation would only diverge when a git button is pressed — a condition no replay can reproduce, so the include check is the only place it can be caught |
| 13 | Dependency direction between the simulation and net / hosting (§11.5): `src/Engine/Core`, `src/Engine/Engine`, `src/GameLogic` and `src/Shared` must not include `Engine/Net/`, `Platform/Net/`, `Server/` or the GameLift SDK except through the documented allow list; `Session/` never includes `Net/`; GameLift names appear only in `src/Server` and `build/Server.vcxproj` |
| 14 | Line endings follow `.gitattributes`: the index holds LF for every text file, files declared `eol=crlf` (`.bat`, Visual Studio project files) are CRLF in the working tree, and no LF text file carries a CR (`docs/line-endings.md`) |
| 15 | Raw D3D11 / DXGI types stay inside the rendering boundary of §6.3. Outside `src/Engine/Renderer/`, only the files on the rule's allow list may include `d3d11*` / `dxgi*` / `d3dcompiler` or name `ID3D11*` / `IDXGI*` / `D3D11_*` / `DXGI_*`; the list is a ratchet (an entry that no longer exists is an error too), so adding one is a design decision that also updates §6.3 (M93b) |
| 16 | (warning only) Documents under `docs/`, `README.md`, `engine_spec.md` and `AGENTS.md` do not carry the developer machine's absolute paths (a drive letter followed by `HAL`, `HAKtokyo` or `Users`, and `file:` URLs with a drive letter); links are repository-relative. Two historical records are allow-listed with their reasons (M93d) |
| 18 | (`check_rules.ps1` rule 18) The disturbance-field simulation (`src/Engine/Engine/Disturbance/*.cpp`, excluding self tests and the render hand-off) does not call CRT transcendental functions (`exp`, `pow`, `log`, `sin`, `cos`, `tan` and the like): they differ across CRTs and would break the Debug / Release / WARP bit match. Decay is a keep rate per tick. The rule itself is checked by `tools\check_rules_selftest.ps1` (violating input must produce an error), which the `rules` job of `replay_verify.bat` runs (§10.16) |

### 11.3 Automated Verification: Replay Consistency Test

**Mechanism:**

1. Create a replay file that records input from the gamepad, keyboard, and mouse, together with time data such as delta time
2. Play the same replay in both Debug and Release builds
3. For every frame, calculate and record a hash of world state, including all entity Transforms, major components, and internal deterministic RNG state
4. Compare the hash sequences from both configurations. **The test fails if even one frame differs**, and reports the first divergent frame together with the differing state

- The fixed timestep adopted in Section 5.3 is a prerequisite, not an option: a variable delta time makes the hash sequence unreproducible by construction
- CPU particles are included in the hash. GPU particles are excluded because they are rendering output; their behavior is verified separately through comparison mode without readback
- **Out-of-ECS sim state** is carried by a three-part contract: the pool itself, a `WorldHasher`
  section reached through `SimSources`, and a `SimSnapshot` section reached through `SimRefs`.
  Wiring only one of the three produces the worst failure mode there is — the replay passes while
  rewinding (time travel / rollback) diverges. There are three such pools today:
  `CpuParticleBackend`, `XpbdBackend` and, from M65a, `AcousticField`
- The acoustic field folds **only its wave slot table**. The occupancy grid, the per-wave distance
  fields, the navigation flow field and the afterglow volume are all *derived* and are hashed
  nowhere: arrival energy is a pure function of the integer chamfer distance, so any of them can
  be rebuilt from (origin cell, ring, amplitude) alone after a restore. The fold is
  **content-gated** — with no active wave the section is not folded at all, which is why adding
  the field left every replay pair and golden image that predates it bit-identical (the suite is
  seven pairs and twenty-four images today)
- The test can run in CI through a command-line invocation such as `Editor.exe --replay-verify xxx.rep`
- `tools\replay_verify.bat` runs **nine scene pairs**, each rebuilt from code before recording:
  the default demo (scripts, physics, particles, schema fields), the parts showcase
  (`--parts-demo`: skinned bones, part following, part raycasts), the game-flow showcase
  (`--flow-demo`, M51j: **LoadScene transitions across two scenes, TimeControl pause and
  50% time-scale windows, PersistStore carry-over, SaveGame writes and action-map evaluation**
  driven by a deterministic tick timeline in `FlowTitleDriver` / `FlowGameDriver`) and the
  local-multiplayer showcase (`--local-demo --local-players 2 --synth-input`, M52g: per-player
  input lanes) and the physics showcase (`--physics-demo`, M59d: aerodynamics, buoyancy, Magnus,
  the gyroscopic term, materials and density-derived mass, CCD) and the joint showcase
  (`--joint-demo`, M60i: the constraint solver, all five joint types, limits, motors, breaking,
  adhesion, compound colliders, cooked convex hulls, a generated ragdoll and a driven vehicle,
  at `substeps = 16`) and the acoustic showcase (`--acoustic-demo`, M65g: the wave slot table —
  the one part of the acoustic field that *is* simulation state — plus the enemy FSM and the
  player scripts, **recorded with `--synth-input`** so that the raw mouse deltas the look angles
  integrate are not a constant zero) and the UI showcase (`--ui-demo --ui-demo-input`, M75f:
  toggles, sliders and the interaction state machine — hovered/pressed/clicked/focused/changed —
  driven by a scripted input timeline so the pair actually exercises presses instead of recording
  silence) and the destruction showcase (`--fracture-demo`, M80: the pre-baked Voronoi pieces
  fall and roll as one compound rigidbody, cannon balls detach chunks from a rolling box, a
  kinematic wall and a skinned arm (§10.8), and a GameLogic script breaks the wall early through
  `ApplyFractureDamage` and receives `onBreak` — the pair is what proves the ABI v22 event
  round-trips bit-identically between Debug and Release). The flow pair is the aggregate proof
  that the M51 gameplay-flow features are replay-deterministic; the physics and joint pairs are
  the same for every equation M59 and M60 added. The joint pair also covers the `.mcvx`
  convex-hull cook: Debug and Release bake it independently into separate cooked directories and
  still agree bit for bit
- **jobs A/B (M90g, ADR-028).** The suite has grown to 13 scene chains (the list above plus `--nav-demo`,
  `--perception-demo`, `--bt-demo`, `--anim-demo`), plus a `jobsab` job: a `.rep` recorded serially (`--no-jobs`) is
  verified with the workers on, in Debug and Release, so the per-tick world hash proves the parallel simulation systems
  (§5.4) equal the serial ones. A kCookVersion bump (M90e, 6) keeps the cold-record / warm-verify bit match (M51b)
- **compute A/B (M91, ADR-030).** A `compute` job (the `--compute-demo` scene: Debug stress, Release, `Server.exe` without a GPU) and a `computeab` job: a `.rep` recorded with Auto is verified with `--compute-force-cpu` in Debug and Release. State is in the hash (CMP section) and Fx is not, so an Fx result that leaked into State breaks the hash at tick 0 (measured on a real GPU and on `--warp`).
- **2D lane (M94w, ADR-033).** A `2d` job: `--2d-demo --synth-input` is recorded in Debug, verified in Debug (snapshot stress 37), Release and `Server.exe` without a GPU. The scene holds plane2D bodies, a CC with a moving platform, tile overrides (the TM2D section), a `GridAgent2D`, Camera2DFollow and a GameLogic script, so it proves the plane invariants, the tile override table and the 2D snapshot round trip across builds. `tools\mcp\src\verify.rs` lists 22 fixed jobs (rule 15-e keeps the list and `replay_verify.bat` equal).

**Field-level divergence diagnosis (M52a).** Knowing *which tick* broke is not the same as
knowing *what* broke. `HashWorld`, `HashWorldDetailed` and `HashWorldDump` are three exits of a
single walk — three separate implementations would eventually disagree and make the diagnosis
lie — and the third exit writes one tab-separated line per hashed unit
(`tick / entity / name / component / field / raw value in hex / folded hash`). The value column
covers exactly the byte range the hash reads (`FieldTypeSize`), so a `String64` difference past
the terminator stays visible instead of being hidden by string semantics.

- `--hash-dump PATH --hash-dump-tick T` writes the dump at the end of tick `T`, in record,
  verify or plain playback, from either `Editor.exe` or `Runtime.exe`
- A verify mismatch writes `<rep>.tick<N>.actual.dump` plus `<rep>.mismatch.txt` (the tick)
  without being asked
- `--hash-diff A B` compares two dumps and exits 1 if any leaf field differs. Roll-up rows
  (`#nameHash` / `#entity` / `#total`) are counted separately, so a one-field divergence is
  reported as exactly one row instead of drowning in the fold chain that follows it
- `tools\replay_verify.bat` calls this automatically **only when a pair fails**: it re-records
  the expected side in Debug at the mismatching tick and prints the field-level diff
- `tools\bisect_replay.bat` is a `git bisect run` wrapper (0 = good, 1 = bad, 125 = build
  failure) that verifies a golden replay recorded on a known-good commit

**Continuous integration (M52b).** `.github\workflows\ci.yml` is a single Windows job that calls
the *same* scripts a developer runs locally — no CI-only verification logic, so there is nothing
to keep in sync twice. It builds the managed host for both configurations, runs
`tools\replay_verify.bat` (eight project builds, seven replay pairs, `check_rules.ps1`),
runs `--selftest` in both configurations, and finishes with a `--package` smoke test whose
success is reported through the process exit code. On failure the replay files and field dumps
are uploaded as artifacts, so a divergence found in CI can be diffed locally with `--hash-diff`.

CI-specific concerns are injected through four kinds of environment variable that the scripts
append verbatim, which is why the script bodies are identical locally and in CI:

| Variable | Value in CI | Purpose |
|---|---|---|
| `MYE_EXTRA_ARGS` | `--warp --no-audio` | appended to every `Editor.exe` invocation |
| `MYE_MSBUILD_ARGS` | `/p:MyeWarnAsError=true` | opt-in warnings-as-errors (off by default) |
| `MYE_DOTNET_ARGS` | `/p:TreatWarningsAsErrors=true` | the same for the C# host |
| `MYE_SHOT_SKIP_FXAA` / `_TAA` / `_SSR` / `_FROXEL` / `_FOG` / `_PARTICLE` / `_RT` | `1` | skip the ten shots whose discrete branches (or GPU-side simulation) amplify machine differences |

`GraphicsDevice::Init` tries `D3D_DRIVER_TYPE_HARDWARE` first and falls back to
`D3D_DRIVER_TYPE_WARP`, logging the adapter it actually adopted; `--warp` skips straight to WARP.
This is a configuration-value branch, not a `#ifdef _DEBUG` branch, so rule 1 still holds.
Because simulation is CPU-only, the world hash does not depend on the adopted driver: a replay
recorded on WARP verifies bit-identically on a discrete GPU and vice versa, which is what makes
a GPU-less runner an acceptable place to prove determinism. Golden screenshots, unlike hashes,
*are* driver-dependent and are therefore always captured with `--warp`.

**Screenshot regression (M52c).** Hashes prove that the *simulation* is reproducible; they say
nothing about what is drawn. `tools\shot_verify.bat` captures 24 deterministic screenshots with
`Runtime.exe` (no ImGui, so neither `imgui.ini` nor the cursor position can leak in) and compares
them against `tests\golden\*.png` pixel by pixel, writing a difference heat map next to any shot
that moved. `--update` re-records the golden set. Fourteen of the 24 gate CI; the other ten
exist only to cover FXAA, TAA, SSR, froxel volumetrics, the fog showcase, the two particle
backends and the three RT lane shots -- all ten compared
at `--tol 0` and all ten skipped on the runner (`MYE_SHOT_SKIP_FXAA` / `_TAA` / `_SSR` /
`_FROXEL` / `_FOG` / `_PARTICLE` / `_RT`). Each is a
pass that **branches discretely**, so a 1-ULP difference flips the branch and throws a few dozen
pixels a long way: FXAA was measured at maxDiff 35 (M52c) and SSR at maxDiff 95 over just 30
pixels (M56d). No tolerance can cover that shape -- a genuine regression looks the same -- so the
runner does not shoot them at all and only bit-identity on the dev machine is claimed. One of the
fourteen, `demo_terrain_deferred`, gates CI at `--tol 12` rather than 3: **anisotropic filtering is
implementation-defined** and the two WARP builds disagree by up to 8 levels on terrain viewed at
grazing angles (four splat layers x albedo+normal, amplified by the derivative-based TBN). Two of the fourteen
(`demo_render_forward` / `demo_render_deferred`, M54a) shoot the `--render-demo` showcase, which
is the only golden scene carrying spot and point lights -- without it every feature added by the
M54-M58 rendering roadmap would be pixel-invariant by default and land with zero coverage.
A further shot (`demo_terrain_deferred`, M58c) uses its own `--terrain-demo` scene rather than
extending `--render-demo`: terrain covers the whole frame, so folding it into the existing
showcase would have re-recorded goldens shared with other in-flight branches, and
`tests\golden\*.png` is binary and therefore unmergeable.

Two further shots (M94w) are the side-scrolling 2D showcase: `2d` (`--2d-demo`, frame 3, day) and `2d_lights` (`--2d-demo --2d-night`, frame 120, two spot lights with shadows and a normal-mapped hero, with the enemy mid-jump) — 32 shots in all, `MYE_SHOT_SKIP_2D` skips both. The earlier shots did not move across the M94 lane: 29 are at maxDiff 0, and `demo_terrain_deferred` equals its pre-M94 picture exactly (its own maxDiff 5 against the golden is a WARP-version difference that predates M94), which is the mechanical evidence that every 2D addition is a presence-gated opt-in.

**Culling regression (M99i).** `tools\cull_verify.bat` is the culling counterpart of the screenshot regression and is run the same way (Release, `--warp --font-embedded --no-fxaa`, after the build). It shoots every scene twice, with frustum culling on and with `--no-frustum-culling`, and requires `Editor.exe --img-diff --tol 0` to find no pixel different, because culling must not change a picture. CI runs it after the screenshot regression with `MYE_CULL_SKIP_CONFIGS=1` (the runner has no GPU, so the `counts` comparison between configurations is skipped). Where this document says a path is covered by it, this is the test: see §6.14 *Verification*.

Eight shots are **not** taken at frame 3: `physics` (M59l), `joints` (M60k), `fog` (M57追補),
the two particle backends (M63a) and the two acoustic paths (M65e) all shoot frame 120, and
`demo_render_rtrefl_restir` (M67g) shoots frame 40.
Every other shot is a near-initial pose, which is the right way to ask "is the renderer still
drawing this scene correctly" but leaves physics untested: after three ticks nothing has visibly
moved. `physics` shoots the M59 showcase at frame 120 (two seconds), where the fluttering feather,
the landed steel ball, the gliding paper plane, the curving ball, the floating buoy and the crate
stack all appear in the same frame; `joints` shoots the M60 showcase at the same frame, where the
double pendulum's trajectory, the swinging rope, the door against its limit, the motored crank, the
elevator on its slider, the cantilevered weld, the pier that snapped under a dropped crate, the
tumbling L-shape and hull pile, the collapsed ragdoll, the two glued boxes and the driving car are
all in one frame. Those two are also **the only images that check the simulation is
machine-independent** rather than merely configuration-independent: two seconds of accumulated
state cannot survive a one-bit difference in the runner's floating point (and `joints` runs at
`substeps = 16`, so it is 1920 substeps of accumulation), which turns the scalar-float /
`/fp:precise` contract into something a pixel comparison can falsify. If either ever reddens on the
runner, the honest fallbacks are dropping it to frame 3 (renderer-only coverage) or moving it to
the local-only `--tol 0` bucket -- not raising the tolerance.

`fog` (M57追補) is the third frame-120 shot and the newest scene, `--fog-demo`. It exists because
two draw paths had **no pixel coverage whatsoever**: the GPU particle backend (unreachable from
the command line until `--particle-backend` existed) and `VfxRenderer`'s Sprite / Trail / TextMesh
(not present in any demo scene or committed scene file -- the text in `flow_title` and `ui_probe`
is screen-space `UIElement`, a different renderer). Either could break and all fourteen other
shots that existed then would stay green. Folding the subjects into an existing scene was not an option: only
`--render-demo` carries a `FogComponent` and it has no emitter, only the default demo has an
emitter and it has no fog, so extending either would have re-recorded goldens shared with other
branches. The scene puts the same pillar at 10/25/45/70 m so the hand-off at the grid's 64 m edge
is visible, runs an additive and an alpha emitter so both composite branches appear, and places
two identical sprites scaled by their distance ratio -- they land at the same on-screen size, so
**the difference between them is the fog and nothing else**. It is `--tol 0` and local-only for
two reasons at once: it enables the froxel volume, and the GPU particle simulation itself runs on
WARP, so particle positions can move with the runner's WARP build. Its trail needs `Rotator` from
`GameLogic.dll` to be built, the same dependency `joints` has on `VehicleDemoDriver`.

The three RT shots (`demo_render_rtrefl` / `demo_render_rtgi`, M67a; `demo_render_rtrefl_restir`,
M67g) closed a hole of the same shape as `fog`'s: none of the nineteen `call :shot` lines passed
a single `--rt-*` flag, so **the ray-traced image was fixed nowhere** and every RT lane could
break with the whole golden set green. The blanket claim that "the RT demo is too slow under WARP"
turned out to be about `--rt-demo` (the closed Cornell box) specifically: `--render-demo`
with `--rt-refl` shoots in 11 s and is bit-identical across repeated runs, which is exactly what a
golden needs. Reflection and GI are shot separately because the only thing they share is
`rt_common.hlsli`'s tracing helper — M67 went on to split that helper, so one shot would have
covered only half of it. The ReSTIR shot is **frame 40, not 3**: at frame 3 the reservoir's `M` is
still around 4, so the per-class caps (16 for `Default`, 32 for `Prop`) have not saturated and the
`ReflectionClass` machinery does not reach the image at all. All three are local-only at `--tol 0`
(`MYE_SHOT_SKIP_RT`) for the SSR reason: BVH traversal branches on hit/miss.

Determinism of a *frame* needs three guarantees that determinism of a *tick* does not:

- **Frame-to-tick coupling.** The tick loop consumes an accumulator fed by real elapsed time, so
  the number of ticks simulated by frame *N* normally depends on how fast the machine drew the
  previous frames. Passing `--screenshot` (without `--shot-every`) therefore switches the loop to
  a fixed frame delta equal to the tick length: the accumulator gains and loses exactly one tick
  per frame, making **frame index equal tick index**. `--shot-realtime` restores wall-clock pacing
- **Resource residency.** Textures decode on a worker thread and are published at a frame
  boundary (M23), so "did the decode finish in time" is another wall-clock dependency. The same
  capture mode drains the async queue before drawing
- **The device on the desk (M68c).** Lane 0's raw mouse delta reaches the simulation through
  v15's `GetMouseDelta`, and M65g's first-person script integrates it into a yaw that rotates a
  *rendered* box, so a mouse nudged during a 123-frame capture moved the acoustic goldens by
  maxDiff 125 over 520 pixels. The capture mode therefore zeroes the device-derived delta of lane
  0. Synthesized (`--synth-input`) and recorded (`.rep`) lanes are substituted afterwards and keep
  theirs — the acoustic replay pair records with `--synth-input` precisely so that those deltas
  are non-zero. Keys and cursor *position* are left alone: no golden is known to depend on them,
  so the pinning stays as narrow as the observed failure

Three machine-dependent inputs are pinned rather than tolerated: the rasterizer (`--warp`, because
WARP and a discrete GPU differ by up to two levels per channel over most of the frame), the
font atlas (`--font-embedded`, because the atlas otherwise picks whichever Japanese TTF the
machine happens to have installed, and an English Windows Server runner has none), and the
antialiasing resolve (`--no-fxaa`).

The third one is not obvious and was measured, not guessed. Pinning the rasterizer to WARP is
*not* enough to make two machines agree: WARP ships in the OS, so a Windows 11 workstation
(`d3d10warp.dll` / `d3dcompiler_47.dll` 10.0.26100, shaders are compiled at runtime with no
on-disk cache) and a `windows-2022` runner (the same two DLLs at 10.0.20348) run different code.
Ablating the frame one stage at a time puts a number on each stage: raw raster and lighting differ
by **at most one level per channel**, tonemapping raises that to three in the deferred path, bloom
contributes nothing measurable — and FXAA amplifies the whole thing to **thirty-five**. That is the
expected behaviour of an edge filter that branches on neighbourhood luma: a one-ULP difference
flips a threshold and the blend weight changes with it, which is why the residual lands as speckle
along geometry edges rather than as a uniform shift. Dropping FXAA from the capture therefore buys
back a strict `--tol 3` comparison over the entire frame, instead of the `--tol 35` that keeping it
would demand — a bad trade, since a 35-level allowance would hide a real regression anywhere on
screen for the sake of one resolve pass. FXAA itself stays covered by `demo_forward_fxaa`, compared
at `--tol 0` on the developer's machine where bit-exactness does hold.

TAA (M55d) is held out of CI for the same reason, pre-emptively: its neighbourhood min/max clamp
is the same shape of computation as the FXAA luma threshold — a branch that a one-ULP difference
can flip — and unlike FXAA its result feeds the next frame's history, so any divergence
accumulates instead of staying local. The amplification factor has not been measured on a runner,
and putting the shot in CI before measuring it would only add a red image nobody can explain.
`demo_render_taa` is therefore local-only at `--tol 0` (`MYE_SHOT_SKIP_TAA`), captured with
`--no-fxaa` so that its whole difference from `demo_render_deferred` is TAA and nothing else.

Debug and Release produce bit-identical images, so the golden set is captured from Release only. The
comparison itself (`--img-diff A B [--tol N] [--fail-pixels N] [--diff-out PNG]`) distinguishes
*equal* (exit 0) from *different* (exit 1) from *not comparable* (exit 2) — folding a size
mismatch or an unreadable file into the success path would let a broken capture read as green.

**Snapshots and time travel (M52d / M52e).** Determinism is normally spent once, at verification
time. The same property also buys the ability to *re-enter* a past tick: `SimSnapshot` captures
the whole simulation lane — the World (archetype columns, entity records, free list, roots, RNG),
the Scene's `TimeControl` / `PersistStore` / file-id counter / source path / override table, the
CPU particle pools, the collision system's previous-pair sets, the script host's started set and
the loop's carried `prevTickInput` and audio-handle counter — into one blob, and restores it
bit-identically. Everything outside that boundary (the C# lane, GPU particles, trails, the
transform side table, audio) is *not* captured; it is either reset by the caller or recomputed.

- Snapshots may only be taken at a tick boundary where no structural change is pending, and the
  restore reads every small section into scratch before touching the world, so a corrupt blob
  fails without leaving a half-restored world behind
- `--snapshot-stress N` inserts a capture → restore → re-capture round trip every `N` ticks of a
  verify run and requires the byte-identical re-capture *and* the unchanged expected hash chain;
  `tools\replay_verify.bat` runs it on all four pairs
- The editor's **Timeline** window keeps a ring of snapshots (one per 30 simulated ticks, capped
  by count and bytes) plus the input of *every* tick, including paused ones — a paused tick still
  advances `prevTickInput`, so skipping it would desynchronise action edges. Seeking restores the
  nearest snapshot at or before the target and re-simulates forward through `RunOneTick`, the
  same function a live tick uses (a second implementation would drift from the first)
- A seek **verifies itself**: the hash after the re-simulation is compared against the hash
  recorded when those ticks first ran, and a mismatch is reported in the window rather than
  silently showing a past that never happened. C# script state is the expected cause, since it
  lies outside the snapshot boundary
- Scrubbing pauses the simulation *and* stops the tick loop entirely. Since M73a the editor's
  Pause does the same (**hold**): `TimeTravel::Hold` keeps the tick index at the current tick
  instead of recording paused ticks, Step runs exactly one tick through a step budget
  (`RequestStep`, re-held at the end of that tick by the loop), and the rule lives in one place
  (`PlayModeController`: Pause = Hold / Resume = EndScrub / Step = RequestStep). A hold also
  requests the boundary check, so edits made while held are re-captured by `Fork` on resume —
  the paused-tick path (`simulated=false`) used to provide that and no longer runs. Resuming
  branches from the scrub point (see Branches below), which is announced in the window because
  Unity has no equivalent behaviour
- A forward seek re-simulates from the current tick only when no *edit point* (a pinned
  snapshot) lies between the current tick and the target; otherwise it restores from the nearest
  snapshot first (`HasEditPointBetween`). Re-simulating from before the edit point would pass the
  fork tick in the pre-edit state and mismatch the lane that was recorded after the edit (found by
  dragging the Timeline strip, M73b; `--whatif-selftest` now crosses the edit point)
- Re-simulation suppresses the output lanes (audio playback, pad vibration, save writes) exactly
  as recording and verification do, but never the *input* lanes (`LoadScene`, `LoadGame`):
  suppressing a read would produce a different world and guarantee a hash mismatch
- `--timetravel-selftest [N]` is the machine-checkable form: it runs `N` ticks, seeks back by
  several distances, re-simulates forward, compares hashes, and then confirms on the live frame
  loop that scrubbing holds the tick index still, that resuming keeps the future as a branch,
  that a hold keeps the tick index still without a seek, and that a step runs exactly one tick
  before holding again (M73a)

**Branches (M72a / M72b).** Resuming after a seek used to discard the recorded future. It is now
kept as a *branch*: at the head of the tick loop `TimeTravel::Fork` moves the entries and
snapshots from the current tick onward into a `TimeTravelBranch`, which owns only that suffix and
delegates everything before its fork tick to its parent lane (a tree; the live lane is id 0).
Two consequences shape the design:

- The state "before tick T" is no longer unique per tick once the Inspector edits the world while
  paused at T, so the snapshot at the fork tick is **lane-specific**: the branch inherits the old
  one, the live lane re-captures the edited state as a *pinned* snapshot, and `HashAtTick` prefers
  a snapshot's recorded hash over the previous entry's `hashAfter`. Without this, seeking back to
  T restored the pre-edit world while its hash still matched — the edit vanished with a green
  "OK" (the M52e defect); seeking past T mismatched. The extra hash is only taken when the
  boundary can have moved (a recorded future exists, a seek just happened, or the previous tick
  was paused)
- A branch whose every tick hashes identically to the live lane by the time the live lane reaches
  its end is collapsed, so stepping and resuming does not multiply lanes; `FirstDivergence`
  reports the first tick at which two lanes' "before" hashes differ, and an edit at the fork tick
  shows up there. `SwitchToBranch` grafts a branch onto the live lane (demoting the current
  suffix to a branch of its own) and the loop then seeks with a forced restore, since the world in
  memory belongs to the lane just left. Budget is shared across lanes; branches whose fork tick
  falls off the ring are pruned, and at most eight are kept

**Ghosts (M72d).** A branch that is not live has no world of its own, so the editor cannot draw
it by rendering — the simulation lane's singletons (script host, collision, acoustic field,
XPBD, particle pools) all capture the live `Scene` at initialisation and cannot be duplicated
without duplicating the loop itself. Instead, at the next frame head after a branch appears,
the loop restores that branch's snapshot, re-simulates it forward through the same `RunOneTick`
with the branch's recorded inputs, and samples every entity that has a `WorldMatrix` and a
`MeshRenderer` into a `GhostTrack`: a key per entity per tick whose matrix changed (static
props keep one key, a destroyed entity gets one tombstone), bounded by a byte and tick budget.
The bake ends with the same hash check a seek performs, so a ghost that could not be reproduced
is marked as such rather than drawn as truth, and the live lane is then restored with a forced
seek to the tick it was at. Seek, ghost bake and (M72g) divergence dumps share one
`RunResim` routine, so output suppression lives in exactly one place.

**Field-level divergence (M72g).** `FirstDivergence` names the tick; `RequestDiff` names the
field. At the frame head the loop restores each of the two lanes from its own snapshot,
re-simulates it to that tick with the lane's recorded inputs, writes a `HashWorldDump` (the
same per-field dump `--hash-dump` produces), and runs `DiffHashDumps` in process with a report
buffer, so the Timeline can show *which entity, which component field, which two byte
patterns* — the tooling M52a built for replay mismatches, pointed at two lanes instead of two
files. The live lane is restored afterwards with a forced seek; a failed restore is shown, not
hidden.

**Input overrides (M72f).** The third way to change a branch is its input. An
`InputOverride` holds an action (its first key binding, else its lowest pad button, else its
mouse button) or an axis (its pos/neg key, else the pad stick value) on one lane for a tick
range. The set is applied after the lane substitution chain (verify / net / synthetic) and
before the tick runs, so the bits land in the ring's entry like any other input and a later seek
replays them; it is never applied while recording, verifying or networked. The override set
lives with the ring (cleared on Stop) and is a to-do list for the live lane — switching lanes
and running the same ticks again applies it again.

`--whatif-selftest [N]` exercises it on the live frame loop: seek back, resume, check that the
old future survived as a branch (and, two frames later, that its ghost is baked, verified and
covers `[F, N]`) and collapses under identical input; seek back again, edit an entity, resume,
check the divergence sits at the fork tick and that seeking back keeps the edit; switch to the
original branch and check the original hash at `N` is reproduced and the demoted lane got a
ghost too; finally seek back to `N`, hold the `Jump` action for twenty ticks, and check the held
bit is in the ring entry, the run diverges within the held range, and the overridden ticks seek.

**Crash bundles (M52f).** A shipped build that dies leaves nothing behind unless it was prepared
in advance, so both executables install four handlers at startup — the unhandled SEH filter,
`std::terminate`, the pure-virtual call handler and the CRT invalid-parameter handler — and write
`crash\<yyyyMMdd_HHmmss>\` containing `minidump.dmp`, `crash.txt` (exception code, faulting module
with its RVA and PE `TimeDateStamp`, build configuration, git hash, current tick, the original
command line and the tail of the log ring), `crash.rep` and, when the scene came from a file, a
copy of it as `scene.json`. `--no-crash-handler` disables the whole thing.

- **Nothing is allocated inside a handler.** The heap may already be corrupt and the crashing
  thread may hold a lock, so every output buffer is reserved at install time, all formatting goes
  through a fixed-capacity sink instead of `printf`, `dbghelp.dll` is resolved during install
  rather than under the loader lock, the faulting module is located with `VirtualQuery` instead of
  `GetModuleHandleEx`, and the log ring is read *without* taking its mutex — a garbled line is a
  far better outcome than a deadlocked report
- Nothing is placed on the stack either, because the worst case is a stack overflow, where only
  about a page remains. `--crash-test stackoverflow` proves the point: `crash.txt` and `crash.rep`
  are written normally, but `MiniDumpWriteDump` itself needs more stack than is left and faulted,
  leaving a zero-byte dump behind. The minidump is therefore written from a thread created for the
  purpose — a fresh stack — with the *crashing* thread's id in the exception information, a
  bounded wait, and deletion of the file if it fails. It is also the last file written, so the two
  that matter are already on disk before the heaviest step is attempted
- `crash.rep` is therefore not built when the crash happens: the engine keeps the finished `.rep`
  byte image alive at all times — one embedded snapshot plus every input since it — so the handler
  only has to `WriteFile` it. Appending a tick publishes itself with a single store to
  `tickCount`, a completed tick's hash is a single aligned 8-byte store, and the image is marked
  not-ready while a fresh snapshot is copied in, so no partially written file can escape
- The input of the tick that was *running* is recorded **before** the tick executes. Recording it
  afterwards would lose the very tick that crashed and make the replay stop one tick short of the
  fault. That tick has no hash yet, so **a `worldHash` of 0 is reserved to mean "no expected
  value"**: the verifier skips the comparison, counts the tick as unverified and says out loud
  that the crash did not reproduce this time. Writing a plausible-looking hash instead would turn
  "it did not reproduce" into a spurious mismatch. The reservation does not change the v4 layout
- Verifying `crash.rep` restores the embedded snapshot, so reproduction does not depend on the
  boot scene, and every tick up to the fault is checked hash-by-hash — that check, not the crash
  itself, is the evidence that the receiver's machine rebuilt the same world
- `--crash-test <av|purecall|terminate|invalidparam|stackoverflow> [--crash-at-tick N]` crashes on
  purpose; `tools\crash_verify.bat` runs all five and requires, for each, that the bundle is complete, that
  the `.rep` replays hash-identically, and that re-running it with the same trigger crashes again
  at the same tick. It is deliberately **not** part of CI, because a job that kills its own
  process cannot cleanly distinguish a staged failure from a real one. CI does, however, upload
  `bin\x64\*\crash\**` with its failure artifacts, so an *unplanned* crash on the runner arrives
  as a replayable bundle rather than as a bare exit code
- In Debug the CRT reports an invalid parameter through an assertion *before* calling the handler,
  and its default report target is a modal dialog — which would hang the process instead of
  producing a bundle. When no debugger is attached the report target is redirected so the handler
  is reached; in Release `crtdbg.h` compiles those calls away, so rule 1 is not involved
- `MYE_GIT_HASH` and `MYE_BUILD_CONFIG` come from a generated header written by an MSBuild target,
  not from a preprocessor definition on the compiler command line: the hash changes with every
  commit, and a changing command line would rebuild every translation unit

**Multiplayer input lanes (M52g).** The simulation consumes `kMaxPlayers = 4` `InputSnapshot`
lanes per tick instead of one. Lane 0 is exactly the historical single input — keyboard, mouse and
XInput slot 0 — and `EngineContext::Input()` is its alias, so every consumer that predates lanes
(editor hit-testing, the C++ and C# script `KeyDown` family) keeps reading it unchanged. Lane *n*
carries XInput slot *n* only; the keyboard is not split between players, because the key
assignment lives in one project-wide action map and per-player maps are out of scope here. The
`.rep` header field `playerCount`, reserved in v4, is what finally varies, so the format itself is
unchanged. `--local-players N` selects the lane count, and during verification **the `.rep` wins
over the flag**, since the tick record length is a property of the file.

`InputActions::Evaluate` now takes the lane array and evaluates the same map once per lane. Lanes
at or beyond `playerCount` are actively zeroed every tick rather than skipped: a skipped lane
would keep the last state a disconnected pad left behind, which reads as a button held forever.

Two pieces are what make this *verifiable* rather than merely present:

- **`PlayerInputComponent`** binds an entity to a lane and mirrors that lane's evaluated action map
  (four axis values, and held / pressed / released bit masks by definition index) into the ECS
  every tick, right after evaluation and before scripts run. Action state is otherwise a temporary
  that never reaches the world hash, so a mis-wired lane would break the recording and the
  verification *symmetrically* and the hashes would still agree. Mirroring it makes the wiring a
  hashed value. The mirror fields must therefore **not** be marked `kFieldNoSerialize`, since the
  hasher skips those. It also gives scripts a way in without new ABI: they read the mirror through
  the v11 `GetComponentField` slot, and the lane-aware slots are deferred to the v13 bundle
- **`--synth-input`** replaces the live capture with `SynthLaneInput(tick, lane)`, a pure function
  that gives each lane a different, block-quantised key and stick pattern. Headless runs otherwise
  have identically empty input on every lane, which no amount of lane plumbing can distinguish.
  It is injected at the same point verification substitutes recorded input, so the synthesised
  values are recorded normally and a `.rep` produced this way replays without the flag

`tools\replay_verify.bat` combines both in its fourth pair. The scene places all four players, so
running it with `--local-players 2` also pins "lanes beyond `playerCount` stay zero" in the same
hash chain. Forcing every entity to read lane 0 makes the pair fail at tick 0, and `--hash-diff`
names the offending `PlayerInput.axes` / `heldBits` / `pressedBits` fields directly.

**Built-in character input (M97a).** `CharacterInputComponent` drives the `CharacterController` on
the same entity from an input lane without a script. `UpdateCharacterInput`
(`Engine/Loop/CharacterInputSystem.cpp`) runs once per tick after action evaluation and **before
the script layer**, inside the tick gate, and writes `moveInput` and `jumpSpeed` (and, in
camera-relative mode, the yaw of `LocalTransform`). Entities are visited in ascending entity index
because consuming a buffered press writes shared sim state.

- **Two input sources, summed.** Direct keys stored on the component (`keyForward` / `keyBack` /
  `keyLeft` / `keyRight` / `keyJump`, virtual-key codes, default WASD + Space, picked by key name in
  the Inspector) and named entries of the project-wide map `assets\input\actions.json`
  (`moveXAxis` / `moveYAxis` / `jumpAction`, default `MoveX` / `MoveY` / `Jump`; gamepad sticks and
  jump buffering come from here). Each axis is `clamp(keys + axis, -1, 1)`. Both are on by default,
  so moving a control to another key means changing the key **and** clearing the matching name; an
  empty name disables that source. Direct keys read the lane's recorded `InputSnapshot`, so replay
  and verification see the same values.
- **Modes** (`charinputmode`): `kWorldAxes3D` (left/right → world X, forward/back → world Z),
  `kCameraRelative3D` (relative to the yaw of `cameraEntity`, or of the primary camera chosen by
  the renderer's rule when that is null; the body turns toward the movement at `turnSpeedDeg`
  unless the entity has a parent; falls back to world axes when there is no camera) and
  `kSideScroll2D` (left/right only, for a `plane2D` controller). The camera pose is composed from
  the `LocalTransform` chain, never from `WorldMatrix`, which rendering also updates.
- **Jump** fires when the controller was grounded on the previous tick and either the direct key
  went down this tick (edge kept in `jumpKeyWasDown`, a hashed sim field) or the action reports
  `kActionPressed` / `kActionBuffered`; a buffered press is consumed when it fires. A press in the
  air does nothing unless the action has `bufferTicks`.
- **Who wins.** The system runs before scripts, so a script calling `CharacterMove` /
  `CharacterJump` in the same tick overrides it. NavMeshAgent, GridAgent2D, the acoustic agent and
  root motion write `moveInput` later in the tick and therefore also win; combining them with
  CharacterInput on one entity is not supported and nothing detects it.
- **Gate.** The system does not run while the tick gate is closed (pause, hit-stop), so a jump
  pressed and released during a pause is dropped rather than fired on resume. A direct jump key
  that is still held when the gate reopens counts as pressed on that tick.

The component is opt-in (TypeId 99, snapshot v80); scenes without it are bit-identical to before.
Regression: `MYE_SELFTEST_ONLY=characterinput`.

**Raw mouse delta and cursor lock (M64a).** `InputSnapshot` grew two `int32` fields,
`mouseDeltaX` / `mouseDeltaY`, taking it from 64 to 72 bytes and bumping the `.rep`, snapshot-blob
and net-protocol versions together. The values are **raw counts from `WM_INPUT`**, not the
difference of the absolute `mouseX` / `mouseY` the struct already carried, and that distinction is
the whole point: once the cursor is clipped to the client rect its absolute position stops moving,
so a difference-based first-person look freezes exactly when it is needed. Raw counts are also
free of pointer acceleration, which removes the OS mouse settings from the simulation — the mouse
**DPI** remains machine-dependent, so sensitivity belongs in project tuning data, never in code.
Registration uses `dwFlags = 0`; `RIDEV_NOLEGACY` would stop `WM_MOUSEMOVE` and every button
message, killing ImGui and editor hit-testing at once, so the deltas are received *in addition to*
the legacy stream. `SynthLaneInput` drives the deltas (but still leaves the mouse *position*
untouched, which would misfire the GameView hit test) so the new bytes are covered by the `.rep`
and snapshot round trips.

The paired ABI slot `SetCursorMode` is an **output lane** in the same sense as `SetPadVibration`:
scripts write a request, the frame tail applies `ClipCursor` / `ShowCursor`, and nothing reads the
state back into the simulation. While locked, the frame tail also **re-centres the cursor every
frame** with `SetCursorPos` (2026-09-14). Centring only at the moment of locking let the hidden
cursor drift inside the clip rect, and in the editor that rect is the whole editor window, so a
Play-time click (a throw) could land on an Inspector panel; raw deltas come from `WM_INPUT` and are
unaffected by the repositioning. **The editor narrows the game's mouse to the Game view** through
`IEngineApp::GameMouseArea` (Runtime returns false = the whole client rect, unchanged). The editor
reports the Game view image rect in main-window client px (multi-viewport is off, so ImGui screen
coordinates are client px). Right after `CaptureSnapshot`, `Input::MaskMouseOutside` clears lane 0's
mouse buttons and wheel when the cursor is outside that rect. Without this, a click on the Stop
button reached the game as a screen click and re-acquired a cursor the player had released with
`Escape`, so the button could never be pressed. Masking before the recorder and the verify/synth
substitutions keeps it inside the recorded input. **The keyboard is masked the same way (M111q):**
while an ImGui text field is active (`IEngineApp::GameOwnsKeyboard()` is false), `Input::MaskKeyboard`
clears the keys and the character queue of every captured lane, as Unity does when the Game view
does not have focus. Without it, text typed into the Inspector during Play also edited the game's
InputField and WASD moved the player. The dropped characters are still consumed from the queue
(the count is taken before masking), so they do not flood into the game when the field is left.
The lock clips to and centres on the same rect,
and is not applied while the rect is empty (view hidden) or while `simulateScripts` is false
(after Stop / while paused), since a stopped game can no longer issue `SetCursorMode(0)`.
Suppression covers recording, verification, time-travel scrubbing
and lost focus — plus, new here, **batch runs** (`--frames` / `--screenshot`), because those never
pass through record or verify and would otherwise let CI and screenshot verification steal the
desktop cursor. `Escape` releases the lock from inside the engine, since a locked cursor during
Play would otherwise leave the editor's Stop button unreachable; the release latches until the
game issues `SetCursorMode(0)` again, so a script that writes `1` every tick cannot swallow it.

**Self-test layers (M95).** `Editor.exe --selftest` has three entry points so that one run does only as much as needed. `MYE_SELFTEST_ONLY=<name,...>` runs the named suites (or aliases such as `m94`, `m95`, `twod`) in table order and takes priority over the other two; names come from `Editor.exe --selftest-list`, and an unknown name prints a list and exits 2. A plain `--selftest` runs the `Fast` tier (a 60-second target in Debug; `Full` tier = physics, surfacematerial, surfacedeferred, fracture, fractureeditor, servernet, navagent, behaviortree, occlusion, twoddemo). `--selftest-full` (or `MYE_SELFTEST_FULL=1`) runs all 110 suites and is what CI, review and pre-push use. The tier table is `src/Editor/SelfTest/SelfTestSuites.cpp`. Known unstable: `fractureeditor` cancel tests and the `computemanaged` FileWatcher tests can fail by timing under load or in a different order.

### 11.4 Networked Determinism (2-player P2P, delay lockstep + predictive rollback)

M52h/M52i turn the replay determinism this chapter guarantees into a netcode. The claim being
cashed in is narrow and exact:

> **When a tick runs** may depend on wall-clock time, packet arrival and frame rate.
> **What a tick consumes** may depend on nothing but confirmed input.

Everything else follows. `NetSession` never writes a byte of simulation state; its only job is to
have every peer's lane for tick *T* in hand before *T* is consumed. `tools\net_verify.bat` proves
the separation held by recording a `.rep` on both peers and requiring that they are byte-identical
**and** identical to a single-process `--local-players 2 --synth-input` reference.

**Transport.** UDP, non-blocking, two peers only (mesh, relay and NAT traversal are out of scope).
There is no retransmission: every packet carries the last `kNetRedundancy = 8` ticks of the
sender's lane, which absorbs loss without any ordering or duplicate handling. A keep-alive every
50 ms is not decoration — while a peer stalls it submits no input, so a lost packet the other side
is waiting for would never be resent and both would deadlock. The handshake compares protocol
version, `MYE_API_VERSION`, `.rep` version, snapshot-blob version, lane count, input delay,
determinism-relevant launch options and **the starting world hash**, and refuses on the first
mismatch: the largest single cause of desync is stopped at the door rather than debugged later.

**Delay lockstep (M52h).** Each peer confirms its own lane for tick `T + inputDelay` immediately
before running tick `T` — once, structurally, per tick. Confirming from the frame head instead
would re-send a different value for the same target tick on frames that run no tick, and the peer
that already consumed the first value desyncs at once. During a session the C# lane is stopped and
`LoadGame` is refused (neither is snapshotted, so neither can be re-simulated); audio is **not**
suspended, because the reason record/verify suspends it is fast-forward playback, not determinism.

**Predictive rollback (M52i).** Waiting for a late lane is only acceptable while the wait is short.
Instead the missing lane is predicted — the newest confirmed value, repeated — the tick runs, and
the world is corrected once the truth arrives:

1. Every tick end captures a `SimSnapshot` of the state *before the next tick* and records what
   the tick consumed, its end-of-tick hash, and whether any lane was predicted
2. Each frame the arrived input is compared against what was actually fed. If they match, the
   speculative flag is simply cleared. If they differ at tick `B`, the snapshot taken before `B`
   is restored and ticks `B..now` are re-simulated through **the same `RunOneTick`** normal ticks
   and time-travel seeks use
3. Speculation is capped at `kNetMaxSpeculation = 8` ticks (133 ms); beyond that the session
   stalls, which is exactly the M52h behaviour. `--net-no-rollback` pins it there permanently

A tick that ran on a prediction is not final, so it is **not** written to the `.rep` and its hash is
**not** advertised to the peer. Recording moves out of `RunOneTick` and into the confirmation step,
where a tick is appended only once its inputs can no longer be overturned. That is why a rollback
run and a lockstep run produce the same file, and why `net_verify.bat` can compare them.

**Desync detection.** Every 8 confirmed ticks a peer advertises `(tick, world hash)`, piggybacked
on the input packets it already sends. The checkpoint interval is fixed rather than "whatever
arrived last" so that both peers converge on the *same* first disagreeing tick — comparing only the
newest advertisement makes the reported tick a function of arrival timing, and the two peers name
different ticks. On a mismatch each peer writes `crash\desync_<tick>_p<lane>\` containing the
`CrashRing` `.rep` (snapshot-embedded, replayable), a field-level hash dump, and the exact command
sequence to localise the divergence, then halts with exit code 4 (`--net-no-halt-on-desync` keeps
running for observation). Continuing silently is the worst option available: after a desync the two
worlds are simply different games that still look playable.

`--net-poke-tick N` corrupts one field of simulation state on purpose, inside the tick body so that
record, verify and networked play all reproduce it. `net_verify.bat` case E uses it end to end:
both peers halt at the same checkpoint, `--rep-diff` names the exact tick, and replaying the two
bundles at that tick and running `--hash-diff` names the single corrupted field.

**What is *not* deterministic here, and must not leak into the simulation.** The ABI v13 slots
`NetLocalPlayer` / `NetPlayerCount` / `NetIsConnected` / `NetPingMs` / `NetRollbackCount` all return
machine-dependent values. Scripts may read them for presentation — UI text, camera framing, debug
draw — but writing any of them into hashed state breaks the peers apart. The engine does not
prevent this; the checkpoint comparison catches it within eight ticks and produces a bundle, which
is the same bargain the rest of this chapter makes: rules plus mechanical verification, not
enforcement. `--net-demo` (`NetDuelDemo` + `NetHudDemo`) exists as the worked example of the split.

### 11.5 Dedicated server (input-confirming, M81)

M81 adds a headless `Server.exe` and a client/server topology next to the 2-player P2P of §11.4. It
cashes in the same claim — *when* a tick runs may depend on the network, *what* a tick consumes may
depend on nothing but confirmed input — for up to **4 clients, late join and reconnect**. The server
confirms every lane's input for tick *T*, writes it to its `.rep`, then sends it; it runs the same
`RunOneTick` itself and never speculates or rolls back. Clients use the §11.4 predictive rollback
against the server's confirmed stream. State is never streamed. Rationale and rejected alternatives:
[ADR-022](docs/adr/ADR-022-dedicated-server.md).

**Roles.** `NetRole` gains `Server = 3` and `Client = 4`; `Host` / `Join` stay as P2P. The server has no
lane of its own: every lane is remote. Because the simulation never reads the role, a `.rep` recorded by
the server replays identically on a client PC (`SessionConfig.role` is a recording fact, not an input).

**What a tick consumes.** Only `SessionConfig` (immutable) and, per tick, `InputSnapshot[4]` plus a
`SystemInputTick`. Joins and leaves are `SystemEvent { eventSeq, playerId, kind, lane }` with
`kind = Join / Leave / Rejoin / Release`, at most `kMaxSystemEventsPerTick = 8` per tick. `eventSeq` is
one session-wide monotone counter assigned by the server; `playerId` is the `eventSeq` of the first Join
and is independent of the lane. The pure function `ApplySystemInput(SessionLanes&, SystemInputTick)` runs
right after phase 1 and before the action map is evaluated: events apply in `eventSeq` order, a Join
takes the lowest `Empty` lane, a Leave turns a lane `Reserved` (keeping its `playerId`), the same
`playerId` rejoining gets the same lane back, and `Release` frees it. An invalid event (a Leave for a
lane that does not exist, an already-applied `eventSeq`) is logged and ignored inside the pure function,
so the server, the clients and a replay all make the same decision. `SessionLanes` lives in the `Scene`,
is part of the snapshot (`kSimSnapshotVersion` 24) and is folded into the world hash only for records that
carry system input.

**Server confirmation (spec 4.1.4).** Tick *T* is confirmed when every *live* lane that has delivered
input has delivered *T*, or when wall-clock time passes the tick's due time plus `deadlineTicks`
(default 3 = 50 ms; game property `myeDeadlineTicks`, `--net-deadline`). A late lane gets
`SubstituteLateInput(previous confirmed input)`: the previous input with the consumable fields (`chars`,
`charCount`, `mouseDeltaX/Y`, `wheelDelta`) zeroed — repeating them would type a character twice and turn
the camera twice. `Reserved` and `Empty` lanes get zero input. Participants who are still downloading a
snapshot are not waited for, otherwise every join would stall everyone. Time decides *which tick* a value
lands in; the value itself is what gets recorded. Each pass of the loop is ordered: receive →
hosting events → deadline decision → confirm → `RunOneTick` → record to `.rep` → send. A reserved lane
is released after `rejoinTimeoutTicks` (default 1800 = 30 s; `myeRejoinTimeoutTicks`, `--net-rejoin-timeout`)
by emitting a `Release` event, so the timeout is on the record rather than in wall-clock time.

**Protocol.** New messages reuse the 64-byte `NetPacketHeader`: `Hello(6)`, `Welcome(7)`, `ClientInput(8)`,
`Confirmed(9)`, `SnapshotChunk(10)`, `SnapshotAck(11)`, `ResyncRequest(12)`; `Reject` names the first
mismatching provenance field. Inputs and confirmations are sent redundantly like §11.4; the snapshot is
the only reliable channel (chunks of at most 1024 bytes, an acknowledgement bitmap, at most 32 chunks per
frame so a join cannot stall the tick). `kNetProtoVersion` is 6 for P2P and server alike.

**Late join and reconnect.** On `Hello` the server picks the next tick boundary *S*, puts a Join (or
Rejoin) into tick *S*'s system input, and snapshots the world *before tick S runs* (right after
`ApplyStructuralChanges`) with `SnapshotMeta.tick = S`. The client restores it and compares the world hash
with `SnapshotMeta.worldHash`; a mismatch aborts the join and asks again (three attempts, then Failed).
A client that vanished without Bye can come back with the same `playerId` and player session ID and take
over its lane (Leave and Rejoin are queued into the same tick).

**Provenance (what is compared before play).** `SimProvenance` = `engineVersion` (hash of `MYE_GIT_HASH`),
`protocolVersion`, `apiVersion`, `schemaVersion`, `replayVersion`, `gameVersion` (64-bit hash of the loaded
`GameLogic.dll` bytes), `contentHash`, `initialSnapshotHash`; `CompareProvenance` names the first
difference. `contentHash` covers every file under `assets\` except render- and audio-only extensions
(images, shaders, audio, font binaries; the `.meta` of those kinds too) and the paths
`content_manifest.json` and `scripts/Generated/`. Packaging bakes `content_manifest.json`
(`--write-content-manifest PATH`); without it the hash is computed at start-up and the time is logged.
`--allow-game-mismatch` downgrades only a `gameVersion` mismatch to a warning and records the fact in
`configBits`; it exists for the Debug↔Release mixes of `server_verify.bat` / `net_verify.bat`.

**Prediction and desync.** Clients may run `kNetMaxSpeculationClient = 12` ticks ahead (P2P stays at 8);
the client's prediction repeats the newest confirmed input but zeroes `chars` / `wheelDelta`
(`PredictLaneInput`), because a prediction never enters recorded state. The server carries its world
hash in `Confirmed` every `kNetHashCheckpoint = 8` ticks. A client that disagrees writes the same
`crash\desync_<tick>_p<lane>\` bundle as §11.4 and asks for a resync (a fresh snapshot) instead of
halting; the server keeps running. Each resync starts a new client `.rep` (`<stem>.rs<N>.rep`). A
client `.rep` (and the bundle's `local.rep`) starts at the join tick, not tick 0; `ReplayPlayer` looks
records up from the embedded snapshot's tick (`startMeta.tick`), so it replays alone, and the bundle's
`desync.txt` says to replay *the server's* `.rep` to the same tick and `--hash-diff` the two dumps (the
server never writes a bundle). `--replay-verify` fails when it compared 0 ticks.
Clock sync shifts only *when* ticks run (±2 % on the accumulator, plus catch-up ticks after a join),
driven by the server's report of how many ms before the deadline the client's input arrived (target
= `clamp(targetMarginMs + 2σ, targetMarginMs, 6 ticks)`, `targetMarginMs` = 16 ms; σ is the standard
deviation of the server's last 180 margin samples, carried in the upper 16 bits of `Confirmed.flags` in
1/4 ms and smoothed by the client, so the payload size and `kNetProtoVersion` are unchanged). The speed factor and the catch-up come from that **one** error: the server
also reports how late an input really was when it arrives after its tick was confirmed (measured against
the deadline, or against the confirmation time for a lane it did not wait on yet), the client runs the
missing ticks once, then drops margin samples for RTT + 100 ms so the old reports are not counted twice.
The confirmed frontier is not used: it runs ahead of the schedule when inputs arrive early, and a
catch-up keyed to it cancelled the slow-down. With a constant delay and no loss the margin sits at the
target from the 10th second on (selftest `V7 time sync`, ±1 tick), and returns there 10 s after a delay
change. **Supported round trip: about 250 ms** (speculation limit 12 ticks + `inputDelay` 3 ticks). A client farther
away than that never catches up with its first valid input, so the server never waits on it; the server
logs a `cannot keep up` WARN once per peer when 90 % of its last 180 samples are late, with the estimated
round trip. It is not rescued (no re-snapshot in M81). The editor, as a server client, disables Pause / Step (the server never pauses; a client tick
with `simulateScripts = false` would desync at every checkpoint); Stop sends Bye and stops the sim.

**Headless `Server.exe`.** Console subsystem, no window, device or audio output. It links the engine but
loads none of `d3d11.dll` / `dxgi.dll` / `d3dcompiler_47.dll` / `xaudio2_9.dll` (all `/DELAYLOAD`) and
checks that after the run (exit 2 if loaded); it never shares the cook cache or hot-reload shadow copies
with the Editor / Runtime. The tick is the very `RunOneTick` of the Editor, so nothing in it branches on
"is this the server". `Server.exe --replay-verify <rep>` replays a `.rep` headlessly and is part of
`replay_verify.bat`. Live options: `--port`, `--hosting local|gamelift`, `--max-players 1..4`,
`--net-delay`, `--net-deadline`, `--net-rejoin-timeout`, `--exit-when-empty`, `--server-timeout`
(exit 5), `--replay-record`, `--replay-ticks`, `--net-loss`, `--allow-game-mismatch`. Clients use
`--net-connect HOST:PORT [--player-session-id ID]` (Runtime and Editor; the Editor's Network window has a
connect box that starts a second editor with these arguments). Measured with 4 Release clients on
the `--local-demo` scene: average tick time 0.06–0.2 ms, with spikes of 7–40 ms around a join
(snapshot capture; inside the 50 ms deadline, but the margin is small). **Measurement environment:**
`server_verify.bat` case D runs the server and four WARP `Runtime.exe` on one PC, so they fight for the
same cores; its tick times, `late-subst` and any forced resync are a load test and are printed, not
judged. Only case A (loss 0, two clients) is judged: `late-subst` (the share of waited lane ticks that
got a substituted input) ≤ 5 % per lane and no server-forced resync.

**Hosting.** `IHostingProvider` (`Init`, `NotifyReady`, `Poll` → `StartSession` / `Terminate` /
`HealthCheck`, `ValidatePlayer`, `PlayerLeft`, `PlayerReleased`, `NotifySessionEnded`, `Shutdown`) with
`LocalHosting` and `GameLiftHosting` (Server SDK 5.6.0, static `/MT` `.lib` + OpenSSL 3 DLLs under
`external\`). SDK callbacks arrive on SDK threads and are only queued; `Poll` consumes them at a tick
boundary. Only `Server.vcxproj` may depend on the SDK (`check_rules` rule 13, which also forbids the
simulation side from including `Net/`, `Hosting/` and `Platform/Net/`). The AWS procedure is
[docs/gamelift-anywhere.md](docs/gamelift-anywhere.md).

**Recording.** `.rep` v9 (`kReplayFileVersion = 9`): header gains `flags` (bit 0 = system-input records),
`SessionConfig`, `SimProvenance` and the starting `SnapshotMeta`; a tick record is
`InputSnapshot × playerCount` + (flag) `SystemInputTick` (200 bytes) + the world hash. v8 files still
load. `rngState` / `rngInc` remain for records without an embedded snapshot, and with one the writer stores the
world's RNG and the reader rejects a mismatch. The server writes its `.rep` incrementally, so a crash
loses at most the unfinished tick; a file whose `tickCount` was never finalised is read up to the last
complete tick. The server's crash bundle has no `crash.rep`; `crash.txt` points at the incremental `.rep`
to feed to `Server.exe --replay-verify`. `--rep-diff` names the first differing field of the new header
and the system input; `--rep-diff-overlap N` compares two `.rep`s that start at different ticks over the
ticks they share.

**Scripting (ABI v23, M81f).** `MYE_API_VERSION` 23, 126 → 131 slots, appended at the end:
`NetLaneMask`, `NetLaneState`, `NetLanePlayerId`, `NetSystemEventCount`, `NetGetSystemEvent`. These
return values **derived from confirmed input** — every client reads the same join on the same tick — so
unlike the ABI v13 slots in §11.4 (machine-dependent, presentation only) they may drive simulation
state. Outside a server session the lanes `[0, playerCount)` are `Connected`, player ids are 0 and no
events exist (`playerCount` comes from the `.rep`-reproduced tick context). The ABI v13 slots
`NetIsConnected` / `NetPlayerCount` read 1 / `playerCount` in a server session (server, client, and the
offline replay of a system-input `.rep`, from its `SessionConfig`), so a game that wrongly writes them
into state still replays like the live run; `NetLocalPlayer` / `NetPingMs` / `NetRollbackCount` stay
machine-dependent (default values in a replay). `NetIsServer` /
`NetIsClient` were deliberately **not** added: every script entry point runs inside a tick, where such
a call could only return an error and 0. The C# side is a position-only mirror (the C# lane is stopped in
network play). **A `GameLogic.dll` built for `apiVersion` 22 is refused by a v23 engine; external projects
(Sanko, HAL Collector) must rebuild.** `NetEventProbe` (counts joins and leaves into the world) is a
verification script and is never attached to the demos automatically, so the demo generation order — the
particle RNG stream — and the goldens do not move.

**Scripting (ABI v24, M82i).** `MYE_API_VERSION` 24, 131 → 139 slots, appended after `NetGetSystemEvent`:
`NavSetDestination`, `NavStop`, `NavGetAgentState`, `NavFindPath`, `NavSamplePosition`, `NavRaycast`,
`NavFindRandomPoint`, `NavCompleteLink` (semantics in §10.9). **A `GameLogic.dll` built for `apiVersion` 23
is refused by a v24 engine; external projects (Sanko, HAL Collector) must rebuild.**

**Scripting (ABI v25, M83 / v26, M84d2).** v25 = 144 slots adds the AI Perception functions (§10.10). v26 = 151 slots
appends, after `PerceptionCanSee`, `NavWarp`, `NavCalculatePath`, `NavSetPath`, `NavFindPathFiltered`,
`NavSamplePositionFiltered`, `NavRaycastFiltered`, `NavFindRandomPointFiltered` (§10.9). Existing slot signatures are
never changed, so the filtered queries are new slots. Each bump makes older `GameLogic.dll` files refuse to load.
**Scripting (ABI v27, M85k).** `MYE_API_VERSION` 27, 151 → 158 slots, appended after `NavFindRandomPointFiltered`:
`BtGetBlackboard`, `BtSetBlackboard`, `BtSendEvent`, `BtEventCount`, `BtGetEvent`, `AnimatorPlay`, `BtRestart` (§10.11). `MyeScriptModule`
gains `btTaskCount` / `btTasks` at its end (C++ behavior-tree tasks registered with `REGISTER_BT_TASK`). A `GameLogic.dll`
built for `apiVersion` 26 is refused by a v27 engine; external projects (Sanko, HAL Collector) must rebuild.
**Scripting (ABI v28, M89c).** `MYE_API_VERSION` 28, 158 → 164 slots, appended after `BtRestart`: `AnimatorSetFloat`,
`AnimatorSetInt`, `AnimatorSetBool`, `AnimatorSetTrigger`, `AnimatorGetParam`, `AnimatorGetState`. Parameters are looked up
by the FNV-1a 64-bit hash of their name; a setter whose type differs from the `.controller.json` declaration returns 0 and
writes nothing, and `AnimatorSetFloat` rejects non-finite values. The v7 `SetAnimatorParam` / `GetAnimatorParam` (index, raw
bits) stay and now reach index 15. A `GameLogic.dll` built for `apiVersion` 27 is refused by a v28 engine; external projects
must rebuild.
**Scripting (ABI v29, M91e).** `MYE_API_VERSION` 29, 164 → 174 slots, appended after `AnimatorGetState`: ten `Compute*` slots (§10.12). `MyeScriptDesc` gains `kernelNameCount` / `kernelNames` and `MyeScriptModule` gains `kernelCount` / `kernels` at their ends. A `GameLogic.dll` built for `apiVersion` 28 is refused by a v29 engine; external projects must rebuild (the editor's [Rebuild Scripts] also generates their kernel table).
**Scripting (ABI v30, M93).** `MYE_API_VERSION` 30, 174 → 178 slots, appended after `ComputeSetManagedDeclarations`: `OnlineMemberCount` / `OnlineMemberName` / `OnlineMemberFlags` (`MYE_ONLINE_MEMBER_OWNER` / `LOCAL` / `SPEAKING` / `MUTED`) / `OnlineJoinCode` (§11.6). They read the lobby copy in `NetRuntimeInfo`, are display-only like `Net*`, and report an empty lobby on the server and in headless runs. A `GameLogic.dll` built for `apiVersion` 29 is refused by a v30 engine; external projects must rebuild. The next ABI bump is v32 (see below for v31, M94n).
**Scripting (ABI v31, M94n).** `MYE_API_VERSION` 31, 178 → 188 slots, appended after `OnlineJoinCode`: `OverlapBoxMasked` / `BoxCast` (axis-aligned box queries on `PhysicsQueries`; `BoxCast` fires 27 rays from the box corners, edge midpoints, face centres and centre, so a thin tip that slips between the rays is missed) / `SpriteByName` (texture path + `.meta` slice name → the `Sprite2D.sprite` AssetID, 0 if absent; the first call reads the `.meta`, so resolve it once in `Start`) / `TilemapGetCell` / `TilemapSetCell` / `TilemapFillRect` / `TilemapDamageCell` (0 nothing, 1 damaged, 2 destroyed, -1 not applicable) / `TilemapWorldToCell` / `TilemapCellToWorld` (cell centre, written through an out pointer like the other vector results) / `TilemapGetBounds` (non-empty cells of a layer). Cell writes go to `TilemapSystem` and are sim state (the override table is part of the world hash and `SimSnapshot`), so call them from inside a tick; coordinates are `-32768..32767` and out-of-range writes return 0. The spatial queries (`Raycast`, `OverlapSphere` / `OverlapBox`, `SphereCast`, `BoxCast` and their masked forms) now also see the boxes of every registered `StaticShapeSource` (the tile boxes, owner = the Tilemap entity, layer = `Tilemap.layer`) through `physicsquery::Install` — without filtering, so each query pays for the whole tile set. A `GameLogic.dll` built for `apiVersion` 30 is refused by a v31 engine; external projects must rebuild. The next ABI bump (M75h, InputField) is v32.

**Scripting (ABI v33, M93e).** `MYE_API_VERSION` 33, 193 → 194 slots, appended after `OverlapCapsuleParts` (built as v30 = 175 on the GitHub maintenance line and moved to the tail when it was merged with the local v30-v32 on 2026-11-05): `SendScriptMessage(engine, from, target, nameHash, value)` (dogfooding #20). `MyeScriptDesc` gains `onMessage` at its end (C++ `Script<T>::OnMessage(ctx, from, nameHash, value)` via `GetMessageFn<T>`, C# `MyeScript.OnMessage`; the managed vtable gains `InvokeMessage` at its end). Messages are queued per tick (`ScriptApiContext::messageQueue`, at most 4096) and delivered **inside the same tick** at two points — right after phase 3 (Update) and right after phase 5 (LateUpdate) — in queue order to every script on the target; messages sent during delivery are delivered in the same pass for up to 8 rounds, the rest is dropped with a warning. Nothing survives the tick, so the snapshot format is unchanged. The C# lane can receive but not send (the slot returns 0 for it: a NoHash lane must not drive hashed state). The slot is not named `SendMessage` because that is a Win32 macro. A `GameLogic.dll` built for `apiVersion` 32 is refused; the runtime check of M93a also refuses a `MyeScripting.dll` built for 32. Coverage: `MessageProbe` on the default showcase's Spinner (replay job `demo`).

**Scripting (ABI v34, M94h game feel).** `MYE_API_VERSION` 34, 194 → 200 slots, appended after `SendScriptMessage` (built as v31 = 175 → 181 on the GitHub side and moved to the tail when it was merged on 2026-11-05): `PlayFeel(engine, nameHash, intensity)`, `PlayFeelDesc(engine, const MyeFeelDesc*, intensity)`, `StopFeel(engine, handle)`, `ConsumeAction(engine, nameHash, player)`, `IsSimStepping(engine)`, `SetFeelOutputScale(engine, channel, scale)` (§10.15). `PlayFeel` returns a handle (> 0), 0 for a time-only desc, -1 when the preset is missing or the caller is the C# lane. `GetActionState` / `GetActionForPlayer` add `kActionBuffered` (bit 3) only for actions with `bufferTicks`, so existing callers see the same values. `SetFeelOutputScale` is an output lane. A `GameLogic.dll` built for `apiVersion` 33 is refused, and so is a `MyeScripting.dll` built for 33; external projects must rebuild.

**Verification.** `Editor.exe --selftest` runs the Session suite and the in-process server/client suite
(one server and three clients over a seeded fake transport: missed deadline, late join, drop → reconnect,
reservation timeout → Release, 20 % loss, reordering; the confirmed-input log, not the arrival order,
decides the hash chain; an event-sequence gap triggers a resync; an injected desync produces a bundle and
a resync; RTT 150 ms does not stall at speculation 12). `Server.exe --selftest` covers the GameLift
hosting against a fake SDK and the incremental `.rep`. `tools\server_verify.bat` runs real processes with
loss, a late join, a drop and rejoin, and a desync injection, then checks that the server `.rep`
equals every client's confirmed ticks and replays identically in Debug and Release `Server.exe` and in a
windowed `Runtime.exe`. It is not in CI, for the reason `net_verify.bat` is not (UDP, several processes,
wall-clock time); the selftests carry the logic in CI.

**Known limits.** Only lane 0's input reaches the UI (no multi-lane UI); canvas size is not compared
for a server session (reference resolution and the font-metrics table are). Compute-ABI results (device-less
server returns 0 / no-op) must not be written into simulation state in a game meant for the server.
A GPU particle back end has to be configured identically on every participant (the `contentHash` covers
`project_settings.json`). The server never uses the cook cache. `AcceptPlayerSession` /
`RemovePlayerSession` are synchronous SDK calls inside the 60 Hz loop. The Anywhere auth token expires
in about 15 minutes. The SDK's TLS does not verify certificates and nothing is encrypted by M81 (player
session ID only). Windows only, 4 players at most.

### 11.6 Online lobby, P2P relay and radio voice (host-as-server, M93)

Decision record: ADR-031. Setup and field test: `docs\eos-setup.md`.

**Topology.** The player who creates a room (the host) runs `Server.exe --hosting local --loopback
--exit-when-empty` as a child process in a kill-on-close job and joins it at `127.0.0.1` as an ordinary
client. Every other member's packets arrive over the online service's P2P and are relayed by the host's
Runtime to the server from one loopback UDP socket per member, so the server sees four ordinary clients.
A member's own client connects to a loopback relay port that forwards to the host over P2P. The server,
the client, the protocol and the `.rep` are unchanged from §11.5; P2P packets above 1,170 bytes are split
into at most four fragments by the relay (`OnlineSession::Fragment`).

**Service.** `IOnlineService` (`src\Engine\Engine\Online\`) is login, lobby (create with a 6-character
join code, find by code, leave, members), P2P datagrams and voice (send on/off, per-member mute,
speaking). Implementations: `EosOnlineService` (Device ID login through Connect, lobby attribute
`JOINCODE`, P2P socket `mye`, the lobby's RTC room; built only when `external\eos-sdk` is present,
`MYE_HAS_EOS`) and `LocalOnlineService` (loopback UDP between processes on one PC, for development,
selftests and CI). `project_settings.json` `online.backend` selects `eos` / `local` / `none`;
`--online-backend` overrides it. The Runtime's `main` passes `CreateOnlineService` through
`EngineConfig::createOnlineService`; `Server.exe` never does, so it carries no EOS import.
The SDK DLL is delay-loaded: an exe built with the SDK starts without it, and `CreateEosOnlineService`
returns null with a warning when the DLL is not next to the exe (the game runs offline). The editor's
game build copies only the files `OnlineRedistFiles(backend)` lists: the SDK DLL (required) and
`xaudio2_9redist.dll` (optional) for `eos`, nothing for `none` / `local`.

**Session lifecycle.** A connect request from the lobby starts the client at a frame boundary
(`StartClient`, the same function `--net-connect` uses). If the client fails before the join snapshot,
the offline world resumes; after the join the world stops (it belongs to the session) and the lobby
window says so. `--online-host` / `--online-join CODE` / `--online-code CODE` drive the lobby from the
command line for tests. The Runtime enables ImGui only to draw the lobby window (`--online-no-ui` turns
it off).

**Voice.** Radio: everybody in the room hears everybody, no positional audio. Always-on by default;
`voice.pushToTalk` sends only while `voice.pushToTalkKey` is held, read from the presentation-lane input
and never written to `InputSnapshot`. The SDK owns the microphone and speakers; the engine mixer is not
involved.

**Boundary.** Lobby state, names, speaking flags and P2P timing never reach the simulation; only the
host server's confirmed inputs do (§11.5). `check_rules` rule 13-a forbids sim-side includes of
`Online\`; rule 13-d confines EOS names to `Online\Eos\` and `build\Common.props`.

**Verification.** `Editor.exe --selftest` runs the Online suite (join-code alphabet, fragment round trips
and loss, a local lobby with data both ways in one process). Two Runtime processes on the `local`
backend record `.rep` files that match tick for tick over their overlap and replay headlessly.

**Known limits.** The EOS implementation compiles against SDK v1.19.2.1 but has not been tested against the service yet. No host
migration: when the host leaves, the session ends. Returning to single player after a session needs a
restart. The editor has no lobby. Keys typed into the lobby window also reach the game.

---

## 12. Milestones

### 12.1 The original plan (M0-M7)

Kept verbatim, because the completion criteria it set are still the ones the project is held to.

| M | Scope | Completion Criteria |
|---|---|---|
| M0 | Foundation | Window creation, DirectX 11 initialization, main loop, logging, and ImGui rendering |
| M1 | ECS + object model | GameObject API, Transform hierarchy, and rendering from a triangle through to meshes |
| M2 | Editor foundation | Hierarchy / reflection-driven Inspector / Console |
| M3 | Hot Reloading I | Shader, asset, and scene-data reloading |
| M4 | Hot Reloading II | GameLogic.dll reloading, including state preservation |
| M5 | Particles | CPU implementation → GPU implementation → GUI switching + comparison mode |
| M6 | Consistency verification | Replay consistency tests running in CI and static enforcement of coding rules |
| M7 | Finalization | Demo scene, Profiler, documentation, and video recording |

The order was intentional: implementing the reload foundation in M3 first accelerated subsequent particle development through dogfooding.

### 12.2 What was actually built (M0-M99)

**2026-07-19 → 2026-11-05, over 600 commits.** The primary source is `git log`; the prefix on each
commit subject names the milestone. Grouped by system rather than by number, because the numbers
interleave — several tracks ran in parallel and a few milestones were revisited weeks later.

| Group | Milestones | Delivered |
|---|---|---|
| Foundation, ECS, editor shell | M0-M2, M8-M11 | Win32 / DX11 / fixed tick / ImGui; GameObject over an archetype ECS; Hierarchy, reflection-driven Inspector, Console, Scene View, Play; `fileId` identity, Undo/Redo, multi-selection, sibling order; ImGuizmo gizmos, click picking, camera control; editor overlays; Asset Browser |
| Hot reloading | M3, M4 | Shaders (include dependency graph, last-good kept on failure), textures, models, scene JSON by `fileId` diff; **GameLogic.dll with script state preserved** (ADR-002 / ADR-003) |
| Rendering core | M6.5, M12, M16, M17, M38, M43, M44, M53 | Deferred + Forward switchable at runtime (ADR-007); Profiler; frustum culling and HDR / post-process; shadows, PBR, `.mat.json`, normal maps; linear pipeline (sRGB decode, OETF); height fog and sun inscattering; colour grading LUT; material live preview |
| Rendering roadmap | M54-M58 | Local-light shadow atlas; TAA and screen-space velocity; decals; hierarchical Z-buffer; SSR; reflection probe capture and local probes; froxel volumetric fog; terrain assets, cook, LOD and collision |
| Ray tracing | M46, M67 | Hybrid path tracing on `cs_5_0` with a hand-written BVH — diffuse GI, directional shadows, specular reflections, SVGF denoise (ADR-009); ReSTIR reflections and `ReflectionClass` (ADR-016), default off |
| Particles and VFX | M5, M29, M32, M42, M61, M63 | CPU (SoA + SIMD) and GPU (compute) back ends with runtime switch and side-by-side comparison; Sprite / Trail / TextMesh; Skybox, Fog, per-camera post-process; bursts, gradients, flipbooks, `EffectComponent` lifecycle; scene depth SRV, soft particles, GPU bitonic sort, distortion; A-group and B-group expansions (rotation, lighting) |
| Animation and skinning | M14, M18, M22, M89 | Animation clips, keyframe tracks and the Animation window; skeletal animation with GPU skinning (128-bone palette, glTF and FBX); Animator Controller with a node graph; skeletal poses as a pure-function pose program (ADR-027) — controller states drive skeletal clips by name (`.controller.json` v2 `"skel"`) on every `SkinnedMesh` in the subtree, demo `--anim-demo`; typed parameters (M89c): 16 slots declared as `int` / `float` / `bool` / `trigger` (float stored as its bit pattern, a trigger is reset when a transition that tests it is taken), ABI v28 setters by name; 1D blend trees (M89d, `"skel":{"blend1d":{"param":i,"children":[{"clip","threshold"}]}}`): the two children around the parameter value are mixed linearly with Q16 weights summing to exactly 65536, and all children share one `uint32` phase per state (`statePhase` / `transitionToPhase`, one cycle = 2^32, advanced by `speed·2^48 / Σ(wQ·L)`) so clips of different lengths stay in step; `hasExitTime` on a blend state fires on the tick its phase completes a cycle; 2D blend trees (M89e, `"skel":{"blend2d":{"paramX":i,"paramY":j,"children":[{"clip","x","y"}]}}`): Freeform Cartesian gradient-band weights from the two parameter values, cut to the 4 most influential children and quantised the same way (a child at the same position as an earlier one is ignored; a non-finite x or y gives child 0); render interpolation (M89f): each pose-program layer also carries `prevTimeQ` / `stepQ` and the renderer samples it at `prevTimeQ + stepQ * interpAlpha` (alpha = 1, as in deterministic captures, editing and record/verify, is exactly the tick's pose; weights, the legacy path, part follow and ragdoll are not interpolated); animation events (M89h, `"clipEvents":{"Walk":[{"tick","name","minWeight","value","int"}]}`, kind `script`): an event fires on the tick whose clock passes its position — `(old, new]` forward, `[new, old)` in reverse, `[0, new]` on the tick a state is entered (`stateEntered`, snapshot v44), once per loop with the clip end equal to its start, at most once per tick, the non-loop end once; blend trees judge only the heaviest child by phase, transitions fire both states (from, then to) gated by `minWeight` against the layer weight, a zero-weight layer never fires; `kind` (M89i, default `script`) picks the receiver: `script` events are sent as self-addressed BT events (`BtEventCount` / `BtGetEvent` / blackboard `eventName`, delivered next tick, `vec` = the fire position); `sound` (`"sound"`, `"volume"`, `"pitch"`) plays at the position on the script audio output lane without reserving a handle; `effect` (`"prefab"`) is spawned at the position by the tick-end effect spawn; `noise` (`"loudness"`, `"range"`) calls `PerceptionReportNoise` with the controller entity as instigator; the position is `jointGlobal × WorldMatrix` of the main `SkinnedMesh` for an optional `"joint"` (pose of this tick, WorldMatrix of the previous tick), otherwise the controller entity's position; root motion (M89j, snapshot v45): every tick the controller measures the horizontal motion of the main `SkinnedMesh` model's root joint (first joint without a parent) over the same layers, clocks and weights as the pose program (a loop wrap adds whole cycles), turns it into world space through the main mesh's `LocalTransform` chain and writes `rootMotionVelocity` (m/s, y = 0); with `applyRootMotion` it moves the entity — nothing while a `NavMeshAgent` has `updatePosition` on, else a non-kinematic `Rigidbody`'s horizontal velocity, else `CharacterController.moveInput`, else `LocalTransform.position` (in parent space) — and every driven mesh removes the root's horizontal offset from the clip start from its pose (`poseRootJoint` / `poseRootUp`, up found per mesh from the conjugate of its chain rotation, so Z-up models work); root yaw (M89k, snapshot v46): over the same layers the controller also measures the change of the root's twist about the up axis since the clip start (swing-twist, sqrt and arithmetic only), writes it as a world-Y quaternion to `rootMotionDeltaRotation` every tick and, with `applyRootMotion` unless a `NavMeshAgent` has `updateRotation` on, multiplies it into `LocalTransform.rotation`, removes the twist from the pose (`poseRootYaw`) and expresses the translation in the entity's current facing (the clip-frame motion is turned back by the yaw already applied, so a turning walk is not rotated twice); two-bone IK (M89l, TypeId 80 `TwoBoneIK`, snapshot v47): up to 4 chains on the `SkinnedMesh` entity, each naming its end joint (the middle is its parent, the root the middle's parent) with `mode` (0 off / 1 position / 2 position + rotation), a target entity (its local point `targetPosition` and rotation × `targetRotation`; without one these are world values), `poleHint` in the entity's local space ((0, 0, 0) keeps the current bend plane) and `weight`; `TwoBoneIkSystem` runs after `SkinningSystem` and before `PartFollowSystem`, resolves the goals through the `LocalTransform` chains (not the previous tick's WorldMatrix) into the mesh's space and writes `SkinnedMesh.poseIk` (none while a ragdoll is active); `SampleSkinnedLocals` solves the chains last on any path (`SolveTwoBoneIk`: lengths kept, out-of-reach targets stretch straight, rotations built from shortest arcs with the half-angle formula, no acos / atan2), so rendering and bone-following parts share the IK pose; the editor's Animation Preview window (M89n) copies the selected character's skinned meshes into its own scene and shows a named skeletal clip or a controller state (blend parameters from in-window sliders) at any tick with play / scrub / ±1 tick, bone overlay and event markers (`--anim-preview NAME --anim-preview-tick N` opens it for screenshots); foot placement (M89m, snapshot v48): a chain with `mode` 3 (ground) probes straight down for ground within ± `groundProbe` of the mesh entity's base height (`RaycastWorld` against collider WorldMatrix, skipping the character's own ancestors and descendants, layers `groundLayerMask`), moves the ankle by the ground height while keeping its animated lift, and lowers `pelvisJoint` (empty: first parentless joint) by the lowest step below the base, capped at `pelvisMaxDrop` (`SkinnedMesh.poseIkPelvisJoint` / `poseIkPelvisOffset`, applied before the chains); ankle alignment (M89q, snapshot v81): a placed foot also gets its ankle rotation = the animation-only ankle rotation tilted so that its up follows the ground — pitch from the height difference between the ray under the ankle and a second ray under the toe (the ankle's lowest-index child joint), roll from the normal under the ankle, normal only when the toe ray is unusable, no alignment on faces without an upward normal — capped at `footMaxTilt` (a slope, rise over run; default 1 = 45 degrees, 0 or less = off) and written to `poseIk[].useRotation` / `rotation`; no state carries over between ticks; editor auto setup (Editor layer only, `TwoBoneIkAutoSetup`): adding `TwoBoneIK` from the Inspector, or its "Auto Setup" button, fills empty chains from joint names (prefix up to `:` / `|` dropped, words split on separators, case changes and digits; exactly one of hand / wrist or foot / ankle and one of l / left or r / right; finger, toe, IK-helper and end words excluded; parent and grandparent required; the shallowest candidate wins) — chains 2 / 3 = feet in mode 3 with weight 1, chains 0 / 1 = hands in mode 1 with weight 0 and a new direct child `IK Target Hand L / R` on the wrist's bind pose as the target; chains that already name a joint, and joints already used by another chain, are left alone; joints without such words are not guessed; the whole add is one Undo; the Inspector picks end / pelvis joints from the skeleton and `mode` from a named combo |
| Assets and prefabs | M13, M23, M24, M30, M36, M39-M41, M48-M50 | Prefabs; asset database with `.meta` GUIDs and async loading; BCn / DDS cook and ufbx FBX import; GUID key resolution that survives renames; collision layers and masks; component copy / paste / reset; static mesh colliders with a BVH; **compose assets (`.actor.json`, prefab 2.0)** with parts, sockets and structural overrides (ADR-011 / ADR-012) |
| Scripting, ABI and input | M19, M21, M31, M34, M35, M37, M47, M64, M70 | Gamepad, XAudio2 and `LoadScene`; in-game UI; script drag-and-drop attach; Japanese in-game text with a dynamic glyph cache; `fillAmount`, 9-slice, focus navigation; ABI bundles; editor localisation (ADR-010); raw mouse look and cursor lock, `Active` propagating down the hierarchy; a **resolution-independent UI canvas** with engine-owned hit testing and focus (§6.11 / §6.12), lossless scene loading (§8.3), and Inspector metadata plus world-space and rotation getters for script fields (§5.2) |
| Audio | M45 | Decode, voice pool, bus graph with dB faders and mute / solo, reverb presets, streaming music, a procedural synth window |
| Physics | M20, M28, M59, M60, M60′, M80 | Rigid bodies and raycasts; capsules and OBBs; an accumulated-impulse substepping solver with aerodynamics, buoyancy, gyroscopic terms, friction, material assets, sleep and islands, CCD and terrain height fields; joints, motors, breakage, compound and convex colliders, ragdolls, vehicles; an XPBD lane for deformables (rope); **Chaos-Destruction-style pre-baked fracture** (§10.8): Voronoi splitting, root-proxy rendering, adhesion breaking, six after-break behaviours and ABI v22's `ApplyFractureDamage`/`onBreak` (ADR-021) |
| Acoustics | M65, M68 | Integer chamfer wavefront propagation in which **one field serves four roles** — the glow volume that draws the world, enemy hearing with direction of arrival, navigation drawn from the same weights, and the player's ears (ADR-017); occlusion and diffraction shaping, room reverb interpolation, waves that are actually audible |
| Determinism and verification | M6, M51, M52 | Replay hashing across Debug / Release plus static rule checks; sim indices, game flow, pause and time scale, save / load, staged packaging; field-level hash diffing, a `git bisect` wrapper, time travel, crash bundles that replay, **two-player P2P rollback netcode** (ADR-013); CI and pixel regression (ADR-014); **headless dedicated server** with late join, reconnect, `.rep` v9 and ABI v23 lane state, hosted locally or on GameLift Anywhere (M81, §11.5, ADR-022) |
| Project system and source control | M26, M27, M33, M66 | `--project` and the project manager; editor theme and Japanese fonts; **Git for the project repository from inside the editor**, backed by an in-process Rust cdylib behind six C entry points (§14, ADR-015) |
| Infrastructure | M25 | Job system (`ParallelFor` / `ParallelRanges`), used by the transform hierarchy and frustum culling |
| Branch debugging | M72, M73 | Time-travel branches kept as lanes instead of discarded futures, ghosts of the branched future in the Scene View, input overrides, divergence drill-down to the first split tick (ADR-018); pause, seek and the reworked Timeline |
| Asset identity | M74 | Sub-asset ids keyed by the `.meta` GUID so two clones at different paths resolve each other's models, plus the migration command for old ids (ADR-019) |
| In-game UI (uGUI-style) | M75a-g | `RectTransform` split from `UIElement`; input recorded in game-surface pixels with a text queue; Canvas and three Canvas Scaler modes; font metric table assets so the sim measures text; Layout Group / LayoutElement / ContentSizeFitter; Selectable, Toggle, ToggleGroup, Slider; ScrollRect, Scrollbar, Dropdown. InputField and the Rect Tool are still open (§12.3) |
| Modal impact sound | M76 | Deep-Modal: a modal synthesiser, a 32³ voxeliser, dataset generation and training tools, a `.dmnet` CPU inference backend, and the `ModalSound` component that turns collisions into synthesised impacts (ADR-020) |
| Sky, water, project shaders | M77-M79 | Panorama skybox and IBL bake from 2D textures; Gerstner-wave water whose formula buoyancy shares; project post and compute effects with a Properties DSL and `.fxstack.json`; project surface shaders on both Forward and Deferred |
| AI | M82-M85 | Recast-based NavMesh with bake, pathfinding, TileCache and Crowd held bit-identical (ADR-023); `AIPerception` sight and hearing (ADR-024); Agent Types, Surface grouping, filters and auto-generated links; **behaviour trees** with `.bt` / `.bb` assets, decorators, aborts, C# tasks and a node editor (ADR-025). ABI v24 → v27 = 158 slots |
| Render optimization | M90 | Measurement first (per-view `RenderStats`, GPU timers, the `render_bench` scenes and `--render-stats-dump`); opt-in **mesh LOD** generated by meshoptimizer into the cooked blob (`kCookVersion` 6); two-phase **GPU occlusion culling** with a per-view max-Z pyramid for Deferred and Forward, default on and saved in `project_settings.json`; per-cascade shadow culling that keeps off-screen casters' shadows, and a conservative skinned AABB; render-side parallelism, a view-shared palette cache and distant-animation throttling (URO); parallel CPU particles / Perception / PartFollow / TwoBoneIk proven by replay_verify's jobs A/B (§5.4, §6.14, ADR-028 / ADR-029) |
| Compute.ForEach | M91 | One `*.kernel.hlsl` source run on the GPU, as a C++ CPU function and as a C# CPU function behind a checked HLSL subset (KL001–KL028); State buffers always on the CPU and in snapshot / hash (SimSnapshot v50), Fx buffers GPU-first with delayed readback; source-hash version check, `COMPUTE_KERNELS` / `[ComputeKernels]` declarations, a Compute section in the script inspector, compute A/B in `replay_verify` (§10.12, ABI v29, ADR-030) |
| 2D lane (side-scrolling) | M94 | Plane-constrained 3D solver as the 2D physics (`plane2D` invariant bit-exact, one-way platforms, a 2D CharacterController mode, polygon / edge shapes, Effector2D, GridAgent2D A*); integer-sorted `Sprite2D` with sorting layers, groups, masks, Sliced / Tiled, sprite-sheet animation as a controller state; tilemaps with rule / animated / breakable tiles whose edits are a sparse sim-state table; Light2D with shadows and normal maps, Line2D, SpriteShape2D, sprite surface shaders, Parallax2D; PixelPerfectCamera2D and Camera2DFollow; Sprite / Tile Palette editors and a 2D Scene View; ABI v31 = 188, SimSnapshot v65, TypeId 81-93, `--2d-demo` with goldens `2d` / `2d_lights` and the `2d` replay job (§6.15, §10.5, §10.9, §10.13, ADR-033) |
| Game feel | M94 (game feel line, GitHub side, merged 2026-11-05) | Hit-stop and timed slow motion on the tick gate, a `FeelState` table of played feels (copies of `MyeFeelDesc`) whose camera shake / kick / FOV, decaying rumble and screen pulse are pure functions of state and interpolation, `.feel.json` presets edited live with curve editing and Undo, `FeelTrigger` (TypeId 81) and `SpringFollow` (TypeId 82), input buffering and stick response curves in `actions.json`, Feel Monitor, `--feel-demo` and the replay job `feel`; content-gated hashing keeps other scenes' hash streams unchanged (§10.15, **ABI v31**, 175 → 181 slots, SimSnapshot v51, ADR-035) |
| Action combat foundations | M95 | Hit stop (`pauseTicks`), part overlap / sphere sweep queries, interruptible controller transitions, CC-vs-CC push-out with contact reports, vertical root motion, event times in seconds / frames; ABI v32 = 193, SimSnapshot v66-v68, controller v3, ADR-034 (§10.14). Plus the three-layer selftest (`MYE_SELFTEST_ONLY`, `--selftest-list`, `--selftest-full`; §11.3) |
| Disturbance field | M96 | A sim-owned grid field (2D ground layer or 3D volume, up to 4) with flow / density / trail / ripple channels, driven by `DisturbanceSourceComponent`, queued impulses (`FieldAddImpulse`, the animation event `disturb`) and uniform wind, solved as a stable-fluids reduction (semi-Lagrangian advection, fixed-iteration Jacobi projection, keep-rate decay, no CRT transcendentals: check_rules rule 18), row-parallel with jobs A/B proof, optionally following a target or the terrain relief. Read by ray-marched ground fog (also in Forward without a skybox), froxel volume fog, grass, water ripples, CPU / GPU particles and terrain trails, and by scripts through `FieldSample`; content-gated hashing keeps other scenes' hash streams unchanged (§10.16, **ABI v35**, 200 -> 202 slots, SimSnapshot v76, TypeId 96 / 97, ADR-036) |
| Distribution and updates | M98 | GitHub Releases published from a version tag (`release.yml`), `MyEngineLauncher.exe` that installs versions side by side under `%LOCALAPPDATA%\MyEngine\Engine\` with SHA-256 and zip-slip checks and updates itself, the editor's daily update check / Help menu / About handing over to the launcher, the Möbius app icon; first public version **0.86**, then **0.86.1** (downloads marked and scanned through the Attachment Manager, no automatic self-copy, the launcher no longer inside the zip), then **0.87.1** (the install folder is chosen at each install), then **0.88.3** (the integrated terminal, M106) (§10.17, ABI / SimSnapshot unchanged, ADR-037) |
| Culling | M99 | The existing frustum and GPU occlusion culling became four independent project settings (frustum / occlusion / distance / screen size) with CLI overrides, and frustum on/off is a pixel-identical A/B (`tools\cull_verify.bat`); **distance culling** (per object through the new `RenderCulling` component, per tag, project default; the smallest positive value wins) and **screen-size culling** (LOD's screen-height formula, 10% hysteresis, default off) for meshes, shadows included; frustum tests on GPU particles (analytic bound from the descriptor), trails, billboards, decals and Sprite2D / Line2D / SpriteShape2D; off-screen casters in the local-light shadow atlas; a frozen culling camera and per-reason debug boxes with per-reason counts; a measured decision not to build a BVH (frustum test 0.477 ms of 12.7 ms at 58k objects). ABI unchanged at v35, TypeId 100, SimSnapshot v82, ADR-038 (§6.14) |
| Look window | M109 | Window > Look: a trial copy of the camera's look (built-in post, project / standard post, surface overrides) drawn in Game View, **Apply** as one Undo entry, **Save** with the scene, split-screen **comparison** in Game View, an opt-in "Show Look" in Scene View; `.fxstack.json` v2 with `surface` rows (derived materials, whole scene / tag / render group), `RenderGroupComponent` (TypeId 102, NoHash, SimSnapshot stays v82), per-object post effects through a Custom-Depth-style group mask, `MyEnginePostFrame` with `gTime` / depth constants, surface shaders on skinned meshes, and 21 standard shaders (§6.16, ADR-043; ABI unchanged) |
| In-game UI editing, text and events | M111 | The Scene View shows the UI as a board (1 canvas unit = 1 world unit, aspect follows the Game View) with click selection, a **Rect Tool**, anchor triangles, anchor presets that keep the rect (Shift / Alt), Set Native Size, navigation arrows and Game View resolution presets; **font assets** (`.ttf` / `.ttc`) with `UITextStyle` (SDF, outline, shadow, bold, spacing, Auto Size, Overflow, rich text) over **one layout function shared by the simulation and the renderer**; **InputField** (keyboard, mouse selection, clipboard, multi-line, IME) with paste through the character queue into the `.rep` and copy / IME kept outside the simulation; **UIEvents** wired in the Inspector and delivered as script messages (`UI_MESSAGES`). TypeId 103 / 104 / 105, SimSnapshot stays v82, ABI v38 = 212 (§6.17, §9.5, ADR-044, version 0.95.4) |
| Hardening, documentation and dogfooding close-out | M93 (maintenance line a-g, GitHub side, merged 2026-11-05) | (a) the C# host compares the API table's `version` with the mirror's `kExpectedApiVersion` at `Bootstrap.Initialize` and refuses a stale `MyeScripting.dll` (rule 11-e); (b) §6.3's rendering boundary rewritten to match the implementation and frozen by rule 16 (26-file allow list, a ratchet); (c) the review ledger `docs/rev/oversights.md` §8 with the status of all 55 fix requirements, plus the small fixes (`AdjustWindowRectExForDpi` / `WM_DPICHANGED`, NaN-safe `Clamp01` / histogram bins / modal damping, cascade-split and exposure-speed guards); (d) README / AGENTS / feature guide refreshed, 100+ machine-specific absolute paths removed from docs, rule 17 warns if they return; (e) the last five dogfooding findings: `--debug-draw-log`, `builtin://wheel`, the missing-`PhysicsEnvironment` warning, `SendScriptMessage` / `onMessage` (**ABI v33**, 193 → 194 slots after the merge; the CharacterController contact events of this line were dropped in favour of M95's opt-in `reportContacts`); (f) document-level Undo for the Animator Controller, Animation Preview and Audio Mixer windows (`UndoDocOp`, `DocUndoRecorder`); (g) the three largest sources split into per-responsibility translation units by pure code motion — `DemoContent.cpp` → `DemoContent{Render,Animation,Flow,Physics,Vfx,Audio,Ui,Ai,Compute}.cpp`, `PhysicsSystem.cpp` → `PhysicsCharacters.cpp` / `PhysicsMaterials.cpp` / `PhysicsBodyOps.cpp` (+ `PhysicsSystemInternal.h`, `RaycastWorld` into `PhysicsQueries.cpp`), `InspectorWindow.cpp` → `InspectorWindowAssets.cpp` / `InspectorWindowNav.cpp` (the physics and inspector splits were redone on the merged code) |

**A note on the numbering.** M17-M25 and M30-M31 have no commits of their own: they were finished
before the repository was brought up to date and landed in two bundle commits (`M16-M25` and
`M29-M32`) whose bodies list them individually. **M61 and M62 are overloaded** — the physics
roadmap in `plans/` reserved them for fracture and for thermal / fluid work, but the numbers were
later spent on the particle A-group expansion. Nothing named M61 or M62 in this repository refers
to the physics roadmap.

### 12.3 Paused and unstarted

| Item | State |
|---|---|
| M60′ e-n (XPBD deformables) | **Paused.** a-d shipped (backend, solver core, rope, two-way attachment). The remaining ten sub-milestones — particle/world collision, cloth, soft bodies, plasticity, showcase — are unstarted, and rope still has no replay or screenshot coverage |
| M61 / M62 (physics roadmap) | **Partially superseded.** The old roadmap reserved these numbers for fracture and for thermal / fluid / optical / electrical, but both numbers were later spent on the particle A-group expansion (see the numbering note above). Fracture itself shipped under its own number, M80 (§10.8); thermal / fluid / optical / electrical are still unstarted |
| M75h-j (in-game UI) | **Superseded by M111.** The InputField (with its ABI bump), the Rect Tool and the spec sections shipped there; the remaining ABI Get/Set slots for Toggle / Slider / Dropdown (plan section G) are not built. Plan: `plans\m75-ugui.md` |
| M86 (Smart Objects) | **Unstarted, designed.** `SmartObjectComponent` with slots, a reservation table in the snapshot and hash, four behaviour-tree nodes, one ABI bump. Plan: `plans\ai-roadmap-m83-m86.md` |
| Engine MCP server (M87) | **Unstarted, design settled.** Engine index dump, a stdio JSON-RPC server with search / describe, structured verify jobs, notes. Plan: `plans\エンジンMCPサーバ.md` |
| Sequencer | **Unstarted.** A tick-based sequencer. (Blend trees, two-bone IK, root motion and animation events shipped as M89; mesh LOD and GPU occlusion culling as M90.) No plan file yet |
| Numbering | ABI version, component TypeId and ADR numbers are **taken from the current tail when a milestone starts** (after M111: ABI v38 = 212, TypeId 105, SimSnapshot v82, ADR-044; after M109: ABI v37, TypeId 102, SimSnapshot v82, ADR-043; after M99: ABI v35 = 202, TypeId 100, SimSnapshot v82, ADR-038; after M96: ABI v35 = 202, TypeId 97, SimSnapshot v76, ADR-036; before it, after the 2026-11-05 merges: ABI v34 = 200, TypeId 95, SimSnapshot v69, ADR-035). Plan files that name a specific future number are stale on that point |
| Dogfooding backlog | **Closed.** All 20 findings in [`docs/dogfooding.md`](docs/dogfooding.md) are settled: `--debug-draw-log` (11), `builtin://wheel` (13), the missing-`PhysicsEnvironment` warning (19) and `SendScriptMessage` / `onMessage` (20, ABI v33) shipped in M93e; CharacterController contacts (17) shipped in M95 (`reportContacts` / `collideCharacters`, ADR-034) |

---

## 13. Architecture Decision Records (ADR)

Record major design decisions so they can be clearly discussed during interviews.

| # | Decision | Rationale / Trade-off |
|---|---|---|
| ADR-1 | Adopt a hybrid ECS | Combines Unity-compatible usability with ECS performance. Resolves API usability issues encountered with the pure ECS used in the previous project. Trade-off: implementation cost of maintaining a dual structure |
| ADR-2 | Restrict hot reloading to GameLogic.dll | Significantly reduces complexity compared with making the entire engine a DLL. Trade-off: engine-side changes still require rebuilding |
| ADR-3 | Store script state on the engine side | Eliminates the need to back up state during DLL reloads. Trade-off: fields must be registered for reflection |
| ADR-4 | Guarantee consistency through rules and automated testing | Rules alone cannot prevent human error. Replay hash comparison provides mechanical verification |
| ADR-5 | Add further entries as decisions are made | |

The full records live in [`docs/adr/`](docs/adr/), one file per decision:
ADR-001 hybrid ECS / ADR-002 DLL-only hot reload / ADR-003 engine-side script state /
ADR-004 replay consistency / ADR-005 fixed tick, per-tick structural changes /
ADR-006 build system / ADR-007 dual render path / ADR-008 particle determinism /
ADR-009 hybrid path tracing (§6.4) / ADR-010 editor localization (§9.1) /
**ADR-011 compose assets (`.actor.json` = prefab 2.0)** (§10) /
ADR-012 structural prefab overrides / **ADR-013 predictive rollback netcode** (§11.4) /
**ADR-014 CI and pixel regression** (§11) /
**ADR-015 in-process Rust collab service (`MyeCollab.dll`)** (§14) /
**ADR-016 ReSTIR reflections and `ReflectionClass`** (§6.4) /
**ADR-017 acoustic propagation driving real audio** (§10.6) /
ADR-018 time-travel branches (what-if replay) / ADR-019 GUID-keyed model sub-asset keys /
ADR-020 Deep-Modal impact synthesis (§10.7) /
**ADR-021 pre-baked destructible fracture** (§10.8) /
**ADR-022 dedicated server (input-confirming) and hosting abstraction** (§11.5) /
**ADR-023 NavMesh (Recast Navigation) and determinism** (§10.9) /
**ADR-024 AI perception: state in components** (§10.10) /
**ADR-025 behavior tree: execution state in a system table** (§10.11) /
**ADR-026 in-process GPU device-loss recovery** (§6.13) /
ADR-027 skeletal pose program (M89) /
**ADR-028 simulation parallelism: output-dimension splits proven by jobs A/B** (§5.4) /
**ADR-029 render optimization: opt-in mesh LOD, two-phase occlusion culling, render-side URO** (§6.14) /
**ADR-030 Compute.ForEach: one kernel source, State on the CPU, Fx GPU-first** (§10.12) /
**ADR-033 the 2D lane: plane-constrained 3D solver, integer sort keys, assets plus a sparse sim-state diff** (§6.15, §10.13) /
**ADR-034 CCs exchange no momentum: priority push-out from the start-of-tick pose plus contact reports** (§10.14).
**ADR-035 game feel: store what was played, derive what is shown** (§10.15; written as ADR-031 on the GitHub side) /
**ADR-036 disturbance field: the simulation owns the field, fog / grass / water / particles / trails only read it** (§10.16) /
**ADR-037 distribution and updates: versioned zips on GitHub Releases, only the launcher swaps installs** (§10.17) /
**ADR-038 culling: four independent switches, distance and screen-size culling, a frustum test on every draw path, no BVH** (§6.14) /
**ADR-043 look window: fxstack v2 is the camera's look, surface overrides are derived materials, per-object post effects use a Custom-Depth-style group mask, Apply is one Undo entry** (§6.16) /
**ADR-044 uGUI editing, text and events: the Scene View shows the UI as a board, one shared text layout for simulation and renderer, UI events are script messages, clipboard and IME stay outside the simulation** (§6.17, §9.5).

---

## 14. Source Control (M66)

Git for the **project** repository from inside the editor: review the working tree, stage,
commit, fetch / pull / push, list / create / switch branches, and resolve a merge conflict
without closing the editor. The engine repository is deliberately not covered — it has no
project manifest, cannot be opened with `--project`, and is edited with an ordinary git client.

The feature is shaped by one moment: **a `pull` or a `checkout` rewrites files under a running
editor**. Everything below is arranged around it. A write operation is refused unless every open
document is saved, the set of files that actually changed decides whether the editor reloads them
in place, reopens the scene, or restarts itself, and the file watcher is held in a batch for the
duration so that a half-applied tree is never hot-reloaded.

**None of it touches the simulation.** The whole feature lives in the Editor layer, and Rule 12
(§11.2) forbids `Engine` / `Runtime` / `GameLogic` / `Shared` from including
`Editor/SourceControl/`. `replay_verify.bat` stays green unchanged across the entire milestone;
that is the claim, and the include check is what keeps it honest — a dependency pointing the
wrong way would only diverge *when someone clicks a git button*, which no replay can reproduce.

### 14.1 An in-process Rust cdylib behind six C entry points

```
Editor.exe (Editor layer only)
  EditorApp
   ├ CollabClient   … LoadLibraryW(<exeDir>\MyeCollab.dll) + GetProcAddress x6.
   │                  Drains mye_collab_poll to NULL every frame and routes replies (id)
   │                  and notifications (event). No thread on the C++ side
   ├ SourceControlState / GitTransaction / SourceControlWindow / ScmHint / PairRule
          │ C ABI: one UTF-8 JSON string in each direction. No per-op slot
          ▼
MyeCollab.dll (Rust cdylib, tools\collab\) … one worker thread (serialised git + fetch timer)
          │                                   + one notify watcher thread. Returns no UI strings
          ▼
   git.exe (2.11+, CREATE_NO_WINDOW, stdin NUL, LC_ALL=C, core.quotepath=false, --no-pager)
```

```c
uint32_t mye_collab_proto_version(void);
void*    mye_collab_create(const char* rootUtf8);        // NULL = failure
void     mye_collab_request(void* h, const char* json);  // asynchronous
char*    mye_collab_poll(void* h);                       // one reply or event, NULL when idle
void     mye_collab_free(char* s);
void     mye_collab_destroy(void* h);
```

- Messages are `{id,op,args}` → `{id,ok,result|error}`, plus unsolicited `{event,...}`. Paths are
  toplevel-relative with `/` separators; the C++ side runs them through `Utf8ToWide` →
  absolute → `NormalizePathKey`.
- **Six functions is the whole ABI.** `src/Shared/EngineAPI.h` ⇄ `Interop.cs` is a positional
  mirror with no runtime version check, and Rule 11 is its only guard rail; adding a second
  structure of that kind would double the amount of mechanical checking the project has to
  maintain. With JSON, a new operation is one string and the ABI stays frozen.
- The version is compared instead of trusted: `PROTO_VERSION` (`tools\collab\src\protocol.rs`) and
  `kCollabProtoVersion` (`src\Editor\SourceControl\CollabProtocol.h`) are matched by Rule 9's
  `$constGroups`, because the DLL and the executable are built and shipped separately — a mismatch
  would otherwise present as "it starts, only the shape of the replies is different".
  **Bump on**: a change to the six C functions, a removed / renamed / re-meaning-ed JSON field, a
  removed or renamed `error.code` or event name. **Do not bump on**: added fields (the C++ side
  reads with `value(key, default)`) or added operations (an unknown op answers `bad_request`).
- Rust panics are contained, not avoided: every export and the worker are wrapped in
  `catch_unwind`, a panic emits `{event:"service_error", code:"internal_panic"}` once and marks
  the handle dead (later requests answer `service_dead`). The profile keeps `panic = "unwind"` —
  switching to `abort` would silently delete the containment.
- **Shutdown calls `destroy` and never `FreeLibrary`.** `notify` 8.2.0's
  `ReadDirectoryChangesWatcher::drop` signals its thread but does not join it, so unmapping the
  module lets that thread run freed code (0xC0000005, reproduced 1–2 times in 6 runs; 0 in 12 after
  removing the call). Shutdown only happens just before process exit, so nothing is lost.
  The same reasoning is a standing rule for the crate: **do not add a thread that cannot be joined.**
  The periodic fetch is a timer inside the existing worker for exactly this reason.
- Build: `cargo build --release` once, copied to **both** `bin\x64\Debug\` and `bin\x64\Release\`
  (`tools\build_collab.bat`); the Rust side has no notion of configuration. rustup (stable) is a
  developer prerequisite. Without the DLL the editor is unharmed and the window reports
  `NoService` — the same degradation as a missing `MyeScripting.dll`. `MyeCollab.dll` is not
  hot-reloadable and cannot be overwritten while the editor runs.
- **First-run auto-build (M66m).** If the editor starts and finds `NoService` because the DLL is
  simply missing, it silently spawns `tools\build_collab.bat` in the background
  (`AssetOps::StartCollabBuild`, same non-blocking pattern as the GameLogic script build) —
  *only* when cargo is resolvable (PATH or the rustup default install path); otherwise it does
  nothing, matching the existing "no rustup, no noise" degradation. On success the DLL is
  reloaded in place (`SourceControlSession::RetryAfterBuild`) and the window becomes usable
  without a restart; a genuine build failure (cargo present, compile broke) is logged but not
  toasted — this is an opportunistic background attempt, not a user-initiated action.

### 14.2 Operations, events and errors (frozen for v1)

| Kind | Timeout | Operations |
|---|---|---|
| Handshake | 5 s | `hello` (git version + settings; the proto version is checked before it, through the export) |
| Read | 30 s | `repo_check` `status` `log` `diff` `diff_names` `branches` `conflicts` `remote_state` `identity_check` `hint_changed` |
| Write | **none** | `stage` `unstage` `commit` `revert` `branch_create` `checkout` `fetch` `pull` `push` `resolve` `merge_abort` `continue` |

A write is never abandoned: git keeps running after a timeout, so reporting "gave up" and then
having the index change anyway is the worst outcome available. Unknown operations classify as
writes for the same reason. Events are `status_changed` / `remote_changed` / `repo_changed` /
`service_error`.

Every write replies with the post-operation `status` and updates the service's `last_head`;
forgetting the latter makes your own commit raise the "HEAD moved outside the editor" toast.
Tree-changing writes (`checkout` / `pull` / `merge_abort` / `continue`) additionally carry the
change set (`names`) **in the same reply** — asking for it in a second round trip lets a
watcher-driven `status` slip in between and produces "it switched, but what changed is unknown".

`error.code` (v1): `not_repo` `toplevel_mismatch` `git_missing` `git_too_old` `identity_missing`
`local_changes_overwritten` `locked_index` `locked_file` `auth_failed` `non_fast_forward`
`conflict` `merge_in_progress` `nothing_to_commit` `network` `internal_panic` `service_dead`
`bad_request` `git_failed` (unclassified; the stderr text rides in `detail`). The C++ side adds one
synthetic `timeout`. Codes map to `Tr()` strings; an unknown code is printed verbatim through
`Text("%s")`. Where the wording of a git message is version-dependent
(`local_changes_overwritten`, `non_fast_forward`) the service substitutes a fixed sentence and the
machine-readable `paths[]` carries the truth.

Why the window is unavailable is an enum rather than a boolean, because the user's next action
differs per case: `NoProject` (bare start) / `NoService` / `ProtoMismatch` / `NoGit` / `GitTooOld`
(< 2.11, no `status --porcelain=v2`) / `NotRepo` / `ToplevelMismatch` / `ServiceDied`.
Protocol v2 adds project-local Git setup: `NotRepo` offers initialization (default branch `main`), author settings, GCM browser sign-in and connection to an existing GitHub HTTPS repository.

### 14.3 The write transaction

A write is allowed only when **every document is saved and nothing is running**. All thirteen
blockers are collected and shown, not just the first:

| Blocker | Source |
|---|---|
| `SceneDirty` / `ActorEdit` | the active scene or a mini-scene asset edit |
| `AnimationDirty` / `ControllerDirty` / `MixerDirty` / `ProjectSettingsDirty` | the four windows that had no dirty flag before M66; each answers `HasUnsavedChanges()` by serialising what *Save* would write and comparing it with the file on disk (500 ms cache, evaluated only from the gate) |
| `Playing` / `NetActive` | play or pause mode, an active net session |
| `BuildRunning` / `ScriptBuildRunning` | the packaging pipeline, a GameLogic script build |
| `OpInFlight` / `MergeInProgress` | another write awaiting its reply; a merge or rebase left half-done |
| `ServiceUnavailable` | any of §14.2's unavailable reasons |

The transaction then runs: **predict** the change set (`diff_names(HEAD, target)`) → confirm in a
modal that names the stage → `ReloadHub::BeginBatch` → run the operation → re-classify with the
*actual* change set (the prediction is allowed to be optimistic; the real one wins) → apply.
Batching the watcher for the whole window is what stops a half-written tree from being reloaded
file by file.

| Stage | What lands in it | What the editor does |
|---|---|---|
| **A** — in place | `M` / `R` of extensions `ReloadHub` already handles (`.hlsl .hlsli .png .tga .jpg .jpeg .dds .wav .ogg .glb .gltf .fbx .mat.json .anim.json .sound.json .mixer.json .physmat.json .feel.json .actor.json .prefab.json`), plus `A` (new files), which are registered incrementally into `AssetDatabase` — a full `ScanAndSync` clears three tables and opens a window where lookups resolve to nothing. Non-active scenes, `project.mye.json`, unknown extensions and anything outside `assets\` / `src\GameLogic\Scripts\` are no-ops | `EndBatch` replays the changes in type order (texture → material → model → actor → scene) |
| **B** — reopen | the active `.scene.json`; `.cpp .h .hpp .inl` under `src\GameLogic\Scripts\` (a header-only change still leaves the DLL stale); `.cs`; `.controller.json`; `.terrain.json`; `.terrain.edit`; `assets\input\actions.json`; `assets\project_settings.json`; a **`D`** of any A-extension (deletions never reach `ReloadHub` — the watcher only enqueues MODIFIED / ADDED / RENAMED_NEW_NAME); A-changes that mix actors and scenes | invalidate the controller / terrain / input caches, then reopen through the `LoadSceneFromPath` path. `.cs` recompiles automatically, `.cpp` raises a "Rebuild Scripts" toast. Only the A subset is passed to `EndBatch` |
| **C** — restart | `assets\schemas\*`; a `.meta` whose guid changed or was renamed (compared before and after, since a prediction cannot see it); more than `kCollabMaxBatchApply` (200) changes | `EndBatch({})`, then a modal with **a single button, "Restart"**. There is no "Later" and no "Cancel": leaving the editor running with in-memory schemas that disagree with the ones on disk means the next save silently drops components it no longer knows — the exact loss stage C exists to prevent. The gate has already guaranteed every document is saved, so an immediate restart costs nothing. If `RelaunchSelfWithProject` fails (`ShellExecuteW` ≤ 32) **the modal stays open** in red; closing it would recreate "Later" |

**Pairing.** A file is staged, reverted and displayed together with its sidecars: `X` with
`X.meta`, and `x.terrain.json` with `x.terrain.edit`. Only sidecars that exist are collected. A
folder's badge and a pair's badge both come from `CombineState` = the heaviest member
(conflict > D > R > A > M > ?), so a deletion cannot hide inside a collapsed folder.
"Save and commit" is three steps in this order — **save, stage the saved document (with its
pair), commit** — because "save then commit" would commit the index as it stood *before* the save.
The commit button is disabled while `user.name` / `user.email` are unset: git happily invents
`user@MACHINE.(none)` and the fabricated identity would then live in shared history.

### 14.3.1 Project Git setup (protocol v2)

The Source Control Connection / Settings window exposes `setup_state`, `repo_init`,
`identity_save`, `github_login`, `remote_connect`, and `setup_cancel`. Editor and collab
must use protocol version 2 together; DLL C ABI slots are unchanged.

Initialization never nests a repository under another repository and never stages or
commits files. Author and selected GitHub account settings are project-local. Authentication
uses Git Credential Manager (`git credential-manager github login --browser`), not gh;
credentials remain with GCM. Account existence is distinct from repository access.

Only `https://github.com/owner/repository[.git]` is accepted for new connections. A successful
`ls-remote` is required before adding/changing origin; an explicit push URL blocks changes.
The old origin must still match the confirmed value. Connections do not fetch, merge, or push;
read access does not prove push permission. Background authentication remains noninteractive.
Browser login has a 300-second process deadline, connection checks 30 seconds. Cancellation
is delivered outside the worker FIFO and the UI stays locked until the process tree exits.
The recommended gitignore lines can be explicitly appended through the existing host hook;
existing lines are preserved. Existing SSH repositories keep the previous behavior.

### 14.4 Remote and conflicts

- `remote_state` is `{hasRemote, upstream, ahead, behind, commits[]}`; with no remote, Push is
  disabled (there is nothing else to judge by). **Pull is enabled only while `behind > 0`** —
  without a preceding fetch the prediction `HEAD..@{u}` is necessarily empty and the confirmation
  modal would be meaningless. Startup and periodic fetch (`scmAutoFetch`, `scmFetchIntervalMin`,
  default 5 min, stored per user in `.mye\editor_settings.json`) keep that condition live.
- Background fetch runs with `GIT_TERMINAL_PROMPT=0` **and** `GCM_INTERACTIVE=never`. Measured:
  the first variable alone does not stop Git Credential Manager from opening a GUI from a
  windowless grandchild process — GCM reads it only as "may I prompt on the terminal". User-driven
  fetch / pull / push deliberately omit `GCM_INTERACTIVE`, because that is the only way a first
  authentication can ever succeed. Background failures notify once per distinct `error.code`.
- A non-fast-forward pull answers `non_fast_forward` (the default is `--ff-only`) and the UI offers
  `pull{allowMerge:true}` (`--no-rebase`).
- Conflicts: `resolve{paths[], side}` takes a **list**, so a file and its `.meta` are resolved in
  one round trip. Whether *ours* / *theirs* exists is decided by the porcelain `u` record's
  **modes (m2 / m3)**, not by its XY letters — `AU` has no counterpart version and
  `checkout --theirs` fails on it; the missing side is a `git rm`. The `conflicts` operation
  returns the seven kinds from git's own documentation plus `unmerged`, and the conflicted paths
  come from porcelain records rather than from parsing git's advice text.
- A conflicted pull does **not** `EndBatch({})`: it asks `conflicts` first and applies the A-stage
  part of `merged[]` before reporting. Conflicts have two entrances — the pull reply, and a merge
  that was already in progress at startup (`status` carries `mergeInProgress` / `rebaseInProgress`
  for exactly this; without them the gate would stay open after a failed pull).
- **A conflicted scene is not valid JSON, so the editor opens it empty.** The `IsConflictedPath`
  check at the top of `SaveCurrentScene` is the only thing standing between that empty scene and
  an overwrite of the conflicted file. `continue` handles merges only; continuing a rebase started
  outside the editor answers `bad_request` (it needs `GIT_EDITOR`), while aborting accepts both.

### 14.5 Verification

| What | Covers |
|---|---|
| `cargo test` (`tools\collab`) | porcelain v2 parsing (M / A / D / R / ? / conflicted `u`), `diff_names`, request→reply, `error.code` classification, the fetch timer, panic containment |
| `tools\collab_verify.bat` | the CLI (`MyeCollabCli.exe`, NDJSON stdin → stdout) against real temporary repositories: status → stage → commit → log → branch → checkout → two clones of a bare origin (push, behind, pull) → conflict → ours → continue, compared with expected NDJSON after normalising SHAs, times and authors. **No editor, no D3D** |
| `--selftest` (`RunSourceControlSelfTest`) | transcript parsing, the DLL round trip, pairing, folder aggregation, all thirteen gate blockers, `EndBatch` ordering, the `.gitignore` template, the new `EditorSettings` keys, `canonicalRoot` persistence, and the badge colour table |
| `MYE_COLLAB_PROBE=<repo> Editor.exe --selftest` | the same self test, extended with a block that drives a real `SourceControlSession` against the repository named by the variable through the loaded DLL: reaching a usable state, the save hint (`hint_changed`) landing in the model, the badge lookup from an absolute path, `revert` of an untracked file, a commit that must fail (`nothing_to_commit`, so the message survives in the box), `branches` plus a `checkout` of the branch already checked out, and a `service_error` closing the gate. **This is the only place where "a button in the window → session → DLL → git" runs without a UI**, which is how the wiring is checked when nobody can click. The block is skipped unless the variable is set, and it deliberately leaves the repository as it found it: the failing commit runs only while nothing is staged and no merge is in progress. **Untracked files do not count as staged** — porcelain v2 reports them with `?` in the index column as well, and treating that as "the index is not empty" made the check skip itself against every fixture |
| `pwsh -File tools\check_rules.ps1` | Rule 12 (Editor-layer containment) and Rule 9 on the proto version pair |
| `tools\collab_fixture.ps1 <dir>` | builds a git-initialised minimal project, because nothing else in the repository can be opened with `--project` — `replay_verify`, `shot_verify` and CI all start bare, where Source Control is off by definition |

The CLI is required to be deterministic: in script mode it emits no `event` lines and starts
neither the watcher nor the fetch timer (both run when the DLL is used through `create`).
`hint_changed` — the "this file was just saved, re-read status now" nudge from the asset
operations — is therefore answered with a status **reply** rather than a notification.
Every temporary repository is created with `GIT_CONFIG_GLOBAL` pointing at an empty file,
`GIT_CONFIG_NOSYSTEM=1` and `core.autocrlf=false`, so a developer's global hooks or `commit.gpgsign`
cannot reach the fixture. CI adds one step before the replay job and sets `MYE_COLLAB_REQUIRED=1`,
which turns the self test's DLL round trip from SKIP into a failure.

### 14.6 Known limitations (v1)

- Detection of git run *outside* the editor is a toast only ("HEAD moved; a restart is
  recommended"). Re-applying such a change through the transaction is v1.5.
- Stage B always reopens the scene. Skipping that when only `.cs` / `.cpp` changed is v1.5; the
  gate guarantees everything is saved, so what is lost today is the undo history.
- **The conflicted-file save guard covers the scene and actor edits only.** `IsConflictedPath` sits
  at the top of `SaveCurrentScene`; the Animation, Animator, Audio Mixer and Project Settings
  windows can still save over a conflicted file and wipe its markers from the working tree. That
  is deliberate: while a merge is in progress the change list switches to conflict mode and has
  **no stage button**, and `resolve` rewrites the working tree from the index
  (`checkout --ours|--theirs`, then `add`), so nothing written that way can reach shared history
  through the editor's own UI — whereas a conflicted *scene* is invalid JSON, opens empty, and
  would be saved back as empty. Two consequences remain: adding such a file from an outside
  terminal (`git add`) does mix it in, and a window that was editing a conflicted document reports
  "unsaved" while being unable to save it, which keeps the write gate closed. Resolve with
  ours / theirs first, then continue or abort. Extending the guard to the four windows is v1.5.
- **A write that never returns is recovered by quitting the editor.** Writes cannot be cancelled
  (§14.2), and the running modal has no button, so a `pre-commit` / `pre-push` hook that waits
  freezes the whole editor. After 15 s the modal adds exactly that instruction: quit and start
  again. The gate guaranteed every document was saved before the operation began, so the only
  thing lost is the undo history. The note appears only past the threshold, because a warning
  printed on every 200 ms commit stops being read as a warning.
- `SoundGenWindow` writes `.wav` files without sending the save hint, so those appear in the
  change list through the watcher's 300 ms debounce instead of immediately.
- The Content Browser badge lookup is per visible entry per frame; at a few hundred tiles the cost
  (estimated ~1 ms/frame) has not been measured. If it shows up, resolve it once per frame.
- Authenticating for the first time must be done once from a terminal (`git push`), because the
  background fetch suppresses the credential GUI on purpose.
- One repository open in two editors at once is unsupported (git's `index.lock` error is shown
  as-is), and paths beyond 260 characters are not supported. Clone paths no longer need to match:
  since M74a sub-asset IDs derive from `.meta` GUIDs (§10.2.1). `canonicalRoot` in
  `project.mye.json` still records the creation path and reports a mismatch, as information only.
- Out of scope for v1: pull requests and review, LFS, sparse checkout, three-way merge of scene
  files, GitHub repository creation, and cloning.

---

## Appendix A: Decisions Log

Every question this document once left open. They are kept rather than deleted: what was uncertain
at the start, and what settled it, is the part of the project worth discussing.

| Chapter | Question | Decision | What settled it |
|---|---|---|---|
| Cover | Engine name | **MyEngine** | Used by `MyEngine.sln`, the README title and the `"engine"` key every `.scene.json` carries |
| 1.4 | Physics: simple collision / external library / out of scope | **Custom solver** (M59, M60) | An external solver would have to stay bit-identical across Debug, Release and the CI WARP runner to satisfy §11. No candidate guarantees that, so the constraint chose the answer |
| 2 | C++ standard: C++20 / C++17 | **C++20** | `<LanguageStandard>stdcpp20` in `build/Common.props`; designated initializers carry the `FieldDesc` tables in §4 |
| 2 | Build system: VS solution / CMake / Premake | **Native VS solution** | ADR-006. One IDE, one compiler, one platform — a generator would add a layer with nothing to abstract over |
| 3.2 | Runtime.exe: include in the initial scope? | **Included** | It is what a packaged build ships (§9, Build Settings), and running the engine without the editor is what exposed the phase-order and lazy-init bugs the editor was hiding |
| 5.3 | Fixed timestep / variable timestep | **Fixed 60 Hz** | ADR-005. §11.3 is unreproducible under a variable delta time by construction, so this was a prerequisite rather than a preference |
| 6.1 | Rendering path: Forward / Deferred | **Both, switchable at runtime** | ADR-007. The lighting maths lives once in `common.hlsli`, so the two paths agree and the switch is a demonstration rather than a fork |
| 6.2 | Priority of shadows, post-processing, skinning | **All implemented** | CSM + a local-light shadow atlas (§6.1), the post-process chain in §6.1, and 128-bone skinning for glTF and FBX |
| 7.3 | Max particle count / GPU alive management / sorting | **100,000 default per emitter; dead list + alive A/B ping-pong; explicit sort key** | GPU capacity clamps to [1,024, 1,000,000]. Draw order is view-space z descending, ties by ascending index, on both back ends (§7.5) |
| 7.4 | Preserve living particles when switching backends? | **No — restart the emitter** | Carrying them across needs a GPU-to-CPU readback, which ADR-008 forbids |
| 8.3 | Scene file format: JSON / custom | **JSON** | It diffs in review and merges in source control (§14); `fileId` already supplies the stable identity a binary format would have given |
| 9 | Gizmos / Play-mode editing policy | **Gizmos included (ImGuizmo, with snapping); Play-mode edits discarded** | Unity's model. `PlayModeController` snapshots to JSON on Play and restores on Stop |
| 10 | Texture cache / model format | **Cooked cache under `cache/cooked/`** | `.mmdl` / `.mpcm` blobs invalidated by size, mtime and content hash (§10.2), BCn DDS texture cook, glTF via cgltf and FBX via ufbx. A packaged build ships a **sealed** cache so it replays without re-parsing after relocation; sub-asset IDs themselves are relocation-proof since M74a (`.meta` GUID keys, §10.2.1) |
