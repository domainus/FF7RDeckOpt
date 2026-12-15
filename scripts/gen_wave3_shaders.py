import os, re, subprocess, sys

DISASM = os.path.expanduser("~/ff7r_opt/disasm")
PATCHED = os.path.expanduser("~/ff7r_opt/patched")
ASM = os.path.expanduser("~/ff7r_opt/tools/dxil_asm")
ENV = dict(os.environ, LD_LIBRARY_PATH=os.path.expanduser("~/ff7r_opt/tools/dxc/lib"))

def nameify_ir(ll):
    """Convert unnamed LLVM numbered labels & SSA registers inside the function body
    to named labels (bN) and named SSA registers (%vN) so blocks/instructions can be
    freely deleted, moved, or reordered without sequential-numbering constraints."""
    m = re.search(r'(define [^\n]+\{\n)(.*?)(\n\}\n)', ll, re.S)
    assert m, "Function body not found"
    head, body, tail = ll[:m.start(2)], m.group(2), ll[m.end(2):]
    # Collect all numbered label IDs (plus implicit entry block 0)
    lbls = set(["0"])
    for lm in re.finditer(r'^; <label>:(\d+)', body, re.M):
        lbls.add(lm.group(1))
    # Prefix entry block with b0:
    body = "b0:\n" + body
    # Replace "; <label>:N ..." lines with "bN:"
    body = re.sub(r'^; <label>:(\d+)[^\n]*', lambda x: f"b{x.group(1)}:", body, flags=re.M)
    # Replace label refs "label %N" -> "label %bN"
    body = re.sub(r'\blabel %(\d+)\b', lambda x: f"label %b{x.group(1)}", body)
    # Replace phi predecessor refs ", %N ]" -> ", %bN ]"
    body = re.sub(r'(, )%(\d+)( \])', lambda x: f"{x.group(1)}%b{x.group(2)}{x.group(3)}", body)
    # Replace all remaining numbered SSA values %N -> %vN
    body = re.sub(r'%(\d+)\b', lambda x: f"%v{x.group(1)}", body)
    return head + body + tail

def strip_unused_decls(ll):
    out_lines = []
    for line in ll.splitlines(True):
        m = re.match(r'^declare [^\n]*(@[\w.\$]+)\(', line)
        if m:
            sym = m.group(1)
            # Check if referenced outside its own declare line
            if ll.count(sym + "(") <= 1:
                continue
        out_lines.append(line)
    return "".join(out_lines)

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

def add_decl(ll, decl_line):
    fn_name = decl_line.split("(")[0].strip()
    if fn_name in ll:
        return ll
    idx = ll.find("attributes #0")
    assert idx != -1
    return ll[:idx] + decl_line + "\n\n" + ll[idx:]

def or_shader_flags(ll, flag_bit):
    def repl(m):
        val = int(m.group(2))
        return f"{m.group(1)}{val | flag_bit}{m.group(3)}"
    out, n = re.subn(r'(!\d+ = !\{i32 0, i64 )(\d+)(, i32 4, )', repl, ll, count=1)
    assert n == 1
    return out

