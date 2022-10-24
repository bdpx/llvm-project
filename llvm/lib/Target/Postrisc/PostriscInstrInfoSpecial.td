//===--- PostriscInstrInfoSpecial.td - Target Description for Postrisc ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file describes the Postrisc special/privileged instructions.
//
//===----------------------------------------------------------------------===//


//===----------------------------------------------------------------------===//
// Register windows/frame and stack/buffer
//===----------------------------------------------------------------------===//
let hasSideEffects = 1 in {
  let imm = 0 in {
    def ALLOC : RAOPX_RbI21<opcode_alloc, (outs), (ins uimm7:$rb), !strconcat(opcode_alloc.mnem, " $rb"), []>;
  }
  let Defs = [sp], Uses = [sp] in {
    def ALLOCSP     : RAOPX_RbI21    <opcode_allocsp, (outs), (ins uimm7:$rb, uimm21    :$imm), !strconcat(opcode_allocsp.mnem,   " $rb, $imm"), []>;
    def ALLOCSP_EXT : RAOPX_RbI21_ext<opcode_allocsp, (outs), (ins uimm7:$rb, uimm21_ext:$imm), !strconcat(opcode_allocsp.mnem, ".l $rb, $imm"), []>;
  }
  def RSCOVER : MISC_NoArgs<opcode_rscover, (outs), (ins), [(int_postrisc_rscover)]>;
  def RSLOAD  : MISC_NoArgs<opcode_rsload,  (outs), (ins), [(int_postrisc_rsload)]>;
}

def flushw : SDNode<"PostriscISD::FLUSHW", SDTNone,
                    [SDNPHasChain, SDNPSideEffect, SDNPMayStore]>;

let hasSideEffects = 1, mayStore = 1 in {
  def RSFLUSH : MISC_NoArgs<opcode_rsflush, (outs), (ins), []>;
}

def : Pat<(flushw), (RSFLUSH)>;
def : Pat<(int_postrisc_rsflush), (RSFLUSH)>;

//===----------------------------------------------------------------------===//
// Software traps: i32 + uimm10(52)
//===----------------------------------------------------------------------===//
def fixed_int_uimm_xform : SDNodeXForm<imm, [{
  return getI32Imm(N->getZExtValue(), SDLoc(N));
}]>;
def fixed_int_uimm : Operand<i32>, IntImmLeaf<i32, [{ return isZextInt(Imm, 10); }], fixed_int_uimm_xform> {
  let DecoderMethod = "DecodeUIMM<10>";
}
def fixed_int_uimm_ext_xform : SDNodeXForm<imm, [{
  return getI32Imm(N->getZExtValue(), SDLoc(N));
}]>;
def fixed_int_uimm_ext : Operand<i32>, IntImmLeaf<i32, [{ return isZextInt(Imm, 10+42); }], fixed_int_uimm_ext_xform> {
  let DecoderMethod = "DecodeUIMM<10+42>";
}

let hasSideEffects = 1, isTerminator = 1 in {
  def INT     : MISC_RbI10    <opcode_int, (outs), (ins GR:$rb, fixed_int_uimm    :$imm), !strconcat(opcode_int.mnem,   " $rb, $imm"), []>;
  def INT_EXT : MISC_RbI10_ext<opcode_int, (outs), (ins GR:$rb, fixed_int_uimm_ext:$imm), !strconcat(opcode_int.mnem, ".l $rb, $imm"), []>;
}

def : Pat<(int_postrisc_int (add i32:$src, fixed_int_uimm:$imm)), (INT (i32 $src), fixed_int_uimm:$imm)>;
def : Pat<(int_postrisc_int      i32:$src                      ), (INT (i32 $src),                   0)>;
def : Pat<(int_postrisc_int                fixed_int_uimm:$imm ), (INT (i32   gz), fixed_int_uimm:$imm)>;

def : Pat<(int_postrisc_int (add i32:$src, fixed_int_uimm_ext:$imm)), (INT_EXT (i32 $src), fixed_int_uimm_ext:$imm)>;
def : Pat<(int_postrisc_int                fixed_int_uimm_ext:$imm ), (INT_EXT (i32   gz), fixed_int_uimm_ext:$imm)>;

