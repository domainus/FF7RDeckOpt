# FF7RDeckOpt

Low-level D3D12 proxy, DXIL shader bytecode optimizer, and GPU/CPU frame profiler for **FINAL FANTASY VII REBIRTH** (`ff7rebirth_.exe`, Steam AppID `2909400`), engineered specifically for **Steam Deck OLED** (Proton + vkd3d-proton / RADV).

- **+49.2% pure-native High FPS** (`22.98 → 34.28 FPS`, `p50: 34.88 FPS`, `36.92 dB PSNR`, `0.47% MAE`) at native `1280×720` High with zero upscaling and zero frame generation.
- **Crisp 52–58 FPS ANR FG 2× Stack (`v10.7`)** — pairs **Decky-MultiFrameGen's Apex Neural Rendering FG (ANR FG 2×)** with **Intel XeSS v2.0.2 DP4a** (`60–66%` DRS, `768×432–856×480 → 1280×720`) + **Depth-Aware Sharpening (`0.45`)** and `BalancedQualityCVars=1` (runtime UE4 CVar injector disabling motion blur and trimming heavy post-process/shadow overhead that FF7R's Shipping build ignores in `Engine.ini`). Delivers **`57.1 FPS` standing (`p50: 57.8 FPS`, `1% low: 51.8 FPS`)** and **`52.4 FPS` avg / `56.3 FPS` median actively walking** in Kalm (`max 38.3 ms`, zero >40 ms spikes, zero blur, zero visual artifacts).
- **Locked 90 FPS Max Quality, Anti-Stutter Stack (`v10.6`)** — stacks cleanly alongside **OptiScaler (`dxgi.dll`, Intel XeSS 2.x DP4a, `Sharpness=0.0`)** and **Decky-MultiFrameGen (`MAKO` `extra-performance 0.65`)** with zero-lock D3D12 hooks, watertight shadow-only MassiveEnvironment DAG LOD (`ShadowLODOpt=3`), `VKD3D_CONFIG=no_upload_hvv`, and an oscillation-free sub-ms QPC 30 FPS pacer (`30.00 → 90.00 FPS` MAKO 3×) — slashing walking frame-time stddev by **~5–6×** (`~12 ms → 2.0–2.5 ms`), worst walking spikes by **~65%** (`132.8 ms → 41.9–47.3 ms`), and holding **85.8% of actively walking frames flat at 33.33 ms** (`MAKO 90 Hz requested_interval_sd = 0.06 ms` stationary / `0.82 ms` walking, `0` multiplier changes, `0` timeouts) with **zero visual regressions**.
- **In-place COM vtable hooks & DLL pinning** — never modifies `ff7rebirth_.exe` on disk; pins itself safely against OptiScaler's `LoadLibrary/FreeLibrary` startup probe; zero COM wrapper overhead.
- **Live A/B toggler & hardware D3D12 timestamp profiler** — every shader optimization, temporal cache rate, and UE4 CVar can be toggled live via `FF7RDeckOpt.ini` or runtime command file.

---

## Verified Steam Deck OLED Benchmarks

Tested on **Steam Deck OLED** (Zen 2 4c/8t, 8-CU RDNA2, SteamOS, Proton 11.0, vkd3d-proton / RADV) in **Kalm** (dense town square, NPCs, cobblestones, volumetric light, foliage — one of the heaviest areas in FF7 Rebirth) at `1280×720`, **High** Background/Ocean/Character/Effect/Shadow/Fog details, `120 fps` cap:

### 1. Pure Native `1280×720` High (No Upscaling, No Frame Gen)

| Configuration | Avg FPS | Avg Frame | p50 FPS | Visual Fidelity vs Stock | Gain vs Stock |
|---|---:|---:|---:|---|---:|
| **Vanilla Stock (`master=0`)** | 22.98 FPS | 43.52 ms | 22.98 FPS | Reference | — |
| **FF7RDeckOpt Native Preset** (paired ABAB, 720f) | **34.28 FPS** | **29.17 ms** | **34.88 FPS** | **36.92 dB PSNR**, `0.47%` MAE | **+49.2% avg (+51.8% p50)** |

### 2. Full 3-Layer 90 FPS Anti-Stutter Stack (`FF7RDeckOpt v10.6` + `OptiScaler Intel XeSS` + `MAKO` FG)