# ---------------------------------------------------------------------------
# 1. mesh_cull_v2: CS_dbbac30a85e6722a (3.20ms -> 100% BIT-EXACT early-outs + load sinking + wave atomics!)
# ---------------------------------------------------------------------------
def build_mesh_cull_v2():
    # Start from already wave-coalesced mesh_cull_v1.ll
    ll = open(f"{PATCHED}/mesh_cull_v1.ll").read()

    # Step A: Remove deferred loads (%99..%117) from blk 86
    deferred_loads_blk = """  %99 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 16, i8 15, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %100 = extractvalue %dx.types.ResRet.f32 %99, 0
  %101 = extractvalue %dx.types.ResRet.f32 %99, 1
  %102 = extractvalue %dx.types.ResRet.f32 %99, 2
  %103 = extractvalue %dx.types.ResRet.f32 %99, 3
  %104 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 32, i8 1, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %105 = extractvalue %dx.types.ResRet.f32 %104, 0
  %106 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 36, i8 7, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %107 = extractvalue %dx.types.ResRet.f32 %106, 0
  %108 = extractvalue %dx.types.ResRet.f32 %106, 1
  %109 = extractvalue %dx.types.ResRet.f32 %106, 2
  %110 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 48, i8 1, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %111 = extractvalue %dx.types.ResRet.f32 %110, 0
  %112 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 52, i8 7, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %113 = extractvalue %dx.types.ResRet.f32 %112, 0
  %114 = extractvalue %dx.types.ResRet.f32 %112, 1
  %115 = extractvalue %dx.types.ResRet.f32 %112, 2
  %116 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %93, i32 %88, i32 64, i8 1, i32 4)  ; RawBufferLoad(srv,index,elementOffset,mask,alignment)
  %117 = extractvalue %dx.types.ResRet.i32 %116, 0"""
    assert deferred_loads_blk in ll, "deferred_loads_blk not found"
    ll = ll.replace(deferred_loads_blk + "\n", "", 1)

    # Step B: Remove LOD sphere quaternion transform (%167..%187) from blk 86
    lod_rot_blk = """  %167 = fmul fast float %123, %102
  %168 = fmul fast float %124, %101
  %169 = fsub fast float %167, %168
  %170 = fmul fast float %124, %100
  %171 = fmul fast float %122, %102
  %172 = fsub fast float %170, %171
  %173 = fmul fast float %122, %101
  %174 = fmul fast float %123, %100
  %175 = fsub fast float %173, %174
  %176 = fmul fast float %169, 2.000000e+00
  %177 = fmul fast float %172, 2.000000e+00
  %178 = fmul fast float %175, 2.000000e+00
  %179 = fmul fast float %176, %125
  %180 = fmul fast float %177, %125
  %181 = fmul fast float %178, %125
  %182 = fmul fast float %178, %123
  %183 = fmul fast float %177, %124
  %184 = fmul fast float %176, %124
  %185 = fmul fast float %178, %122
  %186 = fmul fast float %177, %122
  %187 = fmul fast float %176, %123"""
    assert lod_rot_blk in ll, "lod_rot_blk not found"
    ll = ll.replace(lod_rot_blk + "\n", "", 1)

    # Step C: Frustum reject branches jump DIRECTLY to %835 (ret void!) instead of %220!
    for old_br, new_br in [
        ("br i1 %211, label %220, label %212", "br i1 %211, label %835, label %212"),
        ("br i1 %219, label %220, label %836", "br i1 %219, label %835, label %836"),
        ("br i1 %839, label %220, label %840", "br i1 %839, label %835, label %840"),
        ("br i1 %843, label %220, label %844", "br i1 %843, label %835, label %844"),
        ("br i1 %847, label %220, label %848", "br i1 %847, label %835, label %848"),
    ]:
        assert old_br in ll, f"{old_br} not found"
        ll = ll.replace(old_br, new_br, 1)

    # Step D: Move screen-size cull (%320..%334) UP to blk 220 (zero extra VRAM loads!) with early-out to %835,
    # then load %104 (4 bytes) in ss_pass, then load %99 + lod_rot_blk inside blk 223!
    old_220 = """; <label>:220                                     ; preds = %848, %844, %840, %836, %212, %86
  %221 = phi i1 [ false, %86 ], [ false, %212 ], [ false, %836 ], [ false, %840 ], [ false, %844 ], [ true, %848 ]
  %222 = fcmp fast ugt float %105, 0.000000e+00
  br i1 %222, label %223, label %318, !dx.controlflow.hints !44

; <label>:223                                     ; preds = %220"""

    new_220 = f"""; <label>:220                                     ; preds = %848
  %221 = or i1 true, false
  %320 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %17, i32 75)
  %321 = extractvalue %dx.types.CBufRet.f32 %320, 0
  %322 = extractvalue %dx.types.CBufRet.f32 %320, 1
  %323 = extractvalue %dx.types.CBufRet.f32 %320, 2
  %324 = fsub fast float %158, %321
  %325 = fsub fast float %162, %322
  %326 = fsub fast float %166, %323
  %327 = call float @dx.op.dot3.f32(i32 55, float %324, float %325, float %326, float %324, float %325, float %326)
  %328 = fmul fast float %98, %98
  %329 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %18, i32 8)
  %330 = extractvalue %dx.types.CBufRet.f32 %329, 2
  %331 = fmul fast float %328, %330
  %332 = fdiv fast float %331, %327
  %333 = extractvalue %dx.types.CBufRet.f32 %329, 3
  %334 = fcmp uge float %332, %333
  br i1 %334, label %ss_pass, label %835

ss_pass:
  %104 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 32, i8 1, i32 4)
  %105 = extractvalue %dx.types.ResRet.f32 %104, 0
  %222 = fcmp fast ugt float %105, 0.000000e+00
  br i1 %222, label %223, label %318, !dx.controlflow.hints !44

; <label>:223                                     ; preds = %ss_pass
  %99 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 16, i8 15, i32 4)
  %100 = extractvalue %dx.types.ResRet.f32 %99, 0
  %101 = extractvalue %dx.types.ResRet.f32 %99, 1
  %102 = extractvalue %dx.types.ResRet.f32 %99, 2
  %103 = extractvalue %dx.types.ResRet.f32 %99, 3
{lod_rot_blk}"""

    assert old_220 in ll, "old_220 not found"
    ll = ll.replace(old_220, new_220, 1)

    # Step E: In blk 318, early-out to %835 if !%319 (wrong LOD!), then load remaining 32 bytes (%106..%117) in lod_pass!
    old_318 = """; <label>:318                                     ; preds = %312, %220
  %319 = phi i1 [ %317, %312 ], [ true, %220 ]
  %320 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %17, i32 75)  ; CBufferLoadLegacy(handle,regIndex)
  %321 = extractvalue %dx.types.CBufRet.f32 %320, 0
  %322 = extractvalue %dx.types.CBufRet.f32 %320, 1
  %323 = extractvalue %dx.types.CBufRet.f32 %320, 2
  %324 = fsub fast float %158, %321
  %325 = fsub fast float %162, %322
  %326 = fsub fast float %166, %323
  %327 = call float @dx.op.dot3.f32(i32 55, float %324, float %325, float %326, float %324, float %325, float %326)  ; Dot3(ax,ay,az,bx,by,bz)
  %328 = fmul fast float %98, %98
  %329 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %18, i32 8)  ; CBufferLoadLegacy(handle,regIndex)
  %330 = extractvalue %dx.types.CBufRet.f32 %329, 2
  %331 = fmul fast float %328, %330
  %332 = fdiv fast float %331, %327
  %333 = extractvalue %dx.types.CBufRet.f32 %329, 3
  %334 = fcmp uge float %332, %333"""

    new_318 = """; <label>:318                                     ; preds = %312, %ss_pass
  %319 = phi i1 [ %317, %312 ], [ true, %ss_pass ]
  br i1 %319, label %lod_pass, label %835

lod_pass:
  %106 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 36, i8 7, i32 4)
  %107 = extractvalue %dx.types.ResRet.f32 %106, 0
  %108 = extractvalue %dx.types.ResRet.f32 %106, 1
  %109 = extractvalue %dx.types.ResRet.f32 %106, 2
  %110 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 48, i8 1, i32 4)
  %111 = extractvalue %dx.types.ResRet.f32 %110, 0
  %112 = call %dx.types.ResRet.f32 @dx.op.rawBufferLoad.f32(i32 139, %dx.types.Handle %93, i32 %88, i32 52, i8 7, i32 4)
  %113 = extractvalue %dx.types.ResRet.f32 %112, 0
  %114 = extractvalue %dx.types.ResRet.f32 %112, 1
  %115 = extractvalue %dx.types.ResRet.f32 %112, 2
  %116 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %93, i32 %88, i32 64, i8 1, i32 4)
  %117 = extractvalue %dx.types.ResRet.i32 %116, 0"""

    assert old_318 in ll, "old_318 not found"
    ll = ll.replace(old_318, new_318, 1)

    # Fix any PHI in %715 that referenced %318 (now %lod_pass)
    ll = ll.replace("[ false, %318 ]", "[ false, %lod_pass ]")
    return assemble("mesh_cull_v2", ll)