def : Pat<(trap     ), (INT (i32 gz), fixed_int_illegal_instruction.value)>;
def : Pat<(debugtrap), (INT (i32 gz), fixed_int_breakpoint.value)>;

//===----------------------------------------------------------------------===//
// system call (GR + 12-bit target immediate)
//===----------------------------------------------------------------------===//
let hasSideEffects = 1 in {
  def SYSCALL   : MISC_NoArgs<opcode_syscall,   (outs), (ins), [(int_postrisc_syscall)]>;
  def SYSRET    : MISC_NoArgs<opcode_sysret,    (outs), (ins), [(int_postrisc_sysret)]>;
  def RFI       : MISC_NoArgs<opcode_rfi,       (outs), (ins), [(int_postrisc_rfi)]>;
  def HALT      : MISC_NoArgs<opcode_halt,      (outs), (ins), [(int_postrisc_halt)]>;
  def UNDEF     : MISC_NoArgs<opcode_undef,     (outs), (ins), [(int_postrisc_undef)]>;
}

defm TPA : BUILTIN_R3<opcode_tpa, int_postrisc_tpa, i64, i64, i64>;

defm MBGATH : BUILTIN_R3<opcode_mbgath, int_postrisc_bit_gather, i64, i64, i64>;
defm MBSCAT : BUILTIN_R3<opcode_mbscat, int_postrisc_bit_scatter, i64, i64, i64>;

//===----------------------------------------------------------------------===//
// NOPS
//===----------------------------------------------------------------------===//
let hasSideEffects = 1 in {
  def NOP     : RAOPX_Branch    <opcode_nop, (outs), (ins simm28    :$imm), !strconcat(opcode_nop.mnem,   " $imm"), []>;
  def NOP_EXT : RAOPX_Branch_ext<opcode_nop, (outs), (ins simm28_ext:$imm), !strconcat(opcode_nop.mnem, ".l $imm"), []>;
}

def : Pat<(int_postrisc_nop   uimm28:$imm    ), (NOP     uimm28:$imm)>;
def : Pat<(int_postrisc_nop   uimm28_ext:$imm), (NOP_EXT uimm28_ext:$imm)>;
def : Pat<(int_postrisc_nop_l uimm28_ext:$imm), (NOP_EXT uimm28_ext:$imm)>;

//def : InstAlias<"nopft",   (NOP 0)>;  // nop after FallThrough block
//def : InstAlias<"nopcall", (NOP 1)>;  // nop after call
//def : InstAlias<"nopterm", (NOP 2)>;  // nop after block with terminator

// special codegened NOP, trick to avoid nullification for MBB in tests
let isCodeGenOnly = 1, hasSideEffects = 1 in {
  def NUL_NEVER     : RAOPX_Branch    <opcode_nop, (outs), (ins simm28    :$imm), !strconcat(opcode_nop.mnem,   " $imm"), [(int_postrisc_nul_never simm28    :$imm)]>;
  def NUL_NEVER_EXT : RAOPX_Branch_ext<opcode_nop, (outs), (ins simm28_ext:$imm), !strconcat(opcode_nop.mnem, ".l $imm"), [(int_postrisc_nul_never simm28_ext:$imm)]>;
}

//===----------------------------------------------------------------------===//
// Read/Write special registers
//===----------------------------------------------------------------------===//
def sreg_uimm_xform : SDNodeXForm<imm, [{
  return getI32Imm(N->getZExtValue(), SDLoc(N));
}]>;
def sreg_uimm : Operand<i32>, IntImmLeaf<i32, [{ return isZextInt(Imm, 14); }], sreg_uimm_xform> {
  let DecoderMethod = "DecodeUIMM<14>";
}

// extended (14+42) immediate
def sreg_uimm_ext_xform : SDNodeXForm<imm, [{
  return getI32Imm(N->getZExtValue(), SDLoc(N));
}]>;
def sreg_uimm_ext : Operand<i32>, IntImmLeaf<i32, [{ return isZextInt(Imm, 14+42); }], sreg_uimm_ext_xform> {
  let DecoderMethod = "DecodeUIMM<14+42>";
}

