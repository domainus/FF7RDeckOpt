import os, re, subprocess, sys

DISASM = os.path.expanduser("~/ff7r_opt/disasm")
PATCHED = os.path.expanduser("~/ff7r_opt/patched")
ASM = os.path.expanduser("~/ff7r_opt/tools/dxil_asm")
ENV = dict(os.environ, LD_LIBRARY_PATH=os.path.expanduser("~/ff7r_opt/tools/dxc/lib"))

def nameify_ir(ll):
    m = re.search(r'(define [^\n]+\{\n)(.*?)(\n\}\n)', ll, re.S)
    assert m, "Function body not found"
    head, body, tail = ll[:m.start(2)], m.group(2), ll[m.end(2):]
    body = "b0:\n" + body
    body = re.sub(r'^; <label>:(\d+)[^\n]*', lambda x: f"b{x.group(1)}:", body, flags=re.M)
    body = re.sub(r'\blabel %(\d+)\b', lambda x: f"label %b{x.group(1)}", body)
    body = re.sub(r'(, )%(\d+)( \])', lambda x: f"{x.group(1)}%b{x.group(2)}{x.group(3)}", body)
    body = re.sub(r'%(\d+)\b', lambda x: f"%v{x.group(1)}", body)
    return head + body + tail

def strip_unused_decls(ll):
    out_lines = []
    for line in ll.splitlines(True):
        m = re.match(r'^declare [^\n]*(@[\w.\$]+)\(', line)
        if m:
            sym = m.group(1)
            if ll.count(sym + "(") <= 1:
                continue
        out_lines.append(line)
    return "".join(out_lines)

def add_decl(ll, decl_line):
    fn_name = decl_line.split("(")[0].strip()
    if fn_name in ll:
        return ll
    idx = ll.find("attributes #0")
    assert idx != -1
    return ll[:idx] + decl_line + "\n\n" + ll[idx:]

def or_shader_flags(ll, flag_bit):
    def repl(m):
        return f"{m.group(1)}{int(m.group(2)) | flag_bit}{m.group(3)}"
    out, n = re.subn(r'(!\d+ = !\{i32 0, i64 )(\d+)(, i32 4, )', repl, ll, count=1)
    assert n == 1
    return out

def assemble(name, ll_text):
    ll_text = nameify_ir(ll_text)
    ll_text = strip_unused_decls(ll_text)
    ll_path = os.path.join(PATCHED, f"{name}.ll")
    dxil_path = os.path.join(PATCHED, f"{name}.dxil")
    with open(ll_path, "w") as f:
        f.write(ll_text)
    res = subprocess.run([ASM, ll_path, dxil_path], env=ENV, capture_output=True, text=True)
    if res.returncode != 0:
        print(f"FAIL {name}:\nSTDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}")
        sys.exit(1)
    sz = os.path.getsize(dxil_path)
    print(f"OK   {name}: {sz} bytes  ({res.stdout.strip()})")
    return dxil_path

# ---------------------------------------------------------------------------
# 1. vis_wave_v1: CS_647ec3b7788d61f4 (0.49ms -> 100% bit-exact WaveActiveBitOr!)
# ---------------------------------------------------------------------------
def build_vis_wave_v1():
    ll = open(f"{DISASM}/CS_647ec3b7788d61f4.ll").read()
    old_40 = """; <label>:40                                      ; preds = %35
  %41 = lshr i32 %38, 5
  %42 = and i32 %38, 31
  %43 = shl i32 1, %42
  %44 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4106, i32 261 })  ; AnnotateHandle(res,props)  resource: RWTypedBuffer<U32>
  %45 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %44, i32 2, i32 %41, i32 undef, i32 undef, i32 %43)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  br label %46"""

    new_40 = """; <label>:40                                      ; preds = %35
  %41 = lshr i32 %38, 5
  %42 = and i32 %38, 31
  %43 = shl i32 1, %42
  %w_first = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %41)
  %w_eq = icmp eq i32 %41, %w_first
  %w_all = call i1 @dx.op.waveAllTrue(i32 114, i1 %w_eq)
  br i1 %w_all, label %wv_fast, label %wv_slow

wv_fast:
  %w_mask = call i32 @dx.op.waveActiveBit.i32(i32 120, i32 %43, i8 1)
  %w_is0 = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %w_is0, label %wv_fatom, label %46

wv_fatom:
  %44 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4106, i32 261 })
  %45 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %44, i32 2, i32 %w_first, i32 undef, i32 undef, i32 %w_mask)
  br label %46

wv_slow:
  %w_sh = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4106, i32 261 })
  %w_sa = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %w_sh, i32 2, i32 %41, i32 undef, i32 undef, i32 %43)
  br label %46"""
    assert old_40 in ll, "old_40 not found"
    ll = ll.replace(old_40, new_40, 1)
    ll = add_decl(ll, "declare i32 @dx.op.waveReadLaneFirst.i32(i32, i32) #1")
    ll = add_decl(ll, "declare i32 @dx.op.waveActiveBit.i32(i32, i32, i8) #1")
    ll = add_decl(ll, "declare i1 @dx.op.waveIsFirstLane(i32) #1")
    ll = add_decl(ll, "declare i1 @dx.op.waveAllTrue(i32, i1) #1")
    ll = or_shader_flags(ll, 524288)
    return assemble("vis_wave_v1", ll)

