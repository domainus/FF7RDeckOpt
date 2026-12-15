import os, re, subprocess, sys

DISASM = os.path.expanduser("~/ff7r_opt/disasm")
PATCHED = os.path.expanduser("~/ff7r_opt/patched")
ASM = os.path.expanduser("~/ff7r_opt/tools/dxil_asm")
ENV = dict(os.environ, LD_LIBRARY_PATH=os.path.expanduser("~/ff7r_opt/tools/dxc/lib"))

def assemble(name, ll_text):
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
        new_val = val | flag_bit
        return f"{m.group(1)}{new_val}{m.group(3)}"
    out, n = re.subn(r'(!\d+ = !\{i32 0, i64 )(\d+)(, i32 4, )', repl, ll, count=1)
    assert n == 1, "Failed to update shader flags metadata"
    return out

# ---------------------------------------------------------------------------
# 1. mesh_cull_v1: CS_dbbac30a85e6722a (3.18ms -> wave-coalesced atomics, 100% bit-exact!)
# ---------------------------------------------------------------------------
def build_mesh_cull_v1():
    ll = open(f"{DISASM}/CS_dbbac30a85e6722a.ll").read()

    old_a = """  %788 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %2, i32 0, i32 0, i32 undef, i32 undef, i32 1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  %789 = icmp ult i32 %788, %784
  br i1 %789, label %792, label %790

; <label>:790                                     ; preds = %782
  %791 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %2, i32 0, i32 0, i32 undef, i32 undef, i32 -1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  br label %792

; <label>:792                                     ; preds = %790, %782
  %793 = select i1 %789, i32 %788, i32 -1
  %794 = icmp slt i32 %793, 0
  br i1 %794, label %835, label %795

; <label>:795                                     ; preds = %792
  %796 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %8, %dx.types.ResourceProperties { i32 20490, i32 261 })  ; AnnotateHandle(res,props)  resource: globallycoherent RWTypedBuffer<U32>
  %797 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %796, i32 0, i32 %786, i32 undef, i32 undef, i32 1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)"""

    new_a = """  %wa_cnt = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wa_pfx = call i32 @dx.op.wavePrefixOp(i32 136, i1 true)
  %wa_first = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wa_first, label %wa_do_add, label %wa_join

wa_do_add:
  %wa_raw = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %2, i32 0, i32 0, i32 undef, i32 undef, i32 %wa_cnt)
  br label %wa_join

wa_join:
  %wa_phi = phi i32 [ %wa_raw, %wa_do_add ], [ 0, %782 ]
  %wa_base = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %wa_phi)
  %788 = add i32 %wa_base, %wa_pfx
  %789 = icmp ult i32 %788, %784
  br i1 %789, label %792, label %790

; <label>:790                                     ; preds = %wa_join
  %wa_ovf = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wa_ovf_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wa_ovf_f, label %wa_ovf_do, label %792

wa_ovf_do:
  %wa_neg = sub i32 0, %wa_ovf
  %791 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %2, i32 0, i32 0, i32 undef, i32 undef, i32 %wa_neg)
  br label %792

; <label>:792                                     ; preds = %wa_ovf_do, %790, %wa_join
  %793 = select i1 %789, i32 %788, i32 -1
  %794 = icmp slt i32 %793, 0
  br i1 %794, label %835, label %795

; <label>:795                                     ; preds = %792
  %wa_b_cnt = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wa_b_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wa_b_f, label %wa_b_do, label %wa_b_done

wa_b_do:
  %796 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %8, %dx.types.ResourceProperties { i32 20490, i32 261 })
  %797 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %796, i32 0, i32 %786, i32 undef, i32 undef, i32 %wa_b_cnt)
  br label %wa_b_done

wa_b_done:"""

    old_b = """  %817 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %4, i32 0, i32 0, i32 undef, i32 undef, i32 1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  %818 = icmp ult i32 %817, %816
  br i1 %818, label %821, label %819

; <label>:819                                     ; preds = %810
  %820 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %4, i32 0, i32 0, i32 undef, i32 undef, i32 -1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  br label %821

; <label>:821                                     ; preds = %819, %810
  %822 = select i1 %818, i32 %817, i32 -1
  %823 = icmp slt i32 %822, 0
  br i1 %823, label %835, label %824

; <label>:824                                     ; preds = %821
  %825 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %7, %dx.types.ResourceProperties { i32 20490, i32 261 })  ; AnnotateHandle(res,props)  resource: globallycoherent RWTypedBuffer<U32>
  %826 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %825, i32 0, i32 %813, i32 undef, i32 undef, i32 1)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)"""

    new_b = """  %wb_cnt = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wb_pfx = call i32 @dx.op.wavePrefixOp(i32 136, i1 true)
  %wb_first = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wb_first, label %wb_do_add, label %wb_join

wb_do_add:
  %wb_raw = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %4, i32 0, i32 0, i32 undef, i32 undef, i32 %wb_cnt)
  br label %wb_join

wb_join:
  %wb_phi = phi i32 [ %wb_raw, %wb_do_add ], [ 0, %810 ]
  %wb_base = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %wb_phi)
  %817 = add i32 %wb_base, %wb_pfx
  %818 = icmp ult i32 %817, %816
  br i1 %818, label %821, label %819

; <label>:819                                     ; preds = %wb_join
  %wb_ovf = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wb_ovf_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wb_ovf_f, label %wb_ovf_do, label %821

wb_ovf_do:
  %wb_neg = sub i32 0, %wb_ovf
  %820 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %4, i32 0, i32 0, i32 undef, i32 undef, i32 %wb_neg)
  br label %821

; <label>:821                                     ; preds = %wb_ovf_do, %819, %wb_join
  %822 = select i1 %818, i32 %817, i32 -1
  %823 = icmp slt i32 %822, 0
  br i1 %823, label %835, label %824

; <label>:824                                     ; preds = %821
  %wb_b_cnt = call i32 @dx.op.waveAllOp(i32 135, i1 true)
  %wb_b_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wb_b_f, label %wb_b_do, label %wb_b_done

wb_b_do:
  %825 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %7, %dx.types.ResourceProperties { i32 20490, i32 261 })
  %826 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %825, i32 0, i32 %813, i32 undef, i32 undef, i32 %wb_b_cnt)
  br label %wb_b_done

wb_b_done:"""

    assert old_a in ll, "old_a not found"
    assert old_b in ll, "old_b not found"
    ll = ll.replace(old_a, new_a, 1).replace(old_b, new_b, 1)
    ll = add_decl(ll, "declare i32 @dx.op.waveAllOp(i32, i1) #1")
    ll = add_decl(ll, "declare i32 @dx.op.wavePrefixOp(i32, i1) #1")
    ll = add_decl(ll, "declare i1 @dx.op.waveIsFirstLane(i32) #1")
    ll = add_decl(ll, "declare i32 @dx.op.waveReadLaneFirst.i32(i32, i32) #1")
    ll = or_shader_flags(ll, 524288)
    return assemble("mesh_cull_v1", ll)