# ---------------------------------------------------------------------------
# 2. refl_ssa1 (Top-1 nearest probe, ZERO alloca, ZERO Log2/Exp!)
#    refl_ssa2 (Top-2 smooth linear blend, ZERO alloca, ZERO Log2/Exp!)
# ---------------------------------------------------------------------------
def build_refl_ssa(name, two_probe=False):
    ll = open(f"{DISASM}/CS_f6b2e1b7c2560bab.ll").read()
    # Delete both stack allocas! (Eliminates RADV scratch memory spilling!)
    old_alloc = "  %44 = alloca [8 x i32], align 4\n  %45 = alloca [8 x float], align 4\n"
    assert old_alloc in ll, "allocas not found"
    ll = ll.replace(old_alloc, "", 1)

    start_marker = "  %673 = bitcast [8 x i32]* %44 to i8*"
    end_marker = "; <label>:1173                                    ; preds = %640"
    i0 = ll.find(start_marker)
    i1 = ll.find(end_marker)
    assert i0 != -1 and i1 != -1 and i1 > i0

    if not two_probe:
        # Pure-SSA Top-1 nearest probe (100% loop-free structured DAG for dxil-spirv!)
        body = """  %s_lod = call float @dx.op.binary.f32(i32 35, float 0.000000e+00, float %648)
  %s_bx = fcmp fast oge float %670, 5.000000e-01
  %s_by = fcmp fast oge float %671, 5.000000e-01
  %s_bz = fcmp fast oge float %672, 5.000000e-01
  %s_ix = zext i1 %s_bx to i32
  %s_iy0 = zext i1 %s_by to i32
  %s_iz0 = zext i1 %s_bz to i32
  %s_iy = shl i32 %s_iy0, 1
  %s_iz = shl i32 %s_iz0, 2
  %s_c0_a = or i32 %s_ix, %s_iy
  %s_c0 = or i32 %s_c0_a, %s_iz
  %s_off0 = shl i32 %s_c0, 2
  %s_ld0 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %651, i32 %636, i32 %s_off0, i8 1, i32 4)
  %s_p0 = extractvalue %dx.types.ResRet.i32 %s_ld0, 0
  %s_ok0 = icmp ne i32 %s_p0, -1
  br i1 %s_ok0, label %ssa_pick_done, label %ssa_fb1

ssa_fb1:
  %s_c1f = xor i32 %s_c0, 1
  %s_off1f = shl i32 %s_c1f, 2
  %s_ld1f = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %651, i32 %636, i32 %s_off1f, i8 1, i32 4)
  %s_p1f = extractvalue %dx.types.ResRet.i32 %s_ld1f, 0
  br label %ssa_pick_done

ssa_pick_done:
  %s_pid = phi i32 [ %s_p0, %643 ], [ %s_p1f, %ssa_fb1 ]
  %s_valid = icmp ne i32 %s_pid, -1
  br i1 %s_valid, label %ssa_eval, label %1158

ssa_eval:
  %s_vidx = add i32 %635, 0
  %s_prb_h0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 5, i8 0 }, i32 %s_vidx, i1 true)
  %s_prb_h = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %s_prb_h0, %dx.types.ResourceProperties { i32 524, i32 32 })
  %s_cid_r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %s_prb_h, i32 %s_pid, i32 20, i8 1, i32 4)
  %s_cid = extractvalue %dx.types.ResRet.i32 %s_cid_r, 0
  %s_base_r = call %dx.types.CBufRet.i32 @dx.op.cbufferLoadLegacy.i32(i32 59, %dx.types.Handle %26, i32 %635)
  %s_base = extractvalue %dx.types.CBufRet.i32 %s_base_r, 0
  %s_idx = add i32 %s_cid, %s_base
  %s_eoff = add i32 %s_idx, 512
  %s_er = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %26, i32 %s_eoff)
  %s_e0 = extractvalue %dx.types.CBufRet.f32 %s_er, 0
  %s_exp = call float @dx.op.unary.f32(i32 21, float %s_e0)
  %s_idx0 = add i32 %s_idx, 0
  %s_ch0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %s_idx0, i1 true)
  %s_ch = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %s_ch0, %dx.types.ResourceProperties { i32 5, i32 1033 })
  %s_s17 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %17, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_s18 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_s21 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %21, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_t1 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s17, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float %s_lod)
  %s_t1r = extractvalue %dx.types.ResRet.f32 %s_t1, 0
  %s_t1g = extractvalue %dx.types.ResRet.f32 %s_t1, 1
  %s_t1b = extractvalue %dx.types.ResRet.f32 %s_t1, 2
  %s_o4r = fmul fast float %s_t1r, %s_exp
  %s_o4g = fmul fast float %s_t1g, %s_exp
  %s_o4b = fmul fast float %s_t1b, %s_exp
  %s_t2 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 4.000000e+00)
  %s_t2r = extractvalue %dx.types.ResRet.f32 %s_t2, 0
  %s_t2g = extractvalue %dx.types.ResRet.f32 %s_t2, 1
  %s_t2b = extractvalue %dx.types.ResRet.f32 %s_t2, 2
  %s_t3 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s21, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)
  %s_t3r = extractvalue %dx.types.ResRet.f32 %s_t3, 0
  %s_t3g = extractvalue %dx.types.ResRet.f32 %s_t3, 1
  %s_t3b = extractvalue %dx.types.ResRet.f32 %s_t3, 2
  %s_dr = fsub fast float %s_t3r, %s_t2r
  %s_dg = fsub fast float %s_t3g, %s_t2g
  %s_db = fsub fast float %s_t3b, %s_t2b
  %s_mr = fmul fast float %s_dr, %348
  %s_mg = fmul fast float %s_dg, %348
  %s_mb = fmul fast float %s_db, %348
  %s_lr = fadd fast float %s_mr, %s_t2r
  %s_lg = fadd fast float %s_mg, %s_t2g
  %s_lb = fadd fast float %s_mb, %s_t2b
  %s_o3r = fmul fast float %s_lr, %s_exp
  %s_o3g = fmul fast float %s_lg, %s_exp
  %s_o3b = fmul fast float %s_lb, %s_exp
  %s_t4 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t4r = extractvalue %dx.types.ResRet.f32 %s_t4, 0
  %s_t4g = extractvalue %dx.types.ResRet.f32 %s_t4, 1
  %s_t4b = extractvalue %dx.types.ResRet.f32 %s_t4, 2
  %s_o2r = fmul fast float %s_t4r, %s_exp
  %s_o2g = fmul fast float %s_t4g, %s_exp
  %s_o2b = fmul fast float %s_t4b, %s_exp
  %s_t5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t5r = extractvalue %dx.types.ResRet.f32 %s_t5, 0
  %s_t5g = extractvalue %dx.types.ResRet.f32 %s_t5, 1
  %s_t5b = extractvalue %dx.types.ResRet.f32 %s_t5, 2
  %s_o1r = fmul fast float %s_t5r, %s_exp
  %s_o1g = fmul fast float %s_t5g, %s_exp
  %s_o1b = fmul fast float %s_t5b, %s_exp
  br label %1158

; <label>:1158                                    ; preds = %ssa_eval, %ssa_pick_done
  %1159 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o1r, %ssa_eval ]
  %1160 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o1g, %ssa_eval ]
  %1161 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o1b, %ssa_eval ]
  %1162 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o2r, %ssa_eval ]
  %1163 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o2g, %ssa_eval ]
  %1164 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o2b, %ssa_eval ]
  %1165 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o3r, %ssa_eval ]
  %1166 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o3g, %ssa_eval ]
  %1167 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o3b, %ssa_eval ]
  %1168 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o4r, %ssa_eval ]
  %1169 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o4g, %ssa_eval ]
  %1170 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_o4b, %ssa_eval ]
  br label %1238

"""
    else:
        # Pure-SSA Top-2 smooth linear blend (100% loop-free structured DAG!)
        body = """  %s_lod = call float @dx.op.binary.f32(i32 35, float 0.000000e+00, float %648)
  %s_bx = fcmp fast oge float %670, 5.000000e-01
  %s_by = fcmp fast oge float %671, 5.000000e-01
  %s_bz = fcmp fast oge float %672, 5.000000e-01
  %s_ix = zext i1 %s_bx to i32
  %s_iy0 = zext i1 %s_by to i32
  %s_iz0 = zext i1 %s_bz to i32
  %s_iy = shl i32 %s_iy0, 1
  %s_iz = shl i32 %s_iz0, 2
  %s_c0_a = or i32 %s_ix, %s_iy
  %s_c0 = or i32 %s_c0_a, %s_iz
  %s_dx0 = fsub fast float %670, 5.000000e-01
  %s_dy0 = fsub fast float %671, 5.000000e-01
  %s_dz0 = fsub fast float %672, 5.000000e-01
  %s_dx = call float @dx.op.unary.f32(i32 6, float %s_dx0)
  %s_dy = call float @dx.op.unary.f32(i32 6, float %s_dy0)
  %s_dz = call float @dx.op.unary.f32(i32 6, float %s_dz0)
  %s_xly = fcmp fast olt float %s_dx, %s_dy
  %s_dxy = select i1 %s_xly, float %s_dx, float %s_dy
  %s_bxy = select i1 %s_xly, i32 1, i32 2
  %s_zlm = fcmp fast olt float %s_dz, %s_dxy
  %s_dmin = select i1 %s_zlm, float %s_dz, float %s_dxy
  %s_flip = select i1 %s_zlm, i32 4, i32 %s_bxy
  %s_c1 = xor i32 %s_c0, %s_flip
  %s_t2w = fsub fast float 5.000000e-01, %s_dmin
  %s_off0 = shl i32 %s_c0, 2
  %s_ld0 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %651, i32 %636, i32 %s_off0, i8 1, i32 4)
  %s_p0 = extractvalue %dx.types.ResRet.i32 %s_ld0, 0
  %s_ok0 = icmp ne i32 %s_p0, -1
  br i1 %s_ok0, label %ssa_pick_done, label %ssa_fb1

ssa_fb1:
  %s_off1f = shl i32 %s_c1, 2
  %s_ld1f = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %651, i32 %636, i32 %s_off1f, i8 1, i32 4)
  %s_p1f = extractvalue %dx.types.ResRet.i32 %s_ld1f, 0
  br label %ssa_pick_done

ssa_pick_done:
  %s_pid = phi i32 [ %s_p0, %643 ], [ %s_p1f, %ssa_fb1 ]
  %s_valid = icmp ne i32 %s_pid, -1
  br i1 %s_valid, label %ssa_eval, label %1158

ssa_eval:
  %s_vidx = add i32 %635, 0
  %s_prb_h0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 5, i8 0 }, i32 %s_vidx, i1 true)
  %s_prb_h = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %s_prb_h0, %dx.types.ResourceProperties { i32 524, i32 32 })
  %s_cid_r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %s_prb_h, i32 %s_pid, i32 20, i8 1, i32 4)
  %s_cid = extractvalue %dx.types.ResRet.i32 %s_cid_r, 0
  %s_base_r = call %dx.types.CBufRet.i32 @dx.op.cbufferLoadLegacy.i32(i32 59, %dx.types.Handle %26, i32 %635)
  %s_base = extractvalue %dx.types.CBufRet.i32 %s_base_r, 0
  %s_idx = add i32 %s_cid, %s_base
  %s_eoff = add i32 %s_idx, 512
  %s_er = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %26, i32 %s_eoff)
  %s_e0 = extractvalue %dx.types.CBufRet.f32 %s_er, 0
  %s_exp = call float @dx.op.unary.f32(i32 21, float %s_e0)
  %s_idx0 = add i32 %s_idx, 0
  %s_ch0 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %s_idx0, i1 true)
  %s_ch = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %s_ch0, %dx.types.ResourceProperties { i32 5, i32 1033 })
  %s_s17 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %17, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_s18 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %18, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_s21 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %21, %dx.types.ResourceProperties { i32 14, i32 0 })
  %s_t1 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s17, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float %s_lod)
  %s_t1r = extractvalue %dx.types.ResRet.f32 %s_t1, 0
  %s_t1g = extractvalue %dx.types.ResRet.f32 %s_t1, 1
  %s_t1b = extractvalue %dx.types.ResRet.f32 %s_t1, 2
  %s_a4r = fmul fast float %s_t1r, %s_exp
  %s_a4g = fmul fast float %s_t1g, %s_exp
  %s_a4b = fmul fast float %s_t1b, %s_exp
  %s_t2 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 4.000000e+00)
  %s_t2r = extractvalue %dx.types.ResRet.f32 %s_t2, 0
  %s_t2g = extractvalue %dx.types.ResRet.f32 %s_t2, 1
  %s_t2b = extractvalue %dx.types.ResRet.f32 %s_t2, 2
  %s_t3 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s21, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)
  %s_t3r = extractvalue %dx.types.ResRet.f32 %s_t3, 0
  %s_t3g = extractvalue %dx.types.ResRet.f32 %s_t3, 1
  %s_t3b = extractvalue %dx.types.ResRet.f32 %s_t3, 2
  %s_dr = fsub fast float %s_t3r, %s_t2r
  %s_dg = fsub fast float %s_t3g, %s_t2g
  %s_db = fsub fast float %s_t3b, %s_t2b
  %s_mr = fmul fast float %s_dr, %348
  %s_mg = fmul fast float %s_dg, %348
  %s_mb = fmul fast float %s_db, %348
  %s_lr = fadd fast float %s_mr, %s_t2r
  %s_lg = fadd fast float %s_mg, %s_t2g
  %s_lb = fadd fast float %s_mb, %s_t2b
  %s_a3r = fmul fast float %s_lr, %s_exp
  %s_a3g = fmul fast float %s_lg, %s_exp
  %s_a3b = fmul fast float %s_lb, %s_exp
  %s_t4 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t4r = extractvalue %dx.types.ResRet.f32 %s_t4, 0
  %s_t4g = extractvalue %dx.types.ResRet.f32 %s_t4, 1
  %s_t4b = extractvalue %dx.types.ResRet.f32 %s_t4, 2
  %s_a2r = fmul fast float %s_t4r, %s_exp
  %s_a2g = fmul fast float %s_t4g, %s_exp
  %s_a2b = fmul fast float %s_t4b, %s_exp
  %s_t5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_t5r = extractvalue %dx.types.ResRet.f32 %s_t5, 0
  %s_t5g = extractvalue %dx.types.ResRet.f32 %s_t5, 1
  %s_t5b = extractvalue %dx.types.ResRet.f32 %s_t5, 2
  %s_a1r = fmul fast float %s_t5r, %s_exp
  %s_a1g = fmul fast float %s_t5g, %s_exp
  %s_a1b = fmul fast float %s_t5b, %s_exp
  %s_try2 = fcmp fast ogt float %s_t2w, 0x3FA99999A0000000
  br i1 %s_try2, label %ssa_chk2, label %ssa_out

ssa_chk2:
  %s_off1 = shl i32 %s_c1, 2
  %s_ld1 = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %651, i32 %636, i32 %s_off1, i8 1, i32 4)
  %s_p1 = extractvalue %dx.types.ResRet.i32 %s_ld1, 0
  %s_ok1 = icmp ne i32 %s_p1, -1
  br i1 %s_ok1, label %ssa_cid2, label %ssa_out

ssa_cid2:
  %s_cid2_r = call %dx.types.ResRet.i32 @dx.op.rawBufferLoad.i32(i32 139, %dx.types.Handle %s_prb_h, i32 %s_p1, i32 20, i8 1, i32 4)
  %s_cid2 = extractvalue %dx.types.ResRet.i32 %s_cid2_r, 0
  %s_diff2 = icmp ne i32 %s_cid2, %s_cid
  br i1 %s_diff2, label %ssa_eval2, label %ssa_out

ssa_eval2:
  %s_idx2 = add i32 %s_cid2, %s_base
  %s_eoff2 = add i32 %s_idx2, 512
  %s_er2 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %26, i32 %s_eoff2)
  %s_e02 = extractvalue %dx.types.CBufRet.f32 %s_er2, 0
  %s_exp2 = call float @dx.op.unary.f32(i32 21, float %s_e02)
  %s_idx20 = add i32 %s_idx2, 0
  %s_ch02 = call %dx.types.Handle @dx.op.createHandleFromBinding(i32 217, %dx.types.ResBind { i32 0, i32 -1, i32 1, i8 0 }, i32 %s_idx20, i1 true)
  %s_ch2 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %s_ch02, %dx.types.ResourceProperties { i32 5, i32 1033 })
  %s_u1 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s17, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float %s_lod)
  %s_u1r = extractvalue %dx.types.ResRet.f32 %s_u1, 0
  %s_u1g = extractvalue %dx.types.ResRet.f32 %s_u1, 1
  %s_u1b = extractvalue %dx.types.ResRet.f32 %s_u1, 2
  %s_b4r = fmul fast float %s_u1r, %s_exp2
  %s_b4g = fmul fast float %s_u1g, %s_exp2
  %s_b4b = fmul fast float %s_u1b, %s_exp2
  %s_u2 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 4.000000e+00)
  %s_u2r = extractvalue %dx.types.ResRet.f32 %s_u2, 0
  %s_u2g = extractvalue %dx.types.ResRet.f32 %s_u2, 1
  %s_u2b = extractvalue %dx.types.ResRet.f32 %s_u2, 2
  %s_u3 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s21, float 1.000000e+00, float 0.000000e+00, float 0.000000e+00, float undef, i32 undef, i32 undef, i32 undef, float 7.000000e+00)
  %s_u3r = extractvalue %dx.types.ResRet.f32 %s_u3, 0
  %s_u3g = extractvalue %dx.types.ResRet.f32 %s_u3, 1
  %s_u3b = extractvalue %dx.types.ResRet.f32 %s_u3, 2
  %s_udr = fsub fast float %s_u3r, %s_u2r
  %s_udg = fsub fast float %s_u3g, %s_u2g
  %s_udb = fsub fast float %s_u3b, %s_u2b
  %s_umr = fmul fast float %s_udr, %348
  %s_umg = fmul fast float %s_udg, %348
  %s_umb = fmul fast float %s_udb, %348
  %s_ulr = fadd fast float %s_umr, %s_u2r
  %s_ulg = fadd fast float %s_umg, %s_u2g
  %s_ulb = fadd fast float %s_umb, %s_u2b
  %s_b3r = fmul fast float %s_ulr, %s_exp2
  %s_b3g = fmul fast float %s_ulg, %s_exp2
  %s_b3b = fmul fast float %s_ulb, %s_exp2
  %s_u4 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %344, float %345, float %346, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_u4r = extractvalue %dx.types.ResRet.f32 %s_u4, 0
  %s_u4g = extractvalue %dx.types.ResRet.f32 %s_u4, 1
  %s_u4b = extractvalue %dx.types.ResRet.f32 %s_u4, 2
  %s_b2r = fmul fast float %s_u4r, %s_exp2
  %s_b2g = fmul fast float %s_u4g, %s_exp2
  %s_b2b = fmul fast float %s_u4b, %s_exp2
  %s_u5 = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %s_ch2, %dx.types.Handle %s_s18, float %473, float %474, float %475, float undef, i32 undef, i32 undef, i32 undef, float 8.000000e+00)
  %s_u5r = extractvalue %dx.types.ResRet.f32 %s_u5, 0
  %s_u5g = extractvalue %dx.types.ResRet.f32 %s_u5, 1
  %s_u5b = extractvalue %dx.types.ResRet.f32 %s_u5, 2
  %s_b1r = fmul fast float %s_u5r, %s_exp2
  %s_b1g = fmul fast float %s_u5g, %s_exp2
  %s_b1b = fmul fast float %s_u5b, %s_exp2
  %s_w0 = fsub fast float 1.000000e+00, %s_t2w
  %s_m1r0 = fmul fast float %s_a1r, %s_w0
  %s_m1r1 = fmul fast float %s_b1r, %s_t2w
  %s_m1r  = fadd fast float %s_m1r0, %s_m1r1
  %s_m1g0 = fmul fast float %s_a1g, %s_w0
  %s_m1g1 = fmul fast float %s_b1g, %s_t2w
  %s_m1g  = fadd fast float %s_m1g0, %s_m1g1
  %s_m1b0 = fmul fast float %s_a1b, %s_w0
  %s_m1b1 = fmul fast float %s_b1b, %s_t2w
  %s_m1b  = fadd fast float %s_m1b0, %s_m1b1
  %s_m2r0 = fmul fast float %s_a2r, %s_w0
  %s_m2r1 = fmul fast float %s_b2r, %s_t2w
  %s_m2r  = fadd fast float %s_m2r0, %s_m2r1
  %s_m2g0 = fmul fast float %s_a2g, %s_w0
  %s_m2g1 = fmul fast float %s_b2g, %s_t2w
  %s_m2g  = fadd fast float %s_m2g0, %s_m2g1
  %s_m2b0 = fmul fast float %s_a2b, %s_w0
  %s_m2b1 = fmul fast float %s_b2b, %s_t2w
  %s_m2b  = fadd fast float %s_m2b0, %s_m2b1
  %s_m3r0 = fmul fast float %s_a3r, %s_w0
  %s_m3r1 = fmul fast float %s_b3r, %s_t2w
  %s_m3r  = fadd fast float %s_m3r0, %s_m3r1
  %s_m3g0 = fmul fast float %s_a3g, %s_w0
  %s_m3g1 = fmul fast float %s_b3g, %s_t2w
  %s_m3g  = fadd fast float %s_m3g0, %s_m3g1
  %s_m3b0 = fmul fast float %s_a3b, %s_w0
  %s_m3b1 = fmul fast float %s_b3b, %s_t2w
  %s_m3b  = fadd fast float %s_m3b0, %s_m3b1
  %s_m4r0 = fmul fast float %s_a4r, %s_w0
  %s_m4r1 = fmul fast float %s_b4r, %s_t2w
  %s_m4r  = fadd fast float %s_m4r0, %s_m4r1
  %s_m4g0 = fmul fast float %s_a4g, %s_w0
  %s_m4g1 = fmul fast float %s_b4g, %s_t2w
  %s_m4g  = fadd fast float %s_m4g0, %s_m4g1
  %s_m4b0 = fmul fast float %s_a4b, %s_w0
  %s_m4b1 = fmul fast float %s_b4b, %s_t2w
  %s_m4b  = fadd fast float %s_m4b0, %s_m4b1
  br label %ssa_out

ssa_out:
  %s_f1r = phi float [ %s_a1r, %ssa_eval ], [ %s_a1r, %ssa_chk2 ], [ %s_a1r, %ssa_cid2 ], [ %s_m1r, %ssa_eval2 ]
  %s_f1g = phi float [ %s_a1g, %ssa_eval ], [ %s_a1g, %ssa_chk2 ], [ %s_a1g, %ssa_cid2 ], [ %s_m1g, %ssa_eval2 ]
  %s_f1b = phi float [ %s_a1b, %ssa_eval ], [ %s_a1b, %ssa_chk2 ], [ %s_a1b, %ssa_cid2 ], [ %s_m1b, %ssa_eval2 ]
  %s_f2r = phi float [ %s_a2r, %ssa_eval ], [ %s_a2r, %ssa_chk2 ], [ %s_a2r, %ssa_cid2 ], [ %s_m2r, %ssa_eval2 ]
  %s_f2g = phi float [ %s_a2g, %ssa_eval ], [ %s_a2g, %ssa_chk2 ], [ %s_a2g, %ssa_cid2 ], [ %s_m2g, %ssa_eval2 ]
  %s_f2b = phi float [ %s_a2b, %ssa_eval ], [ %s_a2b, %ssa_chk2 ], [ %s_a2b, %ssa_cid2 ], [ %s_m2b, %ssa_eval2 ]
  %s_f3r = phi float [ %s_a3r, %ssa_eval ], [ %s_a3r, %ssa_chk2 ], [ %s_a3r, %ssa_cid2 ], [ %s_m3r, %ssa_eval2 ]
  %s_f3g = phi float [ %s_a3g, %ssa_eval ], [ %s_a3g, %ssa_chk2 ], [ %s_a3g, %ssa_cid2 ], [ %s_m3g, %ssa_eval2 ]
  %s_f3b = phi float [ %s_a3b, %ssa_eval ], [ %s_a3b, %ssa_chk2 ], [ %s_a3b, %ssa_cid2 ], [ %s_m3b, %ssa_eval2 ]
  %s_f4r = phi float [ %s_a4r, %ssa_eval ], [ %s_a4r, %ssa_chk2 ], [ %s_a4r, %ssa_cid2 ], [ %s_m4r, %ssa_eval2 ]
  %s_f4g = phi float [ %s_a4g, %ssa_eval ], [ %s_a4g, %ssa_chk2 ], [ %s_a4g, %ssa_cid2 ], [ %s_m4g, %ssa_eval2 ]
  %s_f4b = phi float [ %s_a4b, %ssa_eval ], [ %s_a4b, %ssa_chk2 ], [ %s_a4b, %ssa_cid2 ], [ %s_m4b, %ssa_eval2 ]
  br label %1158

; <label>:1158                                    ; preds = %ssa_out, %ssa_pick_done
  %1159 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f1r, %ssa_out ]
  %1160 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f1g, %ssa_out ]
  %1161 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f1b, %ssa_out ]
  %1162 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f2r, %ssa_out ]
  %1163 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f2g, %ssa_out ]
  %1164 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f2b, %ssa_out ]
  %1165 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f3r, %ssa_out ]
  %1166 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f3g, %ssa_out ]
  %1167 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f3b, %ssa_out ]
  %1168 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f4r, %ssa_out ]
  %1169 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f4g, %ssa_out ]
  %1170 = phi float [ 0.000000e+00, %ssa_pick_done ], [ %s_f4b, %ssa_out ]
  br label %1238

"""
    ll = ll[:i0] + body + ll[i1:]
    # Remove now-unused lifetime declarations if any cause issues (optional, check validator!)
    ll = re.sub(r'declare void @llvm\.lifetime\.(start|end)\([^\n]+\n', '', ll)
    return assemble(name, ll)

