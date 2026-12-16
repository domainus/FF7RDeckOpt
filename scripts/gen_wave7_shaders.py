#!/usr/bin/env python3
import os, subprocess, sys

BASE = os.path.expanduser("~/ff7r_opt")
DISASM = f"{BASE}/disasm"
PATCHED = f"{BASE}/patched"
SRC_H = f"{BASE}/src/opt_shaders.h"
DXIL_ASM = f"{BASE}/tools/dxil_asm"

def assemble(name, ll_text):
    ll_path = f"{PATCHED}/{name}.ll"
    dxil_path = f"{PATCHED}/{name}.dxil"
    with open(ll_path, "w") as f:
        f.write(ll_text)
    r = subprocess.run([DXIL_ASM, ll_path, dxil_path], capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL {name}:\n{r.stdout}\n{r.stderr}")
        sys.exit(1)
    sz = os.path.getsize(dxil_path)
    print(f"OK   {name:24s} -> {sz:6d} bytes")
    return dxil_path

def patch_once(ll, old, new, label):
    cnt = ll.count(old)
    assert cnt == 1, f"{label}: expected 1 match, got {cnt} for:\n{old}"
    return ll.replace(old, new, 1)

scales = [
    ("050", "5.000000e-01"),
    ("025", "2.500000e-01"),
    ("012", "1.250000e-01"),
]

# 1) CS_e8837f170379257c: GenerateMassiveEnvironmentBatchedNodesCS (shadow)
ll_nodes_orig = open(f"{DISASM}/CS_e8837f170379257c.ll").read()
# 2) CS_4e717c2272eb8148: ComputeMassiveEnvironmentGenerateBatches (shadow)
ll_batch_orig = open(f"{DISASM}/CS_4e717c2272eb8148.ll").read()
# 3) CS_9e15e8985ed45ecb: GenerateMassiveEnvironmentBatchedMeshlets (shadow)
ll_mesh_orig = open(f"{DISASM}/CS_9e15e8985ed45ecb.ll").read()

for tag, flt in scales:
    ll1 = patch_once(
        ll_nodes_orig,
        "  %181 = extractvalue %dx.types.CBufRet.f32 %180, 0\n",
        f"  %s181 = extractvalue %dx.types.CBufRet.f32 %180, 0\n  %181 = fmul fast float %s181, {flt}\n",
        f"sh_nodes_{tag}",
    )
    assemble(f"sh_nodes_{tag}", ll1)

    ll2 = patch_once(
        ll_batch_orig,
        "  %136 = extractvalue %dx.types.CBufRet.f32 %135, 0\n",
        f"  %s136 = extractvalue %dx.types.CBufRet.f32 %135, 0\n  %136 = fmul fast float %s136, {flt}\n",
        f"sh_batch_{tag}",
    )
    assemble(f"sh_batch_{tag}", ll2)

    ll3 = patch_once(
        ll_mesh_orig,
        "  %210 = extractvalue %dx.types.CBufRet.f32 %209, 0\n",
        f"  %s210 = extractvalue %dx.types.CBufRet.f32 %209, 0\n  %210 = fmul fast float %s210, {flt}\n",
        f"sh_mesh_{tag}",
    )
    assemble(f"sh_mesh_{tag}", ll3)

blobs = {
    "mesh_cull_v1":      f"{PATCHED}/mesh_cull_v1.dxil",
    "mesh_cull2_v1":     f"{PATCHED}/mesh_cull2_v1.dxil",
    "mesh_cull_v2":      f"{PATCHED}/mesh_cull_v2.dxil",
    "mesh_cull2_v2":     f"{PATCHED}/mesh_cull2_v2.dxil",
    "vis_wave_v1":       f"{PATCHED}/vis_wave_v1.dxil",
    "cp_cull_v1":        f"{PATCHED}/cp_cull_v1.dxil",
    "nodes_throttle_v1": f"{PATCHED}/nodes_throttle_v1.dxil",
    "refl_v1":           f"{PATCHED}/refl_ssa1.dxil",
    "refl_v2":           f"{PATCHED}/refl_ssa2.dxil",
    "refl_v3":           f"{PATCHED}/refl_ssa3.dxil",
    "refl_v4":           f"{PATCHED}/refl_ssa4.dxil",
    "refl_v5":           f"{PATCHED}/refl_ssa5.dxil",
    "refl_occ":          f"{PATCHED}/refl_v2.dxil",
    "refl_occ_3tap":     f"{PATCHED}/refl_v2_3tap.dxil",
    "ple_v1":            f"{PATCHED}/ple_v1.dxil",
    "ple_v2":            f"{PATCHED}/ple_v2.dxil",
    "ple_v3":            f"{PATCHED}/ple_ssa2.dxil",
    "ple_v4":            f"{PATCHED}/ple_v3.dxil",
    "fog_ssa1":          f"{PATCHED}/fog_ssa1.dxil",
    "fog_ssa2":          f"{PATCHED}/fog_ssa2.dxil",
    "fog_occ2":          f"{PATCHED}/fog_occ2.dxil",
    "fog_comp_x2":       f"{PATCHED}/fog_comp_x2.dxil",
    "fog_integ_x2":      f"{PATCHED}/fog_integ_x2.dxil",
    "gtao_v1":           f"{PATCHED}/gtao_v1.dxil",
    "gtao_v2":           f"{PATCHED}/gtao_v2.dxil",
    "tlv_filter_v1":     f"{PATCHED}/tlv_filter_v1.dxil",
    "contact_ps1_v1":    f"{PATCHED}/contact_ps1_v1.dxil",
    "contact_ps2_v1":    f"{PATCHED}/contact_ps2_v1.dxil",
    "shadow_pcf_v1":     f"{PATCHED}/shadow_pcf_v1.dxil",
    "taa_v1":            f"{PATCHED}/taa_v1.dxil",
    "sh_nodes_050":      f"{PATCHED}/sh_nodes_050.dxil",
    "sh_nodes_025":      f"{PATCHED}/sh_nodes_025.dxil",
    "sh_nodes_012":      f"{PATCHED}/sh_nodes_012.dxil",
    "sh_batch_050":      f"{PATCHED}/sh_batch_050.dxil",
    "sh_batch_025":      f"{PATCHED}/sh_batch_025.dxil",
    "sh_batch_012":      f"{PATCHED}/sh_batch_012.dxil",
    "sh_mesh_050":       f"{PATCHED}/sh_mesh_050.dxil",
    "sh_mesh_025":       f"{PATCHED}/sh_mesh_025.dxil",
    "sh_mesh_012":       f"{PATCHED}/sh_mesh_012.dxil",
}

with open(SRC_H, "w") as out:
    out.write("#pragma once\n#include <cstdint>\n#include <cstddef>\n\n")
    for k, path in blobs.items():
        data = open(path, "rb").read()
        out.write(f"static const uint8_t kOpt_{k}[] = {{\n")
        for i in range(0, len(data), 16):
            chunk = data[i:i+16]
            out.write("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",\n")
        out.write(f"}};\nstatic const size_t kOpt_{k}_len = {len(data)};\n\n")
print(f"Wrote {SRC_H} with {len(blobs)} shader blobs!")