# ---------------------------------------------------------------------------
# 2. mesh_cull2_v1: CS_950fe906c10c1cba (0.65ms -> wave-coalesced sum atomic, 100% bit-exact!)
# ---------------------------------------------------------------------------
def build_mesh_cull2_v1():
    ll = open(f"{DISASM}/CS_950fe906c10c1cba.ll").read()
    old_c = """  %237 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %236, i32 undef, i32 undef, i32 %235)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  %238 = add nsw i32 %237, %235
  %239 = icmp ugt i32 %238, %77
  br i1 %239, label %240, label %243

; <label>:240                                     ; preds = %226
  %241 = sub nsw i32 0, %235
  %242 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %236, i32 undef, i32 undef, i32 %241)  ; AtomicBinOp(handle,atomicOp,offset0,offset1,offset2,newValue)
  br label %272"""

    new_c = """  %wc_tot = call i32 @dx.op.waveActiveOp.i32(i32 119, i32 %235, i8 0, i8 1)
  %wc_pfx = call i32 @dx.op.wavePrefixOp.i32(i32 121, i32 %235, i8 0, i8 1)
  %wc_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wc_f, label %wc_do, label %wc_join

wc_do:
  %wc_raw = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %236, i32 undef, i32 undef, i32 %wc_tot)
  br label %wc_join

wc_join:
  %wc_phi = phi i32 [ %wc_raw, %wc_do ], [ 0, %226 ]
  %wc_base = call i32 @dx.op.waveReadLaneFirst.i32(i32 118, i32 %wc_phi)
  %237 = add i32 %wc_base, %wc_pfx
  %238 = add nsw i32 %237, %235
  %239 = icmp ugt i32 %238, %77
  br i1 %239, label %240, label %243

; <label>:240                                     ; preds = %wc_join
  %wc_ovf = call i32 @dx.op.waveActiveOp.i32(i32 119, i32 %235, i8 0, i8 1)
  %wc_ovf_f = call i1 @dx.op.waveIsFirstLane(i32 110)
  br i1 %wc_ovf_f, label %wc_ovf_do, label %272

wc_ovf_do:
  %241 = sub nsw i32 0, %wc_ovf
  %242 = call i32 @dx.op.atomicBinOp.i32(i32 78, %dx.types.Handle %3, i32 0, i32 %236, i32 undef, i32 undef, i32 %241)
  br label %272"""

    assert old_c in ll, "old_c not found"
    ll = ll.replace(old_c, new_c, 1)
    ll = add_decl(ll, "declare i32 @dx.op.waveActiveOp.i32(i32, i32, i8, i8) #1")
    ll = add_decl(ll, "declare i32 @dx.op.wavePrefixOp.i32(i32, i32, i8, i8) #1")
    ll = add_decl(ll, "declare i1 @dx.op.waveIsFirstLane(i32) #1")
    ll = add_decl(ll, "declare i32 @dx.op.waveReadLaneFirst.i32(i32, i32) #1")
    ll = or_shader_flags(ll, 524288)
    return assemble("mesh_cull2_v1", ll)

