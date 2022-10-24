//===-- PostriscRegisterInfo.td - Postrisc Register defs ---*- tablegen -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

//===----------------------------------------------------------------------===//
//  Declarations that describe the Postrisc register file
//===----------------------------------------------------------------------===//
// Registers are identified with 7-bit ID numbers.

class PostriscReg<bits<7> Enc, string n> : Register<n> {
  let HWEncoding{6-0} = Enc;
  let Namespace = "POSTRISC";
}

class Ri<bits<7> Enc, string n> : PostriscReg<Enc, n>;

// local/rotating registers
foreach I = 0-119 in {
  def r#I : Ri<!add(0,I), "r"#I>, DwarfRegNum<[!add(0,I)]>;
}

// global registers
def g0 : Ri<gpr_reg_g0.value, gpr_reg_g0.mnem>, DwarfRegNum<[120]>;
def g1 : Ri<gpr_reg_g1.value, gpr_reg_g1.mnem>, DwarfRegNum<[121]>;
def g2 : Ri<gpr_reg_g2.value, gpr_reg_g2.mnem>, DwarfRegNum<[122]>;
def g3 : Ri<gpr_reg_g3.value, gpr_reg_g3.mnem>, DwarfRegNum<[123]>;
def tp : Ri<gpr_reg_tp.value, gpr_reg_tp.mnem>, DwarfRegNum<[124]>;
def fp : Ri<gpr_reg_fp.value, gpr_reg_fp.mnem>, DwarfRegNum<[125]>;
def sp : Ri<gpr_reg_sp.value, gpr_reg_sp.mnem>, DwarfRegNum<[126]>;
def gz : Ri<gpr_reg_gz.value, gpr_reg_gz.mnem>, DwarfRegNum<[127]>;

// Register classes.
// the register order should be defined in terms of the preferred allocation order.
//
def GR : RegisterClass<"POSTRISC",
         [i1, i32, i64, i128, f16, f32, f64, f128, v2f64, v4f32, v8f16, v2i64, v4i32, v8i16, v16i8],
         128,
         (add (sequence "r%u", 0, 119), g0, g1, g2, g3, tp, fp, sp, gz)>;