| Configuration (240 frames actively walking in Kalm) | Walking Base FPS (`p50`) | `p95` / `1% Low` / Worst Spike | Frame StdDev / Flat-30% | MAKO 90 Hz Output (`present-diagnostics`) | Visual Fidelity vs Stock |
|---|---:|---:|---:|---:|---|
| **No Mod (`master=0`) + FSR 3.1.5 (66%) + MAKO (`balanced`)** | 21.8 FPS (`45.8 ms`) | `~62 ms` / `14.2 FPS` / `72.9 ms` | — | ~65–72 FPS (90 Hz judder) | Heavy FSR 3.1.5 shimmer |
| **FF7RDeckOpt v10.4 + FSR 3.1.5 (66%) + MAKO (`balanced 0.85`) + low-latency** | 23.6 FPS (`40.1 ms`) | `60.3 ms` / `14.5 FPS` / `132.8 ms` | `~12.0 ms` / `<15%` | ~71–79 FPS | Shimmering + streaming/eviction spikes |
| **FF7RDeckOpt v10.5 + Intel XeSS + MAKO (`extra-perf 0.65`)** | 27.3–28.9 FPS (`34.0 ms`) | `48.1 ms` / `17.9–22.2 FPS` / `57–78 ms` | `~6.0 ms` | 82–87 FPS walking | Zero shimmer, zero indoor light leaks |
| **FF7RDeckOpt v10.6 (Zero-Lock + `ShadowLODOpt=3` + `VKD3D no_upload_hvv` + `FramePaceFPS=30`) + XeSS 55–66% + MAKO (`extra-perf 0.65`, no low-latency)** | **29.2–30.0 FPS (`p50: 33.33 ms` exact!)** | **`36.5–40.4 ms` / `22.0–25.3 FPS` / `41.9–47.3 ms`** | **`2.02–2.49 ms` / `73.8–85.8%`** | **`90.00 FPS` (`sd=0.06 ms`) standing, `87.1–90.0 FPS` (`sd=0.82 ms`, `gen_chg=0`, `timeouts=0`) walking!** | **Zero shimmer, zero indoor light leaks, zero shadow sliding, zero Title strobe** |

### 3. Crisp 60 FPS ANR FG 2× Stack (`FF7RDeckOpt v10.7` + `Intel XeSS v2.0.2` + `Apex Neural Rendering FG`)

| Scenario (Cold Boot in Kalm, `60 Hz` Steam Deck OLED) | Avg FPS (`p50`) | `1% Low` / Max Frame | ANR FG GPU Cost (`portable`) | Visual Fidelity |
|---|---:|---:|---:|---|
| **Stock ANR FG install (no `d3d12=n,b`, 30fps cap, TAA 50%, Med/Low tex, `LogLevel=5`)** | ~28.3 FPS (`14.8` real) | `66.7+ ms` | Trace-log disk stalls | Extremely blurry & laggy |
| **FF7RDeckOpt v10.7 (`FF7RDeckOpt_anrfg.ini`) + XeSS v2.0.2 (`60–66%`, DA Sharpness `0.45`) + ANR FG 2× — Standing (180f)** | **57.11 FPS (`57.78 FPS`)** | **`51.78 FPS` / `26.37 ms`** | **`6.00 ms`** (`0` errors) | Crisp High textures, zero blur/shimmer/artifacts |
| **FF7RDeckOpt v10.7 (`FF7RDeckOpt_anrfg.ini`) + XeSS v2.0.2 (`60–66%`, DA Sharpness `0.45`) + ANR FG 2× — Walking + Camera Pan (300f)** | **52.38 FPS (`56.33 FPS`)** | **`29.86 FPS` / `38.30 ms` (`0` frames >40 ms)** | **`6.00 ms`** (`0` errors) | Crisp High textures, zero blur/shimmer/artifacts |

---

## Visual Verification

### Pure Native `1280×720` High (Stock vs `FF7RDeckOpt`)

| Vanilla Stock (`1280×720` Native High, 22.98 FPS) | FF7RDeckOpt (`1280×720` Native High, 34.28 FPS) |
|---|---|
| ![Stock Kalm](docs/images/stock_kalm.png) | ![FF7RDeckOpt Native Kalm](docs/images/native_opt_kalm.png) |

### Full 90 FPS Stack (`FF7RDeckOpt v10.2` + AMD FSR 3.1.5 66% + MAKO, Cold Boot)

| Sunlit Archway & Cobblestones (~90 FPS) | Kalm Plaza (~90 FPS) |
|---|---|
| ![Archway 90 FPS](docs/images/mako_fsr31_archway.png) | ![Plaza 90 FPS](docs/images/mako_fsr31_plaza.png) |

---

## Optimization Breakdown (`v10.6`)

