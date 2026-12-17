#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <xinput.h>
#include <cstdio>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <mutex>
#include <shared_mutex>
#include <atomic>
#include <memory>

#include "opt_shaders.h"

// ============================================================================
// FF7RDeckOpt v1 - Low-Level D3D12 + UE4 Engine Profiler & Optimizer
// FINAL FANTASY VII REBIRTH (ff7rebirth_.exe, Steam App ID 2909400)
// Steam Deck OLED (RDNA 2, 1280x800, Proton / vkd3d-proton)
// ============================================================================

static constexpr const char* LOG_PATH  = "Z:\\tmp\\ff7r_opt.log";
static constexpr const char* LIVE_PATH = "Z:\\tmp\\ff7r_live.txt";
static constexpr const char* CMD_PATH  = "Z:\\tmp\\ff7r_cmd.txt";
static constexpr const char* DUMP_DIR  = "Z:\\tmp\\ff7r_dumps";

static std::mutex g_logMutex;
static FILE* g_logFile = nullptr;

static void Logf(const char* fmt, ...) {
    std::lock_guard<std::mutex> lk(g_logMutex);
    if (!g_logFile) {
        g_logFile = fopen(LOG_PATH, "a");
    }
    if (!g_logFile) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_logFile, fmt, ap);
    va_end(ap);
    fflush(g_logFile);
}

static uint64_t Fnv1a64(const void* data, size_t len) {
    if (!data || len == 0) return 0;
    const uint8_t* p = (const uint8_t*)data;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static double NowMs() {
    static LARGE_INTEGER freq = []() {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

// ============================================================================
// Real d3d12.dll Loader & Export Forwarders
// ============================================================================

using PFN_D3D12CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);
using PFN_D3D12GetInterface = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);
using PFN_D3D12SerializeRootSignature = HRESULT(WINAPI*)(const D3D12_ROOT_SIGNATURE_DESC*, D3D_ROOT_SIGNATURE_VERSION, ID3DBlob**, ID3DBlob**);
using PFN_D3D12SerializeVersionedRootSignature = HRESULT(WINAPI*)(const D3D12_VERSIONED_ROOT_SIGNATURE_DESC*, ID3DBlob**, ID3DBlob**);
using PFN_D3D12CreateRootSignatureDeserializer = HRESULT(WINAPI*)(LPCVOID, SIZE_T, REFIID, void**);
using PFN_D3D12CreateVersionedRootSignatureDeserializer = HRESULT(WINAPI*)(LPCVOID, SIZE_T, REFIID, void**);
using PFN_D3D12EnableExperimentalFeatures = HRESULT(WINAPI*)(UINT, const IID*, void*, UINT*);
using PFN_D3D12GetDebugInterface = HRESULT(WINAPI*)(REFIID, void**);

static HMODULE g_realD3D12 = nullptr;
static std::once_flag g_loadOnce;
static PFN_D3D12CreateDevice pfn_D3D12CreateDevice = nullptr;
static PFN_D3D12GetInterface pfn_D3D12GetInterface = nullptr;
static PFN_D3D12SerializeRootSignature pfn_D3D12SerializeRootSignature = nullptr;
static PFN_D3D12SerializeVersionedRootSignature pfn_D3D12SerializeVersionedRootSignature = nullptr;
static PFN_D3D12CreateRootSignatureDeserializer pfn_D3D12CreateRootSignatureDeserializer = nullptr;
static PFN_D3D12CreateVersionedRootSignatureDeserializer pfn_D3D12CreateVersionedRootSignatureDeserializer = nullptr;
static PFN_D3D12EnableExperimentalFeatures pfn_D3D12EnableExperimentalFeatures = nullptr;
static PFN_D3D12GetDebugInterface pfn_D3D12GetDebugInterface = nullptr;

static void EnsureRealD3D12() {
    std::call_once(g_loadOnce, []() {
        wchar_t sysDir[MAX_PATH] = {};
        GetSystemDirectoryW(sysDir, MAX_PATH);
        std::wstring path = std::wstring(sysDir) + L"\\d3d12.dll";
        g_realD3D12 = LoadLibraryW(path.c_str());
        if (!g_realD3D12) {
            g_realD3D12 = LoadLibraryW(L"C:\\windows\\system32\\d3d12.dll");
        }
        Logf("[INIT] FF7RDeckOpt v1 loaded real d3d12.dll -> %p\n", g_realD3D12);
        if (g_realD3D12) {
            pfn_D3D12CreateDevice = (PFN_D3D12CreateDevice)GetProcAddress(g_realD3D12, "D3D12CreateDevice");
            pfn_D3D12GetInterface = (PFN_D3D12GetInterface)GetProcAddress(g_realD3D12, "D3D12GetInterface");
            pfn_D3D12SerializeRootSignature = (PFN_D3D12SerializeRootSignature)GetProcAddress(g_realD3D12, "D3D12SerializeRootSignature");
            pfn_D3D12SerializeVersionedRootSignature = (PFN_D3D12SerializeVersionedRootSignature)GetProcAddress(g_realD3D12, "D3D12SerializeVersionedRootSignature");
            pfn_D3D12CreateRootSignatureDeserializer = (PFN_D3D12CreateRootSignatureDeserializer)GetProcAddress(g_realD3D12, "D3D12CreateRootSignatureDeserializer");
            pfn_D3D12CreateVersionedRootSignatureDeserializer = (PFN_D3D12CreateVersionedRootSignatureDeserializer)GetProcAddress(g_realD3D12, "D3D12CreateVersionedRootSignatureDeserializer");
            pfn_D3D12EnableExperimentalFeatures = (PFN_D3D12EnableExperimentalFeatures)GetProcAddress(g_realD3D12, "D3D12EnableExperimentalFeatures");
            pfn_D3D12GetDebugInterface = (PFN_D3D12GetDebugInterface)GetProcAddress(g_realD3D12, "D3D12GetDebugInterface");
        }
    });
}

// ============================================================================
// Safe Vtable Patch Helper
// ============================================================================

static std::mutex g_vtableMutex;

static bool PatchVtableSlot(void* obj, size_t index, void* hookFn, void** outOrig) {
    if (!obj) return false;
    void** vtbl = *(void***)obj;
    if (!vtbl) return false;
    std::lock_guard<std::mutex> lk(g_vtableMutex);
    if (vtbl[index] == hookFn) return false; // already patched
    if (outOrig && !*outOrig) {
        *outOrig = vtbl[index];
    }
    DWORD oldProt = 0;
    if (!VirtualProtect(&vtbl[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt)) {
        Logf("[ERR] VirtualProtect failed for vtbl %p[%zu] (err=%lu)\n", vtbl, index, GetLastError());
        return false;
    }
    vtbl[index] = hookFn;
    VirtualProtect(&vtbl[index], sizeof(void*), oldProt, &oldProt);
    return true;
}

// MinGW-w64 GCC swaps (this, &ret) on COM methods returning structs > 8 bytes!
// Always call MSVC-ABI struct-returning D3D12 methods via explicit (self, &out) vtable thunks.
static D3D12_RESOURCE_DESC SafeGetResourceDesc(ID3D12Resource* res) {
    D3D12_RESOURCE_DESC out{};
    if (!res) return out;
    using Fn = D3D12_RESOURCE_DESC*(STDMETHODCALLTYPE*)(ID3D12Resource*, D3D12_RESOURCE_DESC*);
    void** vtbl = *(void***)res;
    ((Fn)vtbl[10])(res, &out);
    return out;
}

static D3D12_COMMAND_QUEUE_DESC SafeGetQueueDesc(ID3D12CommandQueue* cq) {
    D3D12_COMMAND_QUEUE_DESC out{};
    if (!cq) return out;
    using Fn = D3D12_COMMAND_QUEUE_DESC*(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, D3D12_COMMAND_QUEUE_DESC*);
    void** vtbl = *(void***)cq;
    ((Fn)vtbl[18])(cq, &out);
    return out;
}

// ============================================================================
// PSO, Shader, View & Resource Tracking
// ============================================================================

// ============================================================================
// Live Optimization Config & Shader Replacement Framework
// ============================================================================

struct OptConfig {
    std::atomic<bool> masterEnable{true};
    std::atomic<uint64_t> diagSkipHash{0};        // diagnostic single-shader skip
    std::atomic<int> tlvFilterOpt{0};             // PS_da9fe8cb663381a2 fast 4-tap tetrahedral 3D filter
    std::atomic<int> tlvRate{1};                  // Translucency Lighting Volume update period (1=every frame, 2..3)
    std::atomic<int> shadowFarRate{1};            // Far shadow cascade 1 temporal cache period (1=every frame, 2..4)
    std::atomic<int> fogInjectRate{1};            // InjectCompoundLightCS temporal rate
    std::atomic<int> fogFullRate{1};              // Full 4-pass Volumetric CompoundLight temporal rate (staggered)
    std::atomic<int> fogShaderOpt{0};             // 1=fog_ssa1, 2=fog_ssa2 (2x1), 3=full 2x1 pipeline, 4=fog_occ2, 5=fog_occ2+comp_x2+integ_x2
    std::atomic<int> shadowLODOpt{0};             // MassiveEnvironment shadow culling LOD scale: 1..3=Cas1 only (0.50/0.25/0.125), 4..6=all cascades
    std::atomic<int> shadowFarSlice{0};           // 1=scissor-strip 2-half time-slicing of Shadow Cascade 1 (lifts 1% lows)
    std::atomic<int> reflOpt{0};                  // CS_f6b2e1b7: 1..5=ssa1..5, 6=refl_occ (DistCube 5-tap), 7=refl_occ_3tap (DistCube 3-tap)
    std::atomic<int> pleOpt{0};                   // CS_397d5b24: 1=2x1 DistCube, 2=2x2 DistCube, 3=2x2 SSA, 4=2x2 DistCube + c=0.12 soft-ramp
    std::atomic<int> pleRate{1};                  // CS_397d5b24 temporal update period (1=every frame, 2=every 2nd frame)
    std::atomic<int> contactOpt{0};               // PS_c9b3269f + PS_ff134b6b: 1=4-step dithered contact shadows (vs 8-step)
    std::atomic<int> shadowPCFOpt{0};             // PS_ed87c91b: 1=centered 1-gather 2x2 bilinear blue-noise PCF (vs 4-gather 4x4)
    std::atomic<int> taaOpt{0};                   // (kept 0 = stock 5-tap Catmull-Rom)
    std::atomic<int> gtaoOpt{0};                  // PS_1400ef23: 1=2x4, 2=1x4 temporal blue-noise
    std::atomic<int> meshCullOpt{0};              // 1=wave, 2=+early-out+vis_wave+cp_cull, 3=+nodes_throttle (1/4 streaming atomics)
    std::atomic<int> antiStutterStreaming{0};     // 1=auto-apply UE4 anti-stutter streaming CVars (amortize copies, cap 2/f, 3200MB fixed pool)
    std::atomic<int> shadowCSMRes{0};             // 0=game default (2048), else r.Shadow.MaxCSMResolution (e.g. 1536)
    std::atomic<int> drsMinPct{0};                // 0=game default, else r.DynamicRes.MinScreenPercentage (e.g. 55)
    std::atomic<int> drsBudgetMs{0};              // 0=game default, else r.DynamicRes.FrameTimeBudget (e.g. 31)
    std::atomic<int> framePaceFps{0};             // 0=off, else sub-ms QPC spin-wait real-frame pacer (e.g. 30 for locked 30->90)
    std::atomic<int> balancedQualityCVars{0};     // 1=apply crisp 60fps balanced UE4 CVars (no motion blur, half-res SSR, 1024 shadows, subtle LOD)
};

static OptConfig g_opt;

static void LoadConfigIni(HMODULE hSelf) {
    char dllPath[MAX_PATH] = {};
    if (!GetModuleFileNameA(hSelf, dllPath, MAX_PATH)) return;
    char* slash = strrchr(dllPath, '\\');
    if (!slash) slash = strrchr(dllPath, '/');
    if (!slash) return;
    strcpy(slash + 1, "FF7RDeckOpt.ini");
    FILE* f = fopen(dllPath, "r");
    if (!f) {
        Logf("[INI] No %s found; using defaults (all opts off until enabled)\n", dllPath);
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '#' || *p == ';' || *p == '[' || *p == '\r' || *p == '\n' || *p == '\0') continue;
        char* eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char* k = p;
        char* ke = eq - 1;
        while (ke > k && (*ke == ' ' || *ke == '\t')) *ke-- = '\0';
        char* v = eq + 1;
        while (*v == ' ' || *v == '\t') ++v;
        int iv = atoi(v);
        if (_stricmp(k, "MasterEnable") == 0) g_opt.masterEnable.store(iv != 0);
        else if (_stricmp(k, "ShadowFarRate") == 0) g_opt.shadowFarRate.store(std::max(1, iv));
        else if (_stricmp(k, "TLVRate") == 0) g_opt.tlvRate.store(std::max(1, iv));
        else if (_stricmp(k, "TLVFilterOpt") == 0) g_opt.tlvFilterOpt.store(iv);
        else if (_stricmp(k, "FogInjectRate") == 0) g_opt.fogInjectRate.store(std::max(1, iv));
        else if (_stricmp(k, "FogFullRate") == 0) g_opt.fogFullRate.store(std::max(1, iv));
        else if (_stricmp(k, "FogShaderOpt") == 0) g_opt.fogShaderOpt.store(iv);
        else if (_stricmp(k, "ShadowLODOpt") == 0) g_opt.shadowLODOpt.store(iv);
        else if (_stricmp(k, "ShadowFarSlice") == 0) g_opt.shadowFarSlice.store(iv);
        else if (_stricmp(k, "ReflectionOpt") == 0) g_opt.reflOpt.store(iv);
        else if (_stricmp(k, "PLEOpt") == 0) g_opt.pleOpt.store(iv);
        else if (_stricmp(k, "PLERate") == 0) g_opt.pleRate.store(std::max(1, iv));
        else if (_stricmp(k, "ContactShadowOpt") == 0) g_opt.contactOpt.store(iv);
        else if (_stricmp(k, "ShadowPCFOpt") == 0) g_opt.shadowPCFOpt.store(iv);
        else if (_stricmp(k, "GTAOOpt") == 0) g_opt.gtaoOpt.store(iv);
        else if (_stricmp(k, "TAAOpt") == 0) g_opt.taaOpt.store(iv);
        else if (_stricmp(k, "MeshCullOpt") == 0) g_opt.meshCullOpt.store(iv);
        else if (_stricmp(k, "AntiStutterStreaming") == 0) g_opt.antiStutterStreaming.store(iv);
        else if (_stricmp(k, "ShadowCSMRes") == 0) g_opt.shadowCSMRes.store(iv);
        else if (_stricmp(k, "DRSMinPct") == 0) g_opt.drsMinPct.store(iv);
        else if (_stricmp(k, "DRSBudgetMs") == 0) g_opt.drsBudgetMs.store(iv);
        else if (_stricmp(k, "FramePaceFPS") == 0) g_opt.framePaceFps.store(iv);
        else if (_stricmp(k, "BalancedQualityCVars") == 0) g_opt.balancedQualityCVars.store(iv);
    }
    fclose(f);
    Logf("[INI] Loaded %s: master=%d shadowFar=%d slice=%d pcf=%d shLOD=%d tlv=%d tlvF=%d fogFull=%d fogSh=%d refl=%d ple=%d pleR=%d cs=%d gtao=%d meshCull=%d antiStutter=%d csmRes=%d drsMin=%d drsBudget=%d pace=%d balCV=%d\n",
         dllPath, (int)g_opt.masterEnable.load(), g_opt.shadowFarRate.load(), g_opt.shadowFarSlice.load(), g_opt.shadowPCFOpt.load(), g_opt.shadowLODOpt.load(),
         g_opt.tlvRate.load(), g_opt.tlvFilterOpt.load(), g_opt.fogFullRate.load(), g_opt.fogShaderOpt.load(),
         g_opt.reflOpt.load(), g_opt.pleOpt.load(), g_opt.pleRate.load(), g_opt.contactOpt.load(),
         g_opt.gtaoOpt.load(), g_opt.meshCullOpt.load(), g_opt.antiStutterStreaming.load(),
         g_opt.shadowCSMRes.load(), g_opt.drsMinPct.load(), g_opt.drsBudgetMs.load(), g_opt.framePaceFps.load(), g_opt.balancedQualityCVars.load());
}
static std::atomic<uint64_t> g_frameIdx{0};
static ID3D12Device* g_device = nullptr;

// Far Shadow Cascade 1 (VP=(2052,4, 2040x2040) on 4096x2048 D16 atlas) persistent backup texture
static ID3D12Resource* g_shadowFarCache = nullptr;
static ID3D12Resource* g_shadowAtlasLastRes = nullptr;
static std::atomic<uint64_t> g_shadowAtlasLastFrame{0};
static std::atomic<bool> g_shadowFarCacheValid{false};
static std::mutex g_shadowCacheMutex;

static bool EnsureShadowFarCache(ID3D12Resource* atlasRes) {
    if (g_shadowFarCache) return true;
    std::lock_guard<std::mutex> lk(g_shadowCacheMutex);
    if (g_shadowFarCache) return true;
    if (!g_device || !atlasRes) return false;
    D3D12_RESOURCE_DESC ad = SafeGetResourceDesc(atlasRes);
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = 2048;
    rd.Height = 2048;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = ad.Format; // match exact typeless/D16 format for CopyTextureRegion!
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    rd.Flags = D3D12_RESOURCE_FLAG_NONE;
    HRESULT hr = g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g_shadowFarCache));
    Logf("[OPT] Created ShadowFarCache 2048x2048 fmt=%u -> hr=0x%08lx (%p)\n",
         (unsigned)ad.Format, (unsigned long)hr, g_shadowFarCache);
    return SUCCEEDED(hr) && g_shadowFarCache != nullptr;
}

struct PSOInfo {
    uint64_t vsHash = 0;
    uint64_t psHash = 0;
    uint64_t csHash = 0;
    uint64_t msHash = 0;
    uint64_t asHash = 0;
    uint64_t gsHash = 0;
    uint64_t dsHash = 0;
    uint64_t hsHash = 0;
    uint32_t numRTs = 0;
    DXGI_FORMAT rtFormats[8] = {};
    DXGI_FORMAT dsvFormat = DXGI_FORMAT_UNKNOWN;
    bool isCompute = false;
    bool isMesh = false;
    ID3D12PipelineState* altPSO[8] = {}; // optional optimized replacement PSOs (variants 1..7)
};

struct ShaderBlobEntry {
    char stage[4] = {}; // "VS", "PS", "CS", "MS", "AS", etc.
    std::vector<uint8_t> bytecode;
};

struct ViewInfo {
    uint32_t width = 0;
    uint32_t height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ID3D12Resource* resource = nullptr;
};

static std::shared_mutex g_metaMutex;     // full PSO map (only read during GPU profiling)
static std::shared_mutex g_optPsoMutex;   // tiny (~15-entry) optimized/tracked PSO map (zero walking writes!)
static std::shared_mutex g_viewMutex;     // RTV/DSV view maps (isolated from PSO lookups!)
static std::unordered_map<ID3D12PipelineState*, PSOInfo> g_psoMap;
static std::unordered_map<ID3D12PipelineState*, PSOInfo> g_optPsoMap;
static std::unordered_map<uint64_t, ShaderBlobEntry> g_shaderBlobs;
static std::unordered_map<SIZE_T, ViewInfo> g_rtvMap;
static std::unordered_map<SIZE_T, ViewInfo> g_dsvMap;

static bool IsTrackedOptPSO(const PSOInfo& info) {
    for (int i = 1; i < 8; ++i) if (info.altPSO[i]) return true;
    uint64_t h = info.isCompute ? info.csHash : info.psHash;
    if (h == 0x3b81bfdaa35f0a85ULL || h == 0x7ce9b36d33e9f385ULL || h == 0xda9fe8cb663381a2ULL ||
        h == 0x9defc9fb8a982276ULL || h == 0x3286f56a9b06f77dULL || h == 0x35d4ca454c893dd8ULL ||
        h == 0x018f2e6f99d87cc8ULL || h == 0x397d5b24b450f2a8ULL) return true;
    return false;
}

static uint64_t RegisterShaderBlob(const char* /*stage*/, const D3D12_SHADER_BYTECODE& bc) {
    if (!bc.pShaderBytecode || bc.BytecodeLength == 0) return 0;
    // Pure hash only — do NOT allocate/copy hundreds of MB of shader bytecode into RAM or lock g_metaMutex!
    return Fnv1a64(bc.pShaderBytecode, bc.BytecodeLength);
}

static void RegisterPSO(ID3D12PipelineState* pso, const PSOInfo& info) {
    if (!pso) return;
    if (IsTrackedOptPSO(info)) {
        std::unique_lock<std::shared_mutex> ulk(g_optPsoMutex);
        g_optPsoMap[pso] = info;
    }
    // Only populate full 8000+ entry g_psoMap if we are actively profiling or tracing!
    // Wait: keep lightweight insert in g_metaMutex ONLY (isolated from hot gameplay g_optPsoMutex!)
    std::unique_lock<std::shared_mutex> ulk(g_metaMutex);
    g_psoMap[pso] = info;
}

