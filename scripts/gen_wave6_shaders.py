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

def build_refl_v2_3tap():
    ll = open(f"{PATCHED}/refl_v2.ll").read()
    old_loop = """  %1004 = add i32 %977, 0
  %1005 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %1004, i1 true)  ; CreateHandleFromBinding(bind,index,nonUniformIndex)
  %1006 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1005, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1007 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %21, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1008 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1006, %dx.types.Handle %1007, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1009 = extractvalue %dx.types.ResRet.f32 %1008, 0
  %1010 = extractvalue %dx.types.ResRet.f32 %1008, 1
  %1011 = extractvalue %dx.types.ResRet.f32 %1008, 2
  %1012 = fmul fast float %1009, %981
  %1013 = fmul fast float %1010, %981
  %1014 = fmul fast float %1011, %981
  %1015 = add i32 %977, 0
  %1016 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %1015, i1 true)  ; CreateHandleFromBinding(bind,index,nonUniformIndex)
  %1017 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1016, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1018 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1019 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1017, %dx.types.Handle %1018, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1020 = extractvalue %dx.types.ResRet.f32 %1019, 0
  %1021 = extractvalue %dx.types.ResRet.f32 %1019, 1
  %1022 = extractvalue %dx.types.ResRet.f32 %1019, 2
  %1023 = fmul fast float %1020, %981
  %1024 = fmul fast float %1021, %981
  %1025 = fmul fast float %1022, %981
  %1026 = add i32 %977, 0
  %1027 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %1026, i1 true)  ; CreateHandleFromBinding(bind,index,nonUniformIndex)
  %1028 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1027, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1029 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1030 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1028, %dx.types.Handle %1029, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1031 = extractvalue %dx.types.ResRet.f32 %1030, 0
  %1032 = extractvalue %dx.types.ResRet.f32 %1030, 1
  %1033 = extractvalue %dx.types.ResRet.f32 %1030, 2"""
    new_loop = """  %1030 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %995, %dx.types.Handle %996, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %1031 = extractvalue %dx.types.ResRet.f32 %1030, 0
  %1032 = extractvalue %dx.types.ResRet.f32 %1030, 1
  %1033 = extractvalue %dx.types.ResRet.f32 %1030, 2
  %1012 = fmul fast float %1031, %981
  %1013 = fmul fast float %1032, %981
  %1014 = fmul fast float %1033, %981
  %1023 = fadd fast float %1012, 0.000000e+00
  %1024 = fadd fast float %1013, 0.000000e+00
  %1025 = fadd fast float %1014, 0.000000e+00"""
    assert old_loop in ll, "old_loop not found"
    ll = ll.replace(old_loop, new_loop, 1)

    old_fb = """  %1202 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %16, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1203 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %21, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1204 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1202, %dx.types.Handle %1203, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1205 = extractvalue %dx.types.ResRet.f32 %1204, 0
  %1206 = extractvalue %dx.types.ResRet.f32 %1204, 1
  %1207 = extractvalue %dx.types.ResRet.f32 %1204, 2
  %1208 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %16, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1209 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1210 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1208, %dx.types.Handle %1209, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1211 = extractvalue %dx.types.ResRet.f32 %1210, 0
  %1212 = extractvalue %dx.types.ResRet.f32 %1210, 1
  %1213 = extractvalue %dx.types.ResRet.f32 %1210, 2
  %1214 = fmul fast float %1211, %1186
  %1215 = fmul fast float %1212, %1186
  %1216 = fmul fast float %1213, %1186
  %1217 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %16, %dx.types.ResourceProperties { i32 5, i32 1033 })  ; AnnotateHandle(res,props)  resource: TextureCube<4xF32>
  %1218 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })  ; AnnotateHandle(res,props)  resource: SamplerState
  %1219 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1217, %dx.types.Handle %1218, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)  ; SampleLevel(srv,sampler,coord0,coord1,coord2,coord3,offset0,offset1,offset2,LOD)
  %1220 = extractvalue %dx.types.ResRet.f32 %1219, 0
  %1221 = extractvalue %dx.types.ResRet.f32 %1219, 1
  %1222 = extractvalue %dx.types.ResRet.f32 %1219, 2
  %1223 = fmul fast float %1220, %1186
  %1224 = fmul fast float %1221, %1186
  %1225 = fmul fast float %1222, %1186"""
    new_fb = """  %1219 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %1196, %dx.types.Handle %1197, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %1205 = extractvalue %dx.types.ResRet.f32 %1219, 0
  %1206 = extractvalue %dx.types.ResRet.f32 %1219, 1
  %1207 = extractvalue %dx.types.ResRet.f32 %1219, 2
  %1223 = fmul fast float %1205, %1186
  %1224 = fmul fast float %1206, %1186
  %1225 = fmul fast float %1207, %1186
  %1214 = fadd fast float %1223, 0.000000e+00
  %1215 = fadd fast float %1224, 0.000000e+00
  %1216 = fadd fast float %1225, 0.000000e+00"""
    assert old_fb in ll, "old_fb not found"
    ll = ll.replace(old_fb, new_fb, 1)
    return assemble("refl_v2_3tap", ll)