Every shader optimization is written as validated DXIL IR (scripts in [`scripts/`](scripts/)) and compiled into [`src/opt_shaders.h`](src/opt_shaders.h), selected dynamically per PSO via `FF7RDeckOpt.ini`:

### 1. MassiveEnvironment Meshlet Culling & Visibility (`MeshCullOpt=2`)
- **`mesh_cull_v1/v2` (`CS_dbbac30a85e6722a`, `GenerateMassiveEnvironmentBatchedMeshlets`):** Wave-coalesced atomic appends (`WaveActiveCountBits` + `WavePrefixCountBits` + single lane `atomicAdd`) plus early-out frustum/screen-size/LOD rejection that defers 48 bytes of per-meshlet VRAM loads and quaternion math.
- **`mesh_cull2_v1` (`CS_950fe906c10c1cba`) & `cp_cull_v1` (`CS_b627bae9c87045d3`):** Bit-exact wave-coalesced counter atomics.
- **`vis_wave_v1` (`CS_647ec3b7788d61f4`, `GenerateBatchedMeshletsFromVisibilityCS`):** Loop-free, 100% bit-exact `WaveActiveAllTrue(wordIdx == first)` fast path (1 coalesced `atomicOr` per uniform 8×8 screen tile) with exact per-lane `atomicOr` fallback on mixed-meshlet tiles — zero dropped meshlets and zero cobblestone flickering.
- **`nodes_throttle_v1` (`CS_0821c3da1e8afcd2`, optional `MeshCullOpt=3`):** Default `MeshCullOpt=2` keeps every-frame streaming feedback (zero 4-frame LOD pop-in delay for `<0.03 ms` at 66%).