# ---------------------------------------------------------------------------
# 3. refl_v1 (c=0.10), refl_v2 (c=0.12), refl_v3 (c=0.12 + skip DistCube on w<0.30)
#    CS_f6b2e1b7c2560bab (3.61ms -> C0-continuous soft-ramp trilinear probe pruning!)
# ---------------------------------------------------------------------------
def build_refl(name, cutoff_hex, skip_dist_below_hex=None):
    ll = open(f"{DISASM}/CS_f6b2e1b7c2560bab.ll").read()
    old_706 = """  %756 = fmul fast float %755, %754
  %757 = icmp eq i32 %720, -1
  br i1 %757, label %783, label %758, !dx.controlflow.hints !68"""

    if skip_dist_below_hex is None:
        new_706 = f"""  %w_raw = fmul fast float %755, %754
  %756 = fsub fast float %w_raw, {cutoff_hex}
  %w_keep = fcmp fast ogt float %756, 0.000000e+00
  br i1 %w_keep, label %vis_706, label %944

vis_706:
  %757 = icmp eq i32 %720, -1
  br i1 %757, label %783, label %758, !dx.controlflow.hints !68"""
    else:
        new_706 = f"""  %w_raw = fmul fast float %755, %754
  %756 = fsub fast float %w_raw, {cutoff_hex}
  %w_keep = fcmp fast ogt float %756, 0.000000e+00
  br i1 %w_keep, label %vis_706, label %944

vis_706:
  %v_a = icmp eq i32 %720, -1
  %v_b = fcmp fast olt float %w_raw, {skip_dist_below_hex}
  %757 = or i1 %v_a, %v_b
  br i1 %757, label %783, label %758, !dx.controlflow.hints !68"""

    assert old_706 in ll, "old_706 not found"
    ll = ll.replace(old_706, new_706, 1)

    old_783 = "  %784 = phi float [ 1.000000e+00, %706 ], [ %782, %778 ], [ 1.000000e+00, %758 ]"
    new_783 = "  %784 = phi float [ 1.000000e+00, %vis_706 ], [ %782, %778 ], [ 1.000000e+00, %758 ]"
    assert old_783 in ll, "old_783 not found"
    ll = ll.replace(old_783, new_783, 1)

    old_944 = "  %945 = phi i32 [ %700, %699 ], [ %700, %919 ], [ %700, %934 ], [ %943, %940 ], [ %700, %938 ]"
    new_944 = "  %945 = phi i32 [ %700, %699 ], [ %700, %706 ], [ %700, %919 ], [ %700, %934 ], [ %943, %940 ], [ %700, %938 ]"
    assert old_944 in ll, "old_944 not found"
    ll = ll.replace(old_944, new_944, 1)

    return assemble(name, ll)