// Parse D3D12_PIPELINE_STATE_STREAM_DESC (ID3D12Device2::CreatePipelineState)
static PSOInfo ParseStreamDesc(const D3D12_PIPELINE_STATE_STREAM_DESC* desc) {
    PSOInfo info{};
    if (!desc || !desc->pPipelineStateSubobjectStream || desc->SizeInBytes == 0) return info;
    const uint8_t* ptr = (const uint8_t*)desc->pPipelineStateSubobjectStream;
    const uint8_t* end = ptr + desc->SizeInBytes;
    auto alignUp = [](size_t v, size_t a) { return (v + a - 1) & ~(a - 1); };
    while (ptr + sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE) <= end) {
        D3D12_PIPELINE_STATE_SUBOBJECT_TYPE type = *(const D3D12_PIPELINE_STATE_SUBOBJECT_TYPE*)ptr;
        size_t payloadAlign = 4;
        size_t payloadSize = 0;
        switch (type) {
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: payloadAlign = alignof(ID3D12RootSignature*); payloadSize = sizeof(ID3D12RootSignature*); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS:
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS:
                payloadAlign = alignof(D3D12_SHADER_BYTECODE); payloadSize = sizeof(D3D12_SHADER_BYTECODE); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: payloadAlign = alignof(D3D12_STREAM_OUTPUT_DESC); payloadSize = sizeof(D3D12_STREAM_OUTPUT_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: payloadAlign = alignof(D3D12_BLEND_DESC); payloadSize = sizeof(D3D12_BLEND_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: payloadAlign = alignof(UINT); payloadSize = sizeof(UINT); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: payloadAlign = alignof(D3D12_RASTERIZER_DESC); payloadSize = sizeof(D3D12_RASTERIZER_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: payloadAlign = alignof(D3D12_DEPTH_STENCIL_DESC); payloadSize = sizeof(D3D12_DEPTH_STENCIL_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: payloadAlign = alignof(D3D12_INPUT_LAYOUT_DESC); payloadSize = sizeof(D3D12_INPUT_LAYOUT_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: payloadAlign = alignof(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE); payloadSize = sizeof(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: payloadAlign = alignof(D3D12_PRIMITIVE_TOPOLOGY_TYPE); payloadSize = sizeof(D3D12_PRIMITIVE_TOPOLOGY_TYPE); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: payloadAlign = alignof(D3D12_RT_FORMAT_ARRAY); payloadSize = sizeof(D3D12_RT_FORMAT_ARRAY); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: payloadAlign = alignof(DXGI_FORMAT); payloadSize = sizeof(DXGI_FORMAT); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: payloadAlign = alignof(DXGI_SAMPLE_DESC); payloadSize = sizeof(DXGI_SAMPLE_DESC); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: payloadAlign = alignof(UINT); payloadSize = sizeof(UINT); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: payloadAlign = alignof(D3D12_CACHED_PIPELINE_STATE); payloadSize = sizeof(D3D12_CACHED_PIPELINE_STATE); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: payloadAlign = alignof(D3D12_PIPELINE_STATE_FLAGS); payloadSize = sizeof(D3D12_PIPELINE_STATE_FLAGS); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: payloadAlign = alignof(D3D12_DEPTH_STENCIL_DESC1); payloadSize = sizeof(D3D12_DEPTH_STENCIL_DESC1); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: payloadAlign = alignof(D3D12_VIEW_INSTANCING_DESC); payloadSize = sizeof(D3D12_VIEW_INSTANCING_DESC); break;
            default:
                return info;
        }
        size_t payloadOff = alignUp(sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE), payloadAlign);
        const uint8_t* payload = ptr + payloadOff;
        if (payload + payloadSize > end) break;
        switch (type) {
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: info.vsHash = RegisterShaderBlob("VS", *(const D3D12_SHADER_BYTECODE*)payload); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: info.psHash = RegisterShaderBlob("PS", *(const D3D12_SHADER_BYTECODE*)payload); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS: info.dsHash = RegisterShaderBlob("DS", *(const D3D12_SHADER_BYTECODE*)payload); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS: info.hsHash = RegisterShaderBlob("HS", *(const D3D12_SHADER_BYTECODE*)payload); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: info.gsHash = RegisterShaderBlob("GS", *(const D3D12_SHADER_BYTECODE*)payload); break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS: info.csHash = RegisterShaderBlob("CS", *(const D3D12_SHADER_BYTECODE*)payload); info.isCompute = true; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS: info.asHash = RegisterShaderBlob("AS", *(const D3D12_SHADER_BYTECODE*)payload); info.isMesh = true; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS: info.msHash = RegisterShaderBlob("MS", *(const D3D12_SHADER_BYTECODE*)payload); info.isMesh = true; break;
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: {
                const auto* rta = (const D3D12_RT_FORMAT_ARRAY*)payload;
                info.numRTs = std::min<uint32_t>(rta->NumRenderTargets, 8);
                for (uint32_t i = 0; i < info.numRTs; ++i) info.rtFormats[i] = rta->RTFormats[i];
                break;
            }
            case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT:
                info.dsvFormat = *(const DXGI_FORMAT*)payload;
                break;
            default: break;
        }
        size_t step = alignUp(payloadOff + payloadSize, sizeof(void*));
        ptr += step;
    }
    return info;
}

// ============================================================================
// GPU Timestamp Profiler Ring (4-frame ring, thread-safe across command lists)
// ============================================================================

static constexpr uint32_t NUM_RINGS = 4;
static constexpr uint32_t MAX_TS_QUERIES = 32768; // up to 16,383 spans per frame

struct PassKey {
    uint64_t primaryHash;   // PS hash (or CS hash, or VS/MS if depth-only)
    uint64_t secondaryHash; // VS/MS hash (0 for compute/copy/clear)
    uint16_t rtW;
    uint16_t rtH;
    uint8_t  rtFmt;
    uint8_t  numRTs;
    uint8_t  opType;        // 0=Draw, 1=Dispatch, 2=DispatchMesh, 3=ExecInd, 4=Copy, 5=Clear
    uint8_t  pad;
    bool operator==(const PassKey& o) const {
        return primaryHash == o.primaryHash && secondaryHash == o.secondaryHash &&
               rtW == o.rtW && rtH == o.rtH && rtFmt == o.rtFmt &&
               numRTs == o.numRTs && opType == o.opType;
    }
};

struct PassKeyHash {
    size_t operator()(const PassKey& k) const {
        uint64_t h = k.primaryHash ^ (k.secondaryHash * 0x9e3779b97f4a7c15ULL);
        h ^= ((uint64_t)k.rtW << 32) | ((uint64_t)k.rtH << 16) | ((uint64_t)k.rtFmt << 8) | k.opType;
        return (size_t)(h ^ (h >> 33));
    }
};

struct TimedSpan {
    uint32_t startSlot;
    uint32_t endSlot;
    uint32_t subDraws;
    PassKey  key;
    char     eventName[48];
};

struct ProfRing {
    ID3D12QueryHeap* queryHeap = nullptr;
    ID3D12Resource* readbackBuf = nullptr;
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12GraphicsCommandList* cmdList = nullptr;
    uint64_t fenceVal = 0;
    uint32_t usedQueries = 0;
    uint32_t frameStartSlot = UINT32_MAX;
    uint32_t frameEndSlot = UINT32_MAX;
    bool active = false;
    std::mutex spanMutex;
    std::vector<TimedSpan> spans;
};

static ID3D12CommandQueue* g_directQueue = nullptr;
static ID3D12CommandQueue* g_computeQueue = nullptr;
static uint64_t g_tsFreq = 0;
static ID3D12Fence* g_profFence = nullptr;
static HANDLE g_profFenceEvent = nullptr;
static std::atomic<uint64_t> g_profFenceVal{0};
static ProfRing g_rings[NUM_RINGS];
static std::atomic<uint32_t> g_curRingIdx{0};
static std::atomic<uint32_t> g_nextQuerySlot{0};
static std::atomic<bool> g_gpuProfArmed{false};
static std::atomic<bool> g_profInited{false};
static std::mutex g_profInitMutex;

// Per-command-list tracking
struct CmdListState {
    D3D12_COMMAND_LIST_TYPE type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12PipelineState* curPSO = nullptr;
    ID3D12PipelineState* boundPSO = nullptr;
    PSOInfo curPSOInfo{};
    uint16_t rtW = 0, rtH = 0;
    uint8_t rtFmt = 0, numRTs = 0;
    uint16_t dsvW = 0, dsvH = 0;
    uint8_t dsvFmt = 0;
    ID3D12Resource* dsvRes = nullptr;
    bool shadowFarRenderedOnCL = false;
    int  shadowFarModeOnCL = 0; // 0=full, 2=left, 3=right
    ID3D12Resource* shadowFarResOnCL = nullptr;
    float vpX = 0, vpY = 0, vpW = 0, vpH = 0;
    // Active open GPU timestamp span on this cmdlist
    bool spanOpen = false;
    uint32_t spanRingIdx = 0;
    TimedSpan curSpan{};
    // Event stack (if PIX events emitted)
    std::vector<std::string> eventStack;
    // Per-frame API counters accumulated onto frame stats at Close
    uint32_t draws = 0;
    uint32_t dispatches = 0;
    uint32_t meshDispatches = 0;
    uint32_t execIndirects = 0;
    uint32_t barriers = 0;
    uint32_t copies = 0;
    uint32_t clears = 0;
};

struct TraceEntry {
    uint32_t seq;
    uint8_t  opType; // 0=Draw, 1=Dispatch, 2=Mesh, 3=ExecInd, 4=Copy, 5=Clear
    uint64_t primaryHash;
    uint64_t secondaryHash;
    uint16_t rtW, rtH;
    uint8_t  rtFmt, numRTs;
    int16_t  vpX, vpY, vpW, vpH;
    uint32_t argX, argY, argZ;
    uint32_t startSlot, endSlot;
};

static std::atomic<bool> g_traceArmed{false};
static std::atomic<uint32_t> g_traceSeq{0};
static std::mutex g_traceMutex;
static std::vector<TraceEntry> g_traceEntries;
static uint32_t g_traceRingIdx = 0;

static std::shared_mutex g_clMutex;
static std::unordered_map<ID3D12GraphicsCommandList*, std::unique_ptr<CmdListState>> g_clStates;

static CmdListState* GetCLState(ID3D12GraphicsCommandList* cl) {
    thread_local ID3D12GraphicsCommandList* tl_lastCL = nullptr;
    thread_local CmdListState* tl_lastSt = nullptr;
    if (cl == tl_lastCL && tl_lastSt) return tl_lastSt;
    {
        std::shared_lock<std::shared_mutex> slk(g_clMutex);
        auto it = g_clStates.find(cl);
        if (it != g_clStates.end()) {
            tl_lastCL = cl;
            tl_lastSt = it->second.get();
            return tl_lastSt;
        }
    }
    std::unique_lock<std::shared_mutex> ulk(g_clMutex);
    auto& ptr = g_clStates[cl];
    if (!ptr) {
        ptr = std::make_unique<CmdListState>();
        ptr->type = cl->GetType();
    }
    tl_lastCL = cl;
    tl_lastSt = ptr.get();
    return tl_lastSt;
}

// Per-frame Spike Tracer atomic accumulators (microseconds)
static std::atomic<uint64_t> g_frameExecUs{0};
static std::atomic<uint64_t> g_framePsoCreateUs{0};
static std::atomic<uint32_t> g_framePsoCreateCnt{0};
static std::atomic<uint32_t> g_spikeFramesLeft{0};
static FILE* g_spikeFile = nullptr;
static double g_paceNextTargetMs = 0.0;

// Per-frame global atomic counters
static std::atomic<uint32_t> g_frameDraws{0};
static std::atomic<uint32_t> g_frameDispatches{0};
static std::atomic<uint32_t> g_frameMeshDispatches{0};
static std::atomic<uint32_t> g_frameExecIndirects{0};
static std::atomic<uint32_t> g_frameBarriers{0};
static std::atomic<uint32_t> g_frameCopies{0};
static std::atomic<uint32_t> g_frameClears{0};
static std::atomic<uint32_t> g_frameDirectSubmits{0};
static std::atomic<uint32_t> g_frameComputeSubmits{0};
static std::atomic<uint32_t> g_frameCmdLists{0};

// ============================================================================
// Original Function Pointers for Vtable Hooks
// ============================================================================

using PFN_Dev_CreateCommandQueue = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMMAND_QUEUE_DESC*, REFIID, void**);
using PFN_Dev_CreateGraphicsPSO = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using PFN_Dev_CreateComputePSO = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
using PFN_Dev_CreateCommandList = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device*, UINT, D3D12_COMMAND_LIST_TYPE, ID3D12CommandAllocator*, ID3D12PipelineState*, REFIID, void**);
using PFN_Dev_CreateCommandList1 = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device4*, UINT, D3D12_COMMAND_LIST_TYPE, D3D12_COMMAND_LIST_FLAGS, REFIID, void**);
using PFN_Dev_CreateRTV = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
using PFN_Dev_CreateDSV = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_DEPTH_STENCIL_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
using PFN_Dev_CreatePipelineLibrary = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device1*, const void*, SIZE_T, REFIID, void**);
using PFN_Dev_CreatePipelineState = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device2*, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);

using PFN_PL_LoadGraphics = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary*, LPCWSTR, const D3D12_GRAPHICS_PIPELINE_STATE_DESC*, REFIID, void**);
using PFN_PL_LoadCompute = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary*, LPCWSTR, const D3D12_COMPUTE_PIPELINE_STATE_DESC*, REFIID, void**);
using PFN_PL_LoadPipeline = HRESULT(STDMETHODCALLTYPE*)(ID3D12PipelineLibrary1*, LPCWSTR, const D3D12_PIPELINE_STATE_STREAM_DESC*, REFIID, void**);

using PFN_CQ_ExecuteCommandLists = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

using PFN_CL_Close = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using PFN_CL_Reset = HRESULT(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandAllocator*, ID3D12PipelineState*);
using PFN_CL_DrawInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, UINT);
using PFN_CL_DrawIndexedInstanced = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT, INT, UINT);
using PFN_CL_Dispatch = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, UINT, UINT);
using PFN_CL_CopyTextureRegion = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, const D3D12_TEXTURE_COPY_LOCATION*, UINT, UINT, UINT, const D3D12_TEXTURE_COPY_LOCATION*, const D3D12_BOX*);
using PFN_CL_CopyResource = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*);
using PFN_CL_RSSetViewports = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_VIEWPORT*);
using PFN_CL_RSSetScissorRects = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RECT*);
using PFN_CL_SetPipelineState = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12PipelineState*);
using PFN_CL_ResourceBarrier = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);
using PFN_CL_OMSetRenderTargets = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);
using PFN_CL_ClearDSV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT, const D3D12_RECT*);
using PFN_CL_ClearRTV = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, D3D12_CPU_DESCRIPTOR_HANDLE, const FLOAT[4], UINT, const D3D12_RECT*);
using PFN_CL_BeginEvent = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const void*, UINT);
using PFN_CL_EndEvent = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*);
using PFN_CL_ExecuteIndirect = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, ID3D12CommandSignature*, UINT, ID3D12Resource*, UINT64, ID3D12Resource*, UINT64);
using PFN_CL_DispatchMesh = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList6*, UINT, UINT, UINT);

using PFN_Fac_CreateSwapChain = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using PFN_Fac_CreateSwapChainForHwnd = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using PFN_SC_Present = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using PFN_SC_Present1 = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

static PFN_Dev_CreateCommandQueue o_Dev_CreateCommandQueue = nullptr;
static PFN_Dev_CreateGraphicsPSO o_Dev_CreateGraphicsPSO = nullptr;
static PFN_Dev_CreateComputePSO o_Dev_CreateComputePSO = nullptr;
static PFN_Dev_CreateCommandList o_Dev_CreateCommandList = nullptr;
static PFN_Dev_CreateCommandList1 o_Dev_CreateCommandList1 = nullptr;
static PFN_Dev_CreateRTV o_Dev_CreateRTV = nullptr;
static PFN_Dev_CreateDSV o_Dev_CreateDSV = nullptr;
static PFN_Dev_CreatePipelineLibrary o_Dev_CreatePipelineLibrary = nullptr;
static PFN_Dev_CreatePipelineState o_Dev_CreatePipelineState = nullptr;

static PFN_PL_LoadGraphics o_PL_LoadGraphics = nullptr;
static PFN_PL_LoadCompute o_PL_LoadCompute = nullptr;
static PFN_PL_LoadPipeline o_PL_LoadPipeline = nullptr;

static PFN_CQ_ExecuteCommandLists o_CQ_ExecuteCommandLists = nullptr;

static PFN_CL_Close o_CL_Close = nullptr;
static PFN_CL_Reset o_CL_Reset = nullptr;
static PFN_CL_DrawInstanced o_CL_DrawInstanced = nullptr;
static PFN_CL_DrawIndexedInstanced o_CL_DrawIndexedInstanced = nullptr;
static PFN_CL_Dispatch o_CL_Dispatch = nullptr;
static PFN_CL_CopyTextureRegion o_CL_CopyTextureRegion = nullptr;
static PFN_CL_CopyResource o_CL_CopyResource = nullptr;
static PFN_CL_RSSetViewports o_CL_RSSetViewports = nullptr;
static PFN_CL_RSSetScissorRects o_CL_RSSetScissorRects = nullptr;
static PFN_CL_SetPipelineState o_CL_SetPipelineState = nullptr;
static PFN_CL_ResourceBarrier o_CL_ResourceBarrier = nullptr;
static PFN_CL_OMSetRenderTargets o_CL_OMSetRenderTargets = nullptr;
static PFN_CL_ClearDSV o_CL_ClearDSV = nullptr;
static PFN_CL_ClearRTV o_CL_ClearRTV = nullptr;
static PFN_CL_BeginEvent o_CL_BeginEvent = nullptr;
static PFN_CL_EndEvent o_CL_EndEvent = nullptr;
static PFN_CL_ExecuteIndirect o_CL_ExecuteIndirect = nullptr;
static PFN_CL_DispatchMesh o_CL_DispatchMesh = nullptr;

static PFN_Fac_CreateSwapChain o_Fac_CreateSwapChain = nullptr;
static PFN_Fac_CreateSwapChainForHwnd o_Fac_CreateSwapChainForHwnd = nullptr;
static PFN_SC_Present o_SC_Present = nullptr;
static PFN_SC_Present1 o_SC_Present1 = nullptr;

// ============================================================================
// GPU Profiler Initialization & Span Recording Helpers
// ============================================================================

static bool EnsureProfResources() {
    if (g_profInited.load(std::memory_order_acquire)) return true;
    std::lock_guard<std::mutex> lk(g_profInitMutex);
    if (g_profInited.load()) return true;
    if (!g_device || !g_directQueue) return false;

    if (FAILED(g_directQueue->GetTimestampFrequency(&g_tsFreq)) || g_tsFreq == 0) {
        Logf("[ERR] GetTimestampFrequency failed\n");
        return false;
    }
    if (FAILED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_profFence)))) {
        Logf("[ERR] CreateFence failed\n");
        return false;
    }
    g_profFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    D3D12_QUERY_HEAP_DESC qhd{};
    qhd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qhd.Count = MAX_TS_QUERIES;

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;

    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = (uint64_t)MAX_TS_QUERIES * sizeof(uint64_t);
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_UNKNOWN;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    for (uint32_t i = 0; i < NUM_RINGS; ++i) {
        auto& r = g_rings[i];
        if (FAILED(g_device->CreateQueryHeap(&qhd, IID_PPV_ARGS(&r.queryHeap)))) return false;
        if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&r.readbackBuf)))) return false;
        if (FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&r.alloc)))) return false;
        if (FAILED(o_Dev_CreateCommandList(g_device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, r.alloc, nullptr, IID_PPV_ARGS(&r.cmdList)))) return false;
        o_CL_Close(r.cmdList);
        r.spans.reserve(4096);
    }

    g_profInited.store(true, std::memory_order_release);
    Logf("[PROF] GPU Timestamp Profiler initialized (freq=%llu Hz, %u rings x %u queries)\n",
         (unsigned long long)g_tsFreq, NUM_RINGS, MAX_TS_QUERIES);
    return true;
}

static PassKey MakePassKey(const CmdListState* st, uint8_t opType) {
    PassKey k{};
    k.opType = opType;
    if (st->curPSO && opType <= 3) {
        std::shared_lock<std::shared_mutex> slk(g_metaMutex);
        auto it = g_psoMap.find(st->curPSO);
        if (it != g_psoMap.end()) {
            const auto& p = it->second;
            if (opType == 1 || p.isCompute) {
                k.primaryHash = p.csHash;
            } else if (p.isMesh || opType == 2) {
                k.primaryHash = p.psHash ? p.psHash : p.msHash;
                k.secondaryHash = p.msHash;
            } else {
                k.primaryHash = p.psHash ? p.psHash : p.vsHash;
                k.secondaryHash = p.vsHash;
            }
        }
    }
    if (opType == 0 || opType == 2 || opType == 3 || opType == 5) {
        if (st->numRTs > 0 && st->rtW > 0) {
            k.rtW = st->rtW; k.rtH = st->rtH; k.rtFmt = st->rtFmt; k.numRTs = st->numRTs;
        } else if (st->dsvW > 0) {
            k.rtW = st->dsvW; k.rtH = st->dsvH; k.rtFmt = st->dsvFmt; k.numRTs = 0; // 0 = depth-only
        }
    }
    return k;
}

static void CloseSpan(ID3D12GraphicsCommandList* cl, CmdListState* st) {
    if (!st->spanOpen) return;
    st->spanOpen = false;
    uint32_t ringIdx = st->spanRingIdx;
    auto& ring = g_rings[ringIdx];
    if (!ring.queryHeap) return;
    uint32_t endSlot = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
    if (endSlot < MAX_TS_QUERIES - 2) {
        cl->EndQuery(ring.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, endSlot);
        st->curSpan.endSlot = endSlot;
        std::lock_guard<std::mutex> lk(ring.spanMutex);
        ring.spans.push_back(st->curSpan);
    }
}