# ---------------------------------------------------------------------------
# 2. cp_cull_v1: CS_b627bae9c87045d3 (0.28ms -> 100% bit-exact wave-coalesced atomics!)
# ---------------------------------------------------------------------------
def build_cp_cull_v1():
    ll = open(f"{DISASM}/CS_b627bae9c87045d3.ll").read()
    old_551 = """  %556 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %555, i32 undef, i32 undef, i32 1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  %557 = icmp ult i32 %556, %553
  br i1 %557, label %560, label %558

; <label>:558                                     ; preds = %551
  %559 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %555, i32 undef, i32 undef, i32 -1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  br label %560"""

    new_551 = """  %wc_cnt = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wc_pfx = call i32 @dx.op.wavePrefixOp(i32 136, i1 true)
  %wc_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wc_f, label %wc_add, label %wc_join

wc_add:
  %wc_raw = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %555, i32 undef, i32 undef, i32 %wc_cnt)
  br label %wc_join

wc_join:
  %wc_phi = phi i32 [ %wc_raw, %wc_add ], [ 0, %551 ]
  %wc_base = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %wc_phi)
  %556 = add i32 %wc_base, %wc_pfx
  %557 = icmp ult i32 %556, %553
  br i1 %557, label %560, label %558

; <label>:558                                     ; preds = %wc_join
  %wc_ovf = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wc_of = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wc_of, label %wc_odo, label %560

wc_odo:
  %wc_neg = sub i32 0, %wc_ovf
  %559 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %555, i32 undef, i32 undef, i32 %wc_neg)
  br label %560"""
    assert old_551 in ll, "old_551 not found"
    ll = ll.replace(old_551, new_551, 1)
    ll = add_decl(ll, "declare i32 @dx.op.waveAllOp(i32, i1) #2")
    ll = add_decl(ll, "declare i32 @dx.op.wavePrefixOp(i32, i1) #2")
    ll = add_decl(ll, "declare i1 @dx.op.waveIsFirstLane(i32) #2")
    ll = add_decl(ll, "declare i32 @dx.op.waveReadLaneFirst.i32(i32, i32) #2")
    ll = or_shader_flags(ll, 524288)
    return assemble("cp_cull_v1", ll)

