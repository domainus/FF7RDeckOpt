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
    sz = os.path.getsize(dxil_path)
    print(f"OK   {name}: {sz} bytes")
    return dxil_path

# 1. fog_comp_x2: CS_3286f56a9b06f77d (LightCompositeCS) 2x1 X-pair
def build_fog_comp_x2():
    ll = open(f"{DISASM}/CS_3286f56a9b06f77d.ll").read()
    old_t = "  %13 = call i32 @dx.op.threadId.i32(i32 93, i32 0)  ; ThreadId(component)"
    new_t = "  %fc_raw = call i32 @dx.op.threadId.i32(i32 93, i32 0)\n  %13 = shl i32 %fc_raw, 1"
    assert old_t in ll
    ll = ll.replace(old_t, new_t, 1)

    old_s1 = "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %296, i32 %13, i32 %14, i32 %15, float %293, float %294, float %295, float 0.000000e+00, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"
    old_s2 = "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %297, i32 %13, i32 %14, i32 %15, float %288, float %289, float %290, float %291, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"
    assert old_s1 in ll and old_s2 in ll
    ll = ll.replace(old_s1,
        "  %fc_p1 = add i32 %13, 1\n"
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %296, i32 %13, i32 %14, i32 %15, float %293, float %294, float %295, float 0.000000e+00, i8 15)\n"
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %296, i32 %fc_p1, i32 %14, i32 %15, float %293, float %294, float %295, float 0.000000e+00, i8 15)", 1)
    ll = ll.replace(old_s2,
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %297, i32 %13, i32 %14, i32 %15, float %288, float %289, float %290, float %291, i8 15)\n"
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %297, i32 %fc_p1, i32 %14, i32 %15, float %288, float %289, float %290, float %291, i8 15)", 1)
    return assemble("fog_comp_x2", ll)

# 2. fog_integ_x2: CS_35d4ca454c893dd8 (FinalIntegrationCS) 2x1 X-pair
def build_fog_integ_x2():
    ll = open(f"{DISASM}/CS_35d4ca454c893dd8.ll").read()
    old_t = "  %9 = call i32 @dx.op.threadId.i32(i32 93, i32 0)  ; ThreadId(component)"
    new_t = "  %fi_raw = call i32 @dx.op.threadId.i32(i32 93, i32 0)\n  %9 = shl i32 %fi_raw, 1\n  %fi_p1 = add i32 %9, 1"
    assert old_t in ll
    ll = ll.replace(old_t, new_t, 1)

    old_s1 = "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %199, i32 %9, i32 %10, i32 %38, float %196, float %197, float %198, float 0.000000e+00, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"
    old_s2 = "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %200, i32 %9, i32 %10, i32 %38, float %192, float %193, float %194, float 0.000000e+00, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"
    assert old_s1 in ll and old_s2 in ll
    ll = ll.replace(old_s1,
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %199, i32 %9, i32 %10, i32 %38, float %196, float %197, float %198, float 0.000000e+00, i8 15)\n"
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %199, i32 %fi_p1, i32 %10, i32 %38, float %196, float %197, float %198, float 0.000000e+00, i8 15)", 1)
    ll = ll.replace(old_s2,
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %200, i32 %9, i32 %10, i32 %38, float %192, float %193, float %194, float 0.000000e+00, i8 15)\n"
        "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %200, i32 %fi_p1, i32 %10, i32 %38, float %192, float %193, float %194, float 0.000000e+00, i8 15)", 1)
    return assemble("fog_integ_x2", ll)

# 3. dlight_cs4_a & dlight_cs4_b: PS_c9b3269f5b403ee2 & PS_ff134b6b13e4e273 (8->4 contact shadow steps)
def build_dlight_cs4(name, src_ll, step_reg, step_scale_reg):
    ll = open(f"{DISASM}/{src_ll}").read()
    old_mul = f"  %{step_scale_reg} = fmul fast float %{step_scale_reg - 1}, 0x3FBC71C720000000"
    new_mul = f"  %{step_scale_reg} = fmul fast float %{step_scale_reg - 1}, 0x3FC99999A0000000"
    old_cmp = f"  %{step_reg + 1} = icmp ult i32 %{step_reg}, 8"
    new_cmp = f"  %{step_reg + 1} = icmp ult i32 %{step_reg}, 4"
    assert old_mul in ll, f"missing {old_mul} in {src_ll}"
    assert old_cmp in ll, f"missing {old_cmp} in {src_ll}"
    ll = ll.replace(old_mul, new_mul, 1).replace(old_cmp, new_cmp, 1)
    return assemble(name, ll, already_named=True)