static void BeginOrExtendSpan(ID3D12GraphicsCommandList* cl, CmdListState* st, uint8_t opType) {
    if (!g_gpuProfArmed.load(std::memory_order_relaxed)) return;
    if (st->type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    uint32_t ringIdx = g_curRingIdx.load(std::memory_order_relaxed);
    auto& ring = g_rings[ringIdx];
    if (!ring.queryHeap) return;

    PassKey key = MakePassKey(st, opType);
    if (st->spanOpen) {
        if (st->spanRingIdx == ringIdx && st->curSpan.key == key && opType == 0) {
            st->curSpan.subDraws++;
            return;
        }
        CloseSpan(cl, st);
    }
    uint32_t startSlot = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
    if (startSlot >= MAX_TS_QUERIES - 4) return;
    cl->EndQuery(ring.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, startSlot);
    st->spanOpen = true;
    st->spanRingIdx = ringIdx;
    st->curSpan.startSlot = startSlot;
    st->curSpan.endSlot = UINT32_MAX;
    st->curSpan.subDraws = 1;
    st->curSpan.key = key;
    if (!st->eventStack.empty()) {
        strncpy(st->curSpan.eventName, st->eventStack.back().c_str(), sizeof(st->curSpan.eventName) - 1);
        st->curSpan.eventName[sizeof(st->curSpan.eventName) - 1] = '\0';
    } else {
        st->curSpan.eventName[0] = '\0';
    }
}

// ============================================================================
// Benchmark, GPU Profile Aggregation & Screenshot State
// ============================================================================

struct PassAccum {
    double totalMs = 0.0;
    uint64_t calls = 0;
    uint64_t subDraws = 0;
    std::string eventName;
};

struct ProfSession {
    bool benchActive = false;
    bool gpuActive = false;
    uint32_t targetFrames = 0;
    uint32_t collectedFrames = 0;
    std::string tag = "default";
    std::vector<double> frameTimesMs;
    std::vector<double> presentWaitMs;
    std::vector<double> gpuFrameMs;
    uint64_t sumDraws = 0, sumDispatches = 0, sumMesh = 0, sumInd = 0;
    uint64_t sumBarriers = 0, sumCopies = 0, sumClears = 0;
    uint64_t sumDirectSubmits = 0, sumComputeSubmits = 0, sumCmdLists = 0;
    uint32_t gpuFramesRead = 0;
    std::unordered_map<PassKey, PassAccum, PassKeyHash> passMap;
};

static ProfSession g_sess;
static std::vector<std::pair<PassKey, PassAccum>> g_lastHotPasses;
static std::string g_pendingShotTag;
static bool g_logEventsNextFrame = false;
static std::mutex g_eventLogMutex;
static std::vector<std::string> g_eventLogLines;

static std::atomic<uint64_t> g_totalPresents{0};
static double g_lastPresentEndMs = 0.0;
static double g_lastLiveWriteMs = 0.0;
static uint64_t g_liveFrameCount = 0;
static double g_liveFrameTimeSum = 0.0;
static double g_liveGpuMs = 0.0;
static uint32_t g_swapW = 0, g_swapH = 0;
static DXGI_FORMAT g_swapFmt = DXGI_FORMAT_UNKNOWN;
static HWND g_gameHwnd = nullptr;

// ============================================================================
// Virtual XInput Injection (IAT hook on ff7rebirth_.exe -> XINPUT1_3.dll)
// ============================================================================

using PFN_XInputGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
static PFN_XInputGetState o_XInputGetState = nullptr;
static std::mutex g_padMutex;
static WORD g_padButtons = 0;
static SHORT g_padLX = 0, g_padLY = 0, g_padRX = 0, g_padRY = 0;
static double g_padExpireMs = 0.0;
static uint32_t g_padPacket = 1;

static DWORD WINAPI hk_XInputGetState(DWORD userIdx, XINPUT_STATE* pState) {
    DWORD ret = o_XInputGetState ? o_XInputGetState(userIdx, pState) : ERROR_DEVICE_NOT_CONNECTED;
    if (userIdx == 0 && pState) {
        std::lock_guard<std::mutex> lk(g_padMutex);
        if (ret != ERROR_SUCCESS) {
            memset(pState, 0, sizeof(*pState));
            ret = ERROR_SUCCESS;
        }
        if (NowMs() < g_padExpireMs) {
            pState->dwPacketNumber = ++g_padPacket;
            pState->Gamepad.wButtons |= g_padButtons;
            if (g_padLX) pState->Gamepad.sThumbLX = g_padLX;
            if (g_padLY) pState->Gamepad.sThumbLY = g_padLY;
            if (g_padRX) pState->Gamepad.sThumbRX = g_padRX;
            if (g_padRY) pState->Gamepad.sThumbRY = g_padRY;
        } else {
            pState->dwPacketNumber = g_padPacket;
        }
    }
    return ret;
}

static void HookExeIAT(const char* targetDll, const char* targetFn, uint16_t targetOrd, void* hookFn, void** outOrig) {
    HMODULE base = GetModuleHandleW(nullptr);
    if (!base) return;
    auto* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt = (IMAGE_NT_HEADERS64*)((uint8_t*)base + dos->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    auto* imp = (IMAGE_IMPORT_DESCRIPTOR*)((uint8_t*)base + dir.VirtualAddress);
    for (; imp->Name; ++imp) {
        const char* dllName = (const char*)((uint8_t*)base + imp->Name);
        if (_stricmp(dllName, targetDll) != 0) continue;
        auto* origThunk = (IMAGE_THUNK_DATA64*)((uint8_t*)base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* iatThunk  = (IMAGE_THUNK_DATA64*)((uint8_t*)base + imp->FirstThunk);
        for (; origThunk->u1.AddressOfData; ++origThunk, ++iatThunk) {
            bool match = false;
            if (IMAGE_SNAP_BY_ORDINAL64(origThunk->u1.Ordinal)) {
                if (targetOrd && (origThunk->u1.Ordinal & 0xFFFF) == targetOrd) match = true;
            } else if (targetFn) {
                auto* ibn = (IMAGE_IMPORT_BY_NAME*)((uint8_t*)base + origThunk->u1.AddressOfData);
                if (strcmp((const char*)ibn->Name, targetFn) == 0) match = true;
            }
            if (match) {
                DWORD oldProt = 0;
                if (VirtualProtect(&iatThunk->u1.Function, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt)) {
                    if (outOrig && !*outOrig) *outOrig = (void*)iatThunk->u1.Function;
                    iatThunk->u1.Function = (ULONGLONG)hookFn;
                    VirtualProtect(&iatThunk->u1.Function, sizeof(void*), oldProt, &oldProt);
                    Logf("[HOOK] IAT %s!%s(@%u) hooked (%p -> %p)\n", targetDll, targetFn ? targetFn : "", targetOrd, outOrig ? *outOrig : nullptr, hookFn);
                }
                return;
            }
        }
    }
}

// ============================================================================
// UE4 IConsoleManager (GConsoleManager @ exeBase + 0x08640AF0)
// ============================================================================

static constexpr uintptr_t RVA_GCONSOLEMANAGER = 0x08640AF0ULL;

static void* FindUE4CVar(const char* name) {
    HMODULE base = GetModuleHandleW(nullptr);
    if (!base) return nullptr;
    void* mgr = *(void**)((uint8_t*)base + RVA_GCONSOLEMANAGER);
    if (!mgr) return nullptr;
    void** vtbl = *(void***)mgr;
    if (!vtbl) return nullptr;
    wchar_t wname[256] = {};
    for (size_t i = 0; i < 255 && name[i]; ++i) wname[i] = (wchar_t)(uint8_t)name[i];
    using PFN_FindCVar = void*(*)(void*, const wchar_t*, bool);
    auto fn = (PFN_FindCVar)vtbl[0xB0 / 8];
    return fn(mgr, wname, false);
}

static bool ReadUE4CVar(const char* name, int32_t& outI, float& outF) {
    void* cv = FindUE4CVar(name);
    if (!cv) return false;
    void** vtbl = *(void***)cv;
    if (!vtbl) return false;
    using PFN_AsData = void*(*)(void*);
    void* iData = ((PFN_AsData)vtbl[0x58 / 8])(cv);
    void* fData = ((PFN_AsData)vtbl[0x60 / 8])(cv);
    outI = iData ? *(int32_t*)iData : 0;
    outF = fData ? *(float*)fData : (iData ? (float)outI : 0.0f);
    if (!iData && fData) outI = (int32_t)outF;
    return true;
}

static bool SetUE4CVar(const char* name, const char* val) {
    void* cv = FindUE4CVar(name);
    if (!cv) return false;
    void** vtbl = *(void***)cv;
    if (!vtbl) return false;
    // Try direct write to TConsoleVariableData<int32/float> shadowed GT+RT values (bypasses ECVF_Cheat/ReadOnly in Shipping!)
    using PFN_AsData = void*(*)(void*);
    void* iData = ((PFN_AsData)vtbl[0x58 / 8])(cv);
    void* fData = ((PFN_AsData)vtbl[0x60 / 8])(cv);
    if (iData) {
        int32_t iv = atoi(val);
        ((int32_t*)iData)[0] = iv;
        ((int32_t*)iData)[1] = iv;
    }
    if (fData) {
        float fv = (float)atof(val);
        ((float*)fData)[0] = fv;
        ((float*)fData)[1] = fv;
    }
    // Also clear ECVF_Cheat|ECVF_ReadOnly (0x6) if present and invoke Set()
    using PFN_ClearFlags = void(*)(void*, uint32_t);
    ((PFN_ClearFlags)vtbl[0x28 / 8])(cv, 0x00000006u);
    wchar_t wval[256] = {};
    for (size_t i = 0; i < 255 && val[i]; ++i) wval[i] = (wchar_t)(uint8_t)val[i];
    using PFN_Set = void(*)(void*, const wchar_t*, uint32_t);
    ((PFN_Set)vtbl[0x80 / 8])(cv, wval, 0x0A000000u);
    return true;
}

static void DumpKeyCVars() {
    static const char* kVars[] = {
        "r.ScreenPercentage", "r.DynamicRes.OperationMode", "r.DynamicRes.MinScreenPercentage", "r.DynamicRes.MaxScreenPercentage",
        "r.DynamicRes.FrameTimeBudget", "r.TemporalAA.Upsampling", "r.TemporalAA.Algorithm", "r.DefaultFeature.AntiAliasing",
        "r.VSync", "t.MaxFPS", "r.OneFrameThreadLag", "r.GTSyncType", "r.FinishCurrentFrame",
        "r.EarlyZPass", "r.EarlyZPassOnlyMaterialMasking", "r.EarlyZPassMovable", "r.HZBOcclusion",
        "r.D3D12.AllowAsyncCompute", "r.RDG.AsyncCompute", "D3D12.CommandListBatchingMode",
        "D3D12.MaximumFrameLatency", "D3D12.SyncWithDWM", "D3D12.UseUpdateTexture3DComputeShader",
        "r.Shadow.MaxResolution", "r.Shadow.MaxCSMResolution", "r.Shadow.CSM.MaxCascades",
        "r.Shadow.DistanceScale", "r.Shadow.RadiusThreshold", "r.Shadow.CacheWholeSceneShadows",
        "r.Shadow.CachePreshadow", "r.Shadow.CSMDepthBoundsTest", "r.Shadow.FilterMethod",
        "r.Shadow.PerObject", "r.Shadow.MaxSoftKernelSize", "r.ShadowQuality",
        "r.VolumetricFog", "r.VolumetricFog.GridPixelSize", "r.VolumetricFog.GridSizeZ",
        "r.VolumetricFog.TemporalReprojection", "r.VolumetricFog.HistoryMissSupersampleCount",
        "r.VolumetricCloud", "r.VolumetricCloud.ViewRaySampleMaxCount",
        "r.AmbientOcclusionLevels", "r.AmbientOcclusionRadiusScale", "r.AmbientOcclusionStaticFraction",
        "r.AmbientOcclusion.Compute", "r.AmbientOcclusion.Denoiser.TemporalAccumulation",
        "r.SSR.Quality", "r.SSR.HalfResSceneColor", "r.SSR.Temporal", "r.SSR.MaxRoughness",
        "r.SSS.Scale", "r.SSS.SampleSet", "r.SSS.Quality", "r.SSS.HalfRes",
        "r.TranslucencyLightingVolumeDim", "r.SeparateTranslucency", "r.RefractionQuality",
        "r.BloomQuality", "r.DepthOfFieldQuality", "r.MotionBlurQuality", "r.PostProcessAAQuality",
        "r.ViewDistanceScale", "r.SkeletalMeshLODBias", "r.StaticMeshLODDistanceScale", "r.MipMapLODBias",
        "r.MaxAnisotropy", "r.Streaming.PoolSize", "r.Streaming.MaxTempMemoryAllowed", "r.Streaming.LimitPoolSizeToVRAM",
        "foliage.LODDistanceScale", "foliage.DensityScale", "grass.DensityScale",
        "r.ParallelBasePass", "r.ParallelShadows", "r.ParallelTranslucency", "r.ParallelVelocity",
        "r.RHICmdBypass", "r.RHICmdUseParallelAlgorithms", "r.RHICmdUseThread",
        "r.SceneColorFormat", "r.GBufferFormat", "r.MaterialQualityLevel", "sg.ViewDistanceQuality",
        "sg.AntiAliasingQuality", "sg.ShadowQuality", "sg.PostProcessQuality", "sg.TextureQuality",
        "sg.EffectsQuality", "sg.FoliageQuality", "sg.ShadingQuality"
    };
    FILE* f = fopen("Z:\\tmp\\ff7r_cvars.txt", "w");
    if (!f) return;
    for (const char* name : kVars) {
        int32_t iv = 0; float fv = 0.0f;
        if (ReadUE4CVar(name, iv, fv)) {
            fprintf(f, "%-48s int=%-10d float=%.4f\n", name, iv, fv);
        } else {
            fprintf(f, "%-48s <not found>\n", name);
        }
    }
    fclose(f);
    Logf("[CVAR] Dumped key CVars to Z:\\tmp\\ff7r_cvars.txt\n");
}

// ============================================================================
// Screenshot Capture (D3D12 Backbuffer -> Readback -> 24-bit BMP)
// ============================================================================

static void CaptureScreenshot(IDXGISwapChain* sc, const std::string& tag) {
    if (!g_device || !g_directQueue || !sc) {
        Logf("[SHOT] Skipped '%s' (missing device/queue/swapchain)\n", tag.c_str());
        return;
    }
    if (!EnsureProfResources()) return;

    IDXGISwapChain3* sc3 = nullptr;
    UINT bbIdx = 0;
    if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) {
        bbIdx = sc3->GetCurrentBackBufferIndex();
        sc3->Release();
    }

    ID3D12Resource* bb = nullptr;
    if (FAILED(sc->GetBuffer(bbIdx, IID_PPV_ARGS(&bb))) || !bb) {
        Logf("[SHOT] GetBuffer(%u) failed\n", bbIdx);
        return;
    }

    D3D12_RESOURCE_DESC desc = SafeGetResourceDesc(bb);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT numRows = 0;
    UINT64 rowSize = 0, totalBytes = 0;
    g_device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &numRows, &rowSize, &totalBytes);

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC rbDesc{};
    rbDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rbDesc.Width = totalBytes;
    rbDesc.Height = 1;
    rbDesc.DepthOrArraySize = 1;
    rbDesc.MipLevels = 1;
    rbDesc.Format = DXGI_FORMAT_UNKNOWN;
    rbDesc.SampleDesc.Count = 1;
    rbDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    ID3D12Resource* rb = nullptr;
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12GraphicsCommandList* cl = nullptr;
    if (FAILED(g_device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rbDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb))) ||
        FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
        FAILED(o_Dev_CreateCommandList(g_device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&cl)))) {
        Logf("[SHOT] Resource creation failed\n");
        if (cl) cl->Release();
        if (alloc) alloc->Release();
        if (rb) rb->Release();
        bb->Release();
        return;
    }

    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = bb;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    o_CL_ResourceBarrier(cl, 1, &b);

    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = bb;
    src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.SubresourceIndex = 0;
    dst.pResource = rb;
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dst.PlacedFootprint = fp;
    o_CL_CopyTextureRegion(cl, &dst, 0, 0, 0, &src, nullptr);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    o_CL_ResourceBarrier(cl, 1, &b);

    o_CL_Close(cl);
    ID3D12CommandList* lists[] = { cl };
    o_CQ_ExecuteCommandLists(g_directQueue, 1, lists);

    uint64_t fv = g_profFenceVal.fetch_add(1) + 1;
    g_directQueue->Signal(g_profFence, fv);
    if (g_profFence->GetCompletedValue() < fv) {
        g_profFence->SetEventOnCompletion(fv, g_profFenceEvent);
        WaitForSingleObject(g_profFenceEvent, 5000);
    }

    void* mapped = nullptr;
    D3D12_RANGE rr{ 0, (SIZE_T)totalBytes };
    if (SUCCEEDED(rb->Map(0, &rr, &mapped)) && mapped) {
        uint32_t w = (uint32_t)desc.Width;
        uint32_t h = desc.Height;
        uint32_t rowStride = ((w * 3 + 3) & ~3u);
        uint32_t imgSize = rowStride * h;
        std::vector<uint8_t> bmp(54 + imgSize, 0);
        // BMP Header
        bmp[0] = 'B'; bmp[1] = 'M';
        uint32_t fileSize = 54 + imgSize;
        memcpy(&bmp[2], &fileSize, 4);
        uint32_t pixOff = 54;
        memcpy(&bmp[10], &pixOff, 4);
        uint32_t hdrSz = 40;
        memcpy(&bmp[14], &hdrSz, 4);
        memcpy(&bmp[18], &w, 4);
        int32_t negH = -(int32_t)h; // top-down
        memcpy(&bmp[22], &negH, 4);
        uint16_t planes = 1, bpp = 24;
        memcpy(&bmp[26], &planes, 2);
        memcpy(&bmp[28], &bpp, 2);
        memcpy(&bmp[34], &imgSize, 4);

        const uint8_t* srcBase = (const uint8_t*)mapped;
        DXGI_FORMAT fmt = desc.Format;
        auto halfToFloat = [](uint16_t bits) -> float {
            uint32_t sign = (bits >> 15) & 1;
            uint32_t exp = (bits >> 10) & 0x1F;
            uint32_t mant = bits & 0x3FF;
            if (exp == 0) return 0.0f;
            if (exp == 31) return 1.0f;
            uint32_t f = (sign << 31) | ((exp + 112) << 23) | (mant << 13);
            float out; memcpy(&out, &f, 4);
            return out;
        };
        auto f2b = [](float v) -> uint8_t {
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            return (uint8_t)(v * 255.0f + 0.5f);
        };

        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* srow = srcBase + (size_t)y * fp.Footprint.RowPitch;
            uint8_t* drow = &bmp[54 + (size_t)y * rowStride];
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t r = 0, g = 0, bl = 0;
                if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM || fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
                    r = srow[x*4 + 0]; g = srow[x*4 + 1]; bl = srow[x*4 + 2];
                } else if (fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
                    bl = srow[x*4 + 0]; g = srow[x*4 + 1]; r = srow[x*4 + 2];
                } else if (fmt == DXGI_FORMAT_R10G10B10A2_UNORM) {
                    uint32_t v = ((const uint32_t*)srow)[x];
                    r = (uint8_t)(((v >> 0) & 0x3FF) * 255 / 1023);
                    g = (uint8_t)(((v >> 10) & 0x3FF) * 255 / 1023);
                    bl = (uint8_t)(((v >> 20) & 0x3FF) * 255 / 1023);
                } else if (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT) {
                    const uint16_t* p16 = (const uint16_t*)(srow + x*8);
                    float rf = halfToFloat(p16[0]), gf = halfToFloat(p16[1]), bf = halfToFloat(p16[2]);
                    // Simple Reinhard + sRGB gamma for readable HDR preview
                    rf = powf(rf / (1.0f + rf), 1.0f / 2.2f);
                    gf = powf(gf / (1.0f + gf), 1.0f / 2.2f);
                    bf = powf(bf / (1.0f + bf), 1.0f / 2.2f);
                    r = f2b(rf); g = f2b(gf); bl = f2b(bf);
                }
                drow[x*3 + 0] = bl;
                drow[x*3 + 1] = g;
                drow[x*3 + 2] = r;
            }
        }
        rb->Unmap(0, nullptr);

        char path[256];
        snprintf(path, sizeof(path), "Z:\\tmp\\ff7r_shot_%s.bmp", tag.c_str());
        FILE* f = fopen(path, "wb");
        if (f) {
            fwrite(bmp.data(), 1, bmp.size(), f);
            fclose(f);
            Logf("[SHOT] Saved %s (%ux%u fmt=%u)\n", path, w, h, (unsigned)fmt);
        }
    }

    cl->Release();
    alloc->Release();
    rb->Release();
    bb->Release();
}

// ============================================================================
// Report Generation & Shader Dumping
// ============================================================================

static void DumpHotShaders(uint32_t maxCount) {
    CreateDirectoryA(DUMP_DIR, nullptr);
    char manPath[256];
    snprintf(manPath, sizeof(manPath), "%s\\manifest.txt", DUMP_DIR);
    FILE* mf = fopen(manPath, "w");
    uint32_t dumped = 0;
    std::unordered_set<uint64_t> seen;

    for (const auto& kv : g_lastHotPasses) {
        if (dumped >= maxCount) break;
        const auto& k = kv.first;
        const auto& acc = kv.second;
        uint64_t hashes[2] = { k.primaryHash, k.secondaryHash };
        for (uint64_t h : hashes) {
            if (h == 0 || seen.count(h)) continue;
            seen.insert(h);
            std::shared_lock<std::shared_mutex> slk(g_metaMutex);
            auto it = g_shaderBlobs.find(h);
            if (it == g_shaderBlobs.end() || it->second.bytecode.empty()) continue;
            char fpath[256];
            snprintf(fpath, sizeof(fpath), "%s\\%s_%016llx.dxil", DUMP_DIR, it->second.stage, (unsigned long long)h);
            FILE* sf = fopen(fpath, "wb");
            if (sf) {
                fwrite(it->second.bytecode.data(), 1, it->second.bytecode.size(), sf);
                fclose(sf);
            }
            if (mf) {
                double n = std::max<uint32_t>(1, g_sess.gpuFramesRead ? g_sess.gpuFramesRead : 1);
                fprintf(mf, "%s_%016llx  size=%zu  ms/f=%.3f  calls/f=%.1f  RT=%ux%u(f%u,n%u)  op=%u  evt=%s\n",
                        it->second.stage, (unsigned long long)h, it->second.bytecode.size(),
                        acc.totalMs / n, (double)acc.calls / n,
                        k.rtW, k.rtH, k.rtFmt, k.numRTs, k.opType, acc.eventName.c_str());
            }
            dumped++;
        }
    }
    if (mf) fclose(mf);
    Logf("[DUMP] Dumped %u unique hot shaders to %s\n", dumped, DUMP_DIR);
}

