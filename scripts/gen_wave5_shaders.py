#!/usr/bin/env python3
import os, re, subprocess

BASE = os.path.expanduser("~/ff7r_opt")
DISASM = f"{BASE}/disasm"
PATCHED = f"{BASE}/patched"
DXIL_ASM = f"{BASE}/tools/dxil_asm"
SRC_H = f"{BASE}/src/opt_shaders.h"

def nameify_ir(ll):
    out = []
    need_b0 = (", %0 ]" in ll or ", %0]" in ll)
    for line in ll.splitlines():
        if need_b0 and line.startswith("define void @") and line.rstrip().endswith("{"):
            out.append(line)
            out.append("b0:")
            continue
        m = re.match(r"^; <label>:(\d+)(.*)$", line)
        if m:
            out.append(f"b{m.group(1)}:{m.group(2)}")
            continue
        if line.strip().startswith(";"):
            out.append(line)
            continue
        line = re.sub(r"label %(\d+)\b", r"label %b\1", line)
        line = re.sub(r", %(\d+)\s*\]", r", %b\1 ]", line)
        line = re.sub(r"%(\d+)\b", r"%v\1", line)
        out.append(line)
    return "\n".join(out) + "\n"

def strip_unused_decls(ll):
    lines = ll.splitlines()
    body = "\n".join(l for l in lines if not l.startswith("declare "))
    out = []
    for l in lines:
        if l.startswith("declare "):
            m = re.search(r"@([A-Za-z0-9_.$]+)\(", l)
            if m and (f"@{m.group(1)}(" not in body):
                continue
        out.append(l)
    return "\n".join(out) + "\n"