# 4. nodes_throttle_v1: CS_0821c3da1e8afcd2 (throttle 28 globallycoherent RequestedTextureSizesUAV atomics to 1/4 frames)
def build_nodes_throttle():
    ll = open(f"{DISASM}/CS_0821c3da1e8afcd2.ll").read()
    # Verify nothing inside blocks 218..314 or 570..666 is used after %315 / %667
    # Load View_StateFrameIndexMod8 from cb1 (%16), reg 174 lane 3 (offset 2796 = 174*16 + 12)
    anchor_cb = "  %16 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %13, %dx.types.ResourceProperties { i32 13, i32 4788 })  ; AnnotateHandle(res,props)  resource: CBuffer"
    assert anchor_cb in ll
    inject_cb = anchor_cb + """
  %nt_cb = call %dx.types.CBufRet.i32 @dx.op.cbufferLoadLegacy.i32(i32 59, %dx.types.Handle %16, i32 174)
  %nt_fi = extractvalue %dx.types.CBufRet.i32 %nt_cb, 3
  %nt_m = and i32 %nt_fi, 3
  %nt_do = icmp eq i32 %nt_m, 0"""
    ll = ll.replace(anchor_cb, inject_cb, 1)

    # Guard Block 1 (before %217 = fcmp fast ogt float %181, 0.0)
    b1_anchor = "  %217 = fcmp fast ogt float %181, 0.000000e+00"
    assert b1_anchor in ll
    ll = ll.replace(b1_anchor,
        "  br i1 %nt_do, label %nt_b1, label %315\n\nnt_b1:\n" + b1_anchor, 1)

    # Guard Block 2 (before %569 = fcmp fast ogt float %518, 0.0)
    b2_anchor = "  %569 = fcmp fast ogt float %518, 0.000000e+00"
    assert b2_anchor in ll
    ll = ll.replace(b2_anchor,
        "  br i1 %nt_do, label %nt_b2, label %667\n\nnt_b2:\n" + b2_anchor, 1)

    return assemble("nodes_throttle_v1", ll)

# 5. refl_ssa4: CS_f6b2e1b7c2560bab (smoothstepped t2w > 0.20 gate skipping Probe 2 on ~60% of pixels + 3-tap fallback b1178!)
def build_refl_ssa4():
    ll = open(f"{PATCHED}/refl_ssa3.ll").read()
    # A. Smoothstepped gate: t2w > 0.20 (0x3FC99999A0000000), w2 = (t2w - 0.20) * (5/3) = (t2w - 0.20) * 1.6666667 (0x3FFAAAAAA0000000)
    old_gate = "  %s_try2 = fcmp fast ogt float %s_t2w, 0x3FA99999A0000000"
    new_gate = "  %s_try2 = fcmp fast ogt float %s_t2w, 0x3FC99999A0000000"
    assert old_gate in ll
    ll = ll.replace(old_gate, new_gate, 1)

    old_w0 = "  %s_w0 = fsub fast float 1.000000e+00, %s_t2w"
    new_w0 = """  %s_t2s = fsub fast float %s_t2w, 0x3FC99999A0000000
  %s_w2 = fmul fast float %s_t2s, 0x3FFAAAAAA0000000
  %s_w0 = fsub fast float 1.000000e+00, %s_w2"""
    assert old_w0 in ll
    ll = ll.replace(old_w0, new_w0, 1)
    # Replace remaining %s_t2w uses in ssa_eval2 blend multiplications with %s_w2
    idx_eval2 = ll.find("ssa_eval2:")
    idx_out = ll.find("ssa_out:", idx_eval2)
    seg = ll[idx_eval2:idx_out]
    seg = seg.replace(", %s_t2w\n", ", %s_w2\n")
    # restore the fsub line we just injected
    seg = seg.replace("fsub fast float %s_w2, 0x3FC99999A0000000", "fsub fast float %s_t2w, 0x3FC99999A0000000")
    ll = ll[:idx_eval2] + seg + ll[idx_out:]

    # B. Trim fallback path b1178 from 5 cubemap fetches -> 3 cubemap fetches!
    # In b1178, %v1204 = sample((1,0,0), lod=7), %v1210 = sample(R, lod=8), %v1219 = sample(N, lod=8)
    # Reuse %v1219 for %v1204 and %v1210!
    idx_fb = ll.find("b1178:")
    idx_fb_end = ll.find("b1238:", idx_fb)
    fb = ll[idx_fb:idx_fb_end]
    m_1204 = re.search(r"  %v1204 = call %dx\.types\.ResRet\.f32 @dx\.op\.sampleLevel\.f32[^\n]+\n", fb)
    m_1210 = re.search(r"  %v1210 = call %dx\.types\.ResRet\.f32 @dx\.op\.sampleLevel\.f32[^\n]+\n", fb)
    m_1219_blk = re.search(r"(  %v1217 = call [^\n]+\n  %v1218 = call [^\n]+\n  %v1219 = call %dx\.types\.ResRet\.f32 @dx\.op\.sampleLevel\.f32[^\n]+\n)", fb)
    if m_1204 and m_1210 and m_1219_blk:
        # Move %v1217/%v1218/%v1219 right before %v1204, remove %v1204 & %v1210, replace uses of %v1204 & %v1210 with %v1219
        fb_new = fb.replace(m_1219_blk.group(1), "")
        fb_new = fb_new.replace(m_1204.group(0), m_1219_blk.group(1))
        fb_new = fb_new.replace(m_1210.group(0), "")
        fb_new = fb_new.replace("%v1204", "%v1219").replace("%v1210", "%v1219")
        ll = ll[:idx_fb] + fb_new + ll[idx_fb_end:]
        print("  trimmed b1178 fallback from 5 -> 3 cubemaps")
    else:
        print("  note: b1178 pattern skipped")

    return assemble("refl_ssa4", ll, already_named=True)

build_fog_comp_x2()
build_fog_integ_x2()
build_dlight_cs4("dlight_cs4_a", "PS_c9b3269f5b403ee2.ll", 465, 447)
build_dlight_cs4("dlight_cs4_b", "PS_ff134b6b13e4e273.ll", 474, 456)
build_nodes_throttle()
build_refl_ssa4()

# Regenerate src/opt_shaders.h with ALL 22 shaders!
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