# ---------------------------------------------------------------------------
# 3. ple_ssa2: CS_397d5b24b450f2a8 (2x2 quad-store + Loop-free Pure-SSA Top-2 linear SH blend!)
#    Replaces 8-corner DistanceCubeArray + 72 Log2 + 9 Exp loop!
# ---------------------------------------------------------------------------
def build_ple_ssa2():
    ll = open(f"{PATCHED}/ple_v2.ll").read()
    # Replace from "%353 = add i32 %325, 0" through "%666 = phi float [ %640, %637 ], [ %633, %358 ]"
    s0 = "  %353 = add i32 %325, 0"
    s1 = "  %667 = call float @dx.op.unary.f32(i32 7, float %172)"
    i0 = ll.find(s0)
    i1 = ll.find(s1)
    assert i0 != -1 and i1 != -1 and i1 > i0

    # Recall reversed mapping into %658..%666: %666=sh[0], %665=sh[1], ..., %658=sh[8]!
    load_sh0 = "\n".join([
        f"  %p_a{k}_off = add i32 %p_base0, {k}\n"
        f"  %p_a{k}_r = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %p_sh_h, i32 %p_a{k}_off, i32 0, i8 1, i32 4)\n"
        f"  %p_a{k} = extractvalue %dx.types.ResRet.f32 %p_a{k}_r, 0"
        for k in range(9)
    ])
    load_sh1 = "\n".join([
        f"  %p_b{k}_off = add i32 %p_base1, {k}\n"
        f"  %p_b{k}_r = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %p_sh_h, i32 %p_b{k}_off, i32 0, i8 1, i32 4)\n"
        f"  %p_b{k} = extractvalue %dx.types.ResRet.f32 %p_b{k}_r, 0\n"
        f"  %p_m{k}_0 = fmul fast float %p_a{k}, %p_w0\n"
        f"  %p_m{k}_1 = fmul fast float %p_b{k}, %p_t2w\n"
        f"  %p_m{k} = fadd fast float %p_m{k}_0, %p_m{k}_1"
        for k in range(9)
    ])
    phi_out = "\n".join([
        f"  %p_f{k} = phi float [ %p_a{k}, %ple_eval ], [ %p_a{k}, %ple_chk2 ], [ %p_m{k}, %ple_eval2 ]"
        for k in range(9)
    ])
    # Map %666=sh[0] .. %658=sh[8]
    phi_657 = "\n".join([
        f"  %{666 - k} = phi float [ 0.000000e+00, %ple_pick_done ], [ %p_f{k}, %ple_out ]"
        for k in range(9)
    ])

    body = f"""  %p_bx = fcmp fast oge float %350, 5.000000e-01
  %p_by = fcmp fast oge float %351, 5.000000e-01
  %p_bz = fcmp fast oge float %352, 5.000000e-01
  %p_ix = zext i1 %p_bx to i32
  %p_iy0 = zext i1 %p_by to i32
  %p_iz0 = zext i1 %p_bz to i32
  %p_iy = shl i32 %p_iy0, 1
  %p_iz = shl i32 %p_iz0, 2
  %p_c0a = or i32 %p_ix, %p_iy
  %p_c0 = or i32 %p_c0a, %p_iz
  %p_dx0 = fsub fast float %350, 5.000000e-01
  %p_dy0 = fsub fast float %351, 5.000000e-01
  %p_dz0 = fsub fast float %352, 5.000000e-01
  %p_dx = call float @dx.op.unary.f32(i32 6, float %p_dx0)
  %p_dy = call float @dx.op.unary.f32(i32 6, float %p_dy0)
  %p_dz = call float @dx.op.unary.f32(i32 6, float %p_dz0)
  %p_xly = fcmp fast olt float %p_dx, %p_dy
  %p_dxy = select i1 %p_xly, float %p_dx, float %p_dy
  %p_bxy = select i1 %p_xly, i32 1, i32 2
  %p_zlm = fcmp fast olt float %p_dz, %p_dxy
  %p_dmin = select i1 %p_zlm, float %p_dz, float %p_dxy
  %p_flip = select i1 %p_zlm, i32 4, i32 %p_bxy
  %p_c1 = xor i32 %p_c0, %p_flip
  %p_t2w = fsub fast float 5.000000e-01, %p_dmin
  %p_off0 = shl i32 %p_c0, 2
  %p_ld0 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %332, i32 %326, i32 %p_off0, i8 1, i32 4)
  %p_p0 = extractvalue %dx.types.ResRet.i32 %p_ld0, 0
  %p_ok0 = icmp ne i32 %p_p0, -1
  br i1 %p_ok0, label %ple_pick_done, label %ple_fb1

ple_fb1:
  %p_off1f = shl i32 %p_c1, 2
  %p_ld1f = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %332, i32 %326, i32 %p_off1f, i8 1, i32 4)
  %p_p1f = extractvalue %dx.types.ResRet.i32 %p_ld1f, 0
  br label %ple_pick_done

ple_pick_done:
  %p_pid = phi i32 [ %p_p0, %329 ], [ %p_p1f, %ple_fb1 ]
  %p_valid = icmp ne i32 %p_pid, -1
  br i1 %p_valid, label %ple_eval, label %657

ple_eval:
  %p_vidx = add i32 %325, 0
  %p_sh_h0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind {{ i32 0, i32 -1, i32 3, i8 0 }}, i32 %p_vidx, i1 true)
  %p_sh_h = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %p_sh_h0, %dx.types.ResourceProperties {{ i32 12, i32 4 }})
  %p_base0 = mul i32 %p_pid, 9
{load_sh0}
  %p_try2 = fcmp fast ogt float %p_t2w, 0x3FA99999A0000000
  br i1 %p_try2, label %ple_chk2, label %ple_out

ple_chk2:
  %p_off1 = shl i32 %p_c1, 2
  %p_ld1 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %332, i32 %326, i32 %p_off1, i8 1, i32 4)
  %p_p1 = extractvalue %dx.types.ResRet.i32 %p_ld1, 0
  %p_ok1a = icmp ne i32 %p_p1, -1
  %p_ok1b = icmp ne i32 %p_p1, %p_pid
  %p_ok1 = and i1 %p_ok1a, %p_ok1b
  br i1 %p_ok1, label %ple_eval2, label %ple_out

ple_eval2:
  %p_base1 = mul i32 %p_p1, 9
  %p_w0 = fsub fast float 1.000000e+00, %p_t2w
{load_sh1}
  br label %ple_out

ple_out:
{phi_out}
  br label %657

; <label>:657                                     ; preds = %ple_out, %ple_pick_done
{phi_657}
"""
    ll = ll[:i0] + body + ll[i1:]
    return assemble("ple_ssa2", ll)