static void WriteSessionReport(bool isGpu) {
    char path[256];
    snprintf(path, sizeof(path), "Z:\\tmp\\ff7r_%s_%s.txt", isGpu ? "gpu" : "bench", g_sess.tag.c_str());
    FILE* f = fopen(path, "w");
    if (!f) return;

    auto pct = [](std::vector<double> v, double p) -> double {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        size_t idx = std::min(v.size() - 1, (size_t)(p * (double)(v.size() - 1)));
        return v[idx];
    };
    auto avg = [](const std::vector<double>& v) -> double {
        if (v.empty()) return 0.0;
        double s = 0.0;
        for (double x : v) s += x;
        return s / (double)v.size();
    };

    double ftAvg = avg(g_sess.frameTimesMs);
    double ftP50 = pct(g_sess.frameTimesMs, 0.50);
    double ftP95 = pct(g_sess.frameTimesMs, 0.95);
    double ftP99 = pct(g_sess.frameTimesMs, 0.99);
    double ftMax = pct(g_sess.frameTimesMs, 1.00);
    double pwAvg = avg(g_sess.presentWaitMs);
    double fps = ftAvg > 0.001 ? 1000.0 / ftAvg : 0.0;
    double nf = std::max<double>(1.0, (double)g_sess.collectedFrames);

    fprintf(f, "=== FF7RDeckOpt v1 %s Report (%u frames, tag=%s) ===\n",
            isGpu ? "GPU Profile" : "Clean Bench", g_sess.collectedFrames, g_sess.tag.c_str());
    fprintf(f, "  SwapChain    : %ux%u fmt=%u\n", g_swapW, g_swapH, (unsigned)g_swapFmt);
    fprintf(f, "  FPS          : %.2f (p50=%.2f, 1%% low=%.2f)\n",
            fps, ftP50 > 0.001 ? 1000.0 / ftP50 : 0.0, ftP99 > 0.001 ? 1000.0 / ftP99 : 0.0);
    fprintf(f, "  Frame Time   : avg=%.3f ms | p50=%.3f ms | p95=%.3f ms | p99=%.3f ms | max=%.3f ms\n",
            ftAvg, ftP50, ftP95, ftP99, ftMax);
    fprintf(f, "  Present Wait : avg=%.3f ms | CPU+Submit=%.3f ms\n", pwAvg, std::max(0.0, ftAvg - pwAvg));
    fprintf(f, "  API/frame    : Draws=%.1f Disp=%.1f Mesh=%.1f ExecInd=%.1f Barriers=%.1f Copies=%.1f Clears=%.1f\n",
            g_sess.sumDraws / nf, g_sess.sumDispatches / nf, g_sess.sumMesh / nf,
            g_sess.sumInd / nf, g_sess.sumBarriers / nf, g_sess.sumCopies / nf, g_sess.sumClears / nf);
    fprintf(f, "  Queues/frame : DirectSubmits=%.1f ComputeSubmits=%.1f CmdLists=%.1f\n",
            g_sess.sumDirectSubmits / nf, g_sess.sumComputeSubmits / nf, g_sess.sumCmdLists / nf);

    if (isGpu && g_sess.gpuFramesRead > 0) {
        double gpuAvg = avg(g_sess.gpuFrameMs);
        double gpuP50 = pct(g_sess.gpuFrameMs, 0.50);
        double gpuP95 = pct(g_sess.gpuFrameMs, 0.95);
        double gpuP99 = pct(g_sess.gpuFrameMs, 0.99);
        double gn = (double)g_sess.gpuFramesRead;

        std::vector<std::pair<PassKey, PassAccum>> sorted(g_sess.passMap.begin(), g_sess.passMap.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
            return a.second.totalMs > b.second.totalMs;
        });
        g_lastHotPasses = sorted;

        double sumPassMs = 0.0;
        for (const auto& kv : sorted) sumPassMs += kv.second.totalMs / gn;

        fprintf(f, "\n  GPU Frame    : avg=%.3f ms | p50=%.3f ms | p95=%.3f ms | p99=%.3f ms (n=%u)\n",
                gpuAvg, gpuP50, gpuP95, gpuP99, g_sess.gpuFramesRead);
        fprintf(f, "  Sum of Passes: %.3f ms (%.1f%% of GPU frame, %zu unique passes)\n\n",
                sumPassMs, gpuAvg > 0.001 ? 100.0 * sumPassMs / gpuAvg : 0.0, sorted.size());

        fprintf(f, "  Top 60 GPU Passes (ms/frame):\n");
        fprintf(f, "  %-24s %7s %6s %7s %8s  %-18s %s\n",
                "Pass / Shader", "ms/f", "%GPU", "spans/f", "draws/f", "RT/Target", "Event / Secondary");
        fprintf(f, "  -----------------------------------------------------------------------------------------------------\n");

        static const char* opNames[] = { "DRAW", "CS", "MESH", "IND", "COPY", "CLR" };
        size_t lim = std::min<size_t>(60, sorted.size());
        for (size_t i = 0; i < lim; ++i) {
            const auto& k = sorted[i].first;
            const auto& a = sorted[i].second;
            double msf = a.totalMs / gn;
            double pctGpu = gpuAvg > 0.001 ? 100.0 * msf / gpuAvg : 0.0;
            char name[32];
            if (k.opType == 4) snprintf(name, sizeof(name), "CopyResource/Region");
            else if (k.opType == 5) snprintf(name, sizeof(name), "ClearRTV/DSV");
            else if (k.opType == 1) snprintf(name, sizeof(name), "CS_%016llx", (unsigned long long)k.primaryHash);
            else if (k.opType == 2) snprintf(name, sizeof(name), "MS_%016llx", (unsigned long long)k.primaryHash);
            else if (k.opType == 3) snprintf(name, sizeof(name), "IN_%016llx", (unsigned long long)k.primaryHash);
            else if (k.numRTs == 0 && k.rtW > 0) snprintf(name, sizeof(name), "DP_%016llx", (unsigned long long)k.primaryHash);
            else snprintf(name, sizeof(name), "PS_%016llx", (unsigned long long)k.primaryHash);

            char rtStr[32];
            if (k.opType == 1) snprintf(rtStr, sizeof(rtStr), "compute");
            else if (k.opType == 4) snprintf(rtStr, sizeof(rtStr), "-");
            else if (k.numRTs == 0 && k.rtW > 0) snprintf(rtStr, sizeof(rtStr), "D:%ux%u f%u", k.rtW, k.rtH, k.rtFmt);
            else if (k.rtW > 0) snprintf(rtStr, sizeof(rtStr), "%ux%u f%u x%u", k.rtW, k.rtH, k.rtFmt, k.numRTs);
            else snprintf(rtStr, sizeof(rtStr), "%s", opNames[k.opType % 6]);

            char extra[96];
            if (!a.eventName.empty()) {
                snprintf(extra, sizeof(extra), "[%s] s=%08llx", a.eventName.c_str(), (unsigned long long)(k.secondaryHash & 0xFFFFFFFFULL));
            } else if (k.secondaryHash) {
                snprintf(extra, sizeof(extra), "vs/ms=%016llx", (unsigned long long)k.secondaryHash);
            } else {
                extra[0] = '\0';
            }

            fprintf(f, "  %-24s %7.3f %5.1f%% %7.1f %8.1f  %-18s %s\n",
                    name, msf, pctGpu, (double)a.calls / gn, (double)a.subDraws / gn, rtStr, extra);
        }
    }
    fclose(f);
    Logf("[PROF] Wrote %s (avg=%.2f fps, %.3f ms)\n", path, fps, ftAvg);
}

static void ReadbackRing(uint32_t idx) {
    auto& r = g_rings[idx];
    if (!r.active) return;
    if (g_profFence->GetCompletedValue() < r.fenceVal) {
        g_profFence->SetEventOnCompletion(r.fenceVal, g_profFenceEvent);
        WaitForSingleObject(g_profFenceEvent, 2000);
    }
    void* mapped = nullptr;
    D3D12_RANGE rr{ 0, (SIZE_T)r.usedQueries * sizeof(uint64_t) };
    if (SUCCEEDED(r.readbackBuf->Map(0, &rr, &mapped)) && mapped) {
        const uint64_t* ts = (const uint64_t*)mapped;
        double invFreqMs = 1000.0 / (double)g_tsFreq;

        uint64_t minTs = UINT64_MAX, maxTs = 0;
        {
            std::lock_guard<std::mutex> lk(r.spanMutex);
            if (g_sess.gpuActive) g_sess.gpuFramesRead++;
            for (const auto& sp : r.spans) {
                if (sp.startSlot < r.usedQueries && sp.endSlot < r.usedQueries) {
                    uint64_t t0 = ts[sp.startSlot];
                    uint64_t t1 = ts[sp.endSlot];
                    if (t1 > t0) {
                        if (t0 < minTs) minTs = t0;
                        if (t1 > maxTs) maxTs = t1;
                        double ms = (double)(t1 - t0) * invFreqMs;
                        if (g_sess.gpuActive && ms > 0.0 && ms < 200.0) {
                            auto& acc = g_sess.passMap[sp.key];
                            acc.totalMs += ms;
                            acc.calls += 1;
                            acc.subDraws += sp.subDraws;
                            if (acc.eventName.empty() && sp.eventName[0]) acc.eventName = sp.eventName;
                        }
                    }
                }
            }
        }
        if (maxTs > minTs) {
            double gms = (double)(maxTs - minTs) * invFreqMs;
            if (gms > 0.01 && gms < 500.0) {
                g_liveGpuMs = gms;
                if (g_sess.gpuActive) g_sess.gpuFrameMs.push_back(gms);
            }
        }
        // If this ring holds a completed frame trace, write Z:\tmp\ff7r_trace.txt!
        if (!g_traceEntries.empty() && idx == g_traceRingIdx) {
            std::lock_guard<std::mutex> lk(g_traceMutex);
            std::sort(g_traceEntries.begin(), g_traceEntries.end(),
                      [](const TraceEntry& a, const TraceEntry& b) { return a.seq < b.seq; });
            FILE* tf = fopen("Z:\\tmp\\ff7r_trace.txt", "w");
            if (tf) {
                static const char* opStr[] = { "DRAW", "CS", "MESH", "IND", "COPY", "CLR" };
                fprintf(tf, "seq   op   gpu_ms   primary_hash     sec_hash         RT                  VP(x,y,w,h)             args(x,y,z)\n");
                fprintf(tf, "--------------------------------------------------------------------------------------------------------------------\n");
                for (const auto& te : g_traceEntries) {
                    double ms = 0.0;
                    if (te.startSlot < r.usedQueries && te.endSlot < r.usedQueries && ts[te.endSlot] > ts[te.startSlot]) {
                        ms = (double)(ts[te.endSlot] - ts[te.startSlot]) * invFreqMs;
                    }
                    fprintf(tf, "%4u  %-4s %7.3f  %016llx %016llx %4ux%-4u f%-2u x%-1u  (%4d,%4d %4dx%-4d)  (%u,%u,%u)\n",
                            te.seq, opStr[te.opType % 6], ms,
                            (unsigned long long)te.primaryHash, (unsigned long long)te.secondaryHash,
                            te.rtW, te.rtH, te.rtFmt, te.numRTs,
                            te.vpX, te.vpY, te.vpW, te.vpH,
                            te.argX, te.argY, te.argZ);
                }
                fclose(tf);
                Logf("[TRACE] Wrote %zu trace entries to Z:\\tmp\\ff7r_trace.txt\n", g_traceEntries.size());
            }
            g_traceEntries.clear();
        }
        r.readbackBuf->Unmap(0, nullptr);
    }
    r.active = false;
    {
        std::lock_guard<std::mutex> lk(r.spanMutex);
        r.spans.clear();
    }
}

static void ApplyAutoCVars(uint64_t fidx) {
    if (!g_opt.masterEnable.load(std::memory_order_relaxed)) return;
    if (fidx < 120 || (fidx % 180) != 0) return;
    auto ensureIntVal = [](const char* name, int target) {
        int32_t iv = 0; float fv = 0.0f;
        if (ReadUE4CVar(name, iv, fv) && iv != target) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%d", target);
            if (SetUE4CVar(name, buf)) {
                Logf("[CVAR-AUTO] %s: %d -> %d\n", name, iv, target);
            }
        }
    };
    auto ensureInt = [&](const char* name, int target) {
        if (target <= 0) return;
        ensureIntVal(name, target);
    };
    auto ensureFloatVal = [](const char* name, float target) {
        int32_t iv = 0; float fv = 0.0f;
        if (ReadUE4CVar(name, iv, fv) && fabsf(fv - target) > 0.005f) {
            char buf[32];
            snprintf(buf, sizeof(buf), "%.3f", target);
            if (SetUE4CVar(name, buf)) {
                Logf("[CVAR-AUTO] %s: %.3f -> %.3f\n", name, fv, target);
            }
        }
    };
    if (g_opt.antiStutterStreaming.load(std::memory_order_relaxed) != 0) {
        ensureInt("r.Streaming.AmortizeCPUToGPUCopy", 1);
        ensureInt("r.Streaming.MaxNumTexturesToStreamPerFrame", 2);
        ensureInt("r.Streaming.MaxTempMemoryAllowed", 100);
        ensureInt("r.Streaming.PoolSize", 3200);
        ensureInt("r.Streaming.UseFixedPoolSize", 1);
    }
    ensureInt("r.Shadow.MaxCSMResolution", g_opt.shadowCSMRes.load(std::memory_order_relaxed));
    ensureInt("r.DynamicRes.MinScreenPercentage", g_opt.drsMinPct.load(std::memory_order_relaxed));
    ensureInt("r.DynamicRes.FrameTimeBudget", g_opt.drsBudgetMs.load(std::memory_order_relaxed));
    if (g_opt.balancedQualityCVars.load(std::memory_order_relaxed) != 0) {
        ensureIntVal("r.MotionBlurQuality", 0);
        ensureIntVal("r.SSR.Quality", 2);
        ensureIntVal("r.BloomQuality", 3);
        ensureIntVal("r.DepthOfFieldQuality", 1);
        ensureIntVal("r.Shadow.MaxResolution", 1024);
        ensureFloatVal("r.ViewDistanceScale", 0.85f);
        ensureFloatVal("r.StaticMeshLODDistanceScale", 1.25f);
    }
}

static void PollCommandFile() {
    FILE* f = fopen(CMD_PATH, "r");
    if (!f) return;
    char line[256] = {};
    if (fgets(line, sizeof(line), f)) {
        fclose(f);
        DeleteFileA(CMD_PATH);
        // Strip newline
        size_t len = strlen(line);
        while (len > 0 && (line[len-1] == '\n' || line[len-1] == '\r' || line[len-1] == ' ')) line[--len] = '\0';
        Logf("[CMD] Received: '%s'\n", line);

        char cmd[64] = {}, arg1[64] = {}, arg2[64] = {};
        int n = sscanf(line, "%63s %63s %63s", cmd, arg1, arg2);
        if (n >= 1) {
            if (strcmp(cmd, "shot") == 0) {
                g_pendingShotTag = (n >= 2) ? arg1 : "snap";
            } else if (strcmp(cmd, "bench") == 0) {
                g_sess = ProfSession{};
                g_sess.benchActive = true;
                g_sess.targetFrames = (n >= 2) ? std::max(10, atoi(arg1)) : 180;
                g_sess.tag = (n >= 3) ? arg2 : "run";
                g_gpuProfArmed.store(false, std::memory_order_release);
                Logf("[CMD] Starting clean bench (%u frames, tag=%s)\n", g_sess.targetFrames, g_sess.tag.c_str());
            } else if (strcmp(cmd, "gpu") == 0) {
                if (EnsureProfResources()) {
                    g_sess = ProfSession{};
                    g_sess.gpuActive = true;
                    g_sess.targetFrames = (n >= 2) ? std::max(10, atoi(arg1)) : 60;
                    g_sess.tag = (n >= 3) ? arg2 : "run";
                    g_gpuProfArmed.store(true, std::memory_order_release);
                    Logf("[CMD] Starting GPU timestamp profile (%u frames, tag=%s)\n", g_sess.targetFrames, g_sess.tag.c_str());
                }
            } else if (strcmp(cmd, "dump") == 0) {
                uint32_t cnt = (n >= 2) ? (uint32_t)std::max(1, atoi(arg1)) : 60;
                DumpHotShaders(cnt);
            } else if (strcmp(cmd, "events") == 0) {
                g_logEventsNextFrame = true;
                std::lock_guard<std::mutex> lk(g_eventLogMutex);
                g_eventLogLines.clear();
            } else if (strcmp(cmd, "pad") == 0 && n >= 2) {
                WORD btn = 0;
                if (_stricmp(arg1, "a") == 0) btn = XINPUT_GAMEPAD_A;
                else if (_stricmp(arg1, "b") == 0) btn = XINPUT_GAMEPAD_B;
                else if (_stricmp(arg1, "x") == 0) btn = XINPUT_GAMEPAD_X;
                else if (_stricmp(arg1, "y") == 0) btn = XINPUT_GAMEPAD_Y;
                else if (_stricmp(arg1, "up") == 0) btn = XINPUT_GAMEPAD_DPAD_UP;
                else if (_stricmp(arg1, "down") == 0) btn = XINPUT_GAMEPAD_DPAD_DOWN;
                else if (_stricmp(arg1, "left") == 0) btn = XINPUT_GAMEPAD_DPAD_LEFT;
                else if (_stricmp(arg1, "right") == 0) btn = XINPUT_GAMEPAD_DPAD_RIGHT;
                else if (_stricmp(arg1, "start") == 0) btn = XINPUT_GAMEPAD_START;
                else if (_stricmp(arg1, "back") == 0) btn = XINPUT_GAMEPAD_BACK;
                else if (_stricmp(arg1, "lb") == 0) btn = XINPUT_GAMEPAD_LEFT_SHOULDER;
                else if (_stricmp(arg1, "rb") == 0) btn = XINPUT_GAMEPAD_RIGHT_SHOULDER;
                int ms = (n >= 3) ? std::max(50, atoi(arg2)) : 180;
                std::lock_guard<std::mutex> lk(g_padMutex);
                g_padButtons = btn; g_padLX = g_padLY = g_padRX = g_padRY = 0;
                g_padExpireMs = NowMs() + ms;
                Logf("[PAD] Pressed %s (0x%04x) for %d ms\n", arg1, btn, ms);
            } else if (strcmp(cmd, "stick") == 0) {
                char which[16] = {}; int sx = 0, sy = 0, ms = 1000;
                if (sscanf(line, "%*s %15s %d %d %d", which, &sx, &sy, &ms) >= 3) {
                    std::lock_guard<std::mutex> lk(g_padMutex);
                    g_padButtons = 0; g_padLX = g_padLY = g_padRX = g_padRY = 0;
                    if (which[0] == 'l' || which[0] == 'L') { g_padLX = (SHORT)sx; g_padLY = (SHORT)sy; }
                    else { g_padRX = (SHORT)sx; g_padRY = (SHORT)sy; }
                    g_padExpireMs = NowMs() + ms;
                    Logf("[PAD] Stick %s (%d, %d) for %d ms\n", which, sx, sy, ms);
                }
            } else if (strcmp(cmd, "trace") == 0) {
                if (EnsureProfResources()) {
                    std::lock_guard<std::mutex> lk(g_traceMutex);
                    g_traceEntries.clear();
                    g_traceSeq.store(0);
                    g_traceArmed.store(true, std::memory_order_release);
                    g_gpuProfArmed.store(true, std::memory_order_release);
                    Logf("[CMD] Armed 1-frame detailed GPU trace\n");
                }
            } else if (strcmp(cmd, "spikes") == 0) {
                uint32_t cnt = (n >= 2) ? (uint32_t)std::max(10, atoi(arg1)) : 240;
                if (g_spikeFile) { fclose(g_spikeFile); g_spikeFile = nullptr; }
                g_spikeFile = fopen("Z:\\tmp\\ff7r_spikes.txt", "w");
                if (g_spikeFile) {
                    fprintf(g_spikeFile, "# frame dt_ms present_ms exec_ms pso_ms pso_cnt copies draws dispatches\n");
                    fflush(g_spikeFile);
                }
                g_spikeFramesLeft.store(cnt, std::memory_order_release);
                Logf("[CMD] Armed SpikeTracer for %u frames -> Z:\\tmp\\ff7r_spikes.txt\n", cnt);
            } else if (strcmp(cmd, "opt") == 0 && n >= 3) {
                if (strcmp(arg1, "master") == 0) g_opt.masterEnable.store(atoi(arg2) != 0);
                else if (strcmp(arg1, "skip") == 0) g_opt.diagSkipHash.store(strtoull(arg2, nullptr, 16));
                else if (strcmp(arg1, "tlv_rate") == 0) g_opt.tlvRate.store(std::max(1, atoi(arg2)));
                else if (strcmp(arg1, "shadow_far") == 0) {
                    int v = std::max(1, atoi(arg2));
                    g_opt.shadowFarRate.store(v);
                    g_shadowFarCacheValid.store(false);
                }
                else if (strcmp(arg1, "fog_rate") == 0) g_opt.fogInjectRate.store(std::max(1, atoi(arg2)));
                else if (strcmp(arg1, "fog_full_rate") == 0) g_opt.fogFullRate.store(std::max(1, atoi(arg2)));
                else if (strcmp(arg1, "fog_sh") == 0) g_opt.fogShaderOpt.store(atoi(arg2));
                else if (strcmp(arg1, "shadow_slice") == 0) {
                    g_opt.shadowFarSlice.store(atoi(arg2));
                    g_shadowFarCacheValid.store(false);
                }
                else if (strcmp(arg1, "tlv_filter") == 0) g_opt.tlvFilterOpt.store(atoi(arg2));
                else if (strcmp(arg1, "refl") == 0) g_opt.reflOpt.store(atoi(arg2));
                else if (strcmp(arg1, "ple") == 0) g_opt.pleOpt.store(atoi(arg2));
                else if (strcmp(arg1, "ple_rate") == 0) g_opt.pleRate.store(std::max(1, atoi(arg2)));
                else if (strcmp(arg1, "contact_opt") == 0) g_opt.contactOpt.store(atoi(arg2));
                else if (strcmp(arg1, "shadow_pcf") == 0) g_opt.shadowPCFOpt.store(atoi(arg2));
                else if (strcmp(arg1, "shadow_lod") == 0) g_opt.shadowLODOpt.store(atoi(arg2));
                else if (strcmp(arg1, "taa") == 0) g_opt.taaOpt.store(atoi(arg2));
                else if (strcmp(arg1, "gtao") == 0) g_opt.gtaoOpt.store(atoi(arg2));
                else if (strcmp(arg1, "mesh_cull") == 0) g_opt.meshCullOpt.store(atoi(arg2));
                else if (strcmp(arg1, "pace") == 0) { g_opt.framePaceFps.store(atoi(arg2)); g_paceNextTargetMs = 0.0; }
                else if (strcmp(arg1, "balanced_cvars") == 0) g_opt.balancedQualityCVars.store(atoi(arg2));
                else if (strcmp(arg1, "all") == 0) {
                    int on = atoi(arg2);
                    g_opt.masterEnable.store(true);
                    g_opt.tlvFilterOpt.store(on ? 1 : 0);
                    g_opt.tlvRate.store(on ? 4 : 1);
                    g_opt.shadowFarRate.store(on ? 4 : 1);
                    g_opt.shadowFarSlice.store(0);
                    g_opt.shadowPCFOpt.store(on ? 1 : 0);
                    g_opt.fogInjectRate.store(1);
                    g_opt.fogFullRate.store(on ? 3 : 1);
                    g_opt.fogShaderOpt.store(on ? 2 : 0);
                    g_opt.reflOpt.store(on ? 5 : 0);
                    g_opt.pleOpt.store(on ? 3 : 0);
                    g_opt.pleRate.store(on ? 2 : 1);
                    g_opt.contactOpt.store(0);
                    g_opt.gtaoOpt.store(on ? 2 : 0);
                    g_opt.taaOpt.store(0);
                    g_opt.meshCullOpt.store(on ? 3 : 0);
                    g_shadowFarCacheValid.store(false);
                }
                Logf("[OPT] Set %s = %s\n", arg1, arg2);
            } else if (strcmp(cmd, "cvar_dump") == 0) {
                DumpKeyCVars();
            } else if (strcmp(cmd, "cvar_get") == 0 && n >= 2) {
                int32_t iv = 0; float fv = 0.0f;
                if (ReadUE4CVar(arg1, iv, fv)) Logf("[CVAR] %s = int:%d float:%.4f\n", arg1, iv, fv);
                else Logf("[CVAR] %s NOT FOUND\n", arg1);
            } else if (strcmp(cmd, "cvar_set") == 0 && n >= 3) {
                if (SetUE4CVar(arg1, arg2)) {
                    int32_t iv = 0; float fv = 0.0f;
                    ReadUE4CVar(arg1, iv, fv);
                    Logf("[CVAR] Set %s = %s (now int:%d float:%.4f)\n", arg1, arg2, iv, fv);
                } else {
                    Logf("[CVAR] Set %s FAILED (not found)\n", arg1);
                }
            }
        }
    } else {
        fclose(f);
        DeleteFileA(CMD_PATH);
    }
}

