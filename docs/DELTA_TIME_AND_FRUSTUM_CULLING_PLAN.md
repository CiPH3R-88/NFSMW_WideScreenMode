# NFSMW05 Delta-Time and Frustum-Culling Implementation Plan

> Target: **Need for Speed: Most Wanted (2005), speed.exe v1.3**
>
> Repository: [CiPH3R-88/NFSMW_WideScreenMode](https://github.com/CiPH3R-88/NFSMW_WideScreenMode)
>
> Status: Reverse-engineering plan. No game addresses below are newly asserted.
>
> User requirement: `[GRAPHICS] SimRate = 0` (OFF). Do not enable, tune, or depend on the current SimRate patch.

---

## 1. Goals

Build two independent systems, based on verified engine behavior:

1. **Delta-time correctness:** identify the engine's real-time source, scheduler, simulation consumers, and render loop. Make time-dependent behavior stable across variable render rates. Preserve the game's original physics cadence unless IDA proves a safe way to separate simulation and rendering.
2. **Frustum-culling correctness/performance:** identify the game's existing camera frustum construction and object visibility tests. Improve or repair existing culling only where profiling proves it useful. Preserve visibility for main camera, mirrors, reflections, shadow cameras, and special views.

Non-goals:

- Do not simply multiply all movement by frame delta.
- Do not force simulation to monitor refresh rate.
- Do not replace the engine's culling system blindly.
- Do not change FOV to imitate frustum culling.
- Do not assume shadow-frustum code is the world-object frustum.
- Do not claim higher FPS until frame-time and simulation behavior are measured.

## 2. Findings from the current repository

The current source tree was inspected on the default branch.

### Existing relevant files

| File | Existing role | Plan implication |
|---|---|---|
| `source/SimRate.h` | Patches timestep references and scheduler/world initial timestep; adds a garage frame cap. | Leave SimRate patching disabled. Review the garage cap separately. |
| `source/CameraFOV.h` | Hooks `eView::BuildProjectionMatrix` around `0x006CF400`; changes projection operands; changes a shadow-distance multiplier; hooks shadow camera matrix sites. | This is projection/shadow-camera work. It is not proof of general object frustum culling. |
| `source/Shadowfix.h` | Changes shadow-map resolution, shadow LOD flags, and shadow visibility/fade behavior. | Avoid overlapping these patches while researching world visibility. |
| `source/Resolution.h` | Handles runtime resolution changes and device reset callbacks. | New camera/frustum data must be refreshed after resolution/device changes. |
| `source/MemoryTools.h` | Provides raw writes, CALL/JMP/NOP helpers, and a pattern scanner. | Add signature checks, expected-byte checks, safe patching, and restoration before new hooks. |
| `source/Config.h` and `source/NFSMW_WideScreenMode.ini` | Currently default SimRate to dynamic mode. | Update documented/default configuration to SimRate OFF for this development path. |

### Existing timestep leads (verify in IDA before touching)

The current `SimRate.h` comments identify these v1.3 leads:

| Address | Current source label | What to inspect |
|---|---|---|
| `0x006612B0` | `PrepareRealTimestep` | Full function, callers, input time source, output values. |
| `0x006612EC` | Pointer operand to `flt_8970F0` | Confirm instruction boundary and all cross-references. |
| `0x00665FC0` | `InitializeEverything` | Scheduler initialization and timestep argument provenance. |
| `0x00666100` | Scheduler timestep immediate | Confirm operand type, call convention, and whether it is initialization-only. |
| `0x0075AAD0` | `World_Service` | Determine whether the global is a seed, current timestep, or persistent fixed interval. |
| `0x00903290` | World timestep storage | Find all readers/writers and lifecycle. |
| `0x0065C770` | `GetDebugRealTime` | Determine whether this is debug-only or shared by gameplay. |
| `0x0065C78F`, `0x0065C7D9` | Time pointer operands | Verify references and semantics. |
| `0x0064A680` | `Main_AnimateFrame(float)` | Identify what its float means and all callers. |
| `0x00663E07` | Main-loop CALL site | Determine whether it is safe to retain the garage limiter independently. |

These are **repository annotations**, not independently revalidated disassembly. Confirm every address against the exact executable before use.

### Existing view and shadow leads (verify in IDA)

| Address | Current source label | Important distinction |
|---|---|---|
| `0x006CF400` | `eView::BuildProjectionMatrix` | Projection construction. Inspect frustum extraction separately. |
| `0x006CF4EA` | Projection hook site | Existing hook alters projection setup. Preserve register/stack semantics. |
| `0x006CF568`, `0x006CF57A`, `0x006CF5DE` | Projection operands | FOV/aspect math, not culling planes. |
| `0x006C9570` / `0x006C9655` | Shadow culling/distance multiplier | Shadow-specific until proven otherwise. |
| `0x006E44C0` | ShadowMap camera matrix path | Shadow camera, not necessarily player camera. |
| `0x006E4652`, `0x006E47E4` | Shadow camera hook sites | Existing hooks must not be overwritten. |

---

## 3. IDA preparation and executable validation

### 3.1 Establish the binary

1. Open the exact retail v1.3 `speed.exe` in IDA.
2. Confirm image base, PE timestamp, image size, and preferred load address.
3. Confirm the build matches the plugin's expected executable.
4. Record hashes for the tested executable.
5. Save a clean IDB snapshot.
6. Create a second IDB for annotations and experiments.

Do not port absolute addresses to another executable version without re-analysis.

### 3.2 Build an address and hook ledger

Create a spreadsheet or IDA structure with these columns:

- Symbol / proposed name
- RVA and VA
- Function start/end
- Instruction bytes
- Calling convention
- Arguments and return value
- Registers read/written
- Stack delta
- Callers and callees
- Data xrefs
- Related global variables
- Evidence / confidence
- Existing plugin hook overlap
- Test status

For every proposed hook, save the original bytes and at least one full instruction-boundary disassembly window.

### 3.3 Search strategy

Use IDA names and xrefs first. Then use string references, constants, and instruction patterns. Avoid assuming compiler-generated names.

Search around these conceptual terms:

- Real time, elapsed time, frame time, timestep, scheduler, update, animate, service.
- Camera, view, projection, frustum, clip plane, bounding box, sphere, visibility, cull, occlusion.
- Render scene, submit object, draw list, world sector, terrain, traffic, vehicle, shadow map.

Search float constants only as leads. A constant such as `1/60` does not prove a frame limiter or simulation timestep.

---

## 4. Delta-time investigation

### 4.1 Map the timing pipeline

Trace the complete path:

1. OS/high-resolution clock acquisition.
2. Raw elapsed-time calculation.
3. Clamping, scaling, pause/focus handling.
4. Scheduler accumulator or tick computation.
5. World/gameplay update dispatch.
6. Animation and vehicle update dispatch.
7. Camera update.
8. Render interpolation or render-state preparation.
9. Present/swap and frame pacing.

Draw the call graph. Identify which thread owns each stage.

### 4.2 Find equivalent functions in IDA

Investigate these candidate roles. Names are provisional:

| Proposed IDA name | Evidence to seek | Hook suitability |
|---|---|---|
| `Time_GetCounter` | QPC or equivalent counter read; stable monotonic value. | Usually do not hook unless the engine clock is demonstrably wrong. |
| `Time_UpdateFrameDelta` | Difference between current and previous counter values. | Candidate for observation, not automatic modification. |
| `Time_ClampDelta` | Min/max or pause/focus handling. | Candidate only after documenting intended behavior. |
| `Scheduler_Advance` | Accumulator, fixed interval, tick count, catch-up loop. | High-value observation point. |
| `Scheduler_RunTick` | One simulation tick; repeated calls during catch-up. | Do not replace without complete state/call analysis. |
| `World_Service` | World update entry; global time use. | Candidate for profiling and dataflow analysis. |
| `Main_AnimateFrame` | Existing float parameter in current source. | Determine whether parameter is simulation delta, animation delta, or interpolation alpha. |
| `Camera_Update` | Camera smoothing, follow lag, shake, interpolation. | Candidate for render interpolation audit. |
| `Render_Frame` | Build visible lists and render frame. | Separate from simulation if engine architecture supports it. |
| `Device_Present` | D3D9 Present path. | Frame pacing/measurement only; do not mix with simulation time. |

### 4.3 Inspect the current timestep leads

For `PrepareRealTimestep` at the source-commented `0x006612B0`:

- Decompile the complete function.
- Identify the source of `flt_8970F0`.
- Find all xrefs to the global and its pointer operands.
- Determine whether the function computes elapsed wall time or returns a scheduler interval.
- Track units: seconds, milliseconds, ticks, or normalized frame units.
- Check pause, loading, menu, alt-tab, and long-frame behavior.

For `InitializeEverything` and scheduler initialization:

- Identify the scheduler class/object.
- Follow the timestep argument into stored fields.
- Determine whether it is a fixed tick interval or a maximum update frequency.
- Find the scheduler's update/dispatch function.
- Check whether initialization values are copied or referenced later.

For `World_Service`:

- Enumerate every read and write of `0x00903290`.
- Identify which subsystem owns the value.
- Determine whether it is global world time, initial tick duration, or a mutable delta.
- Check whether it is reset during race start, pause, loading, or world transitions.

For `Main_AnimateFrame(float)`:

- Trace all callers.
- Inspect how the float is consumed.
- Check whether it is multiplied into transforms, passed to animation, or used as an interpolation factor.
- Compare values at 30, 60, 120, and uncapped render rates.

### 4.4 Desired architecture

Prefer **fixed-step simulation with variable-rate rendering**, only if the existing scheduler can safely support it.

Conceptual model:

```cpp
// Pseudocode. Not a drop-in hook.
const double frameElapsed = MonotonicSeconds() - previousFrameTime;
previousFrameTime = now;

accumulator += Clamp(frameElapsed, 0.0, maxFrameDelta);

while (accumulator >= fixedSimulationStep) {
    previousState = currentState;
    RunOriginalSimulationTick(fixedSimulationStep);
    accumulator -= fixedSimulationStep;
}

const float alpha =
    static_cast<float>(accumulator / fixedSimulationStep);

RenderWithInterpolation(previousState, currentState, alpha);
```

Important constraints:

- The fixed simulation step must match the game's verified native cadence.
- Do not assume that native cadence is 60 Hz.
- Do not invent a new cadence from monitor refresh.
- Preserve the original scheduler if it already provides fixed-step behavior.
- Use a monotonic clock.
- Clamp pathological stalls.
- Bound catch-up work to prevent a spiral of death.
- Do not silently discard simulation time without measuring the effect.
- Never feed render interpolation alpha into gameplay physics.
- Interpolate presentation state only.
- Preserve pause, loading, menus, race transitions, and focus-loss behavior.

### 4.5 Interpolation audit

Find state that is read by rendering but written by simulation:

- Vehicle position and orientation.
- Camera position, target, and orientation.
- Wheel transforms and suspension visuals.
- Traffic transforms.
- Animated world objects.
- Particle emitters, trails, and motion blur inputs.

For each, determine whether the game already interpolates. Avoid double interpolation.

Use shortest-path quaternion/slerp or the game's established orientation math. Do not linearly interpolate wrapped Euler angles without handling wraparound.

Do not interpolate authoritative collision state. Rendering must not modify physics state.

### 4.6 Hook design rules

- Observe first; patch second.
- Prefer a call-site wrapper over overwriting a shared function.
- Preserve exact calling convention.
- Preserve registers and flags required by the continuation.
- Reproduce every displaced instruction.
- Use a trampoline for overwritten instruction blocks.
- Never split instructions.
- Verify x86 relative CALL/JMP destinations.
- Avoid calling complex Win32 APIs inside DllMain.
- Avoid allocations, file I/O, or locks in hot hooks.
- Make install/uninstall idempotent.
- Restore original bytes and pointer operands on shutdown.
- Check page protection failures.
- Flush the instruction cache after code modification.

---

## 5. Frustum-culling investigation

### 5.1 Keep projection and culling separate

A projection matrix maps view-space geometry into clip space. A frustum is the volume retained by clipping. The visibility system uses that volume to reject objects.

The existing `CameraFOV.h` work changes projection parameters. It also contains shadow-camera hooks and a shadow-distance multiplier. These do **not** establish that the main world-object culler has been found.

Changing FOV changes the frustum geometry indirectly. It is not a substitute for culling optimization.

### 5.2 Trace camera and frustum construction

Start with the existing projection function lead:

- `eView::BuildProjectionMatrix`, source comment address `0x006CF400`.
- Inspect the full function and all callers.
- Identify view object layout.
- Identify view matrix, projection matrix, viewport, near plane, and far plane.
- Find where the combined view-projection matrix is stored.
- Find whether planes are extracted from that matrix.
- Find whether planes are normalized.
- Find all consumers of the planes.

Search xrefs to candidate view/frustum fields. Follow writes and reads. Look for six plane structures or equivalent SIMD/scalar dot-product tests.

### 5.3 Find the actual visibility tests

Search for functions that test:

- Sphere vs. plane.
- AABB vs. plane.
- OBB vs. plane.
- Object bounding sphere vs. camera.
- World-sector bounds vs. camera.
- Terrain chunk bounds vs. camera.
- Visibility flags / draw-list insertion.
- Occlusion queries or portal/sector visibility.

Candidate function names for IDA, not confirmed symbols:

| Proposed IDA name | What to verify |
|---|---|
| `View_ExtractFrustumPlanes` | Matrix-to-plane extraction and plane orientation. |
| `Frustum_TestSphere` | Radius and signed distance math. |
| `Frustum_TestAABB` | Positive/negative vertex or center-extents test. |
| `Frustum_TestOBB` | Local-axis support and transforms. |
| `WorldSector_IsVisible` | Sector-level reject path. |
| `WorldObject_IsVisible` | Per-object reject path. |
| `RenderList_SubmitObject` | Whether accepted objects enter a draw list. |
| `ShadowView_IsVisible` | Keep shadow visibility separate. |
| `MirrorView_IsVisible` | Mirror camera must use its own frustum. |

For every culler, find:

- Caller and call count.
- Input bounds source.
- Which camera/view is passed.
- Return-value meaning.
- Plane order and sign convention.
- Whether near/far planes are included.
- Any tolerance/epsilon.
- Whether it handles objects intersecting the near plane.
- Side effects, such as visibility flags or list insertion.

### 5.4 Existing multi-view behavior

NFSMW has multiple view types. Confirm the view ID semantics in the current source, then trace their callers:

- Main view.
- Secondary view.
- Rear-view mirror.
- Reflection.
- Picture-in-picture.
- Shadow-map camera.

Do not reuse the main camera's frustum for another view. Each pass must use its own view-projection state and visibility rules.

Do not accidentally cull:
- Reflected cars or scenery.
- Rear-view traffic.
- Shadow casters outside the main camera view.
- Objects needed for motion blur or special effects.
- Objects temporarily outside the frustum but required by streaming or prediction.

### 5.5 Safe optimization sequence

1. Instrument existing culling.
2. Record object/sector tests per frame.
3. Record accepted and rejected counts per view.
4. Profile the cost of each test.
5. Verify bounding volumes are conservative.
6. Improve broad-phase rejection only when it reduces measured work.
7. Preserve the original narrow-phase test.
8. Compare screenshots and visibility traces.

Potential improvements, only after proof:

- Reuse normalized frustum planes until the camera changes.
- Cache transformed bounds where object transforms have not changed.
- Test coarse world sectors before individual objects.
- Reject groups using a conservative aggregate bound.
- Use SIMD only after correctness and scalar baseline tests.
- Avoid duplicate tests across passes only when view/frustum identity matches.

Do not expand the frustum by arbitrary multipliers to hide pop-in. Fix bounds, plane extraction, or update order instead.

### 5.6 Frustum math reference

For a normalized plane ((n,d)), a sphere centered at (c), radius (r), is outside when:

[
n cdot c + d < -r
]

For an AABB with center (c) and extents (e), the projected support radius is:

[
r = |n_x|e_x + |n_y|e_y + |n_z|e_z
]

Reject when:

[
n cdot c + d < -r
]

These formulas assume the plane's inside half-space is non-negative. Confirm the game's convention before implementation. A sign mismatch causes mass disappearance.

---

## 6. Configuration and integration

### 6.1 SimRate OFF baseline

The requested baseline is:

```ini
[GRAPHICS]
SimRate = 0
```

For the experimental branch:

- Keep `SimRate = 0`.
- Ensure the `SimRate::Init` call does not patch scheduler operands.
- Do not redirect timestep pointers.
- Do not write the scheduler initialization timestep.
- Do not write the world timestep global.
- Do not change debug-time pointer operands.
- Decide separately whether `LockGarageFPS` remains enabled.
- Do not let the garage frame limiter be mistaken for a simulation fix.

Current code calls:

```cpp
SimRate::Init(
    g_Config.SimRate != 0,
    g_Config.SimRate,
    g_Config.LockGarageFPS != 0
);
```

With SimRate set to zero, the current implementation skips the timestep patches but still installs the optional garage cap. Confirm this behavior in the tested build.

The source default in `Config.h` currently uses `SimRate = 1`. The INI example also uses `SimRate = 1`. Change both defaults to zero for this branch, if that is the intended public default.

### 6.2 Suggested module boundaries

Proposed files:

- `source/DeltaTime.h`: clock observation, scheduler instrumentation, and later verified timing hooks.
- `source/FrustumCulling.h`: frustum data inspection, visibility instrumentation, and later verified culling hooks.
- `source/HookValidation.h`: executable validation, expected-byte checks, and patch lifecycle helpers.

Keep existing modules focused:

- `SimRate.h`: legacy optional feature; disabled for this plan.
- `CameraFOV.h`: projection/FOV only, unless a proven shared frustum responsibility is documented.
- `Shadowfix.h`: shadow pipeline only.
- `Resolution.h`: notify camera/frustum data when viewport or device changes.

Do not make new modules depend on undocumented globals. Define explicit interfaces after IDA confirms structures.

### 6.3 Initialization order

Recommended order after reverse-engineering:

1. Load config.
2. Validate executable version and hook signatures.
3. Initialize resolution and device callbacks.
4. Initialize camera/projection state.
5. Initialize delta-time observation.
6. Initialize frustum observation.
7. Enable experimental hooks only when all required validations pass.
8. Keep SimRate patching OFF.
9. Log one concise status line per subsystem.

Do not install experimental hooks on signature mismatch. Fail closed and leave vanilla engine behavior intact.

---

## 7. IDA deliverables before coding

Do not start implementation until these are documented:

### Delta-time report

- [ ] Complete clock-to-scheduler call graph.
- [ ] Native timestep units and measured cadence.
- [ ] Scheduler object and field offsets.
- [ ] Simulation tick entry and all important callers.
- [ ] Render-frame entry and Present path.
- [ ] Meaning of `Main_AnimateFrame(float)`.
- [ ] Pause, loading, menu, focus-loss behavior.
- [ ] Existing interpolation sites.
- [ ] Exact safe hook candidates and displaced instructions.

### Frustum report

- [ ] View structure layout.
- [ ] Projection and view matrix storage.
- [ ] Frustum plane storage or derivation path.
- [ ] Plane normalization and inside sign.
- [ ] Sphere/AABB/OBB culling functions.
- [ ] World sector/object visibility path.
- [ ] Draw-list insertion path.
- [ ] Separate mirror/reflection/shadow view handling.
- [ ] Existing culling counters or instrumentation candidates.
- [ ] Exact safe hook candidates and displaced instructions.

### Hook evidence

For every hook, record:

- [ ] Exact v1.3 address and instruction bytes.
- [ ] Function boundaries.
- [ ] Calling convention and stack layout.
- [ ] Register/flag preservation.
- [ ] Original bytes and restoration.
- [ ] Signature validation.
- [ ] No overlap with current plugin patches.
- [ ] Runtime test result.

---

## 8. Test matrix

Use the same save, route, weather, camera, and display mode. Capture frametime data, not only average FPS.

| Scenario | Render target | Checks |
|---|---:|---|
| Main menu | 60 / 120 / 144 / uncapped | UI timing and input response. |
| Safehouse/garage | 60 / 120 / 144 / uncapped | Turntable, camera, menu animation. |
| Freeroam | 60 / 120 / 144 / uncapped | Vehicle physics, camera smoothing, traffic. |
| High-speed driving | 60 / 120 / 144 / uncapped | Collision, suspension, wheel visuals. |
| Traffic-heavy area | 60 / 120 / 144 / uncapped | CPU visibility cost and draw submissions. |
| Rear-view mirror | all targets | Independent camera visibility. |
| Reflection surfaces | all targets | Reflection-view culling correctness. |
| Tunnel/bridge | all targets | Shadow and world visibility. |
| Race start/finish | all targets | Timing transitions and scheduler stability. |
| Alt-tab / pause / resume | all targets | Delta spike recovery and no simulation burst. |
| Resolution/device reset | all targets | Frustum refresh and no stale planes. |

Measure:

- Average FPS.
- 1% and 0.1% low FPS.
- Frame-time graph.
- CPU main-thread time.
- GPU frame time.
- Simulation ticks per second.
- Catch-up ticks per render frame.
- Culling tests and accepted/rejected counts per view.
- Draw calls and submitted object counts.
- Physics determinism/repeatability where practical.

A successful change must preserve gameplay behavior. Higher average FPS alone is insufficient.

---

## 9. Rollout stages

### Stage A — Baseline

- Set SimRate OFF.
- Do not add new hooks.
- Record baseline frame times and gameplay behavior.
- Verify garage limiter separately.

### Stage B — IDA reconnaissance

- Map timing functions.
- Map view/frustum functions.
- Produce call graphs and data structures.
- Confirm addresses and signatures.

### Stage C — Passive instrumentation

- Add counters and timing logs.
- Do not change engine behavior.
- Compare 60, 120, 144, and uncapped rendering.

### Stage D — Delta-time correction

- Preserve original fixed simulation cadence.
- Separate render interpolation only where proven possible.
- Test every timing-sensitive subsystem.
- Keep a runtime disable switch.

### Stage E — Frustum improvements

- Instrument vanilla culling first.
- Correct only verified culling defects.
- Optimize broad-phase tests after profiling.
- Test every camera pass.

### Stage F — Compatibility and release

- Test with the mod's existing features.
- Test X360Stuff and Sunset Mod coexistence.
- Revalidate every patched byte.
- Document known limitations and rollback behavior.

---

## 10. Critical cautions

1. **Do not treat delta time as a universal multiplier.** Existing engine functions may already receive elapsed time or fixed-step values.
2. **Do not update physics once per rendered frame.** That couples gameplay to FPS.
3. **Do not assume the game is architected for interpolation.** Verify state ownership and update order.
4. **Do not mistake projection changes for culling changes.** The current FOV hook is not proof of an object-culling entry point.
5. **Do not conflate shadow culling with world culling.** Shadow and camera passes need separate visibility.
6. **Do not stack hooks at the same instructions.** Audit `CameraFOV.h`, `Shadowfix.h`, `SimRate.h`, and any companion plugin patches.
7. **Do not trust fixed addresses alone.** Validate executable identity and instruction signatures.
8. **Do not initialize complex hooks from DllMain.** Move work to a safe initialization point if required.
9. **Do not ship unverified IDA guesses.** Keep proposed names and addresses clearly marked until confirmed.

## Definition of done

- SimRate remains OFF.
- Vanilla simulation cadence is understood and preserved.
- Render pacing is independent where safely supported.
- No FPS-dependent vehicle or camera behavior is introduced.
- Frustum tests are proven for each view type.
- No scenery, traffic, reflections, or shadows disappear incorrectly.
- Performance improvements are shown by repeatable frame-time/profiling data.
- Every hook has validation, rollback, and compatibility checks.