# ---------------------------------------------------------------------------
# 3. taa_v1: CS_6e112ff1e1d53f52 (1.02ms -> 1-tap exact bilinear history replacing 5-tap Catmull-Rom!)
# ---------------------------------------------------------------------------
def build_taa_v1():
    ll = open(f"{DISASM}/CS_6e112ff1e1d53f52.ll").read()
    s0 = "  %854 = fadd fast float %852, -5.000000e-01"
    s1 = "  %1014 = call float @dx.op.binary.f32(i32 35, float 0.000000e+00, float %1010)"
    i0 = ll.find(s0)
    i1 = ll.find(s1)
    assert i0 != -1 and i1 != -1 and i1 > i0
    fast_hist = """  %tu_raw = fmul fast float %852, %850
  %tv_raw = fmul fast float %853, %851
  %tu_lo = call float @dx.op.binary.f32(i32 35, float %tu_raw, float %843)
  %tv_lo = call float @dx.op.binary.f32(i32 35, float %tv_raw, float %844)
  %tu = call float @dx.op.binary.f32(i32 36, float %tu_lo, float %845)
  %tv = call float @dx.op.binary.f32(i32 36, float %tv_lo, float %846)
  %911 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %2, %dx.types.ResourceProperties { i32 2, i32 1033 })
  %912 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %7, %dx.types.ResourceProperties { i32 14, i32 0 })
  %t_smp = call %dx.types.ResRet.f32 @dx.op.sampleLevel.f32(i32 62, %dx.types.Handle %911, %dx.types.Handle %912, float %tu, float %tv, float undef, float undef, i32 0, i32 0, i32 undef, float 0.000000e+00)
  %t_r0 = extractvalue %dx.types.ResRet.f32 %t_smp, 0
  %t_g0 = extractvalue %dx.types.ResRet.f32 %t_smp, 1
  %t_b0 = extractvalue %dx.types.ResRet.f32 %t_smp, 2
  %1013 = extractvalue %dx.types.ResRet.f32 %t_smp, 3
  %1010 = call float @dx.op.binary.f32(i32 36, float %t_r0, float 6.550400e+04)
  %1011 = call float @dx.op.binary.f32(i32 36, float %t_g0, float 6.550400e+04)
  %1012 = call float @dx.op.binary.f32(i32 36, float %t_b0, float 6.550400e+04)
"""
    ll = ll[:i0] + fast_hist + ll[i1:]
    return assemble("taa_v1", ll)