def build_fog_occ2():
    ll = open(f"{DISASM}/CS_9defc9fb8a982276.ll").read()
    g0 = "  %395 = fsub fast float 1.500000e+00, %335"
    g1 = "  br label %552"
    gi0 = ll.find(g0); gi1 = ll.find(g1, gi0)
    assert gi0 != -1 and gi1 != -1 and gi1 > gi0
    fast_pcf = """  %fp_s0 = fadd fast float %391, %392
  %fp_s1 = fadd fast float %393, %394
  %fp_s2 = fadd fast float %fp_s0, %fp_s1
  %551 = fmul fast float %fp_s2, 2.500000e-01
"""
    ll = ll[:gi0] + fast_pcf + ll[gi1:]

    old_898 = """  %943 = fmul fast float %942, %941
  %944 = icmp eq i32 %907, -1
  br i1 %944, label %970, label %945, !dx.controlflow.hints !67"""
    new_898 = """  %fw_raw = fmul fast float %942, %941
  %943 = fsub fast float %fw_raw, 0x3FBEB851E0000000
  %fw_keep = fcmp fast ogt float %943, 0.000000e+00
  br i1 %fw_keep, label %fog_vis, label %1146

fog_vis:
  %944 = icmp eq i32 %907, -1
  br i1 %944, label %970, label %945, !dx.controlflow.hints !67"""
    assert old_898 in ll, "old_898 not found"
    ll = ll.replace(old_898, new_898, 1)

    old_970 = "  %971 = phi float [ 1.000000e+00, %898 ], [ %969, %965 ], [ 1.000000e+00, %945 ]"
    new_970 = "  %971 = phi float [ 1.000000e+00, %fog_vis ], [ %969, %965 ], [ 1.000000e+00, %945 ]"
    assert old_970 in ll, "old_970 not found"
    ll = ll.replace(old_970, new_970, 1)

    old_1146 = """  %1147 = phi float [ %1112, %1075 ], [ %883, %882 ]
  %1148 = phi float [ %1116, %1075 ], [ %884, %882 ]
  %1149 = phi float [ %1120, %1075 ], [ %885, %882 ]
  %1150 = phi float [ %1124, %1075 ], [ %886, %882 ]
  %1151 = phi float [ %1128, %1075 ], [ %887, %882 ]
  %1152 = phi float [ %1132, %1075 ], [ %888, %882 ]
  %1153 = phi float [ %1136, %1075 ], [ %889, %882 ]
  %1154 = phi float [ %1140, %1075 ], [ %890, %882 ]
  %1155 = phi float [ %1144, %1075 ], [ %891, %882 ]
  %1156 = phi float [ %1145, %1075 ], [ %892, %882 ]"""
    new_1146 = """  %1147 = phi float [ %1112, %1075 ], [ %883, %882 ], [ %883, %898 ]
  %1148 = phi float [ %1116, %1075 ], [ %884, %882 ], [ %884, %898 ]
  %1149 = phi float [ %1120, %1075 ], [ %885, %882 ], [ %885, %898 ]
  %1150 = phi float [ %1124, %1075 ], [ %886, %882 ], [ %886, %898 ]
  %1151 = phi float [ %1128, %1075 ], [ %887, %882 ], [ %887, %898 ]
  %1152 = phi float [ %1132, %1075 ], [ %888, %882 ], [ %888, %898 ]
  %1153 = phi float [ %1136, %1075 ], [ %889, %882 ], [ %889, %898 ]
  %1154 = phi float [ %1140, %1075 ], [ %890, %882 ], [ %890, %898 ]
  %1155 = phi float [ %1144, %1075 ], [ %891, %882 ], [ %891, %898 ]
  %1156 = phi float [ %1145, %1075 ], [ %892, %882 ], [ %892, %898 ]"""
    assert old_1146 in ll, "old_1146 not found"
    ll = ll.replace(old_1146, new_1146, 1)

    old_t24 = "  %24 = call i32 @dx.op.threadId.i32(i32 93, i32 0)  ; ThreadId(component)"
    new_t24 = "  %fx_raw = call i32 @dx.op.threadId.i32(i32 93, i32 0)\n  %24 = shl i32 %fx_raw, 1"
    assert old_t24 in ll
    ll = ll.replace(old_t24, new_t24, 1)
    old_st = "  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %1350, i32 %24, i32 %25, i32 %26, float %1347, float %1348, float %1349, float 0.000000e+00, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"
    new_st = """  %fx_p1 = add i32 %24, 1
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %1350, i32 %24, i32 %25, i32 %26, float %1347, float %1348, float %1349, float 0.000000e+00, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %1350, i32 %fx_p1, i32 %25, i32 %26, float %1347, float %1348, float %1349, float 0.000000e+00, i8 15)"""
    assert old_st in ll
    ll = ll.replace(old_st, new_st, 1)
    return assemble("fog_occ2", ll)

build_refl_v2_3tap()
build_fog_occ2()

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