# ---------------------------------------------------------------------------
# 4. fog_ssa1 (1x full grid) & fog_ssa2 (2x1 X-pair): CS_9defc9fb8a982276 (InjectCompoundLightCS)
#    1-tap textureGather (4-tap PCF replacing 16-tap!) + Loop-free Pure-SSA Top-1 SH probe!
# ---------------------------------------------------------------------------
def build_fog_ssa(name, pair_x=False):
    ll = open(f"{DISASM}/CS_9defc9fb8a982276.ll").read()

    # Step A: Replace 4x textureGather (lines 1020..1185) with 1x textureGather (%391..%394 average)
    g0 = "  %395 = fsub fast float 1.500000e+00, %335"
    g1 = "  br label %552"
    gi0 = ll.find(g0)
    gi1 = ll.find(g1, gi0)
    assert gi0 != -1 and gi1 != -1 and gi1 > gi0
    fast_pcf = """  %fp_s0 = fadd fast float %391, %392
  %fp_s1 = fadd fast float %393, %394
  %fp_s2 = fadd fast float %fp_s0, %fp_s1
  %551 = fmul fast float %fp_s2, 2.500000e-01
"""
    ll = ll[:gi0] + fast_pcf + ll[gi1:]

    # Step B: Replace 8-corner probe loop (%875..%1188) with Loop-free Pure-SSA Top-1 nearest SH probe!
    p0 = "  %875 = add i32 %847, 0"
    p1 = "  %1189 = call float @dx.op.unary.f32(i32 7, float %165)"
    pi0 = ll.find(p0)
    pi1 = ll.find(p1)
    assert pi0 != -1 and pi1 != -1 and pi1 > pi0

    load_fsh = "\n".join([
        f"  %f_a{k}_off = add i32 %f_base0, {k}\n"
        f"  %f_a{k}_r = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %f_sh_h, i32 %f_a{k}_off, i32 0, i8 1, i32 4)\n"
        f"  %f_a{k} = extractvalue %dx.types.ResRet.f32 %f_a{k}_r, 0"
        for k in range(9)
    ])
    # Forward mapping into %1180..%1188: %1180=sh[0], ..., %1188=sh[8]!
    phi_1179 = "\n".join([
        f"  %{1180 + k} = phi float [ 0.000000e+00, %fog_pick_done ], [ %f_a{k}, %fog_eval ]"
        for k in range(9)
    ])

    probe_body = f"""  %f_bx = fcmp fast oge float %872, 5.000000e-01
  %f_by = fcmp fast oge float %873, 5.000000e-01
  %f_bz = fcmp fast oge float %874, 5.000000e-01
  %f_ix = zext i1 %f_bx to i32
  %f_iy0 = zext i1 %f_by to i32
  %f_iz0 = zext i1 %f_bz to i32
  %f_iy = shl i32 %f_iy0, 1
  %f_iz = shl i32 %f_iz0, 2
  %f_c0a = or i32 %f_ix, %f_iy
  %f_c0 = or i32 %f_c0a, %f_iz
  %f_off0 = shl i32 %f_c0, 2
  %f_ld0 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %854, i32 %848, i32 %f_off0, i8 1, i32 4)
  %f_p0 = extractvalue %dx.types.ResRet.i32 %f_ld0, 0
  %f_ok0 = icmp ne i32 %f_p0, -1
  br i1 %f_ok0, label %fog_pick_done, label %fog_fb1

fog_fb1:
  %f_c1 = xor i32 %f_c0, 1
  %f_off1 = shl i32 %f_c1, 2
  %f_ld1 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %854, i32 %848, i32 %f_off1, i8 1, i32 4)
  %f_p1 = extractvalue %dx.types.ResRet.i32 %f_ld1, 0
  br label %fog_pick_done

fog_pick_done:
  %f_pid = phi i32 [ %f_p0, %851 ], [ %f_p1, %fog_fb1 ]
  %f_valid = icmp ne i32 %f_pid, -1
  br i1 %f_valid, label %fog_eval, label %1179

fog_eval:
  %f_vidx = add i32 %847, 0
  %f_sh_h0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind {{ i32 0, i32 -1, i32 3, i8 0 }}, i32 %f_vidx, i1 true)
  %f_sh_h = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %f_sh_h0, %dx.types.ResourceProperties {{ i32 12, i32 4 }})
  %f_base0 = mul i32 %f_pid, 9
{load_fsh}
  br label %1179

; <label>:1179                                    ; preds = %fog_eval, %fog_pick_done
{phi_1179}
"""
    ll = ll[:pi0] + probe_body + ll[pi1:]

    if pair_x:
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

    return assemble(name, ll)