def assemble(name, ll_text, already_named=False):
    ll_path = f"{PATCHED}/{name}.ll"
    dxil_path = f"{PATCHED}/{name}.dxil"
    if not already_named:
        ll_text = nameify_ir(ll_text)
    ll_text = strip_unused_decls(ll_text)
    with open(ll_path, "w") as f:
        f.write(ll_text)
    r = subprocess.run([DXIL_ASM, ll_path, dxil_path], capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL {name}:\n{r.stdout}\n{r.stderr}")
        raise SystemExit(1)
    print(f"OK   {name}: {os.path.getsize(dxil_path)} bytes")
    return dxil_path

# 1. shadow_pcf_v1: PS_ed87c91be5e0594f (4x textureGather 16-tap PCF -> 1x centered textureGather(1,1) 4-tap bilinear PCF with blue noise!)
def build_shadow_pcf_v1():
    ll = open(f"{DISASM}/PS_ed87c91be5e0594f.ll").read()
    # Shift receiver-plane depth-bias center from (-0.5,-0.5) to (+0.5,+0.5) to match offset (1,1)!
    old_c = "  %204 = fadd fast float %198, -5.000000e-01\n  %205 = fadd fast float %199, -5.000000e-01"
    new_c = "  %204 = fadd fast float %198, 5.000000e-01\n  %205 = fadd fast float %199, 5.000000e-01"
    assert old_c in ll
    ll = ll.replace(old_c, new_c, 1)

    # Shift the single textureGather from offset (0,0) -> (1,1) (exact center of the 4x4 kernel!)
    old_g = "  %211 = call %dx.types.ResRet.f32 @dx.op.textureGather.f32(i32 73, %dx.types.Handle %209, %dx.types.Handle %210, float %202, float %203, float undef, float undef, i32 0, i32 0, i32 0)  ; TextureGather(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,channel)"
    new_g = "  %211 = call %dx.types.ResRet.f32 @dx.op.textureGather.f32(i32 73, %dx.types.Handle %209, %dx.types.Handle %210, float %202, float %203, float undef, float undef, i32 1, i32 1, i32 0)"
    assert old_g in ll
    ll = ll.replace(old_g, new_g, 1)

    # Replace remaining 3 textureGathers + 4x4 tent blend (%281..%507) with exact 2x2 bilinear blend of (%280, %279, %277, %278)
    s0 = "  %281 = fadd fast float %198, 1.500000e+00"
    s1 = "  br label %508"
    i0 = ll.find(s0)
    i1 = ll.find(s1, i0)
    assert i0 != -1 and i1 != -1 and i1 > i0
    fast_bilin = """  %sp_omx = fsub fast float 1.000000e+00, %200
  %sp_omy = fsub fast float 1.000000e+00, %201
  %sp_r0a = fmul fast float %280, %sp_omx
  %sp_r0b = fmul fast float %279, %200
  %sp_r0  = fadd fast float %sp_r0a, %sp_r0b
  %sp_r1a = fmul fast float %277, %sp_omx
  %sp_r1b = fmul fast float %278, %200
  %sp_r1  = fadd fast float %sp_r1a, %sp_r1b
  %sp_c0  = fmul fast float %sp_r0, %sp_omy
  %sp_c1  = fmul fast float %sp_r1, %201
  %sp_pcf = fadd fast float %sp_c0, %sp_c1
  %507 = fadd float %sp_pcf, -1.000000e+00
"""
    ll = ll[:i0] + fast_bilin + ll[i1:]
    return assemble("shadow_pcf_v1", ll)

# 2. refl_ssa5: CS_f6b2e1b7c2560bab (1-probe Pure-SSA 3-tap cubemap + 3-tap fallback b1178!)
#    Start from refl_ssa4.ll (already 3-tap + 3-tap fallback b1178!) and unconditionally branch ssa_eval -> ssa_out!
def build_refl_ssa5():
    ll = open(f"{PATCHED}/refl_ssa4.ll").read()
    # Replace the end of ssa_eval (%s_try2 = ...) through ssa_eval2 so it goes straight to ssa_out (1-probe, 3 cubemap taps!)
    i0 = ll.find("  %s_try2 = ")
    i1 = ll.find("ssa_out:", i0)
    assert i0 != -1 and i1 != -1 and i1 > i0
    ll = ll[:i0] + "  br label %ssa_out\n\n" + ll[i1:]
    # Update phi nodes in ssa_out to single predecessor %ssa_eval
    i_out = ll.find("ssa_out:")
    i_end = ll.find("  br label %b1158", i_out)
    assert i_out != -1 and i_end != -1
    out_blk = ll[i_out:i_end]
    out_blk = re.sub(r"\[ (%s_a\d[rgb]), %ssa_eval \], \[ %s_a\d[rgb], %ssa_chk2 \], \[ %s_a\d[rgb], %ssa_cid2 \], \[ %s_m\d[rgb], %ssa_eval2 \]", r"[ \1, %ssa_eval ]", out_blk)
    ll = ll[:i_out] + out_blk + ll[i_end:]
    return assemble("refl_ssa5", ll, already_named=True)

build_shadow_pcf_v1()
build_refl_ssa5()

blobs = {
    "mesh_cull_v1":      f"{PATCHED}/mesh_cull_v1.dxil",
    "mesh_cull_v2":      f"{PATCHED}/mesh_cull_v2.dxil",
    "mesh_cull2_v1":     f"{PATCHED}/mesh_cull2_v1.dxil",
    "vis_wave_v1":       f"{PATCHED}/vis_wave_v1.dxil",
    "cp_cull_v1":        f"{PATCHED}/cp_cull_v1.dxil",
    "nodes_throttle_v1": f"{PATCHED}/nodes_throttle_v1.dxil",
    "refl_v1":           f"{PATCHED}/refl_ssa1.dxil",
    "refl_v2":           f"{PATCHED}/refl_ssa2.dxil",
    "refl_v3":           f"{PATCHED}/refl_ssa3.dxil",
    "refl_v4":           f"{PATCHED}/refl_ssa4.dxil",
    "refl_v5":           f"{PATCHED}/refl_ssa5.dxil",
    "ple_v1":            f"{PATCHED}/ple_v1.dxil",
    "ple_v2":            f"{PATCHED}/ple_v2.dxil",
    "ple_v3":            f"{PATCHED}/ple_ssa2.dxil",
    "fog_ssa1":          f"{PATCHED}/fog_ssa1.dxil",
    "fog_ssa2":          f"{PATCHED}/fog_ssa2.dxil",
    "fog_comp_x2":       f"{PATCHED}/fog_comp_x2.dxil",
    "fog_integ_x2":      f"{PATCHED}/fog_integ_x2.dxil",
    "gtao_v1":           f"{PATCHED}/gtao_v1.dxil",
    "gtao_v2":           f"{PATCHED}/gtao_v2.dxil",
    "tlv_filter_v1":     f"{PATCHED}/tlv_filter_v1.dxil",
    "dlight_cs4_a":      f"{PATCHED}/dlight_cs4_a.dxil",
    "dlight_cs4_b":      f"{PATCHED}/dlight_cs4_b.dxil",
    "shadow_pcf_v1":     f"{PATCHED}/shadow_pcf_v1.dxil",
}
with open(SRC_H, "w") as out:
    out.write("#pragma once\n#include <cstdint>\n#include <cstddef>\n\n")
    for name, path in blobs.items():
        data = open(path, "rb").read()
        out.write(f"static constexpr size_t kDXIL_{name}_Size = {len(data)};\n")
        out.write(f"static const uint8_t kDXIL_{name}[{len(data)}] = {{\n")
        for i in range(0, len(data), 16):
            chunk = ",".join(f"0x{b:02x}" for b in data[i:i+16])
            out.write(f"    {chunk},\n")
        out.write("};\n\n")
print(f"Wrote {SRC_H} with {len(blobs)} shaders!")
