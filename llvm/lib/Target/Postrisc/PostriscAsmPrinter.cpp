//===-- PostriscAsmPrinter.cpp - Postrisc LLVM assembly writer ------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file contains a printer that converts from our internal representation
// of machine-dependent LLVM code to GAS-format POSTRISC assembly language.
//
//===----------------------------------------------------------------------===//

#include "PostriscAsmPrinter.h"
#include "MCTargetDesc/PostriscInstPrinter.h"
#include "MCTargetDesc/PostriscMCAsmInfo.h"
#include "MCTargetDesc/PostriscMCTargetDesc.h"
#include "MCTargetDesc/PostriscTargetStreamer.h"
#include "Postrisc.h"
#include "PostriscInstrInfo.h"
#include "PostriscTargetMachine.h"
#include "TargetInfo/PostriscTargetInfo.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/CodeGen/AsmPrinter.h"
#include "llvm/CodeGen/AsmPrinterAnalysis.h"
#include "llvm/CodeGen/MachineInstr.h"
#include "llvm/CodeGen/MachineFunction.h"
#include "llvm/CodeGen/MachineOperand.h"
#include "llvm/CodeGen/MachineModuleInfoImpls.h"
#include "llvm/CodeGen/MachineRegisterInfo.h"
#include "llvm/CodeGen/TargetLoweringObjectFileImpl.h"
#include "llvm/IR/Mangler.h"
#include "llvm/MC/MCAsmInfo.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSymbol.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/Debug.h"
using namespace llvm;

#define DEBUG_TYPE "asm-printer"

namespace {
class PostriscAsmPrinter : public AsmPrinter {
  PostriscTargetStreamer &getTargetStreamer() {
    return static_cast<PostriscTargetStreamer &>(
        *OutStreamer->getTargetStreamer());
  }

public:
  explicit PostriscAsmPrinter(TargetMachine &TM,
                           std::unique_ptr<MCStreamer> Streamer)
      : AsmPrinter(TM, std::move(Streamer), ID) {}

  StringRef getPassName() const override { return "Postrisc Assembly Printer"; }

  void printOperand(const MachineInstr *MI, int opNum, raw_ostream &OS);
  void printMemOperand(const MachineInstr *MI, int opNum, raw_ostream &OS);

  void emitFunctionBodyStart() override;
  void emitInstruction(const MachineInstr *MI) override;

  static const char *getRegisterName(MCRegister Reg) {
    return PostriscInstPrinter::getRegisterName(Reg);
  }

  bool PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                       const char *ExtraCode, raw_ostream &O) override;
  bool PrintAsmMemoryOperand(const MachineInstr *MI, unsigned OpNo,
                             const char *ExtraCode, raw_ostream &O) override;
  void PrintSymbolOperand(const MachineOperand &MO, raw_ostream &O) override;

  MCOperand lowerOperand(const MachineOperand &MO) const;

private:
  void lowerToMCInst(const MachineInstr *MI, MCInst &OutMI);

public:
  static char ID;
};
} // end of anonymous namespace

static MCOperand createPostriscMCOperand(uint16_t Kind, MCSymbol *Sym,
                                      MCContext &OutContext) {
  const MCSymbolRefExpr *MCSym = MCSymbolRefExpr::create(Sym, OutContext);
  auto *expr = MCSpecifierExpr::create(MCSym, Kind, OutContext);
  return MCOperand::createExpr(expr);
}