// ============================================================================
// Command List Vtable Hooks
// ============================================================================

static void RecordTraceBegin(ID3D12GraphicsCommandList* cl, CmdListState* st, uint8_t opType,
                             uint32_t ax, uint32_t ay, uint32_t az, uint32_t& outStartSlot) {
    outStartSlot = UINT32_MAX;
    if (!g_traceArmed.load(std::memory_order_relaxed)) return;
    if (st->type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    uint32_t ringIdx = g_curRingIdx.load(std::memory_order_relaxed);
    auto& ring = g_rings[ringIdx];
    if (!ring.queryHeap) return;
    uint32_t s = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
    if (s < MAX_TS_QUERIES - 4) {
        cl->EndQuery(ring.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, s);
        outStartSlot = s;
    }
}

static void RecordTraceEnd(ID3D12GraphicsCommandList* cl, CmdListState* st, uint8_t opType,
                           uint32_t ax, uint32_t ay, uint32_t az, uint32_t startSlot) {
    if (startSlot == UINT32_MAX) return;
    uint32_t ringIdx = g_curRingIdx.load(std::memory_order_relaxed);
    auto& ring = g_rings[ringIdx];
    if (!ring.queryHeap) return;
    uint32_t e = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
    if (e < MAX_TS_QUERIES - 2) {
        cl->EndQuery(ring.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, e);
        PassKey k = MakePassKey(st, opType);
        TraceEntry te{};
        te.seq = g_traceSeq.fetch_add(1, std::memory_order_relaxed);
        te.opType = opType;
        te.primaryHash = k.primaryHash;
        te.secondaryHash = k.secondaryHash;
        te.rtW = k.rtW; te.rtH = k.rtH; te.rtFmt = k.rtFmt; te.numRTs = k.numRTs;
        te.vpX = (int16_t)st->vpX; te.vpY = (int16_t)st->vpY;
        te.vpW = (int16_t)st->vpW; te.vpH = (int16_t)st->vpH;
        te.argX = ax; te.argY = ay; te.argZ = az;
        te.startSlot = startSlot; te.endSlot = e;
        std::lock_guard<std::mutex> lk(g_traceMutex);
        g_traceEntries.push_back(te);
    }
}

// 0 = Full render, 1 = Skip (fully cached), 2 = Left strip [2048..3072], 3 = Right strip [3072..4096]
static int GetShadowFarMode() {
    if (!g_opt.masterEnable.load(std::memory_order_relaxed)) return 0;
    int sfr = g_opt.shadowFarRate.load(std::memory_order_relaxed);
    if (sfr <= 1) return 0;
    uint64_t fidx = g_frameIdx.load(std::memory_order_relaxed);
    uint64_t lastF = g_shadowAtlasLastFrame.load(std::memory_order_relaxed);
    // Invalidate cache across loading screens, menus, cutscenes, or zone transitions (>2 frames without shadow atlas)
    if (lastF == 0 || fidx < lastF || (fidx - lastF) > 2ULL) {
        g_shadowFarCacheValid.store(false, std::memory_order_release);
        return 0;
    }
    if (!g_shadowFarCacheValid.load(std::memory_order_acquire)) return 0;
    if (g_opt.shadowFarSlice.load(std::memory_order_relaxed) != 0) {
        uint64_t m = fidx % 4ULL;
        if (m == 0) return 2; // left half
        if (m == 2) return 3; // right half
        return 1;             // skip
    }
    return ((fidx % (uint64_t)sfr) != 0) ? 1 : 0;
}

static void RestoreShadowFarFromCache(ID3D12GraphicsCommandList* cl, ID3D12Resource* atlas, int sfm) {
    if (!g_shadowFarCache || !atlas || sfm == 0) return;
    D3D12_RESOURCE_BARRIER b[2]{};
    b[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b[0].Transition.pResource = atlas;
    b[0].Transition.Subresource = 0;
    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    b[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b[1].Transition.pResource = g_shadowFarCache;
    b[1].Transition.Subresource = 0;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    o_CL_ResourceBarrier(cl, 2, b);

    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = g_shadowFarCache; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    dst.pResource = atlas; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    if (sfm == 1) {
        o_CL_CopyTextureRegion(cl, &dst, 2048, 0, 0, &src, nullptr);
    } else if (sfm == 2) {
        D3D12_BOX box{ 1024, 0, 0, 2048, 2048, 1 };
        o_CL_CopyTextureRegion(cl, &dst, 3072, 0, 0, &src, &box);
    } else {
        D3D12_BOX box{ 0, 0, 0, 1024, 2048, 1 };
        o_CL_CopyTextureRegion(cl, &dst, 2048, 0, 0, &src, &box);
    }

    b[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    b[0].Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    b[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    o_CL_ResourceBarrier(cl, 2, b);
}

static void SnapshotShadowFarIfPending(ID3D12GraphicsCommandList* cl, CmdListState* st) {
    if (!st->shadowFarRenderedOnCL || !st->shadowFarResOnCL) return;
    ID3D12Resource* atlas = st->shadowFarResOnCL;
    int mode = st->shadowFarModeOnCL;
    st->shadowFarRenderedOnCL = false;
    st->shadowFarResOnCL = nullptr;
    if (g_opt.shadowFarRate.load(std::memory_order_relaxed) <= 1) return;
    if (!EnsureShadowFarCache(atlas)) return;

    D3D12_RESOURCE_BARRIER b1{};
    b1.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b1.Transition.pResource = atlas;
    b1.Transition.Subresource = 0;
    b1.Transition.StateBefore = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    b1.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    o_CL_ResourceBarrier(cl, 1, &b1);

    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.pResource = atlas; src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
    dst.pResource = g_shadowFarCache; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    if (mode == 2) {
        D3D12_BOX box{ 2048, 0, 0, 3072, 2048, 1 };
        o_CL_CopyTextureRegion(cl, &dst, 0, 0, 0, &src, &box);
    } else if (mode == 3) {
        D3D12_BOX box{ 3072, 0, 0, 4096, 2048, 1 };
        o_CL_CopyTextureRegion(cl, &dst, 1024, 0, 0, &src, &box);
    } else {
        D3D12_BOX box{ 2048, 0, 0, 4096, 2048, 1 };
        o_CL_CopyTextureRegion(cl, &dst, 0, 0, 0, &src, &box);
    }

    b1.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    b1.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    o_CL_ResourceBarrier(cl, 1, &b1);

    g_shadowAtlasLastRes = atlas;
    g_shadowAtlasLastFrame.store(g_frameIdx.load(std::memory_order_relaxed), std::memory_order_relaxed);
    g_shadowFarCacheValid.store(true, std::memory_order_release);
}

static bool ShouldSkipCurrentPass(CmdListState* st, uint8_t opType) {
    if (!g_opt.masterEnable.load(std::memory_order_relaxed)) return false;
    uint64_t ph = st->curPSOInfo.isCompute ? st->curPSOInfo.csHash
                 : (st->curPSOInfo.psHash ? st->curPSOInfo.psHash : (st->curPSOInfo.msHash ? st->curPSOInfo.msHash : st->curPSOInfo.vsHash));
    uint64_t sh = st->curPSOInfo.isMesh ? st->curPSOInfo.msHash : st->curPSOInfo.vsHash;
    uint64_t diag = g_opt.diagSkipHash.load(std::memory_order_relaxed);
    if (diag && (ph == diag || sh == diag)) return true;

    uint64_t fidx = g_frameIdx.load(std::memory_order_relaxed);

    // Far Shadow Cascade 1 (VP=(2052,4, 2040x2040) on 4096x2048 D16 shadow atlas)
    if (st->dsvW == 4096 && st->dsvH == 2048 && st->numRTs == 0 && st->vpX >= 2048.0f) {
        int sfm = GetShadowFarMode();
        if (sfm == 1) {
            return true;
        } else if (g_opt.shadowFarRate.load(std::memory_order_relaxed) > 1 && st->dsvRes) {
            st->shadowFarRenderedOnCL = true;
            st->shadowFarModeOnCL = sfm;
            st->shadowFarResOnCL = st->dsvRes;
        }
    }

    // Translucency Lighting Volume rate control (staggered phase: never collides with Shadow Cascade 1!)
    int tlvR = g_opt.tlvRate.load(std::memory_order_relaxed);
    if (tlvR > 1) {
        uint64_t tlvPhase = g_opt.shadowFarSlice.load(std::memory_order_relaxed) ? 3ULL : ((tlvR >= 4) ? 2ULL : 1ULL);
        if ((fidx % (uint64_t)tlvR) != tlvPhase) {
            if (ph == 0x3b81bfdaa35f0a85ULL || ph == 0xda9fe8cb663381a2ULL ||
                ph == 0x7ce9b36d33e9f385ULL || ph == 0x287ddaa5f275ebd7ULL ||
                ph == 0xb28b74678a7ffb18ULL)
                return true;
        }
    }

    // Full 4-pass Volumetric CompoundLight temporal rate (staggered phase 1: never collides with Shadow Cascade 1 or TLV@phase2!)
    // Must use an ODD period (>=3) so UE4's double-buffered ping-pong fog history updates both parity buffers cleanly.
    int fogFR = g_opt.fogFullRate.load(std::memory_order_relaxed);
    if (fogFR > 1 && (fogFR & 1) == 0) fogFR += 1;
    if (fogFR > 1 && fidx >= 16ULL && (fidx % (uint64_t)fogFR) != 1ULL) {
        if (ph == 0x018f2e6f99d87cc8ULL || ph == 0x9defc9fb8a982276ULL || ph == 0x3286f56a9b06f77dULL || ph == 0x35d4ca454c893dd8ULL)
            return true;
    }

    // InjectCompoundLightCS-only temporal rate (fallback when fogFullRate == 1; staggered phase 1)
    int fogR = g_opt.fogInjectRate.load(std::memory_order_relaxed);
    if (fogR > 1 && fogFR <= 1 && (fidx % (uint64_t)fogR) != 1ULL) {
        if (ph == 0x9defc9fb8a982276ULL) return true;
    }

    // PLE (RenderQuantizedPrecomputedLightCS) optional temporal rate (staggered phase 0)
    int pleR = g_opt.pleRate.load(std::memory_order_relaxed);
    if (pleR > 1 && (fidx % (uint64_t)pleR) != 0ULL) {
        if (ph == 0x397d5b24b450f2a8ULL) return true;
    }

    return false;
}

static HRESULT STDMETHODCALLTYPE hk_CL_Reset(ID3D12GraphicsCommandList* cl, ID3D12CommandAllocator* alloc, ID3D12PipelineState* pso) {
    CmdListState* st = GetCLState(cl);
    st->curPSO = pso;
    st->boundPSO = pso;
    st->curPSOInfo = PSOInfo{};
    if (pso) {
        if (g_gpuProfArmed.load(std::memory_order_relaxed) || g_traceArmed.load(std::memory_order_relaxed)) {
            std::shared_lock<std::shared_mutex> slk(g_metaMutex);
            auto it = g_psoMap.find(pso);
            if (it != g_psoMap.end()) st->curPSOInfo = it->second;
        } else {
            std::shared_lock<std::shared_mutex> slk(g_optPsoMutex);
            auto it = g_optPsoMap.find(pso);
            if (it != g_optPsoMap.end()) st->curPSOInfo = it->second;
        }
    }
    st->spanOpen = false;
    st->rtW = st->rtH = 0; st->rtFmt = 0; st->numRTs = 0;
    st->dsvW = st->dsvH = 0; st->dsvFmt = 0; st->dsvRes = nullptr;
    st->shadowFarRenderedOnCL = false; st->shadowFarResOnCL = nullptr;
    st->vpX = st->vpY = st->vpW = st->vpH = 0;
    st->eventStack.clear();
    st->draws = st->dispatches = st->meshDispatches = st->execIndirects = 0;
    st->barriers = st->copies = st->clears = 0;
    return o_CL_Reset(cl, alloc, pso);
}

static HRESULT STDMETHODCALLTYPE hk_CL_Close(ID3D12GraphicsCommandList* cl) {
    CmdListState* st = GetCLState(cl);
    if (st->spanOpen) CloseSpan(cl, st);
    SnapshotShadowFarIfPending(cl, st);
    g_frameDraws.fetch_add(st->draws, std::memory_order_relaxed);
    g_frameDispatches.fetch_add(st->dispatches, std::memory_order_relaxed);
    g_frameMeshDispatches.fetch_add(st->meshDispatches, std::memory_order_relaxed);
    g_frameExecIndirects.fetch_add(st->execIndirects, std::memory_order_relaxed);
    g_frameBarriers.fetch_add(st->barriers, std::memory_order_relaxed);
    g_frameCopies.fetch_add(st->copies, std::memory_order_relaxed);
    g_frameClears.fetch_add(st->clears, std::memory_order_relaxed);
    return o_CL_Close(cl);
}

static void STDMETHODCALLTYPE hk_CL_RSSetViewports(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_VIEWPORT* vps) {
    if (n > 0 && vps) {
        CmdListState* st = GetCLState(cl);
        st->vpX = vps[0].TopLeftX;
        st->vpY = vps[0].TopLeftY;
        st->vpW = vps[0].Width;
        st->vpH = vps[0].Height;
    }
    o_CL_RSSetViewports(cl, n, vps);
}

static void STDMETHODCALLTYPE hk_CL_RSSetScissorRects(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RECT* rects) {
    if (n > 0 && rects) {
        CmdListState* st = GetCLState(cl);
        if (st->dsvW == 4096 && st->dsvH == 2048 && st->numRTs == 0 && st->vpX >= 2048.0f) {
            int sfm = GetShadowFarMode();
            if (sfm == 2 || sfm == 3) {
                D3D12_RECT mod[16];
                UINT cnt = std::min<UINT>(n, 16);
                LONG lo = (sfm == 2) ? 2048 : 3072;
                LONG hi = (sfm == 2) ? 3072 : 4096;
                for (UINT i = 0; i < cnt; ++i) {
                    mod[i] = rects[i];
                    if (mod[i].left < lo) mod[i].left = lo;
                    if (mod[i].right > hi) mod[i].right = hi;
                    if (mod[i].right < mod[i].left) mod[i].right = mod[i].left;
                }
                o_CL_RSSetScissorRects(cl, cnt, mod);
                return;
            }
        }
    }
    o_CL_RSSetScissorRects(cl, n, rects);
}

static ID3D12PipelineState* SelectOptPSO(const PSOInfo& info, ID3D12PipelineState* orig, float vpX = 0.0f) {
    if (!g_opt.masterEnable.load(std::memory_order_relaxed)) return orig;
    if (info.isCompute) {
        if (info.csHash == 0xf6b2e1b7c2560babULL) {
            int v = g_opt.reflOpt.load(std::memory_order_relaxed);
            if (v >= 1 && v <= 7 && info.altPSO[v]) return info.altPSO[v];
        } else if (info.csHash == 0x397d5b24b450f2a8ULL) {
            int v = g_opt.pleOpt.load(std::memory_order_relaxed);
            if (v >= 1 && v <= 4 && info.altPSO[v]) return info.altPSO[v];
        } else if (info.csHash == 0x9defc9fb8a982276ULL) {
            int v = g_opt.fogShaderOpt.load(std::memory_order_relaxed);
            int slot = (v == 4 || v == 5) ? 3 : ((v >= 2) ? 2 : v);
            if (slot >= 1 && slot <= 3 && info.altPSO[slot]) return info.altPSO[slot];
        } else if (info.csHash == 0x3286f56a9b06f77dULL || info.csHash == 0x35d4ca454c893dd8ULL) {
            int v = g_opt.fogShaderOpt.load(std::memory_order_relaxed);
            if ((v == 3 || v == 5) && info.altPSO[1]) return info.altPSO[1];
        } else if (info.csHash == 0xe8837f170379257cULL || info.csHash == 0x4e717c2272eb8148ULL || info.csHash == 0x9e15e8985ed45ecbULL) {
            int v = g_opt.shadowLODOpt.load(std::memory_order_relaxed);
            if (v >= 1 && v <= 6) {
                bool apply = (v >= 4) || (vpX >= 512.0f);
                int slot = (v >= 4) ? (v - 3) : v;
                if (apply && slot >= 1 && slot <= 3 && info.altPSO[slot]) return info.altPSO[slot];
            }
        } else if (info.csHash == 0xdbbac30a85e6722aULL) {
            int v = g_opt.meshCullOpt.load(std::memory_order_relaxed);
            int slot = (v >= 2) ? 2 : v;
            if (slot >= 1 && slot <= 2 && info.altPSO[slot]) return info.altPSO[slot];
        } else if (info.csHash == 0x950fe906c10c1cbaULL || info.csHash == 0x647ec3b7788d61f4ULL || info.csHash == 0xb627bae9c87045d3ULL) {
            int v = g_opt.meshCullOpt.load(std::memory_order_relaxed);
            if (v >= 1 && info.altPSO[1]) return info.altPSO[1];
        } else if (info.csHash == 0x0821c3da1e8afcd2ULL) {
            int v = g_opt.meshCullOpt.load(std::memory_order_relaxed);
            if (v >= 3 && info.altPSO[1]) return info.altPSO[1];
        }
    } else {
        if (info.psHash == 0x1400ef2327ab1fb1ULL) {
            int v = g_opt.gtaoOpt.load(std::memory_order_relaxed);
            if (v >= 1 && v <= 3 && info.altPSO[v]) return info.altPSO[v];
        } else if (info.psHash == 0xda9fe8cb663381a2ULL) {
            int v = g_opt.tlvFilterOpt.load(std::memory_order_relaxed);
            if (v >= 1 && v <= 3 && info.altPSO[v]) return info.altPSO[v];
        } else if (info.psHash == 0xc9b3269f5b403ee2ULL || info.psHash == 0xff134b6b13e4e273ULL) {
            int v = g_opt.contactOpt.load(std::memory_order_relaxed);
            if (v >= 1 && info.altPSO[1]) return info.altPSO[1];
        } else if (info.psHash == 0xed87c91be5e0594fULL) {
            int v = g_opt.shadowPCFOpt.load(std::memory_order_relaxed);
            if (v >= 1 && info.altPSO[1]) return info.altPSO[1];
        }
    }
    return orig;
}

static void STDMETHODCALLTYPE hk_CL_SetPipelineState(ID3D12GraphicsCommandList* cl, ID3D12PipelineState* pso) {
    CmdListState* st = GetCLState(cl);
    if (st->spanOpen && st->curPSO != pso) CloseSpan(cl, st);
    st->curPSO = pso;
    st->boundPSO = pso;
    st->curPSOInfo = PSOInfo{};
    ID3D12PipelineState* actual = pso;
    if (pso) {
        if (g_gpuProfArmed.load(std::memory_order_relaxed) || g_traceArmed.load(std::memory_order_relaxed)) {
            std::shared_lock<std::shared_mutex> slk(g_metaMutex);
            auto it = g_psoMap.find(pso);
            if (it != g_psoMap.end()) {
                st->curPSOInfo = it->second;
                actual = SelectOptPSO(it->second, pso, st->vpX);
            }
        } else {
            // Fast-path: lookup tiny (~15-entry) lock-contention-free g_optPsoMap!
            std::shared_lock<std::shared_mutex> slk(g_optPsoMutex);
            auto it = g_optPsoMap.find(pso);
            if (it != g_optPsoMap.end()) {
                st->curPSOInfo = it->second;
                actual = SelectOptPSO(it->second, pso, st->vpX);
            }
        }
    }
    st->boundPSO = actual;
    o_CL_SetPipelineState(cl, actual);
}

static void STDMETHODCALLTYPE hk_CL_OMSetRenderTargets(ID3D12GraphicsCommandList* cl, UINT numRTs,
        const D3D12_CPU_DESCRIPTOR_HANDLE* pRTVs, BOOL singleHandle, const D3D12_CPU_DESCRIPTOR_HANDLE* pDSV) {
    bool needViews = g_gpuProfArmed.load(std::memory_order_relaxed) ||
                     g_traceArmed.load(std::memory_order_relaxed) ||
                     g_opt.shadowFarRate.load(std::memory_order_relaxed) > 1;
    if (!needViews) {
        o_CL_OMSetRenderTargets(cl, numRTs, pRTVs, singleHandle, pDSV);
        return;
    }
    CmdListState* st = GetCLState(cl);
    if (st->spanOpen) CloseSpan(cl, st);
    // If leaving 4096x2048 shadow atlas after rendering Cascade 1, snapshot Cascade 1 into private cache!
    ID3D12Resource* newDsvRes = nullptr;
    uint16_t newDsvW = 0, newDsvH = 0; uint8_t newDsvFmt = 0;
    {
        std::shared_lock<std::shared_mutex> slk(g_viewMutex);
        if (pDSV) {
            auto it = g_dsvMap.find(pDSV->ptr);
            if (it != g_dsvMap.end()) {
                newDsvW = (uint16_t)it->second.width;
                newDsvH = (uint16_t)it->second.height;
                newDsvFmt = (uint8_t)it->second.format;
                newDsvRes = it->second.resource;
            }
        }
        st->numRTs = (uint8_t)std::min<UINT>(numRTs, 8);
        st->rtW = st->rtH = 0; st->rtFmt = 0;
        if (numRTs > 0 && pRTVs) {
            auto it = g_rtvMap.find(pRTVs[0].ptr);
            if (it != g_rtvMap.end()) {
                st->rtW = (uint16_t)it->second.width;
                st->rtH = (uint16_t)it->second.height;
                st->rtFmt = (uint8_t)it->second.format;
            }
        }
    }
    if (st->shadowFarRenderedOnCL && newDsvRes != st->shadowFarResOnCL) {
        SnapshotShadowFarIfPending(cl, st);
    }
    st->dsvW = newDsvW; st->dsvH = newDsvH; st->dsvFmt = newDsvFmt; st->dsvRes = newDsvRes;
    o_CL_OMSetRenderTargets(cl, numRTs, pRTVs, singleHandle, pDSV);
}

static void STDMETHODCALLTYPE hk_CL_DrawInstanced(ID3D12GraphicsCommandList* cl, UINT vc, UINT ic, UINT sv, UINT si) {
    CmdListState* st = GetCLState(cl);
    if (ShouldSkipCurrentPass(st, 0)) return;
    st->draws++;
    if (g_traceArmed.load(std::memory_order_relaxed)) {
        uint32_t ts0; RecordTraceBegin(cl, st, 0, vc, ic, 0, ts0);
        o_CL_DrawInstanced(cl, vc, ic, sv, si);
        RecordTraceEnd(cl, st, 0, vc, ic, 0, ts0);
        return;
    }
    BeginOrExtendSpan(cl, st, 0);
    o_CL_DrawInstanced(cl, vc, ic, sv, si);
}

static void STDMETHODCALLTYPE hk_CL_DrawIndexedInstanced(ID3D12GraphicsCommandList* cl, UINT idxCnt, UINT instCnt, UINT sIdx, INT bVert, UINT sInst) {
    CmdListState* st = GetCLState(cl);
    if (ShouldSkipCurrentPass(st, 0)) return;
    st->draws++;
    if (g_traceArmed.load(std::memory_order_relaxed)) {
        uint32_t ts0; RecordTraceBegin(cl, st, 0, idxCnt, instCnt, 0, ts0);
        o_CL_DrawIndexedInstanced(cl, idxCnt, instCnt, sIdx, bVert, sInst);
        RecordTraceEnd(cl, st, 0, idxCnt, instCnt, 0, ts0);
        return;
    }
    BeginOrExtendSpan(cl, st, 0);
    o_CL_DrawIndexedInstanced(cl, idxCnt, instCnt, sIdx, bVert, sInst);
}

static void STDMETHODCALLTYPE hk_CL_Dispatch(ID3D12GraphicsCommandList* cl, UINT x, UINT y, UINT z) {
    CmdListState* st = GetCLState(cl);
    if (ShouldSkipCurrentPass(st, 1)) return;
    // Match 2x1 / 2x2 quad-store dispatch grid when PLE or Fog optimized variant is bound
    if (g_opt.masterEnable.load(std::memory_order_relaxed)) {
        if (st->curPSOInfo.csHash == 0x397d5b24b450f2a8ULL) {
            int pv = g_opt.pleOpt.load(std::memory_order_relaxed);
            if (pv == 1 && st->curPSOInfo.altPSO[1]) {
                x = (x + 1) / 2;
            } else if ((pv == 2 || pv == 3 || pv == 4) && st->curPSOInfo.altPSO[pv]) {
                x = (x + 1) / 2;
                y = (y + 1) / 2;
            }
        } else if (st->curPSOInfo.csHash == 0x9defc9fb8a982276ULL) {
            int fv = g_opt.fogShaderOpt.load(std::memory_order_relaxed);
            if (((fv == 2 || fv == 3) && st->curPSOInfo.altPSO[2]) || ((fv == 4 || fv == 5) && st->curPSOInfo.altPSO[3])) {
                x = (x + 1) / 2;
            }
        } else if (st->curPSOInfo.csHash == 0x3286f56a9b06f77dULL || st->curPSOInfo.csHash == 0x35d4ca454c893dd8ULL) {
            int fv = g_opt.fogShaderOpt.load(std::memory_order_relaxed);
            if ((fv == 3 || fv == 5) && st->curPSOInfo.altPSO[1]) {
                x = (x + 1) / 2;
            }
        }
    }
    st->dispatches++;
    if (g_traceArmed.load(std::memory_order_relaxed)) {
        uint32_t ts0; RecordTraceBegin(cl, st, 1, x, y, z, ts0);
        o_CL_Dispatch(cl, x, y, z);
        RecordTraceEnd(cl, st, 1, x, y, z, ts0);
        return;
    }
    BeginOrExtendSpan(cl, st, 1);
    o_CL_Dispatch(cl, x, y, z);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_DispatchMesh(ID3D12GraphicsCommandList6* cl, UINT x, UINT y, UINT z) {
    CmdListState* st = GetCLState(cl);
    if (ShouldSkipCurrentPass(st, 2)) return;
    st->meshDispatches++;
    if (g_traceArmed.load(std::memory_order_relaxed)) {
        uint32_t ts0; RecordTraceBegin(cl, st, 2, x, y, z, ts0);
        o_CL_DispatchMesh(cl, x, y, z);
        RecordTraceEnd(cl, st, 2, x, y, z, ts0);
        return;
    }
    BeginOrExtendSpan(cl, st, 2);
    o_CL_DispatchMesh(cl, x, y, z);
}

static void STDMETHODCALLTYPE hk_CL_ExecuteIndirect(ID3D12GraphicsCommandList* cl, ID3D12CommandSignature* sig,
        UINT maxCnt, ID3D12Resource* argBuf, UINT64 argOff, ID3D12Resource* cntBuf, UINT64 cntOff) {
    CmdListState* st = GetCLState(cl);
    if (ShouldSkipCurrentPass(st, 3)) return;
    if (st->curPSO && (st->curPSOInfo.csHash == 0xe8837f170379257cULL ||
                       st->curPSOInfo.csHash == 0x4e717c2272eb8148ULL ||
                       st->curPSOInfo.csHash == 0x9e15e8985ed45ecbULL)) {
        ID3D12PipelineState* want = SelectOptPSO(st->curPSOInfo, st->curPSO, st->vpX);
        if (want != st->boundPSO) {
            st->boundPSO = want;
            o_CL_SetPipelineState(cl, want);
        }
    }
    st->execIndirects++;
    if (g_traceArmed.load(std::memory_order_relaxed)) {
        uint32_t ts0; RecordTraceBegin(cl, st, 3, maxCnt, (uint32_t)argOff, cntBuf ? 1u : 0u, ts0);
        o_CL_ExecuteIndirect(cl, sig, maxCnt, argBuf, argOff, cntBuf, cntOff);
        RecordTraceEnd(cl, st, 3, maxCnt, (uint32_t)argOff, cntBuf ? 1u : 0u, ts0);
        return;
    }
    BeginOrExtendSpan(cl, st, 3);
    o_CL_ExecuteIndirect(cl, sig, maxCnt, argBuf, argOff, cntBuf, cntOff);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_CopyTextureRegion(ID3D12GraphicsCommandList* cl, const D3D12_TEXTURE_COPY_LOCATION* dst,
        UINT x, UINT y, UINT z, const D3D12_TEXTURE_COPY_LOCATION* src, const D3D12_BOX* box) {
    CmdListState* st = GetCLState(cl);
    st->copies++;
    BeginOrExtendSpan(cl, st, 4);
    o_CL_CopyTextureRegion(cl, dst, x, y, z, src, box);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_CopyResource(ID3D12GraphicsCommandList* cl, ID3D12Resource* dst, ID3D12Resource* src) {
    CmdListState* st = GetCLState(cl);
    st->copies++;
    BeginOrExtendSpan(cl, st, 4);
    o_CL_CopyResource(cl, dst, src);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_ClearRTV(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        const FLOAT rgba[4], UINT nRects, const D3D12_RECT* rects) {
    CmdListState* st = GetCLState(cl);
    st->clears++;
    BeginOrExtendSpan(cl, st, 5);
    o_CL_ClearRTV(cl, rtv, rgba, nRects, rects);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_ClearDSV(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE dsv,
        D3D12_CLEAR_FLAGS flags, FLOAT depth, UINT8 stencil, UINT nRects, const D3D12_RECT* rects) {
    CmdListState* st = GetCLState(cl);
    // Far Shadow Cascade 1 caching / scissor-strip time-slicing on 4096x2048 D16 atlas
    if (g_opt.masterEnable.load(std::memory_order_relaxed) && g_opt.shadowFarRate.load(std::memory_order_relaxed) > 1) {
        ViewInfo vi{};
        {
            std::shared_lock<std::shared_mutex> slk(g_viewMutex);
            auto it = g_dsvMap.find(dsv.ptr);
            if (it != g_dsvMap.end()) vi = it->second;
        }
        if (vi.width == 4096 && vi.height == 2048 && vi.resource) {
            int sfm = GetShadowFarMode();
            g_shadowAtlasLastFrame.store(g_frameIdx.load(std::memory_order_relaxed), std::memory_order_relaxed);
            if (sfm != 0) {
                if (nRects > 0 && rects && rects[0].left >= 2048) {
                    if (sfm != 1) {
                        D3D12_RECT strip = (sfm == 2) ? D3D12_RECT{ 2048, 0, 3072, 2048 } : D3D12_RECT{ 3072, 0, 4096, 2048 };
                        o_CL_ClearDSV(cl, dsv, flags, depth, stencil, 1, &strip);
                    }
                    // Always restore preserved Cascade 1 region from private cache (immune to RDG transient heap aliasing)
                    RestoreShadowFarFromCache(cl, vi.resource, sfm);
                    return;
                }
                if (nRects == 0) {
                    if (sfm == 1) {
                        D3D12_RECT leftHalf{ 0, 0, 2048, 2048 };
                        o_CL_ClearDSV(cl, dsv, flags, depth, stencil, 1, &leftHalf);
                    } else if (sfm == 2) {
                        D3D12_RECT clr{ 0, 0, 3072, 2048 };
                        o_CL_ClearDSV(cl, dsv, flags, depth, stencil, 1, &clr);
                    } else {
                        D3D12_RECT clrs[2] = { { 0, 0, 2048, 2048 }, { 3072, 0, 4096, 2048 } };
                        o_CL_ClearDSV(cl, dsv, flags, depth, stencil, 2, clrs);
                    }
                    // Always restore preserved Cascade 1 region from private cache (immune to RDG transient heap aliasing)
                    RestoreShadowFarFromCache(cl, vi.resource, sfm);
                    return;
                }
            }
        }
    }
    st->clears++;
    BeginOrExtendSpan(cl, st, 5);
    o_CL_ClearDSV(cl, dsv, flags, depth, stencil, nRects, rects);
    if (st->spanOpen) CloseSpan(cl, st);
}

static void STDMETHODCALLTYPE hk_CL_ResourceBarrier(ID3D12GraphicsCommandList* cl, UINT n, const D3D12_RESOURCE_BARRIER* b) {
    if (!g_gpuProfArmed.load(std::memory_order_relaxed) && !g_traceArmed.load(std::memory_order_relaxed) && !g_sess.benchActive) {
        o_CL_ResourceBarrier(cl, n, b);
        return;
    }
    CmdListState* st = GetCLState(cl);
    st->barriers += n;
    if (st->spanOpen) CloseSpan(cl, st);
    o_CL_ResourceBarrier(cl, n, b);
}

static void STDMETHODCALLTYPE hk_CL_BeginEvent(ID3D12GraphicsCommandList* cl, UINT meta, const void* data, UINT size) {
    if (!g_gpuProfArmed.load(std::memory_order_relaxed) && !g_traceArmed.load(std::memory_order_relaxed) && !g_logEventsNextFrame) {
        o_CL_BeginEvent(cl, meta, data, size);
        return;
    }
    CmdListState* st = GetCLState(cl);
    std::string name;
    if (data && size > 0) {
        if (meta == 1 && size >= 2) { // ANSI
            name.assign((const char*)data, strnlen((const char*)data, std::min<UINT>(size, 64)));
        } else if (meta == 2 && size >= 2) { // UTF-16
            const wchar_t* ws = (const wchar_t*)data;
            size_t wn = std::min<size_t>(size / 2, 64);
            for (size_t i = 0; i < wn && ws[i]; ++i) name.push_back((char)(ws[i] & 0x7F));
        }
    }
    if (!name.empty()) {
        st->eventStack.push_back(name);
        if (g_logEventsNextFrame) {
            std::lock_guard<std::mutex> lk(g_eventLogMutex);
            if (g_eventLogLines.size() < 4000) {
                g_eventLogLines.push_back(std::string(st->eventStack.size() * 2, ' ') + name);
            }
        }
    }
    o_CL_BeginEvent(cl, meta, data, size);
}

static void STDMETHODCALLTYPE hk_CL_EndEvent(ID3D12GraphicsCommandList* cl) {
    if (!g_gpuProfArmed.load(std::memory_order_relaxed) && !g_traceArmed.load(std::memory_order_relaxed) && !g_logEventsNextFrame) {
        o_CL_EndEvent(cl);
        return;
    }
    CmdListState* st = GetCLState(cl);
    if (!st->eventStack.empty()) st->eventStack.pop_back();
    o_CL_EndEvent(cl);
}

static void HookCommandList(ID3D12GraphicsCommandList* cl) {
    if (!cl) return;
    static std::atomic<bool> hooked{false};
    if (!hooked.exchange(true)) {
        PatchVtableSlot(cl, 9,  (void*)hk_CL_Close, (void**)&o_CL_Close);
        PatchVtableSlot(cl, 10, (void*)hk_CL_Reset, (void**)&o_CL_Reset);
        PatchVtableSlot(cl, 12, (void*)hk_CL_DrawInstanced, (void**)&o_CL_DrawInstanced);
        PatchVtableSlot(cl, 13, (void*)hk_CL_DrawIndexedInstanced, (void**)&o_CL_DrawIndexedInstanced);
        PatchVtableSlot(cl, 14, (void*)hk_CL_Dispatch, (void**)&o_CL_Dispatch);
        PatchVtableSlot(cl, 16, (void*)hk_CL_CopyTextureRegion, (void**)&o_CL_CopyTextureRegion);
        PatchVtableSlot(cl, 17, (void*)hk_CL_CopyResource, (void**)&o_CL_CopyResource);
        PatchVtableSlot(cl, 21, (void*)hk_CL_RSSetViewports, (void**)&o_CL_RSSetViewports);
        PatchVtableSlot(cl, 22, (void*)hk_CL_RSSetScissorRects, (void**)&o_CL_RSSetScissorRects);
        PatchVtableSlot(cl, 25, (void*)hk_CL_SetPipelineState, (void**)&o_CL_SetPipelineState);
        PatchVtableSlot(cl, 26, (void*)hk_CL_ResourceBarrier, (void**)&o_CL_ResourceBarrier);
        PatchVtableSlot(cl, 46, (void*)hk_CL_OMSetRenderTargets, (void**)&o_CL_OMSetRenderTargets);
        PatchVtableSlot(cl, 47, (void*)hk_CL_ClearDSV, (void**)&o_CL_ClearDSV);
        PatchVtableSlot(cl, 48, (void*)hk_CL_ClearRTV, (void**)&o_CL_ClearRTV);
        PatchVtableSlot(cl, 57, (void*)hk_CL_BeginEvent, (void**)&o_CL_BeginEvent);
        PatchVtableSlot(cl, 58, (void*)hk_CL_EndEvent, (void**)&o_CL_EndEvent);
        PatchVtableSlot(cl, 59, (void*)hk_CL_ExecuteIndirect, (void**)&o_CL_ExecuteIndirect);
        // Check if ID3D12GraphicsCommandList6 (DispatchMesh at [79])
        ID3D12GraphicsCommandList6* cl6 = nullptr;
        if (SUCCEEDED(cl->QueryInterface(IID_PPV_ARGS(&cl6))) && cl6) {
            PatchVtableSlot(cl6, 79, (void*)hk_CL_DispatchMesh, (void**)&o_CL_DispatchMesh);
            cl6->Release();
            Logf("[HOOK] ID3D12GraphicsCommandList6 (including DispatchMesh) hooked (%p)\n", cl);
        } else {
            Logf("[HOOK] ID3D12GraphicsCommandList hooked (%p)\n", cl);
        }
    }
}

// ============================================================================
// Command Queue & SwapChain Present Hooks
// ============================================================================

static void STDMETHODCALLTYPE hk_CQ_ExecuteCommandLists(ID3D12CommandQueue* cq, UINT num, ID3D12CommandList* const* lists) {
    if (!g_directQueue) {
        D3D12_COMMAND_QUEUE_DESC d = SafeGetQueueDesc(cq);
        if (d.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) g_directQueue = cq;
        else if (d.Type == D3D12_COMMAND_LIST_TYPE_COMPUTE && !g_computeQueue) g_computeQueue = cq;
    }
    if (cq == g_directQueue) g_frameDirectSubmits.fetch_add(1, std::memory_order_relaxed);
    else if (cq == g_computeQueue) g_frameComputeSubmits.fetch_add(1, std::memory_order_relaxed);
    g_frameCmdLists.fetch_add(num, std::memory_order_relaxed);
    double t0 = NowMs();
    o_CQ_ExecuteCommandLists(cq, num, lists);
    double dt = NowMs() - t0;
    if (dt > 0.0) g_frameExecUs.fetch_add((uint64_t)(dt * 1000.0), std::memory_order_relaxed);
}

static void OnPresentBegin(IDXGISwapChain* sc) {
    // 1. Handle screenshot request before Present flips
    if (!g_pendingShotTag.empty()) {
        std::string tag = g_pendingShotTag;
        g_pendingShotTag.clear();
        CaptureScreenshot(sc, tag);
    }

    // 2. If GPU profiling armed, resolve current ring's timestamps on direct queue
    if (g_gpuProfArmed.load(std::memory_order_relaxed) && g_profInited.load(std::memory_order_acquire) && g_directQueue) {
        uint32_t curIdx = g_curRingIdx.load(std::memory_order_relaxed);
        bool finishingTrace = g_traceArmed.exchange(false, std::memory_order_acq_rel);
        if (finishingTrace) {
            g_traceRingIdx = curIdx;
        }
        auto& r = g_rings[curIdx];
        uint32_t endSlot = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
        uint32_t used = std::min(endSlot + 1, MAX_TS_QUERIES);
        if (used > 0) {
            r.alloc->Reset();
            o_CL_Reset(r.cmdList, r.alloc, nullptr);
            if (endSlot < MAX_TS_QUERIES) {
                r.cmdList->EndQuery(r.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, endSlot);
                r.frameEndSlot = endSlot;
            }
            r.cmdList->ResolveQueryData(r.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, 0, used, r.readbackBuf, 0);
            o_CL_Close(r.cmdList);
            ID3D12CommandList* cls[] = { r.cmdList };
            o_CQ_ExecuteCommandLists(g_directQueue, 1, cls);
            uint64_t fv = g_profFenceVal.fetch_add(1) + 1;
            g_directQueue->Signal(g_profFence, fv);
            r.fenceVal = fv;
            r.usedQueries = used;
            r.active = true;
        }
        if (finishingTrace) {
            ReadbackRing(curIdx);
            if (!g_sess.gpuActive) g_gpuProfArmed.store(false, std::memory_order_release);
            g_nextQuerySlot.store(0, std::memory_order_relaxed);
        } else {
            // Advance ring & readback oldest ring
            uint32_t nextIdx = (curIdx + 1) % NUM_RINGS;
            ReadbackRing(nextIdx);
            g_curRingIdx.store(nextIdx, std::memory_order_relaxed);
            g_nextQuerySlot.store(0, std::memory_order_relaxed);

            // Emit frameStart timestamp for next frame on next ring
            auto& nr = g_rings[nextIdx];
            nr.frameStartSlot = g_nextQuerySlot.fetch_add(1, std::memory_order_relaxed);
            nr.frameEndSlot = UINT32_MAX;
            nr.alloc->Reset();
            o_CL_Reset(nr.cmdList, nr.alloc, nullptr);
            nr.cmdList->EndQuery(nr.queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, nr.frameStartSlot);
            o_CL_Close(nr.cmdList);
            ID3D12CommandList* cls[] = { nr.cmdList };
            o_CQ_ExecuteCommandLists(g_directQueue, 1, cls);
        }
    }
    g_frameIdx.fetch_add(1, std::memory_order_relaxed);
}

static void OnPresentEnd(IDXGISwapChain* sc, double presentWaitMs) {
    double now = NowMs();
    double ft = (g_lastPresentEndMs > 0.0) ? (now - g_lastPresentEndMs) : 0.0;
    g_lastPresentEndMs = now;
    uint64_t frameNum = g_totalPresents.fetch_add(1) + 1;

    uint32_t d  = g_frameDraws.exchange(0, std::memory_order_relaxed);
    uint32_t cs = g_frameDispatches.exchange(0, std::memory_order_relaxed);
    uint32_t ms = g_frameMeshDispatches.exchange(0, std::memory_order_relaxed);
    uint32_t in = g_frameExecIndirects.exchange(0, std::memory_order_relaxed);
    uint32_t br = g_frameBarriers.exchange(0, std::memory_order_relaxed);
    uint32_t cp = g_frameCopies.exchange(0, std::memory_order_relaxed);
    uint32_t cl = g_frameClears.exchange(0, std::memory_order_relaxed);
    uint32_t dq = g_frameDirectSubmits.exchange(0, std::memory_order_relaxed);
    uint32_t cq = g_frameComputeSubmits.exchange(0, std::memory_order_relaxed);
    uint32_t nl = g_frameCmdLists.exchange(0, std::memory_order_relaxed);

    if (g_swapW == 0 && sc) {
        DXGI_SWAP_CHAIN_DESC sd{};
        if (SUCCEEDED(sc->GetDesc(&sd))) {
            g_swapW = sd.BufferDesc.Width;
            g_swapH = sd.BufferDesc.Height;
            g_swapFmt = sd.BufferDesc.Format;
        }
    }

    if (g_logEventsNextFrame && !g_eventLogLines.empty()) {
        g_logEventsNextFrame = false;
        std::lock_guard<std::mutex> lk(g_eventLogMutex);
        FILE* ef = fopen("Z:\\tmp\\ff7r_events.txt", "w");
        if (ef) {
            for (const auto& l : g_eventLogLines) fprintf(ef, "%s\n", l.c_str());
            fclose(ef);
            Logf("[EVENTS] Wrote %zu PIX event lines to Z:\\tmp\\ff7r_events.txt\n", g_eventLogLines.size());
        }
        g_eventLogLines.clear();
    }

    if (ft > 0.1 && ft < 2000.0) {
        g_liveFrameCount++;
        g_liveFrameTimeSum += ft;

        if (g_sess.benchActive || g_sess.gpuActive) {
            g_sess.frameTimesMs.push_back(ft);
            g_sess.presentWaitMs.push_back(presentWaitMs);
            g_sess.sumDraws += d; g_sess.sumDispatches += cs; g_sess.sumMesh += ms;
            g_sess.sumInd += in; g_sess.sumBarriers += br; g_sess.sumCopies += cp;
            g_sess.sumClears += cl; g_sess.sumDirectSubmits += dq;
            g_sess.sumComputeSubmits += cq; g_sess.sumCmdLists += nl;
            g_sess.collectedFrames++;

            if (g_sess.collectedFrames >= g_sess.targetFrames) {
                bool wasGpu = g_sess.gpuActive;
                if (wasGpu) {
                    // Drain remaining in-flight rings
                    for (uint32_t i = 0; i < NUM_RINGS; ++i) {
                        ReadbackRing((g_curRingIdx.load() + i) % NUM_RINGS);
                    }
                    g_gpuProfArmed.store(false, std::memory_order_release);
                }
                WriteSessionReport(wasGpu);
                g_sess.benchActive = false;
                g_sess.gpuActive = false;
            }
        }
    }

    if ((g_sess.benchActive || g_sess.gpuActive) && now - g_lastLiveWriteMs >= 1000.0) {
        double fps = (g_liveFrameTimeSum > 0.01) ? (1000.0 * g_liveFrameCount / g_liveFrameTimeSum) : 0.0;
        FILE* lf = fopen(LIVE_PATH, "w");
        if (lf) {
            size_t nPso = 0, nShad = 0;
            {
                std::shared_lock<std::shared_mutex> slk(g_metaMutex);
                nPso = g_psoMap.size();
                nShad = g_shaderBlobs.size();
            }
            fprintf(lf, "frame=%llu fps=%.2f ft=%.2fms gpu=%.2fms res=%ux%u fmt=%u draws=%u cs=%u mesh=%u ind=%u dq=%u cq=%u psos=%zu shaders=%zu\n",
                    (unsigned long long)frameNum, fps, fps > 0 ? 1000.0 / fps : 0.0, g_liveGpuMs,
                    g_swapW, g_swapH, (unsigned)g_swapFmt, d, cs, ms, in, dq, cq, nPso, nShad);
            fclose(lf);
        }
        g_liveFrameCount = 0;
        g_liveFrameTimeSum = 0.0;
        g_lastLiveWriteMs = now;
    }

    // SpikeTracer per-frame logging (captures EVERY frame during spikes <N>)
    double execMs = g_frameExecUs.exchange(0, std::memory_order_relaxed) / 1000.0;
    double psoMs  = g_framePsoCreateUs.exchange(0, std::memory_order_relaxed) / 1000.0;
    uint32_t psoCnt = g_framePsoCreateCnt.exchange(0, std::memory_order_relaxed);
    uint32_t spLeft = g_spikeFramesLeft.load(std::memory_order_relaxed);
    if (spLeft > 0) {
        if (g_spikeFile && ft > 0.0) {
            fprintf(g_spikeFile, "%llu %.3f %.3f %.3f %.3f %u %u %u %u\n",
                    (unsigned long long)frameNum, ft, presentWaitMs, execMs, psoMs, psoCnt, cp, d, cs);
        }
        if (g_spikeFramesLeft.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            if (g_spikeFile) { fclose(g_spikeFile); g_spikeFile = nullptr; }
            Logf("[SPIKES] Completed SpikeTracer -> Z:\\tmp\\ff7r_spikes.txt\n");
        }
    }

    ApplyAutoCVars(g_frameIdx.load(std::memory_order_relaxed));
    PollCommandFile();
}

static void PrecisionFramePace() {
    int paceFps = g_opt.framePaceFps.load(std::memory_order_relaxed);
    if (paceFps <= 0) { g_paceNextTargetMs = 0.0; return; }
    double targetMs = 1000.0 / (double)paceFps;
    double now = NowMs();
    if (g_paceNextTargetMs <= 0.0 || now >= g_paceNextTargetMs) {
        // Never emit a short catch-up frame after a late frame (prevents 46ms -> 20ms -> 56ms swapchain oscillation)
        g_paceNextTargetMs = now + targetMs;
        return;
    }
    while (now < g_paceNextTargetMs) {
        double rem = g_paceNextTargetMs - now;
        if (rem > 1.5) Sleep(1);
        else YieldProcessor();
        now = NowMs();
    }
    g_paceNextTargetMs += targetMs;
}

static HRESULT STDMETHODCALLTYPE hk_SC_Present(IDXGISwapChain* sc, UINT sync, UINT flags) {
    OnPresentBegin(sc);
    PrecisionFramePace();
    double t0 = NowMs();
    HRESULT hr = o_SC_Present(sc, sync, flags);
    double t1 = NowMs();
    OnPresentEnd(sc, t1 - t0);
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_SC_Present1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    OnPresentBegin(sc);
    PrecisionFramePace();
    double t0 = NowMs();
    HRESULT hr = o_SC_Present1(sc, sync, flags, params);
    double t1 = NowMs();
    OnPresentEnd(sc, t1 - t0);
    return hr;
}

static void HookSwapChain(IDXGISwapChain* sc) {
    if (!sc) return;
    if (PatchVtableSlot(sc, 8, (void*)hk_SC_Present, (void**)&o_SC_Present)) {
        Logf("[HOOK] IDXGISwapChain::Present hooked (%p)\n", sc);
    }
    IDXGISwapChain1* sc1 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc1))) && sc1) {
        if (PatchVtableSlot(sc1, 22, (void*)hk_SC_Present1, (void**)&o_SC_Present1)) {
            Logf("[HOOK] IDXGISwapChain1::Present1 hooked (%p)\n", sc1);
        }
        sc1->Release();
    }
}

static HRESULT STDMETHODCALLTYPE hk_Fac_CreateSwapChain(IDXGIFactory* fac, IUnknown* pDev, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** ppSC) {
    HRESULT hr = o_Fac_CreateSwapChain(fac, pDev, desc, ppSC);
    if (SUCCEEDED(hr) && ppSC && *ppSC) {
        if (pDev) {
            ID3D12CommandQueue* cq = nullptr;
            if (SUCCEEDED(pDev->QueryInterface(IID_PPV_ARGS(&cq))) && cq) {
                g_directQueue = cq;
                cq->Release();
            }
        }
        HookSwapChain(*ppSC);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Fac_CreateSwapChainForHwnd(IDXGIFactory2* fac, IUnknown* pDev, HWND hwnd,
        const DXGI_SWAP_CHAIN_DESC1* desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fsDesc,
        IDXGIOutput* out, IDXGISwapChain1** ppSC) {
    HRESULT hr = o_Fac_CreateSwapChainForHwnd(fac, pDev, hwnd, desc, fsDesc, out, ppSC);
    if (SUCCEEDED(hr) && ppSC && *ppSC) {
        if (pDev) {
            ID3D12CommandQueue* cq = nullptr;
            if (SUCCEEDED(pDev->QueryInterface(IID_PPV_ARGS(&cq))) && cq) {
                g_directQueue = cq;
                cq->Release();
            }
        }
        if (desc) { g_swapW = desc->Width; g_swapH = desc->Height; g_swapFmt = desc->Format; }
        g_gameHwnd = hwnd;
        Logf("[HOOK] CreateSwapChainForHwnd -> %ux%u fmt=%u hwnd=%p sc=%p queue=%p\n",
             g_swapW, g_swapH, (unsigned)g_swapFmt, hwnd, *ppSC, g_directQueue);
        HookSwapChain(*ppSC);
    }
    return hr;
}

static void HookDXGIFactory() {
    static std::atomic<bool> done{false};
    if (done.exchange(true)) return;
    HMODULE hDxgi = GetModuleHandleW(L"dxgi.dll");
    if (!hDxgi) hDxgi = LoadLibraryW(L"dxgi.dll");
    if (!hDxgi) return;
    using PFN_CreateDXGIFactory1 = HRESULT(WINAPI*)(REFIID, void**);
    auto fn = (PFN_CreateDXGIFactory1)GetProcAddress(hDxgi, "CreateDXGIFactory1");
    if (!fn) return;
    IDXGIFactory2* fac = nullptr;
    if (SUCCEEDED(fn(IID_PPV_ARGS(&fac))) && fac) {
        PatchVtableSlot(fac, 10, (void*)hk_Fac_CreateSwapChain, (void**)&o_Fac_CreateSwapChain);
        PatchVtableSlot(fac, 15, (void*)hk_Fac_CreateSwapChainForHwnd, (void**)&o_Fac_CreateSwapChainForHwnd);
        Logf("[HOOK] IDXGIFactory2 CreateSwapChain/ForHwnd hooked (%p)\n", fac);
        fac->Release();
    }
}

// ============================================================================
// PipelineLibrary & Device Vtable Hooks
// ============================================================================

static PSOInfo MakeGraphicsPSOInfo(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* d) {
    PSOInfo info{};
    if (!d) return info;
    info.vsHash = RegisterShaderBlob("VS", d->VS);
    info.psHash = RegisterShaderBlob("PS", d->PS);
    info.dsHash = RegisterShaderBlob("DS", d->DS);
    info.hsHash = RegisterShaderBlob("HS", d->HS);
    info.gsHash = RegisterShaderBlob("GS", d->GS);
    info.numRTs = std::min<uint32_t>(d->NumRenderTargets, 8);
    for (uint32_t i = 0; i < info.numRTs; ++i) info.rtFormats[i] = d->RTVFormats[i];
    info.dsvFormat = d->DSVFormat;
    return info;
}

static PSOInfo MakeComputePSOInfo(const D3D12_COMPUTE_PIPELINE_STATE_DESC* d) {
    PSOInfo info{};
    if (!d) return info;
    info.csHash = RegisterShaderBlob("CS", d->CS);
    info.isCompute = true;
    return info;
}

struct OptShaderVariant {
    uint8_t slot;
    const uint8_t* bc;
    size_t sz;
    const char* tag;
};

static int GetOptVariantsForHash(uint64_t hash, bool isCompute, OptShaderVariant out[5]) {
    if (isCompute) {
        if (hash == 0xdbbac30a85e6722aULL) {
            out[0] = { 1, kDXIL_mesh_cull_v1, kDXIL_mesh_cull_v1_Size, "mesh_cull_v1" };
            out[1] = { 2, kDXIL_mesh_cull_v2, kDXIL_mesh_cull_v2_Size, "mesh_cull_v2" };
            return 2;
        }
        if (hash == 0x950fe906c10c1cbaULL) {
            out[0] = { 1, kDXIL_mesh_cull2_v1, kDXIL_mesh_cull2_v1_Size, "mesh_cull2_v1" };
            return 1;
        }
        if (hash == 0x647ec3b7788d61f4ULL) {
            out[0] = { 1, kDXIL_vis_wave_v1, kDXIL_vis_wave_v1_Size, "vis_wave_v1" };
            return 1;
        }
        if (hash == 0xb627bae9c87045d3ULL) {
            out[0] = { 1, kDXIL_cp_cull_v1, kDXIL_cp_cull_v1_Size, "cp_cull_v1" };
            return 1;
        }
        if (hash == 0x0821c3da1e8afcd2ULL) {
            out[0] = { 1, kDXIL_nodes_throttle_v1, kDXIL_nodes_throttle_v1_Size, "nodes_throttle_v1" };
            return 1;
        }
        if (hash == 0xf6b2e1b7c2560babULL) {
            out[0] = { 1, kDXIL_refl_v1, kDXIL_refl_v1_Size, "refl_ssa1" };
            out[1] = { 2, kDXIL_refl_v2, kDXIL_refl_v2_Size, "refl_ssa2" };
            out[2] = { 3, kDXIL_refl_v3, kDXIL_refl_v3_Size, "refl_ssa3" };
            out[3] = { 4, kDXIL_refl_v4, kDXIL_refl_v4_Size, "refl_ssa4" };
            out[4] = { 5, kDXIL_refl_v5, kDXIL_refl_v5_Size, "refl_ssa5" };
            out[5] = { 6, kDXIL_refl_occ, kDXIL_refl_occ_Size, "refl_occ" };
            out[6] = { 7, kDXIL_refl_occ_3tap, kDXIL_refl_occ_3tap_Size, "refl_occ_3tap" };
            return 7;
        }
        if (hash == 0x397d5b24b450f2a8ULL) {
            out[0] = { 1, kDXIL_ple_v1, kDXIL_ple_v1_Size, "ple_v1" };
            out[1] = { 2, kDXIL_ple_v2, kDXIL_ple_v2_Size, "ple_v2" };
            out[2] = { 3, kDXIL_ple_v3, kDXIL_ple_v3_Size, "ple_ssa2" };
            out[3] = { 4, kDXIL_ple_v4, kDXIL_ple_v4_Size, "ple_v4" };
            return 4;
        }
        if (hash == 0x9defc9fb8a982276ULL) {
            out[0] = { 1, kDXIL_fog_ssa1, kDXIL_fog_ssa1_Size, "fog_ssa1" };
            out[1] = { 2, kDXIL_fog_ssa2, kDXIL_fog_ssa2_Size, "fog_ssa2" };
            out[2] = { 3, kDXIL_fog_occ2, kDXIL_fog_occ2_Size, "fog_occ2" };
            return 3;
        }
        if (hash == 0x3286f56a9b06f77dULL) {
            out[0] = { 1, kDXIL_fog_comp_x2, kDXIL_fog_comp_x2_Size, "fog_comp_x2" };
            return 1;
        }
        if (hash == 0x35d4ca454c893dd8ULL) {
            out[0] = { 1, kDXIL_fog_integ_x2, kDXIL_fog_integ_x2_Size, "fog_integ_x2" };
            return 1;
        }
        if (hash == 0xe8837f170379257cULL) {
            out[0] = { 1, kDXIL_sh_nodes_050, kDXIL_sh_nodes_050_Size, "sh_nodes_050" };
            out[1] = { 2, kDXIL_sh_nodes_025, kDXIL_sh_nodes_025_Size, "sh_nodes_025" };
            out[2] = { 3, kDXIL_sh_nodes_012, kDXIL_sh_nodes_012_Size, "sh_nodes_012" };
            return 3;
        }
        if (hash == 0x4e717c2272eb8148ULL) {
            out[0] = { 1, kDXIL_sh_batch_050, kDXIL_sh_batch_050_Size, "sh_batch_050" };
            out[1] = { 2, kDXIL_sh_batch_025, kDXIL_sh_batch_025_Size, "sh_batch_025" };
            out[2] = { 3, kDXIL_sh_batch_012, kDXIL_sh_batch_012_Size, "sh_batch_012" };
            return 3;
        }
        if (hash == 0x9e15e8985ed45ecbULL) {
            out[0] = { 1, kDXIL_sh_mesh_050, kDXIL_sh_mesh_050_Size, "sh_mesh_050" };
            out[1] = { 2, kDXIL_sh_mesh_025, kDXIL_sh_mesh_025_Size, "sh_mesh_025" };
            out[2] = { 3, kDXIL_sh_mesh_012, kDXIL_sh_mesh_012_Size, "sh_mesh_012" };
            return 3;
        }
    } else {
        if (hash == 0x1400ef2327ab1fb1ULL) {
            out[0] = { 1, kDXIL_gtao_v1, kDXIL_gtao_v1_Size, "gtao_v1" };
            out[1] = { 2, kDXIL_gtao_v2, kDXIL_gtao_v2_Size, "gtao_v2" };
            return 2;
        }
        if (hash == 0xda9fe8cb663381a2ULL) {
            out[0] = { 1, kDXIL_tlv_filter_v1, kDXIL_tlv_filter_v1_Size, "tlv_filter_v1" };
            return 1;
        }
        if (hash == 0xc9b3269f5b403ee2ULL) {
            out[0] = { 1, kDXIL_dlight_cs4_a, kDXIL_dlight_cs4_a_Size, "dlight_cs4_a" };
            return 1;
        }
        if (hash == 0xff134b6b13e4e273ULL) {
            out[0] = { 1, kDXIL_dlight_cs4_b, kDXIL_dlight_cs4_b_Size, "dlight_cs4_b" };
            return 1;
        }
        if (hash == 0xed87c91be5e0594fULL) {
            out[0] = { 1, kDXIL_shadow_pcf_v1, kDXIL_shadow_pcf_v1_Size, "shadow_pcf_v1" };
            return 1;
        }
    }
    return 0;
}

static void TryBuildGraphicsAltPSO(ID3D12Device* dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, PSOInfo& info) {
    if (!dev || !desc) return;
    OptShaderVariant vars[8];
    int n = GetOptVariantsForHash(info.psHash, false, vars);
    for (int i = 0; i < n; ++i) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mod = *desc;
        mod.PS.pShaderBytecode = vars[i].bc;
        mod.PS.BytecodeLength = vars[i].sz;
        mod.CachedPSO.pCachedBlob = nullptr;
        mod.CachedPSO.CachedBlobSizeInBytes = 0;
        ID3D12PipelineState* alt = nullptr;
        HRESULT hr = o_Dev_CreateGraphicsPSO(dev, &mod, IID_PPV_ARGS(&alt));
        if (SUCCEEDED(hr) && alt) {
            info.altPSO[vars[i].slot] = alt;
            Logf("[OPT] Built Graphics altPSO[%u] %s (PS_%016llx -> %p)\n",
                 (unsigned)vars[i].slot, vars[i].tag, (unsigned long long)info.psHash, alt);
        } else {
            Logf("[ERR] Failed Graphics altPSO[%u] %s hr=0x%08lx\n",
                 (unsigned)vars[i].slot, vars[i].tag, (unsigned long)hr);
        }
    }
}

static void TryBuildComputeAltPSO(ID3D12Device* dev, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, PSOInfo& info) {
    if (!dev || !desc) return;
    OptShaderVariant vars[8];
    int n = GetOptVariantsForHash(info.csHash, true, vars);
    for (int i = 0; i < n; ++i) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC mod = *desc;
        mod.CS.pShaderBytecode = vars[i].bc;
        mod.CS.BytecodeLength = vars[i].sz;
        mod.CachedPSO.pCachedBlob = nullptr;
        mod.CachedPSO.CachedBlobSizeInBytes = 0;
        ID3D12PipelineState* alt = nullptr;
        HRESULT hr = o_Dev_CreateComputePSO(dev, &mod, IID_PPV_ARGS(&alt));
        if (SUCCEEDED(hr) && alt) {
            info.altPSO[vars[i].slot] = alt;
            Logf("[OPT] Built Compute altPSO[%u] %s (CS_%016llx -> %p)\n",
                 (unsigned)vars[i].slot, vars[i].tag, (unsigned long long)info.csHash, alt);
        } else {
            Logf("[ERR] Failed Compute altPSO[%u] %s hr=0x%08lx\n",
                 (unsigned)vars[i].slot, vars[i].tag, (unsigned long)hr);
        }
    }
}

static void TryBuildStreamAltPSO(ID3D12Device2* dev, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, PSOInfo& info) {
    if (!dev || !desc || !desc->pPipelineStateSubobjectStream || desc->SizeInBytes == 0) return;
    OptShaderVariant vars[8];
    int n = 0;
    D3D12_PIPELINE_STATE_SUBOBJECT_TYPE targetType = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
    if (info.csHash) {
        n = GetOptVariantsForHash(info.csHash, true, vars);
        targetType = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS;
    } else if (info.psHash) {
        n = GetOptVariantsForHash(info.psHash, false, vars);
        targetType = D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS;
    }
    if (n == 0) return;

    for (int i = 0; i < n; ++i) {
        std::vector<uint8_t> copy((const uint8_t*)desc->pPipelineStateSubobjectStream,
                                  (const uint8_t*)desc->pPipelineStateSubobjectStream + desc->SizeInBytes);
        uint8_t* ptr = copy.data();
        uint8_t* end = ptr + copy.size();
        auto alignUp = [](size_t v, size_t a) { return (v + a - 1) & ~(a - 1); };
        while (ptr + sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE) <= end) {
            auto type = *(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE*)ptr;
            size_t pa = 4, ps = 0;
            switch (type) {
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: pa = alignof(void*); ps = sizeof(void*); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS:
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS:
                    pa = alignof(D3D12_SHADER_BYTECODE); ps = sizeof(D3D12_SHADER_BYTECODE); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: pa = alignof(D3D12_STREAM_OUTPUT_DESC); ps = sizeof(D3D12_STREAM_OUTPUT_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: pa = alignof(D3D12_BLEND_DESC); ps = sizeof(D3D12_BLEND_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: pa = alignof(UINT); ps = sizeof(UINT); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: pa = alignof(D3D12_RASTERIZER_DESC); ps = sizeof(D3D12_RASTERIZER_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: pa = alignof(D3D12_DEPTH_STENCIL_DESC); ps = sizeof(D3D12_DEPTH_STENCIL_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: pa = alignof(D3D12_INPUT_LAYOUT_DESC); ps = sizeof(D3D12_INPUT_LAYOUT_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE: pa = alignof(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE); ps = sizeof(D3D12_INDEX_BUFFER_STRIP_CUT_VALUE); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: pa = alignof(D3D12_PRIMITIVE_TOPOLOGY_TYPE); ps = sizeof(D3D12_PRIMITIVE_TOPOLOGY_TYPE); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: pa = alignof(D3D12_RT_FORMAT_ARRAY); ps = sizeof(D3D12_RT_FORMAT_ARRAY); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: pa = alignof(DXGI_FORMAT); ps = sizeof(DXGI_FORMAT); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: pa = alignof(DXGI_SAMPLE_DESC); ps = sizeof(DXGI_SAMPLE_DESC); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: pa = alignof(UINT); ps = sizeof(UINT); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: pa = alignof(D3D12_CACHED_PIPELINE_STATE); ps = sizeof(D3D12_CACHED_PIPELINE_STATE); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: pa = alignof(D3D12_PIPELINE_STATE_FLAGS); ps = sizeof(D3D12_PIPELINE_STATE_FLAGS); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: pa = alignof(D3D12_DEPTH_STENCIL_DESC1); ps = sizeof(D3D12_DEPTH_STENCIL_DESC1); break;
                case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: pa = alignof(D3D12_VIEW_INSTANCING_DESC); ps = sizeof(D3D12_VIEW_INSTANCING_DESC); break;
                default: goto done_parse;
            }
            size_t poff = alignUp(sizeof(D3D12_PIPELINE_STATE_SUBOBJECT_TYPE), pa);
            uint8_t* payload = ptr + poff;
            if (payload + ps > end) break;
            if (type == targetType) {
                auto* sbc = (D3D12_SHADER_BYTECODE*)payload;
                sbc->pShaderBytecode = vars[i].bc;
                sbc->BytecodeLength = vars[i].sz;
            } else if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO) {
                auto* cp = (D3D12_CACHED_PIPELINE_STATE*)payload;
                cp->pCachedBlob = nullptr;
                cp->CachedBlobSizeInBytes = 0;
            }
            ptr += alignUp(poff + ps, sizeof(void*));
        }
    done_parse:
        D3D12_PIPELINE_STATE_STREAM_DESC modDesc{ copy.size(), copy.data() };
        ID3D12PipelineState* alt = nullptr;
        HRESULT hr = o_Dev_CreatePipelineState(dev, &modDesc, IID_PPV_ARGS(&alt));
        if (SUCCEEDED(hr) && alt) {
            info.altPSO[vars[i].slot] = alt;
            Logf("[OPT] Built Stream altPSO[%u] %s (%p)\n", (unsigned)vars[i].slot, vars[i].tag, alt);
        } else {
            Logf("[ERR] Failed Stream altPSO[%u] %s hr=0x%08lx\n", (unsigned)vars[i].slot, vars[i].tag, (unsigned long)hr);
        }
    }
}

static HRESULT STDMETHODCALLTYPE hk_PL_LoadGraphics(ID3D12PipelineLibrary* pl, LPCWSTR name,
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** ppPSO) {
    HRESULT hr = o_PL_LoadGraphics(pl, name, desc, riid, ppPSO);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = MakeGraphicsPSOInfo(desc);
        TryBuildGraphicsAltPSO(g_device, desc, info);
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_PL_LoadCompute(ID3D12PipelineLibrary* pl, LPCWSTR name,
        const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID riid, void** ppPSO) {
    HRESULT hr = o_PL_LoadCompute(pl, name, desc, riid, ppPSO);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = MakeComputePSOInfo(desc);
        TryBuildComputeAltPSO(g_device, desc, info);
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_PL_LoadPipeline(ID3D12PipelineLibrary1* pl, LPCWSTR name,
        const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** ppPSO) {
    double t0 = NowMs();
    HRESULT hr = o_PL_LoadPipeline(pl, name, desc, riid, ppPSO);
    double dt = NowMs() - t0;
    g_framePsoCreateUs.fetch_add((uint64_t)(dt * 1000.0), std::memory_order_relaxed);
    g_framePsoCreateCnt.fetch_add(1, std::memory_order_relaxed);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = ParseStreamDesc(desc);
        ID3D12Device2* d2 = nullptr;
        if (g_device && SUCCEEDED(g_device->QueryInterface(IID_PPV_ARGS(&d2))) && d2) {
            TryBuildStreamAltPSO(d2, desc, info);
            d2->Release();
        }
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreateCommandQueue(ID3D12Device* dev, const D3D12_COMMAND_QUEUE_DESC* desc, REFIID riid, void** ppQ) {
    HRESULT hr = o_Dev_CreateCommandQueue(dev, desc, riid, ppQ);
    if (SUCCEEDED(hr) && ppQ && *ppQ) {
        auto* cq = (ID3D12CommandQueue*)*ppQ;
        if (PatchVtableSlot(cq, 10, (void*)hk_CQ_ExecuteCommandLists, (void**)&o_CQ_ExecuteCommandLists)) {
            Logf("[HOOK] ID3D12CommandQueue::ExecuteCommandLists hooked (%p, type=%d)\n", cq, desc ? (int)desc->Type : -1);
        }
        if (desc && desc->Type == D3D12_COMMAND_LIST_TYPE_DIRECT && !g_directQueue) {
            g_directQueue = cq;
        }
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreateGraphicsPSO(ID3D12Device* dev, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid, void** ppPSO) {
    double t0 = NowMs();
    HRESULT hr = o_Dev_CreateGraphicsPSO(dev, desc, riid, ppPSO);
    double dt = NowMs() - t0;
    g_framePsoCreateUs.fetch_add((uint64_t)(dt * 1000.0), std::memory_order_relaxed);
    g_framePsoCreateCnt.fetch_add(1, std::memory_order_relaxed);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = MakeGraphicsPSOInfo(desc);
        TryBuildGraphicsAltPSO(dev, desc, info);
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreateComputePSO(ID3D12Device* dev, const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc, REFIID riid, void** ppPSO) {
    double t0 = NowMs();
    HRESULT hr = o_Dev_CreateComputePSO(dev, desc, riid, ppPSO);
    double dt = NowMs() - t0;
    g_framePsoCreateUs.fetch_add((uint64_t)(dt * 1000.0), std::memory_order_relaxed);
    g_framePsoCreateCnt.fetch_add(1, std::memory_order_relaxed);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = MakeComputePSOInfo(desc);
        TryBuildComputeAltPSO(dev, desc, info);
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreatePipelineState(ID3D12Device2* dev, const D3D12_PIPELINE_STATE_STREAM_DESC* desc, REFIID riid, void** ppPSO) {
    double t0 = NowMs();
    HRESULT hr = o_Dev_CreatePipelineState(dev, desc, riid, ppPSO);
    double dt = NowMs() - t0;
    g_framePsoCreateUs.fetch_add((uint64_t)(dt * 1000.0), std::memory_order_relaxed);
    g_framePsoCreateCnt.fetch_add(1, std::memory_order_relaxed);
    if (SUCCEEDED(hr) && ppPSO && *ppPSO) {
        PSOInfo info = ParseStreamDesc(desc);
        TryBuildStreamAltPSO(dev, desc, info);
        RegisterPSO((ID3D12PipelineState*)*ppPSO, info);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreatePipelineLibrary(ID3D12Device1* dev, const void* blob, SIZE_T len, REFIID riid, void** ppLib) {
    HRESULT hr = o_Dev_CreatePipelineLibrary(dev, blob, len, riid, ppLib);
    if (SUCCEEDED(hr) && ppLib && *ppLib) {
        auto* pl = (ID3D12PipelineLibrary*)*ppLib;
        PatchVtableSlot(pl, 9,  (void*)hk_PL_LoadGraphics, (void**)&o_PL_LoadGraphics);
        PatchVtableSlot(pl, 10, (void*)hk_PL_LoadCompute,  (void**)&o_PL_LoadCompute);
        ID3D12PipelineLibrary1* pl1 = nullptr;
        if (SUCCEEDED(pl->QueryInterface(IID_PPV_ARGS(&pl1))) && pl1) {
            PatchVtableSlot(pl1, 13, (void*)hk_PL_LoadPipeline, (void**)&o_PL_LoadPipeline);
            pl1->Release();
        }
        Logf("[HOOK] ID3D12PipelineLibrary hooked (%p, blob=%zu bytes)\n", pl, len);
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreateCommandList(ID3D12Device* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
        ID3D12CommandAllocator* alloc, ID3D12PipelineState* pso, REFIID riid, void** ppCL) {
    HRESULT hr = o_Dev_CreateCommandList(dev, nodeMask, type, alloc, pso, riid, ppCL);
    if (SUCCEEDED(hr) && ppCL && *ppCL && (type == D3D12_COMMAND_LIST_TYPE_DIRECT || type == D3D12_COMMAND_LIST_TYPE_COMPUTE)) {
        auto* cl = (ID3D12GraphicsCommandList*)*ppCL;
        HookCommandList(cl);
        CmdListState* st = GetCLState(cl);
        st->type = type;
        st->curPSO = pso;
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE hk_Dev_CreateCommandList1(ID3D12Device4* dev, UINT nodeMask, D3D12_COMMAND_LIST_TYPE type,
        D3D12_COMMAND_LIST_FLAGS flags, REFIID riid, void** ppCL) {
    HRESULT hr = o_Dev_CreateCommandList1(dev, nodeMask, type, flags, riid, ppCL);
    if (SUCCEEDED(hr) && ppCL && *ppCL && (type == D3D12_COMMAND_LIST_TYPE_DIRECT || type == D3D12_COMMAND_LIST_TYPE_COMPUTE)) {
        auto* cl = (ID3D12GraphicsCommandList*)*ppCL;
        HookCommandList(cl);
        CmdListState* st = GetCLState(cl);
        st->type = type;
    }
    return hr;
}

static void STDMETHODCALLTYPE hk_Dev_CreateRTV(ID3D12Device* dev, ID3D12Resource* res,
        const D3D12_RENDER_TARGET_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE dest) {
    o_Dev_CreateRTV(dev, res, desc, dest);
    if (!res) return;
    if (!g_gpuProfArmed.load(std::memory_order_relaxed) && !g_traceArmed.load(std::memory_order_relaxed) &&
        g_opt.shadowFarRate.load(std::memory_order_relaxed) <= 1) return;
    D3D12_RESOURCE_DESC rd = SafeGetResourceDesc(res);
    uint32_t mip = 0;
    DXGI_FORMAT fmt = rd.Format;
    if (desc) {
        if (desc->Format != DXGI_FORMAT_UNKNOWN) fmt = desc->Format;
        if (desc->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2D) mip = desc->Texture2D.MipSlice;
        else if (desc->ViewDimension == D3D12_RTV_DIMENSION_TEXTURE2DARRAY) mip = desc->Texture2DArray.MipSlice;
    }
    ViewInfo vi{};
    vi.width = std::max<uint32_t>(1, (uint32_t)(rd.Width >> mip));
    vi.height = std::max<uint32_t>(1, rd.Height >> mip);
    vi.format = fmt;
    vi.resource = res;
    std::unique_lock<std::shared_mutex> ulk(g_viewMutex);
    g_rtvMap[dest.ptr] = vi;
}

static void STDMETHODCALLTYPE hk_Dev_CreateDSV(ID3D12Device* dev, ID3D12Resource* res,
        const D3D12_DEPTH_STENCIL_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE dest) {
    o_Dev_CreateDSV(dev, res, desc, dest);
    if (!res) return;
    if (!g_gpuProfArmed.load(std::memory_order_relaxed) && !g_traceArmed.load(std::memory_order_relaxed) &&
        g_opt.shadowFarRate.load(std::memory_order_relaxed) <= 1) return;
    D3D12_RESOURCE_DESC rd = SafeGetResourceDesc(res);
    uint32_t mip = 0;
    DXGI_FORMAT fmt = rd.Format;
    if (desc) {
        if (desc->Format != DXGI_FORMAT_UNKNOWN) fmt = desc->Format;
        if (desc->ViewDimension == D3D12_DSV_DIMENSION_TEXTURE2D) mip = desc->Texture2D.MipSlice;
        else if (desc->ViewDimension == D3D12_DSV_DIMENSION_TEXTURE2DARRAY) mip = desc->Texture2DArray.MipSlice;
    }
    ViewInfo vi{};
    vi.width = std::max<uint32_t>(1, (uint32_t)(rd.Width >> mip));
    vi.height = std::max<uint32_t>(1, rd.Height >> mip);
    vi.format = fmt;
    vi.resource = res;
    std::unique_lock<std::shared_mutex> ulk(g_viewMutex);
    g_dsvMap[dest.ptr] = vi;
}

static void HookDevice(ID3D12Device* dev) {
    if (!dev) return;
    g_device = dev;
    PatchVtableSlot(dev, 8,  (void*)hk_Dev_CreateCommandQueue, (void**)&o_Dev_CreateCommandQueue);
    PatchVtableSlot(dev, 10, (void*)hk_Dev_CreateGraphicsPSO,  (void**)&o_Dev_CreateGraphicsPSO);
    PatchVtableSlot(dev, 11, (void*)hk_Dev_CreateComputePSO,   (void**)&o_Dev_CreateComputePSO);
    PatchVtableSlot(dev, 12, (void*)hk_Dev_CreateCommandList,  (void**)&o_Dev_CreateCommandList);
    PatchVtableSlot(dev, 20, (void*)hk_Dev_CreateRTV,          (void**)&o_Dev_CreateRTV);
    PatchVtableSlot(dev, 21, (void*)hk_Dev_CreateDSV,          (void**)&o_Dev_CreateDSV);

    ID3D12Device1* d1 = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&d1))) && d1) {
        PatchVtableSlot(d1, 44, (void*)hk_Dev_CreatePipelineLibrary, (void**)&o_Dev_CreatePipelineLibrary);
        d1->Release();
    }
    ID3D12Device2* d2 = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&d2))) && d2) {
        PatchVtableSlot(d2, 47, (void*)hk_Dev_CreatePipelineState, (void**)&o_Dev_CreatePipelineState);
        d2->Release();
    }
    ID3D12Device4* d4 = nullptr;
    if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&d4))) && d4) {
        PatchVtableSlot(d4, 51, (void*)hk_Dev_CreateCommandList1, (void**)&o_Dev_CreateCommandList1);
        d4->Release();
    }
    Logf("[HOOK] ID3D12Device hooked (%p)\n", dev);
    HookDXGIFactory();
}

// ============================================================================
// Exported d3d12.dll Entry Points
// ============================================================================

extern "C" {

HRESULT WINAPI D3D12CreateDevice(IUnknown* pAdapter, D3D_FEATURE_LEVEL MinFeatureLevel, REFIID riid, void** ppDevice) {
    EnsureRealD3D12();
    if (!pfn_D3D12CreateDevice) return E_FAIL;
    HRESULT hr = pfn_D3D12CreateDevice(pAdapter, MinFeatureLevel, riid, ppDevice);
    Logf("[API] D3D12CreateDevice(adapter=%p, fl=0x%x) -> hr=0x%08lx dev=%p\n",
         pAdapter, (unsigned)MinFeatureLevel, (unsigned long)hr, (ppDevice ? *ppDevice : nullptr));
    if (SUCCEEDED(hr) && ppDevice && *ppDevice) {
        ID3D12Device* dev = nullptr;
        if (SUCCEEDED(((IUnknown*)*ppDevice)->QueryInterface(IID_PPV_ARGS(&dev))) && dev) {
            HookDevice(dev);
            dev->Release();
        }
    }
    return hr;
}

HRESULT WINAPI D3D12GetInterface(REFCLSID rclsid, REFIID riid, void** ppvDebug) {
    EnsureRealD3D12();
    if (!pfn_D3D12GetInterface) return E_NOINTERFACE;
    HRESULT hr = pfn_D3D12GetInterface(rclsid, riid, ppvDebug);
    Logf("[API] D3D12GetInterface -> hr=0x%08lx ptr=%p\n", (unsigned long)hr, ppvDebug ? *ppvDebug : nullptr);
    return hr;
}

HRESULT WINAPI D3D12SerializeRootSignature(const D3D12_ROOT_SIGNATURE_DESC* pRootSignature,
        D3D_ROOT_SIGNATURE_VERSION Version, ID3DBlob** ppBlob, ID3DBlob** ppErrorBlob) {
    EnsureRealD3D12();
    return pfn_D3D12SerializeRootSignature ? pfn_D3D12SerializeRootSignature(pRootSignature, Version, ppBlob, ppErrorBlob) : E_FAIL;
}

HRESULT WINAPI D3D12SerializeVersionedRootSignature(const D3D12_VERSIONED_ROOT_SIGNATURE_DESC* pRootSignature,
        ID3DBlob** ppBlob, ID3DBlob** ppErrorBlob) {
    EnsureRealD3D12();
    return pfn_D3D12SerializeVersionedRootSignature ? pfn_D3D12SerializeVersionedRootSignature(pRootSignature, ppBlob, ppErrorBlob) : E_FAIL;
}

HRESULT WINAPI D3D12CreateRootSignatureDeserializer(LPCVOID pSrcData, SIZE_T SrcDataSizeInBytes,
        REFIID pRootSignatureDeserializerInterface, void** ppRootSignatureDeserializer) {
    EnsureRealD3D12();
    return pfn_D3D12CreateRootSignatureDeserializer ? pfn_D3D12CreateRootSignatureDeserializer(pSrcData, SrcDataSizeInBytes, pRootSignatureDeserializerInterface, ppRootSignatureDeserializer) : E_FAIL;
}

HRESULT WINAPI D3D12CreateVersionedRootSignatureDeserializer(LPCVOID pSrcData, SIZE_T SrcDataSizeInBytes,
        REFIID pRootSignatureDeserializerInterface, void** ppRootSignatureDeserializer) {
    EnsureRealD3D12();
    return pfn_D3D12CreateVersionedRootSignatureDeserializer ? pfn_D3D12CreateVersionedRootSignatureDeserializer(pSrcData, SrcDataSizeInBytes, pRootSignatureDeserializerInterface, ppRootSignatureDeserializer) : E_FAIL;
}

HRESULT WINAPI D3D12EnableExperimentalFeatures(UINT NumFeatures, const IID* pIIDs, void* pConfigurationStructs, UINT* pConfigurationStructSizes) {
    EnsureRealD3D12();
    return pfn_D3D12EnableExperimentalFeatures ? pfn_D3D12EnableExperimentalFeatures(NumFeatures, pIIDs, pConfigurationStructs, pConfigurationStructSizes) : E_FAIL;
}

HRESULT WINAPI D3D12GetDebugInterface(REFIID riid, void** ppvDebug) {
    EnsureRealD3D12();
    return pfn_D3D12GetDebugInterface ? pfn_D3D12GetDebugInterface(riid, ppvDebug) : E_NOINTERFACE;
}

static LONG WINAPI CrashVEH(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == 0x406D1388 || code == 0x000006BA || code == 0xE06D7363 || code == 0x40010006)
        return EXCEPTION_CONTINUE_SEARCH;
    if ((code & 0xC0000000u) == 0xC0000000u) {
        void* addr = ep->ExceptionRecord->ExceptionAddress;
        HMODULE mod = nullptr;
        char modName[MAX_PATH] = "unknown";
        uintptr_t rva = (uintptr_t)addr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCSTR)addr, &mod) && mod) {
            GetModuleFileNameA(mod, modName, MAX_PATH);
            rva = (uintptr_t)addr - (uintptr_t)mod;
        }
        Logf("[CRASH] Exception 0x%08lx at %p (%s + 0x%llx) info0=%llx info1=%llx\n",
             (unsigned long)code, addr, modName, (unsigned long long)rva,
             ep->ExceptionRecord->NumberParameters > 0 ? (unsigned long long)ep->ExceptionRecord->ExceptionInformation[0] : 0ULL,
             ep->ExceptionRecord->NumberParameters > 1 ? (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1] : 0ULL);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static PVOID g_vehHandle = nullptr;

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);
        // Pin DLL in memory so third-party probes (e.g. OptiScaler dxgi.dll) calling FreeLibrary("d3d12.dll")
        // cannot unload us out from under our IAT / vtable / VEH hooks!
        HMODULE hPinned = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           (LPCSTR)&DllMain, &hPinned);
        g_vehHandle = AddVectoredExceptionHandler(1, CrashVEH);
        HookExeIAT("XINPUT1_3.dll", "XInputGetState", 2, (void*)hk_XInputGetState, (void**)&o_XInputGetState);
        Logf("\n================ FF7RDeckOpt v10.7 ATTACH (pid=%lu) ================\n", GetCurrentProcessId());
        LoadConfigIni(hInst);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_vehHandle) { RemoveVectoredExceptionHandler(g_vehHandle); g_vehHandle = nullptr; }
        Logf("================ FF7RDeckOpt v10.7 DETACH (frames=%llu) ================\n",
             (unsigned long long)g_totalPresents.load());
    }
    return TRUE;
}

} // extern "C"