# ---------------------------------------------------------------------------
# 4. ple_v1 (2x1 half-X), ple_v2 (2x2 quad): CS_397d5b24b450f2a8 (2.03ms)
# ---------------------------------------------------------------------------
def build_ple(name, quad_y=False):
    ll = open(f"{DISASM}/CS_397d5b24b450f2a8.ll").read()
    old_tid = """  %14 = call i32 @dx.op.threadId.i32(i32 93, i32 0)  ; ThreadId(component)
  %15 = call i32 @dx.op.threadId.i32(i32 93, i32 1)  ; ThreadId(component)"""
    if not quad_y:
        new_tid = """  %tx_raw = call i32 @dx.op.threadId.i32(i32 93, i32 0)
  %14 = shl i32 %tx_raw, 1
  %15 = call i32 @dx.op.threadId.i32(i32 93, i32 1)"""
    else:
        new_tid = """  %tx_raw = call i32 @dx.op.threadId.i32(i32 93, i32 0)
  %ty_raw = call i32 @dx.op.threadId.i32(i32 93, i32 1)
  %14 = shl i32 %tx_raw, 1
  %15 = shl i32 %ty_raw, 1"""
    assert old_tid in ll, "old_tid not found"
    ll = ll.replace(old_tid, new_tid, 1)

    old_store = """  %746 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %2, %dx.types.ResourceProperties { i32 4098, i32 1033 })  ; AnnotateHandle(res,props)  resource: RWTexture2D<4xF32>
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %32, i32 %33, i32 undef, float %740, float %741, float %742, float %734, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)
  %747 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4098, i32 1033 })  ; AnnotateHandle(res,props)  resource: RWTexture2D<4xF32>
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %32, i32 %33, i32 undef, float %743, float %744, float %745, float %734, i8 15)  ; TextureStore(srv,coord0,coord1,coord2,value0,value1,value2,value3,mask)"""

    if not quad_y:
        new_store = """  %cx_p1 = add i32 %32, 1
  %746 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %2, %dx.types.ResourceProperties { i32 4098, i32 1033 })
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %32, i32 %33, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %cx_p1, i32 %33, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  %747 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4098, i32 1033 })
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %32, i32 %33, i32 undef, float %743, float %744, float %745, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %cx_p1, i32 %33, i32 undef, float %743, float %744, float %745, float %734, i8 15)"""
    else:
        new_store = """  %cx_p1 = add i32 %32, 1
  %cy_p1 = add i32 %33, 1
  %746 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %2, %dx.types.ResourceProperties { i32 4098, i32 1033 })
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %32, i32 %33, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %cx_p1, i32 %33, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %32, i32 %cy_p1, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %746, i32 %cx_p1, i32 %cy_p1, i32 undef, float %740, float %741, float %742, float %734, i8 15)
  %747 = call %dx.types.Handle @dx.op.annotateHandle(i32 216, %dx.types.Handle %1, %dx.types.ResourceProperties { i32 4098, i32 1033 })
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %32, i32 %33, i32 undef, float %743, float %744, float %745, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %cx_p1, i32 %33, i32 undef, float %743, float %744, float %745, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %32, i32 %cy_p1, i32 undef, float %743, float %744, float %745, float %734, i8 15)
  call void @dx.op.textureStore.f32(i32 67, %dx.types.Handle %747, i32 %cx_p1, i32 %cy_p1, i32 undef, float %743, float %744, float %745, float %734, i8 15)"""
    assert old_store in ll, "old_store not found"
    ll = ll.replace(old_store, new_store, 1)
    return assemble(name, ll)

# ---------------------------------------------------------------------------
# 5. gtao_v2 (1 step x 4 dirs with temporal blue noise): PS_1400ef2327ab1fb1
# ---------------------------------------------------------------------------
def build_gtao_v2():
    ll = open(f"{DISASM}/PS_1400ef2327ab1fb1.ll").read()
    old_mul = "  %126 = fmul fast float %125, 2.500000e-01"
    old_cmp = "  %136 = icmp eq i32 %135, 4"
    assert old_mul in ll and old_cmp in ll
    ll = ll.replace(old_mul, "  %126 = fmul fast float %125, 1.000000e+00", 1)
    ll = ll.replace(old_cmp, "  %136 = icmp eq i32 %135, 1", 1)
    return assemble("gtao_v2", ll)

blobs = {}
blobs["mesh_cull_v1"]  = build_mesh_cull_v1()
blobs["mesh_cull2_v1"] = build_mesh_cull2_v1()
blobs["refl_v1"] = build_refl("refl_v1", "0x3FB99999A0000000")
blobs["refl_v2"] = build_refl("refl_v2", "0x3FBEB851E0000000")
blobs["refl_v3"] = build_refl("refl_v3", "0x3FBEB851E0000000", "0x3FD3333340000000")
blobs["ple_v1"]  = build_ple("ple_v1", quad_y=False)
blobs["ple_v2"]  = build_ple("ple_v2", quad_y=True)
blobs["gtao_v1"] = os.path.join(PATCHED, "gtao_v1.dxil")
blobs["gtao_v2"] = build_gtao_v2()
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