MCOperand PostriscAsmPrinter::lowerOperand(const MachineOperand &MO) const {
  LLVM_DEBUG(dbgs() << "MO.getType()=" << (unsigned)MO.getType() << "\n");
  switch (MO.getType()) {
  default:
    LLVM_DEBUG(dbgs() << "unknown MO.getType()=" << (unsigned)MO.getType() << "\n");
    llvm_unreachable("unknown operand type");
    break;
  case MachineOperand::MO_Register:
    if (MO.isImplicit())
      break;
    return MCOperand::createReg(MO.getReg());

  case MachineOperand::MO_Immediate:
    return MCOperand::createImm(MO.getImm());

  case MachineOperand::MO_MachineBasicBlock:
  case MachineOperand::MO_GlobalAddress:
  case MachineOperand::MO_BlockAddress:
  case MachineOperand::MO_ExternalSymbol:
  case MachineOperand::MO_MCSymbol:
  case MachineOperand::MO_JumpTableIndex:
  case MachineOperand::MO_ConstantPoolIndex: {
    auto RelType = MO.getTargetFlags();
    const MCSymbol *Symbol = nullptr;
    int64_t Offset = 0;

    switch (MO.getType()) {
    default:
      LLVM_DEBUG(dbgs() << "unknown MO.getType()=" << (unsigned)MO.getType() << "\n");
      llvm_unreachable("Unknown type in LowerSymbolOperand");
    case MachineOperand::MO_MachineBasicBlock:
      Symbol = MO.getMBB()->getSymbol();
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:MachineBasicBlock=" << *Symbol << "\n");
      break;
    case MachineOperand::MO_GlobalAddress:
      Symbol = getSymbol(MO.getGlobal());
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:GlobalAddress=" << *Symbol << "\n");
      Offset += MO.getOffset();
      break;
    case MachineOperand::MO_BlockAddress:
      Symbol = GetBlockAddressSymbol(MO.getBlockAddress());
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:BlockAddress=" << *Symbol << "\n");
      Offset += MO.getOffset();
      break;
    case MachineOperand::MO_ExternalSymbol:
      Symbol = GetExternalSymbolSymbol(MO.getSymbolName());
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:ExternalSymbol=" << *Symbol << "\n");
      Offset += MO.getOffset();
      break;
    case MachineOperand::MO_JumpTableIndex:
      Symbol = GetJTISymbol(MO.getIndex());
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:JumpTableIndex=" << *Symbol << "\n");
      break;
    case MachineOperand::MO_ConstantPoolIndex:
      Symbol = GetCPISymbol(MO.getIndex());
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:ConstantPoolSymbol=" << *Symbol << "\n");
      Offset += MO.getOffset();
      break;
    case MachineOperand::MO_MCSymbol:
      Symbol = MO.getMCSymbol();
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand:MCSymbol=" << *Symbol << "\n");
      Offset += MO.getOffset();
      break;
    }

    const MCExpr *expr = MCSymbolRefExpr::create(Symbol, OutContext);

    if (Offset != 0) {
      LLVM_DEBUG(dbgs() << "LowerSymbolOperand: offset=" << Offset << "\n");
      expr = MCBinaryExpr::createAdd(expr, MCConstantExpr::create(MO.getOffset(), OutContext), OutContext);
    }
    // LLVM_DEBUG(dbgs() << "LowerSymbolOperand: Symbol=" << *Symbol << " MCSym=" << *expr << "\n");

    if (RelType)
      expr = MCSpecifierExpr::create(expr, RelType, OutContext);
    return MCOperand::createExpr(expr);
  }

  case MachineOperand::MO_RegisterMask:
    break;
  case MachineOperand::MO_Metadata:
    LLVM_DEBUG(dbgs() << "MO_Metadata: MO=" << MO << "\n");
    break;
  }
  return MCOperand();
}

void PostriscAsmPrinter::lowerToMCInst(const MachineInstr *MI, MCInst &OutMI) {
  OutMI.setOpcode(MI->getOpcode());

  for (const MachineOperand &MO : MI->operands()) {
    MCOperand MCOp = lowerOperand(MO);
    if (MCOp.isValid())
      OutMI.addOperand(MCOp);
  }
}