# ---------------------------------------------------------------------------
# 5. refl_ssa3: CS_f6b2e1b7c2560bab (Pure-SSA Top-2 linear blend with 3 cubemap taps instead of 5!)
#    Reuses (N, lod=8.0) for redundant ((1,0,0), lod=7.0) and (R, lod=8.0) 1x1/2x2 mip fetches!
# ---------------------------------------------------------------------------
def build_refl_ssa3():
    ll = open(f"{PATCHED}/refl_ssa2.ll").read()
    # In refl_ssa2.ll (already nameified!), remove %s_t3 and %s_t4, compute %s_t5 FIRST, reuse %s_t5 for %s_t3 & %s_t4!
    old_p1 = """  %s_t3 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s21, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)
  %s_t3r = extractvalue %dx.types.ResRet.f32 %s_t3, 0
  %s_t3g = extractvalue %dx.types.ResRet.f32 %s_t3, 1
  %s_t3b = extractvalue %dx.types.ResRet.f32 %s_t3, 2
  %s_dr = fsub fast float %s_t3r, %s_t2r
  %s_dg = fsub fast float %s_t3g, %s_t2g
  %s_db = fsub fast float %s_t3b, %s_t2b
  %s_mr = fmul fast float %s_dr, %v348
  %s_mg = fmul fast float %s_dg, %v348
  %s_mb = fmul fast float %s_db, %v348
  %s_lr = fadd fast float %s_mr, %s_t2r
  %s_lg = fadd fast float %s_mg, %s_t2g
  %s_lb = fadd fast float %s_mb, %s_t2b
  %s_a3r = fmul fast float %s_lr, %s_exp
  %s_a3g = fmul fast float %s_lg, %s_exp
  %s_a3b = fmul fast float %s_lb, %s_exp
  %s_t4 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %v344, float %v345, float %v346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t4r = extractvalue %dx.types.ResRet.f32 %s_t4, 0
  %s_t4g = extractvalue %dx.types.ResRet.f32 %s_t4, 1
  %s_t4b = extractvalue %dx.types.ResRet.f32 %s_t4, 2
  %s_a2r = fmul fast float %s_t4r, %s_exp
  %s_a2g = fmul fast float %s_t4g, %s_exp
  %s_a2b = fmul fast float %s_t4b, %s_exp
  %s_t5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %v473, float %v474, float %v475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t5r = extractvalue %dx.types.ResRet.f32 %s_t5, 0
  %s_t5g = extractvalue %dx.types.ResRet.f32 %s_t5, 1
  %s_t5b = extractvalue %dx.types.ResRet.f32 %s_t5, 2
  %s_a1r = fmul fast float %s_t5r, %s_exp
  %s_a1g = fmul fast float %s_t5g, %s_exp
  %s_a1b = fmul fast float %s_t5b, %s_exp"""

    new_p1 = """  %s_t5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %v473, float %v474, float %v475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t5r = extractvalue %dx.types.ResRet.f32 %s_t5, 0
  %s_t5g = extractvalue %dx.types.ResRet.f32 %s_t5, 1
  %s_t5b = extractvalue %dx.types.ResRet.f32 %s_t5, 2
  %s_a1r = fmul fast float %s_t5r, %s_exp
  %s_a1g = fmul fast float %s_t5g, %s_exp
  %s_a1b = fmul fast float %s_t5b, %s_exp
  %s_a2r = fadd fast float %s_a1r, 0.000000e+00
  %s_a2g = fadd fast float %s_a1g, 0.000000e+00
  %s_a2b = fadd fast float %s_a1b, 0.000000e+00
  %s_dr = fsub fast float %s_t5r, %s_t2r
  %s_dg = fsub fast float %s_t5g, %s_t2g
  %s_db = fsub fast float %s_t5b, %s_t2b
  %s_mr = fmul fast float %s_dr, %v348
  %s_mg = fmul fast float %s_dg, %v348
  %s_mb = fmul fast float %s_db, %v348
  %s_lr = fadd fast float %s_mr, %s_t2r
  %s_lg = fadd fast float %s_mg, %s_t2g
  %s_lb = fadd fast float %s_mb, %s_t2b
  %s_a3r = fmul fast float %s_lr, %s_exp
  %s_a3g = fmul fast float %s_lg, %s_exp
  %s_a3b = fmul fast float %s_lb, %s_exp"""

    old_p2 = """  %s_u3 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s21, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)
  %s_u3r = extractvalue %dx.types.ResRet.f32 %s_u3, 0
  %s_u3g = extractvalue %dx.types.ResRet.f32 %s_u3, 1
  %s_u3b = extractvalue %dx.types.ResRet.f32 %s_u3, 2
  %s_udr = fsub fast float %s_u3r, %s_u2r
  %s_udg = fsub fast float %s_u3g, %s_u2g
  %s_udb = fsub fast float %s_u3b, %s_u2b
  %s_umr = fmul fast float %s_udr, %v348
  %s_umg = fmul fast float %s_udg, %v348
  %s_umb = fmul fast float %s_udb, %v348
  %s_ulr = fadd fast float %s_umr, %s_u2r
  %s_ulg = fadd fast float %s_umg, %s_u2g
  %s_ulb = fadd fast float %s_umb, %s_u2b
  %s_b3r = fmul fast float %s_ulr, %s_exp2
  %s_b3g = fmul fast float %s_ulg, %s_exp2
  %s_b3b = fmul fast float %s_ulb, %s_exp2
  %s_u4 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %v344, float %v345, float %v346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_u4r = extractvalue %dx.types.ResRet.f32 %s_u4, 0
  %s_u4g = extractvalue %dx.types.ResRet.f32 %s_u4, 1
  %s_u4b = extractvalue %dx.types.ResRet.f32 %s_u4, 2
  %s_b2r = fmul fast float %s_u4r, %s_exp2
  %s_b2g = fmul fast float %s_u4g, %s_exp2
  %s_b2b = fmul fast float %s_u4b, %s_exp2
  %s_u5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %v473, float %v474, float %v475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_u5r = extractvalue %dx.types.ResRet.f32 %s_u5, 0
  %s_u5g = extractvalue %dx.types.ResRet.f32 %s_u5, 1
  %s_u5b = extractvalue %dx.types.ResRet.f32 %s_u5, 2
  %s_b1r = fmul fast float %s_u5r, %s_exp2
  %s_b1g = fmul fast float %s_u5g, %s_exp2
  %s_b1b = fmul fast float %s_u5b, %s_exp2"""

    new_p2 = """  %s_u5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %v473, float %v474, float %v475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_u5r = extractvalue %dx.types.ResRet.f32 %s_u5, 0
  %s_u5g = extractvalue %dx.types.ResRet.f32 %s_u5, 1
  %s_u5b = extractvalue %dx.types.ResRet.f32 %s_u5, 2
  %s_b1r = fmul fast float %s_u5r, %s_exp2
  %s_b1g = fmul fast float %s_u5g, %s_exp2
  %s_b1b = fmul fast float %s_u5b, %s_exp2
  %s_b2r = fadd fast float %s_b1r, 0.000000e+00
  %s_b2g = fadd fast float %s_b1g, 0.000000e+00
  %s_b2b = fadd fast float %s_b1b, 0.000000e+00
  %s_udr = fsub fast float %s_u5r, %s_u2r
  %s_udg = fsub fast float %s_u5g, %s_u2g
  %s_udb = fsub fast float %s_u5b, %s_u2b
  %s_umr = fmul fast float %s_udr, %v348
  %s_umg = fmul fast float %s_udg, %v348
  %s_umb = fmul fast float %s_udb, %v348
  %s_ulr = fadd fast float %s_umr, %s_u2r
  %s_ulg = fadd fast float %s_umg, %s_u2g
  %s_ulb = fadd fast float %s_umb, %s_u2b
  %s_b3r = fmul fast float %s_ulr, %s_exp2
  %s_b3g = fmul fast float %s_ulg, %s_exp2
  %s_b3b = fmul fast float %s_ulb, %s_exp2"""

    assert old_p1 in ll, "old_p1 not found"
    assert old_p2 in ll, "old_p2 not found"
    ll = ll.replace(old_p1, new_p1, 1).replace(old_p2, new_p2, 1)
    # Already nameified, so write & assemble directly without double-nameifying!
    ll_path = os.path.join(PATCHED, "refl_ssa3.ll")
    dxil_path = os.path.join(PATCHED, "refl_ssa3.dxil")
    with open(ll_path, "w") as f:
        f.write(ll)
    res = subprocess.run([ASM, ll_path, dxil_path], env=ENV, capture_output=True, text=True)
    if res.returncode != 0:
        print(f"FAIL refl_ssa3:\n{res.stdout}\n{res.stderr}")
        sys.exit(1)
    print(f"OK   refl_ssa3: {os.path.getsize(dxil_path)} bytes  ({res.stdout.strip()})")
    return dxil_path