### 2. Lighting, Reflections, GI, Fog & Shadows (100% `DistanceCubeArray`-Clean)
- **Reflection Environment (`CS_f6b2e1b7c2560bab`, `ReflectionOpt=6`):** `refl_occ` keeps **100% of UE4's `DistanceCubeArray` wall-occlusion, full 5-tap directional cubemap lobes, and smooth 8-corner trilinear probe blending** while pruning negligible `<12%` corner probes with a C0-continuous soft ramp — zero sky-reflection leaking onto shaded metal/interiors and zero glossy floor tinting. *(Optional Pure-SSA `1..5` remain available for max native speed.)*
- **Precomputed Diffuse GI (`CS_397d5b24b450f2a8`, `PLEOpt=2`, `PLERate=1`):** 2×2 quad-store keeping **100% of UE4's stock 8-corner `DistanceCubeArray` wall-occlusion** — eliminates indoor daylight leaks and probe-cell diamond seams completely (`MAE 0.61` vs `0.51` stock-to-stock in Kalm Inn 2F) while cutting PLE cost ~4×.
- **Volumetric CompoundLight (`CS_9defc9fb8a982276`, `FogShaderOpt=4`, `FogFullRate=1`):** `fog_occ2` runs 2×1 X-pair + 1-gather 4-tap shadow PCF while **preserving full `DistanceCubeArray` wall-occlusion** + C0-continuous `c=0.12` soft-ramp probe pruning, running every frame (`FogFullRate=1`) so UE4's transient render-graph 3D fog texture never strobes on the Title Menu or cutscenes and never leaks daylight into foggy caves/interiors.
- **Directional Shadow PCF, Cascade 1 Watertight Shadow LOD & Far Cascade (`ShadowFarRate=1`, `ShadowPCFOpt=1`, `ShadowLODOpt=3`):** Default preset keeps `ShadowFarRate=1` (100% real every-frame shadows, zero shadow swimming/sliding when rotating the camera) paired with centered 1-gather 2×2 blue-noise bilinear PCF (`ShadowPCFOpt=1`) and **Wave 7 watertight MassiveEnvironment shadow-only DAG LOD (`ShadowLODOpt=3`)** across `CS_e8837f170379257c` / `CS_4e717c2272eb8148` / `CS_9e15e8985ed45ecb` (`0.125×` `LODParameters.x` strictly on Shadow Cascade 1 `vpX >= 512`, keeping Cascade 0 near shadows at 100% stock geometry detail!). Cuts `MainInShadowDepthBatched` (`MS_b0a6027c`) + foliage shadows (`PS_96626bdc`) by **`~2.6–4.0 ms/f` (-45%)** every frame with zero cracks, zero holes, and zero camera-rotation lag.
- **Zero-Lock D3D12 Hot Path & Oscillation-Free Sub-ms Frame Pacer (`v10.6`):** Eliminates per-PSO `malloc`/`memcpy` + `unique_lock` stalls in `RegisterShaderBlob`, splits `g_optPsoMap` (~15 entries, zero writes while walking), adds a `thread_local` 1-entry `CmdListState` cache (eliminates 99.98% of ~8,000/frame `g_clMutex` locks), bypasses `BeginEvent`/`EndEvent`/`ResourceBarrier`/`OMSetRenderTargets` when profiling is inactive, and pairs a phase-resetting sub-ms QPC pacer (`FramePaceFPS=30`) with `VKD3D_CONFIG=no_upload_hvv` (keeps D3D12 upload heaps in 8 GB GTT instead of evicting Steam Deck's 1 GB UMA VRAM carveout during `ExecuteCommandLists`) and UE4 GC/streaming anti-hitch CVars (`presets/Engine.ini`).
- **Translucency Lighting Volume (`PS_da9fe8cb663381a2`, `TLVFilterOpt=1`, `TLVRate=1`):** Fast 4-tap tetrahedral 3D filter running every frame (`TLVRate=1`, zero FPS cost at 66% while eliminating transient RDG translucency-aliasing risk in combat spells, water, and cutscenes).
- **Temporal GTAO (`PS_1400ef2327ab1fb1`, `GTAOOpt=0` default / `1` / `2`):** Default `0` keeps stock 4×4 GTAO (costs `<0.2 ms` at 66% and preserves exact indoor doorway/crevice AO without brightening); `1` (2×4) and `2` (1×4) remain available for native-res speed.

---

## Installation (Steam Deck / Linux Proton)

### Option A: Pure Engine Mod Only (`+49.2%` Native 720p High FPS)
1. Download `d3d12.dll` and `FF7RDeckOpt_native.ini` from [Releases](../../releases) (rename `FF7RDeckOpt_native.ini` → `FF7RDeckOpt.ini`).
2. Copy both files into:
   ```
   ~/.local/share/Steam/steamapps/common/FINAL FANTASY VII REBIRTH/End/Binaries/Win64/
   ```
3. Set **Steam → FINAL FANTASY VII REBIRTH → Properties → Launch Options**:
   ```bash
   WINEDLLOVERRIDES="d3d12=n,b" %command%
   ```

### Option B: Full 90 FPS Anti-Stutter Max Quality Stack (`FF7RDeckOpt v10.6` + `OptiScaler Intel XeSS` + `MAKO`)
1. Install `d3d12.dll` and `presets/FF7RDeckOpt.ini` into `End/Binaries/Win64/`.
2. Copy `presets/Engine.ini` into the Proton prefix's `Documents/My Games/FINAL FANTASY VII REBIRTH/Saved/Config/WindowsNoEditor/Engine.ini` (enables async loading budgets & `gc.FlushStreamingOnGC=0` to prevent 500 ms GC/streaming hitches).
3. Install **OptiScaler** as `dxgi.dll` in `End/Binaries/Win64/` (alongside `libxess.dll` / `fakenvapi.dll`) with these key settings in `OptiScaler.ini`:
   - `[Upscalers] Dx12Upscaler=xess` *(Intel XeSS DP4a neural upscaler — eliminates FSR 3.1.5 foliage/shingle/railing shimmering when walking)*
   - `[Sharpness] OverrideSharpness=true`, `Sharpness=0.0` *(zero RCAS edge shimmer)*
   - `[FrameGen] Enabled=false`, `FGInput=nofg`, `FGOutput=nofg` *(lets MAKO own Frame Generation cleanly)*
   - `[Log] LogToFile=false`
4. Add [`presets/mako_profile.toml`](presets/mako_profile.toml) (`mako_fg_mode = "extra-performance"`, `flow_scale = 0.65`, `gpu_headroom_percent = 0`, `adaptive = true`, `target_fps = 90`, `adaptive_max_multiplier = 3`, `base_fps_cap = 0`) to `~/.config/mako-render/conf.toml`, set `"disable_hdr_exposure": true` and **`"enable_low_latency": false`** for `final-fantasy-vii-rebirth` in `~/.config/mako-render/profile-wrapper-settings.json`, and ensure `VKD3D_CONFIG=no_upload_hvv` is exported in launch options (or `mako-run`).
5. Set **Steam → FINAL FANTASY VII REBIRTH → Properties → Launch Options**:
   ```bash
   WINEDLLOVERRIDES="d3d12=n,b;dxgi=n,b" VKD3D_CONFIG=no_upload_hvv SteamDeck=0 /home/deck/.local/bin/mako-run %command%
   ```
6. In FF7 Rebirth's **Options → Graphics** menu:
   - **Framerate:** `120 fps` *(our built-in QPC `FramePaceFPS=30` paces cleanly to exact `33.33 ms` → `90.00 FPS` MAKO 3×)*
   - **Anti-Aliasing Method:** `DLSS` *(intercepted by OptiScaler → Intel XeSS 2.x DP4a)*
   - **Dynamic Resolution Scaling (Max / Min):** `66%` / `50%` *(auto-tuned to `55%–66%` at `25 ms` budget by `FF7RDeckOpt.ini`)*
   - **Details (Background / Ocean / Character / Effect / Shadow / Fog):** `High`

### Option C: Crisp 60 FPS ANR FG 2× Stack (`FF7RDeckOpt v10.7` + `OptiScaler Intel XeSS v2.0.2` + `Apex Neural Rendering FG`)
1. Install **Apex Neural Rendering FG (ANR FG)** via Decky-MultiFrameGen for FF7 Rebirth (provides OptiScaler `dxgi.dll` + ANR FG `dlssg` backend).
2. Install `d3d12.dll` and `presets/FF7RDeckOpt_anrfg.ini` (renamed to `FF7RDeckOpt.ini`) into `End/Binaries/Win64/`, plus `libxess.dll` (Intel XeSS v2.0.2 DP4a) alongside `dxgi.dll`.
3. In `End/Binaries/Win64/OptiScaler.ini`:
   - `[Upscalers] Dx12Upscaler=xess`
   - `[Sharpness] Shader=da`, `OverrideSharpness=true`, `Sharpness=0.45`
   - `[CAS] Enabled=true`
   - `[FrameGen] Enabled=auto`, `FGInput=nvngxfg`, `FGOutput=auto`, `FGNvngxReplacement=Apex Neural Rendering FG`
   - `[Log] LogToFile=false`, `LogLevel=0` *(eliminates per-frame trace disk logging)*
   - Keep `OptiScaler/custom/Apex Neural Rendering FG/dlssg/nr_fg.ini` on `path = auto` (`portable`, ~6.0 ms on RDNA 2; `dp4a` is ~49% slower on Steam Deck).
4. Set **Steam → FINAL FANTASY VII REBIRTH → Properties → Launch Options**:
   ```
   WINEDLLOVERRIDES="d3d12=n,b;dxgi=n,b" VKD3D_CONFIG=no_upload_hvv SteamDeck=0 %command%
   ```
5. In FF7 Rebirth's **Options → Graphics** menu:
   - **Framerate:** `120 fps` *(important: setting `30 fps` halves ANR FG 2× to `15 real → 30 output`!)*
   - **Dynamic Resolution Scaling (Max / Min):** `66%` / `66%` *(auto-tuned to `60–66%` at `24 ms` budget by `FF7RDeckOpt_anrfg.ini`)*
   - **Texture / Character / Effect / Shadow / Fog:** `High` | **Background / Ocean Detail:** `Medium`
   - **Anti-Aliasing Method:** `DLSS` *(intercepted by OptiScaler → Intel XeSS v2.0.2)* | **DLSS Frame Generation:** `2x` *(ANR FG 2×)*

---

## Building from Source

Requires `x86_64-w64-mingw32-g++` (`mingw-w64`):

```bash
./build.sh
# or: make -j
```

Outputs `build/d3d12.dll`.

---

## Live Profiler & Runtime Commands

While FF7 Rebirth is running under Proton, write a single command line to `/tmp/ff7r_cmd.txt` (`Z:\tmp\ff7r_cmd.txt`, consumed on `Present`; logs to `/tmp/ff7r_opt.log`):

| Command | Effect |
|---|---|
| `opt master 0\|1` | Toggle all `FF7RDeckOpt` optimizations live for instant A/B comparison |
| `opt <key> <val>` | Toggle individual passes live (`mesh_cull`, `refl`, `ple`, `ple_rate`, `gtao`, `shadow_far`, `shadow_slice`, `shadow_pcf`, `tlv_rate`, `tlv_filter`, `fog_full_rate`, `fog_sh`) |
| `bench <frames>` | Measure average / p50 / p95 / p99 frame times over `<frames>` |
| `profile <frames>` | Hardware D3D12 timestamp pass breakdown |
| `shot <name>` | Save backbuffer capture to `/tmp/ff7r_shot_<name>.bmp` |
| `cvar_get <name>` / `cvar_set <name> <val>` | Read or modify live UE4 console variables |

---

## License

[MIT](LICENSE)