void PostriscAsmPrinter::emitInstruction(const MachineInstr *MI) {
  MCInst MCB;
  MCB.setOpcode(POSTRISC::BUNDLE);
  MCB.addOperand(MCOperand::createImm(0));
  // const PostriscnstrInfo &MCII = *Subtarget->getInstrInfo();

  assert(MI->isBundle());
  const MachineBasicBlock* MBB = MI->getParent();
  MachineBasicBlock::const_instr_iterator MII = MI->getIterator();

  for (++MII; MII != MBB->instr_end() && MII->isInsideBundle(); ++MII) {
    LLVM_DEBUG(dbgs() << "AP::emitInstruction(loop): " << *MII << "\n");

    if (MII->isImplicitDef()) {
      emitImplicitDef(&*MII);
      continue;
    }

    if (MII->isDebugInstr()) {
      // LLVM_DEBUG(dbgs() << "AP::emitInstruction(loop): " << *MII << "\n");
      continue;
    }

    LLVM_DEBUG(dbgs() << "AP::emitInstruction(bundle)\n");
    MCInst *MCI = OutContext.createMCInst();
    lowerToMCInst(&*MII, *MCI);
    // for in-bundle instructions we need just visit instruction
    // and register symbols inside operands, so use parent version
    OutStreamer->MCStreamer::emitInstruction(*MCI, getSubtargetInfo());
    MCB.addOperand(MCOperand::createInst(MCI));
  }
  EmitToStreamer(*OutStreamer, MCB);
}

void PostriscAsmPrinter::emitFunctionBodyStart() {
  if (!MF->getSubtarget<PostriscSubtarget>().is64Bit())
    return;

  const MachineRegisterInfo &MRI = MF->getRegInfo();
  const unsigned globalRegs[] = { POSTRISC::g0, POSTRISC::g1, POSTRISC::g2, POSTRISC::g3 };
  for (const unsigned reg : globalRegs) {
    if (MRI.use_empty(reg))
      continue;

    // Record the declaration so that inline asm that declares the register
    // in another way is rejected, like GNU as does.
    bool Ignore = (reg == POSTRISC::g2) || (reg == POSTRISC::g3);
    unsigned RegNo = MRI.getTargetRegisterInfo()->getEncodingValue(reg);
    PostriscTargetStreamer &TS = getTargetStreamer();
    switch (TS.getRegisterDeclKind(RegNo, Ignore, "")) {
    case PostriscTargetStreamer::RegisterDeclKind::Conflict:
      OutContext.reportError(SMLoc(),
                             "redefinition of global register %" +
                                 StringRef(getRegisterName(reg)).lower());
      continue;
    case PostriscTargetStreamer::RegisterDeclKind::New:
      TS.declareRegister(RegNo, Ignore, "");
      break;
    case PostriscTargetStreamer::RegisterDeclKind::Same:
      break;
    }

    if (Ignore)
      TS.emitPostriscRegisterIgnore(reg);
    else
      TS.emitPostriscRegisterScratch(reg);
  }
}

void PostriscAsmPrinter::printOperand(const MachineInstr *MI, int opNum,
                                   raw_ostream &O) {
  const DataLayout &DL = getDataLayout();
  const MachineOperand &MO = MI->getOperand(opNum);
  switch (MO.getType()) {
  case MachineOperand::MO_Register:
    O << "%" << StringRef(getRegisterName(MO.getReg())).lower();
    break;

  case MachineOperand::MO_Immediate:
    O << MO.getImm();
    break;
  case MachineOperand::MO_MachineBasicBlock:
    MO.getMBB()->getSymbol()->print(O, MAI);
    return;
  case MachineOperand::MO_GlobalAddress:
    PrintSymbolOperand(MO, O);
    break;
  case MachineOperand::MO_BlockAddress:
    O <<  GetBlockAddressSymbol(MO.getBlockAddress())->getName();
    break;
  case MachineOperand::MO_ExternalSymbol:
    O << MO.getSymbolName();
    break;
  case MachineOperand::MO_ConstantPoolIndex:
    O << DL.getInternalSymbolPrefix() << "CPI" << getFunctionNumber() << "_"
      << MO.getIndex();
    break;
  case MachineOperand::MO_JumpTableIndex:
    O << DL.getInternalSymbolPrefix() << "JTI" << getFunctionNumber() << '_' << MO.getIndex();
    // O << MO.getSymbolName();
    // Symbol = GetJTISymbol(MO.getIndex());
    break;
  case MachineOperand::MO_Metadata:
    MO.getMetadata()->printAsOperand(O, MMI->getModule());
    break;
  default:
    llvm_unreachable("<unknown operand type>");
  }
}