blobs = {}
blobs["mesh_cull_v1"]  = os.path.join(PATCHED, "mesh_cull_v1.dxil")
blobs["mesh_cull_v2"]  = os.path.join(PATCHED, "mesh_cull_v2.dxil")
blobs["mesh_cull2_v1"] = os.path.join(PATCHED, "mesh_cull2_v1.dxil")
blobs["vis_wave_v1"]   = build_vis_wave_v1()
blobs["cp_cull_v1"]    = build_cp_cull_v1()
blobs["refl_v1"]       = os.path.join(PATCHED, "refl_ssa1.dxil")
blobs["refl_v2"]       = os.path.join(PATCHED, "refl_ssa2.dxil")
blobs["refl_v3"]       = build_refl_ssa3()
blobs["ple_v1"]        = os.path.join(PATCHED, "ple_v1.dxil")
blobs["ple_v2"]        = os.path.join(PATCHED, "ple_v2.dxil")
blobs["ple_v3"]        = build_ple_ssa2()
blobs["fog_ssa1"]      = build_fog_ssa("fog_ssa1", pair_x=False)
blobs["fog_ssa2"]      = build_fog_ssa("fog_ssa2", pair_x=True)
blobs["gtao_v1"]       = os.path.join(PATCHED, "gtao_v1.dxil")
blobs["gtao_v2"]       = os.path.join(PATCHED, "gtao_v2.dxil")
blobs["tlv_filter_v1"] = os.path.join(PATCHED, "tlv_filter_v1.dxil")

hdr_path = os.path.expanduser("~/ff7r_opt/src/opt_shaders.h")
with open(hdr_path, "w") as out:
    out.write("#pragma once\n#include <cstdint>\n#include <cstddef>\n\n")
    for name, path in blobs.items():
        data = open(path, "rb").read()
        out.write(f"static constexpr size_t kDXIL_{name}_Size = {len(data)};\n")
        out.write(f"static const uint8_t kDXIL_{name}[{len(data)}] = {{\n")
        for i in range(0, len(data), 16):
            chunk = ",".join(f"0x{b:02x}" for b in data[i:i+16])
            out.write(f"    {chunk},\n")
        out.write("};\n\n")
print(f"Wrote {hdr_path} ({len(blobs)} shaders)")