let hasSideEffects = 1 in {
  def GETSR : FUSED_Mid_Imm<opcode_getsr, (outs GR:$ra),  (ins GR:$rb, sreg_uimm:$imm), !strconcat(opcode_getsr.mnem, " $ra, $rb, $imm"), []>;
  def SETSR : FUSED_Mid_Imm<opcode_setsr, (outs), (ins GR:$ra, GR:$rb, sreg_uimm:$imm), !strconcat(opcode_setsr.mnem, " $ra, $rb, $imm"), []>;

  def GETSR_EXT : FUSED_Mid_Imm_ext<opcode_getsr, (outs GR:$ra),  (ins GR:$rb, sreg_uimm_ext:$imm), !strconcat(opcode_getsr.mnem, ".l $ra, $rb, $imm"), []>;
  def SETSR_EXT : FUSED_Mid_Imm_ext<opcode_setsr, (outs), (ins GR:$ra, GR:$rb, sreg_uimm_ext:$imm), !strconcat(opcode_setsr.mnem, ".l $ra, $rb, $imm"), []>;
}

def : Pat<(i128 (int_postrisc_get_sr (add i32:$rb, sreg_uimm:$imm))), (GETSR (i32 $rb), sreg_uimm:$imm)>;
def : Pat<(i128 (int_postrisc_get_sr      i32:$rb                 )), (GETSR (i32 $rb),              0)>;
def : Pat<(i128 (int_postrisc_get_sr               sreg_uimm:$imm )), (GETSR (i32  gz), sreg_uimm:$imm)>;

def : Pat<(i128 (int_postrisc_get_sr (add i32:$rb, sreg_uimm_ext:$imm))), (GETSR_EXT (i32 $rb), sreg_uimm_ext:$imm)>;
def : Pat<(i128 (int_postrisc_get_sr               sreg_uimm_ext:$imm )), (GETSR_EXT (i32  gz), sreg_uimm_ext:$imm)>;

def : Pat<(int_postrisc_set_sr i128:$ra, (add i32:$rb, sreg_uimm:$imm)), (SETSR (i128 $ra), (i32 $rb), sreg_uimm:$imm)>;
def : Pat<(int_postrisc_set_sr i128:$ra,      i32:$rb                 ), (SETSR (i128 $ra), (i32 $rb),              0)>;
def : Pat<(int_postrisc_set_sr i128:$ra,               sreg_uimm:$imm ), (SETSR (i128 $ra), (i32  gz), sreg_uimm:$imm)>;

def : Pat<(int_postrisc_set_sr i128:$ra, (add i32:$rb, sreg_uimm_ext:$imm)), (SETSR_EXT (i128 $ra), (i32 $rb), sreg_uimm_ext:$imm)>;
def : Pat<(int_postrisc_set_sr i128:$ra,               sreg_uimm_ext:$imm ), (SETSR_EXT (i128 $ra), (i32  gz), sreg_uimm_ext:$imm)>;

def : Pat<(i64 (readcyclecounter )), (GETSR (i32 gz), spr_reg_cycle_counter.value)>;
def : Pat<(i64 (readsteadycounter)), (GETSR (i32 gz), spr_reg_steady_counter.value)>;

//===----------------------------------------------------------------------===//
// sys: system maintenance
//===----------------------------------------------------------------------===//
def sys_command : Operand<i32>, TImmLeaf<i32, [{ return isUInt<14>(Imm); }]> {
  let DecoderMethod = "DecodeUIMM<14>";
}
def sys_command_ext : Operand<i32>, TImmLeaf<i32, [{ return isUInt<14+42>(Imm); }]> {
  let DecoderMethod = "DecodeUIMM<14+42>";
}

let hasSideEffects = 1 in {
  def SYS     : FUSED_Mid_Imm    <opcode_sys, (outs GR:$ra), (ins GR:$rb, sys_command    :$imm), !strconcat(opcode_sys.mnem,   " $ra, $rb, $imm"), []>;
  def SYS_EXT : FUSED_Mid_Imm_ext<opcode_sys, (outs GR:$ra), (ins GR:$rb, sys_command_ext:$imm), !strconcat(opcode_sys.mnem, ".l $ra, $rb, $imm"), []>;
}