# ---------------------------------------------------------------------------
# 4. ple_v3: CS_397d5b24b450f2a8 (2x2 quad-store + C0 soft-ramp c=0.12 probe pruning!)
# ---------------------------------------------------------------------------
def build_ple_v3():
    ll = open(f"{PATCHED}/ple_v2.ll").read()
    old_376 = """  %421 = fmul fast float %420, %419
  %422 = icmp eq i32 %385, -1
  br i1 %422, label %448, label %423, !dx.controlflow.hints !42"""
    new_376 = """  %pw_raw = fmul fast float %420, %419
  %421 = fsub fast float %pw_raw, 0x3FBEB851E0000000
  %pw_keep = fcmp fast ogt float %421, 0.000000e+00
  br i1 %pw_keep, label %ple_vis, label %624

ple_vis:
  %422 = icmp eq i32 %385, -1
  br i1 %422, label %448, label %423, !dx.controlflow.hints !42"""
    assert old_376 in ll, "old_376 not found"
    ll = ll.replace(old_376, new_376, 1)

    old_448 = "  %449 = phi float [ 1.000000e+00, %376 ], [ %447, %443 ], [ 1.000000e+00, %423 ]"
    new_448 = "  %449 = phi float [ 1.000000e+00, %ple_vis ], [ %447, %443 ], [ 1.000000e+00, %423 ]"
    assert old_448 in ll, "old_448 not found"
    ll = ll.replace(old_448, new_448, 1)

    old_624 = """; <label>:624                                     ; preds = %553, %360
  %625 = phi float [ %622, %553 ], [ %361, %360 ]
  %626 = phi float [ %618, %553 ], [ %362, %360 ]
  %627 = phi float [ %614, %553 ], [ %363, %360 ]
  %628 = phi float [ %610, %553 ], [ %364, %360 ]
  %629 = phi float [ %606, %553 ], [ %365, %360 ]
  %630 = phi float [ %602, %553 ], [ %366, %360 ]
  %631 = phi float [ %598, %553 ], [ %367, %360 ]
  %632 = phi float [ %594, %553 ], [ %368, %360 ]
  %633 = phi float [ %590, %553 ], [ %369, %360 ]
  %634 = phi float [ %623, %553 ], [ %370, %360 ]"""
    new_624 = """; <label>:624                                     ; preds = %553, %360, %376
  %625 = phi float [ %622, %553 ], [ %361, %360 ], [ %361, %376 ]
  %626 = phi float [ %618, %553 ], [ %362, %360 ], [ %362, %376 ]
  %627 = phi float [ %614, %553 ], [ %363, %360 ], [ %363, %376 ]
  %628 = phi float [ %610, %553 ], [ %364, %360 ], [ %364, %376 ]
  %629 = phi float [ %606, %553 ], [ %365, %360 ], [ %365, %376 ]
  %630 = phi float [ %602, %553 ], [ %366, %360 ], [ %366, %376 ]
  %631 = phi float [ %598, %553 ], [ %367, %360 ], [ %367, %376 ]
  %632 = phi float [ %594, %553 ], [ %368, %360 ], [ %368, %376 ]
  %633 = phi float [ %590, %553 ], [ %369, %360 ], [ %369, %376 ]
  %634 = phi float [ %623, %553 ], [ %370, %360 ], [ %370, %376 ]"""
    assert old_624 in ll, "old_624 not found"
    ll = ll.replace(old_624, new_624, 1)
    return assemble("ple_v3", ll)

blobs = {}
blobs["mesh_cull_v1"]  = os.path.join(PATCHED, "mesh_cull_v1.dxil")
blobs["mesh_cull_v2"]  = build_mesh_cull_v2()
blobs["mesh_cull2_v1"] = os.path.join(PATCHED, "mesh_cull2_v1.dxil")
blobs["refl_v1"]       = os.path.join(PATCHED, "refl_v2.dxil")  # c=0.12 soft ramp
blobs["refl_v2"]       = build_refl_ssa("refl_ssa1", two_probe=False)
blobs["refl_v3"]       = build_refl_ssa("refl_ssa2", two_probe=True)
blobs["ple_v1"]        = os.path.join(PATCHED, "ple_v1.dxil")
blobs["ple_v2"]        = os.path.join(PATCHED, "ple_v2.dxil")
blobs["ple_v3"]        = build_ple_v3()
blobs["taa_v1"]        = build_taa_v1()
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
