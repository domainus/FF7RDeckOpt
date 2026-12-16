# FF7RDeckOpt

Low-level D3D12 proxy, DXIL shader bytecode optimizer, and GPU/CPU frame profiler for **FINAL FANTASY VII REBIRTH** (`ff7rebirth_.exe`, Steam AppID `2909400`), engineered specifically for **Steam Deck OLED** (Proton + vkd3d-proton / RADV).

- **+49.2% pure-native High FPS** (`22.98 → 34.28 FPS`, `p50: 34.88 FPS`, `36.92 dB PSNR`, `0.47% MAE`) at native `1280×720` High with zero upscaling and zero frame generation.
- **Locked ~90 FPS Max Quality stack** — stacks cleanly alongside **OptiScaler (`dxgi.dll`, pure AMD FSR 3.1.5)** and **Decky-MultiFrameGen (`MAKO` Frame Generation)** to lift Kalm from `66–78 FPS` (no mod) to **`89.8–90.0 FPS`** stationary and **`83–87 FPS`** during continuous 360° camera panning at `66%` (`848×476`) Quality with **zero flickering, zero missing meshlets, and zero checkerboard artifacts**.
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

### 2. Full 3-Layer 90 FPS Stack (`FF7RDeckOpt v10.4` + `OptiScaler AMD FSR 3.1.5` + `MAKO` FG)

| Configuration | Base FPS (D3D12) | MAKO Presented Output | Visual Fidelity vs Stock | Notes |
|---|---:|---:|---|---|
| **No Mod (`master=0`) + FSR 3.1.5 (66%) + MAKO (`balanced`)** | 24.1–26.1 FPS (22.2 pan) | 72–78 FPS (66.5 pan) | Reference | Falls 12–24 FPS short of 90 |
| **FF7RDeckOpt v10.4 + FSR 3.1.5 (66%) + MAKO (`balanced`)** | **26.2–32.7 FPS** (`+9%` heaviest Kalm archway → `32.7` indoors) | **79–90 FPS** (locked `90` indoors / most areas) | **Indistinguishable from stock** (`MAE 0.61` indoors vs `0.51` stock-to-stock; `MAE 1.27` plaza vs `1.44` stock-to-stock) | **Zero-artifact default (`DistanceCubeArray`-clean, every-frame shadows/fog/TLV)** |
| **FF7RDeckOpt v10.4 + FSR 3.1.5 (Dyn 50–66%) + MAKO (`balanced`)** | 32–35 FPS | **89.9–90.0 FPS** | Clean | Optional extra headroom for heavy combat |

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

## Optimization Breakdown (`v10.4`)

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
- **Directional Shadow PCF & Far Cascade (`ShadowFarRate=1`, `ShadowPCFOpt=1`):** Default preset keeps `ShadowFarRate=1` (100% real every-frame shadows, zero shadow swimming/sliding when rotating the camera, flat frame pacing for smooth MAKO cadence) paired with centered 1-gather 2×2 blue-noise bilinear PCF (`ShadowPCFOpt=1`). Optional `ShadowFarRate=4` + `ShadowFarSlice=1` caching remains available in `FF7RDeckOpt_native.ini` (with scene-cut auto-invalidation and RDG aliasing-immune cache restore in `ClearDSV`).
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

### Option B: Full 90 FPS Max Quality Stack (`FF7RDeckOpt v10.4` + `OptiScaler AMD FSR 3.1.5` + `MAKO`)
1. Install `d3d12.dll` and `presets/FF7RDeckOpt.ini` into `End/Binaries/Win64/`.
2. Install **OptiScaler** as `dxgi.dll` in `End/Binaries/Win64/` (alongside `amd_fidelityfx_dx12.dll` / `amd_fidelityfx_upscaler_dx12.dll` / `fakenvapi.dll`) with these key settings in `OptiScaler.ini`:
   - `[Upscalers] Dx12Upscaler=fsr31`
   - `[FSR] Fsr4Update=false` *(avoids experimental RDNA2 INT8 FSR 4 micro-grid artifacts)*
   - `[Sharpness] OverrideSharpness=true`, `Sharpness=0.25`
   - `[FrameGen] Enabled=false`, `FGInput=nofg`, `FGOutput=nofg` *(lets MAKO own Frame Generation cleanly)*
   - `[Log] LogToFile=false`
3. Add the [`presets/mako_profile.toml`](presets/mako_profile.toml) profile to `~/.config/mako-render/conf.toml` (via **Decky-MultiFrameGen** / MAKO) and enable `"disable_hdr_exposure": true` for `final-fantasy-vii-rebirth` so FF7 Rebirth creates an SDR 8-bit swapchain where MAKO activates instead of HDR passthrough.
4. Set **Steam → FINAL FANTASY VII REBIRTH → Properties → Launch Options**:
   ```bash
   WINEDLLOVERRIDES="d3d12=n,b;dxgi=n,b" SteamDeck=0 /home/deck/.local/bin/mako-run %command%
   ```
5. In FF7 Rebirth's **Options → Graphics** menu:
   - **Framerate:** `120 fps`
   - **Anti-Aliasing Method:** `DLSS` *(intercepted by OptiScaler → AMD FSR 3.1.5)*
   - **Dynamic Resolution Scaling (Max / Min):** `66%` / `66%` *(or `66%` / `50%` for extra combat headroom)*
   - **Details (Background / Ocean / Character / Effect / Shadow / Fog):** `High`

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
