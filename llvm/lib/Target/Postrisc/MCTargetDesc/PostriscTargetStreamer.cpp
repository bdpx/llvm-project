//===-- PostriscTargetStreamer.cpp - Postrisc Target Streamer Methods -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file provides Postrisc specific target streamer methods.
//
//===----------------------------------------------------------------------===//

#include "PostriscTargetStreamer.h"
#include "PostriscInstPrinter.h"
#include "PostriscMCTargetDesc.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCRegister.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCSymbolELF.h"
#include "llvm/Support/FormattedStream.h"

using namespace llvm;

static unsigned getEFlagsForFeatureSet(const MCSubtargetInfo &STI) {
  unsigned EFlags = 0;

  // add custom arch ELF features (sample)
  if (STI.hasFeature(Postrisc::FeatureSIMD))
    EFlags |= ELF::EF_POSTRISC_ARCH_32;

  return EFlags;
}

// pin vtable to this file
PostriscTargetStreamer::PostriscTargetStreamer(MCStreamer &S) : MCTargetStreamer(S) {}

void PostriscTargetStreamer::anchor() {}

PostriscTargetStreamer::RegisterDeclKind
PostriscTargetStreamer::getRegisterDeclKind(unsigned RegNo, bool Ignore,
                                         StringRef Name) const {
  assert(RegNo >= 120 && "not a global register");
  RegNo -= 120;
  const GlobalRegDecl &Decl = GlobalRegDecls[RegNo];
  if (!Decl.Declared)
    return RegisterDeclKind::New;
  if (Decl.Ignore == Ignore && Decl.Name == Name)
    return RegisterDeclKind::Same;
  return RegisterDeclKind::Conflict;
}

void PostriscTargetStreamer::declareRegister(unsigned RegNo, bool Ignore,
                                          StringRef Name) {
  assert(RegNo >= 120 && "not a global register");
  RegNo -= 120;
  GlobalRegDecl &Decl = GlobalRegDecls[RegNo];
  Decl.Declared = true;
  Decl.Ignore = Ignore;
  Decl.Name = Name.str();
}

PostriscTargetAsmStreamer::PostriscTargetAsmStreamer(MCStreamer &S,
                                               formatted_raw_ostream &OS)
    : PostriscTargetStreamer(S), OS(OS) {}

void PostriscTargetAsmStreamer::emitPostriscRegisterIgnore(unsigned reg) {
  OS << "\t.register "
     << "%" << StringRef(PostriscInstPrinter::getRegisterName(reg)).lower()
     << ", #ignore\n";
}

void PostriscTargetAsmStreamer::emitPostriscRegisterScratch(unsigned reg) {
  OS << "\t.register "
     << "%" << StringRef(PostriscInstPrinter::getRegisterName(reg)).lower()
     << ", #scratch\n";
}

void PostriscTargetAsmStreamer::emitPostriscRegisterName(unsigned reg,
                                                   StringRef Name) {
  OS << "\t.register %"
     << StringRef(PostriscInstPrinter::getRegisterName(reg)).lower() << ", "
     << Name << '\n';
}

PostriscTargetELFStreamer::PostriscTargetELFStreamer(MCStreamer &S,
                                               const MCSubtargetInfo &STI)
    : PostriscTargetStreamer(S), Is64Bit(true) {
  ELFObjectWriter &W = getStreamer().getWriter();
  unsigned EFlags = W.getELFHeaderEFlags();

  EFlags |= getEFlagsForFeatureSet(STI);

  W.setELFHeaderEFlags(EFlags);
}

MCELFStreamer &PostriscTargetELFStreamer::getStreamer() {
  return static_cast<MCELFStreamer &>(Streamer);
}

// Like GNU as, record a 64-bit application register declared as scratch or
// with a name in an STT_POSTRISC_REGISTER symbol, so that the linker can check
// that its uses agree. The symbol is undefined and its value is the register
// number. A scratch register's symbol has an empty name. 32-bit objects get no
// such symbols, and neither does a register declared #ignore.
void PostriscTargetELFStreamer::emitRegisterSymbol(unsigned reg, StringRef Name) {
  if (!Is64Bit)
    return;

  MCContext &Ctx = getStreamer().getContext();
  unsigned RegNo = Ctx.getRegisterInfo()->getEncodingValue(reg);
  assert(RegNo >= 120 && "not a global register");
  RegNo -= 120;
  // A function using the register declares it again, so emit it once.
  if (HasRegisterSymbol[RegNo])
    return;
  HasRegisterSymbol[RegNo] = true;

  auto *Sym = static_cast<MCSymbolELF *>(
      Name.empty() ? Ctx.createLocalSymbol(Name) : Ctx.getOrCreateSymbol(Name));
  getStreamer().emitAssignment(Sym, MCConstantExpr::create(RegNo, Ctx));
  getStreamer().emitSymbolAttribute(Sym, MCSA_Global);
  Sym->setType(ELF::STT_POSTRISC_REGISTER);
}

void PostriscTargetELFStreamer::emitPostriscRegisterScratch(unsigned reg) {
  emitRegisterSymbol(reg, "");
}

void PostriscTargetELFStreamer::emitPostriscRegisterName(unsigned reg,
                                                   StringRef Name) {
  emitRegisterSymbol(reg, Name);
}