void PostriscAsmPrinter::PrintSymbolOperand(const MachineOperand &MO,
                                         raw_ostream &O) {
  const unsigned RelType = MO.getTargetFlags();
  StringRef Specifier = Postrisc::getSpecifierName(RelType);
  if (!Specifier.empty())
    O << '%' << Specifier << '(';
  AsmPrinter::PrintSymbolOperand(MO, O);
  if (!Specifier.empty())
    O << ')';
}

void PostriscAsmPrinter::printMemOperand(const MachineInstr *MI, int opNum,
                                      raw_ostream &O) {
  printOperand(MI, opNum, O);

  if (MI->getOperand(opNum+1).isReg() &&
      MI->getOperand(opNum+1).getReg() == POSTRISC::gz)
    return;   // don't print "+%g0"
  if (MI->getOperand(opNum+1).isImm() &&
      MI->getOperand(opNum+1).getImm() == 0)
    return;   // don't print "+0"

  O << "+";
  printOperand(MI, opNum+1, O);
}

/// PrintAsmOperand - Print out an operand for an inline asm expression.
///
bool PostriscAsmPrinter::PrintAsmOperand(const MachineInstr *MI, unsigned OpNo,
                                      const char *ExtraCode,
                                      raw_ostream &O) {
  if (ExtraCode && ExtraCode[0]) {
    if (ExtraCode[1] != 0) return true; // Unknown modifier.

    switch (ExtraCode[0]) {
    default:
      // See if this is a generic print operand
      return AsmPrinter::PrintAsmOperand(MI, OpNo, ExtraCode, O);
    case 'r':
    case 'f':
     break;
    }
  }

  printOperand(MI, OpNo, O);

  return false;
}

bool PostriscAsmPrinter::PrintAsmMemoryOperand(const MachineInstr *MI,
                                            unsigned OpNo,
                                            const char *ExtraCode,
                                            raw_ostream &O) {
  if (ExtraCode && ExtraCode[0])
    return true;  // Unknown modifier

  O << '[';
  printMemOperand(MI, OpNo, O);
  O << ']';

  return false;
}

char PostriscAsmPrinter::ID = 0;

INITIALIZE_PASS(PostriscAsmPrinter, "postrisc-asm-printer", "Postrisc Assembly Printer",
                false, false)

// Force static initialization.
extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializePostriscAsmPrinter() {
  RegisterAsmPrinter<PostriscAsmPrinter> X(getThePostriscTarget());
}

PreservedAnalyses PostriscAsmPrinterBeginPass::run(Module &M,
                                                ModuleAnalysisManager &MAM) {
  PostriscAsmPrinter &AsmPrinter = static_cast<PostriscAsmPrinter &>(
      MAM.getResult<AsmPrinterAnalysis>(M).getPrinter());
  setupModuleAsmPrinter(M, MAM, AsmPrinter);
  AsmPrinter.doInitialization(M);
  return PreservedAnalyses::all();
}

PreservedAnalyses
PostriscAsmPrinterPass::run(MachineFunction &MF,
                         MachineFunctionAnalysisManager &MFAM) {
  PostriscAsmPrinter &AsmPrinter = static_cast<PostriscAsmPrinter &>(
      MFAM.getResult<ModuleAnalysisManagerMachineFunctionProxy>(MF)
          .getCachedResult<AsmPrinterAnalysis>(*MF.getFunction().getParent())
          ->getPrinter());
  setupMachineFunctionAsmPrinter(MFAM, MF, AsmPrinter);
  AsmPrinter.runOnMachineFunction(MF);
  return PreservedAnalyses::all();
}

PreservedAnalyses PostriscAsmPrinterEndPass::run(Module &M,
                                              ModuleAnalysisManager &MAM) {
  PostriscAsmPrinter &AsmPrinter = static_cast<PostriscAsmPrinter &>(
      MAM.getResult<AsmPrinterAnalysis>(M).getPrinter());
  setupModuleAsmPrinter(M, MAM, AsmPrinter);
  AsmPrinter.doFinalization(M);
  return PreservedAnalyses::all();
}