def : Pat<(i128 (int_postrisc_sys i128:$src, sys_command    :$imm)), (SYS     (i128 $src), sys_command    :$imm)>;
def : Pat<(i128 (int_postrisc_sys i128:$src, sys_command_ext:$imm)), (SYS_EXT (i128 $src), sys_command_ext:$imm)>;

//===----------------------------------------------------------------------===//
// TLB
//===----------------------------------------------------------------------===//
let hasSideEffects = 1 in {
  def SETITR : MISC_Rabc<opcode_setitr, (outs), (ins GR:$ra, GR:$rb, GR:$rc), !strconcat(opcode_setitr.mnem, " $ra, $rb, $rc"), []>;
  def SETDTR : MISC_Rabc<opcode_setdtr, (outs), (ins GR:$ra, GR:$rb, GR:$rc), !strconcat(opcode_setdtr.mnem, " $ra, $rb, $rc"), []>;
}
def : Pat<(int_postrisc_set_itr i64:$ra, i64:$rb, i32:$rc), (SETITR GR:$ra, GR:$rb, GR:$rc)>;
def : Pat<(int_postrisc_set_dtr i64:$ra, i64:$rb, i32:$rc), (SETDTR GR:$ra, GR:$rb, GR:$rc)>;

let hasSideEffects = 1 in {
def PTC : MISC_Rabc<opcode_ptc,
           (outs), (ins GR:$ra, GR:$rb, GR:$rc),
           !strconcat(opcode_ptc.mnem,  " $ra, $rb, $rc"),
           [(int_postrisc_tlb_purge iPTR:$ra, iPTR:$rb, i32:$rc)]>;
}

//===----------------------------------------------------------------------===//
// Cache flush/invalidate/touch
//===----------------------------------------------------------------------===//
multiclass RAOPX_CACHE<raopx_opx opx, ClangBuiltin Op, Operand immOp, Operand immOpExt, InstrItinClass itin = IIC_iu_instr>
{
  def NAME        : RAOPX_RbI21    <opx, (outs), (ins GR:$rb, immOp   :$imm), !strconcat(opx.mnem,   " $rb, $imm"), [], itin>;
  def NAME # _EXT : RAOPX_RbI21_ext<opx, (outs), (ins GR:$rb, immOpExt:$imm), !strconcat(opx.mnem, ".l $rb, $imm"), [], itin>;

  def : Pat<(Op      iPTR:$rb                ), (!cast<InstBase>(NAME) GR:$rb, 0)>;
  def : Pat<(Op (add iPTR:$rb, immOp   :$imm)), (!cast<InstBase>(NAME) GR:$rb, immOp:$imm)>;
  def : Pat<(Op (add iPTR:$rb, immOpExt:$imm)), (!cast<InstBaseExt>(NAME # _EXT) GR:$rb, immOpExt:$imm)>;
}

defm DCBF : RAOPX_CACHE<opcode_dcbf, int_postrisc_dcbf, simm21, simm21_ext>;
defm DCBI : RAOPX_CACHE<opcode_dcbi, int_postrisc_dcbi, simm21, simm21_ext>;
defm DCBT : RAOPX_CACHE<opcode_dcbt, int_postrisc_dcbt, simm21, simm21_ext>;
defm ICBI : RAOPX_CACHE<opcode_icbi, int_postrisc_icbi, simm21, simm21_ext>;

//===----------------------------------------------------------------------===//
// Random generator
//===----------------------------------------------------------------------===//
def RANDOM : MISC_Rab<opcode_random, (outs GR:$ra), (ins GR:$rb), !strconcat(opcode_random.mnem, " $ra, $rb"), []>;

def : Pat<(int_postrisc_random_n i64:$rb), (RANDOM (i64 $rb))>;
def : Pat<(int_postrisc_random), (RANDOM (i64 gz))>;

//===----------------------------------------------------------------------===//
// Exceptions
//===----------------------------------------------------------------------===//
defm EHTHROW : RAOPX_CACHE<opcode_ehthrow, int_postrisc_eh_throw, simm21, simm21_ext>;
