//===-- PostriscAsmParser.cpp - Parse Postrisc assembly to MCInst instructions --===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/PostriscMCAsmInfo.h"
#include "MCTargetDesc/PostriscMCTargetDesc.h"
#include "MCTargetDesc/PostriscTargetStreamer.h"
#include "MCTargetDesc/PostriscBaseInfo.h"
#include "TargetInfo/PostriscTargetInfo.h"
#include "Postrisc.h"
#include "llvm/ADT/SmallBitVector.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/MC/MCAsmMacro.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCInst.h"
#include "llvm/MC/MCInstBuilder.h"
#include "llvm/MC/MCInstrInfo.h"
#include "llvm/MC/MCObjectFileInfo.h"
#include "llvm/MC/MCParser/AsmLexer.h"
#include "llvm/MC/MCParser/MCAsmParser.h"
#include "llvm/MC/MCParser/MCParsedAsmOperand.h"
#include "llvm/MC/MCParser/MCTargetAsmParser.h"
#include "llvm/MC/MCRegisterInfo.h"
#include "llvm/MC/MCStreamer.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCSymbol.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/SMLoc.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Support/Debug.h"
#include "llvm/TargetParser/Triple.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <memory>
#include <string>

#define DEBUG_TYPE "postrisc-asmparser"

using namespace llvm;

// The generated AsmMatcher PostriscGenAsmMatcher uses "Postrisc" as the target
// namespace. But POSTRISC backend uses "POSTRISC" as its namespace.
namespace llvm {
namespace Postrisc {

    using namespace POSTRISC;

} // end namespace Postrisc
} // end namespace llvm

namespace {

class PostriscOperand;

class PostriscAsmParser : public MCTargetAsmParser {
  MCAsmParser &Parser;
  const MCRegisterInfo &MRI;
  MCInst MCB;
  int bundle_size = 0;

  enum class TailRelocKind { Load_GOT, Add_TLS, Load_TLS, Call_TLS };

  /// @name Auto-generated Match Functions
  /// {

#define GET_ASSEMBLER_HEADER
#include "PostriscGenAsmMatcher.inc"

  /// }

  // public interface of the MCTargetAsmParser.
  bool matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                               OperandVector &Operands, MCStreamer &Out,
                               uint64_t &ErrorInfo,
                               bool MatchingInlineAsm) override;
  bool parseRegister(MCRegister &Reg, SMLoc &StartLoc, SMLoc &EndLoc) override;
  ParseStatus tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                               SMLoc &EndLoc) override;

  ParseStatus parseAddressSpaceArg(OperandVector &Operands);
  ParseStatus parseRoundingModeArg(OperandVector &Operands);
  ParseStatus parseMemoryOrderingArg(OperandVector &Operands);

  bool parseInstruction(ParseInstructionInfo &Info, StringRef Name,
                        SMLoc NameLoc, OperandVector &Operands) override;
  ParseStatus parseDirective(AsmToken DirectiveID) override;
  bool parseDirectiveRegister();
  bool parseExprWithSpecifier(const MCExpr *&Res, SMLoc &E);
  bool parseDataExpr(const MCExpr *&Res) override;

  std::unique_ptr<PostriscOperand> defaultAddressSpaceArgOp() const;
  std::unique_ptr<PostriscOperand> defaultRoundingModeArgOp() const;
  std::unique_ptr<PostriscOperand> defaultMemoryOrderingArgOp() const;

  // Custom parse functions for Postrisc specific operands.
  bool matchOneInstruction(MCInst &MCB, SMLoc IDLoc,
                           OperandVector &Operands, uint64_t &ErrorInfo,
                           bool MatchingInlineAsm);

  ParseStatus parseCallTarget(OperandVector &Operands);

  ParseStatus parseOperand(OperandVector &Operands, StringRef Name);

  ParseStatus parsePostriscAsmOperand(std::unique_ptr<PostriscOperand> &Operand);

  ParseStatus parseExpression(int64_t &Val);

  // Helper function for dealing with %lo / %hi in PIC mode.
  const MCSpecifierExpr *adjustPICRelocation(Postrisc::Specifier VK,
                                             const MCExpr *subExpr);

  // Helper function to see if current token can start an expression.
  bool isPossibleExpression(const AsmToken &Token);

  // Check if mnemonic is valid.
  MatchResultTy mnemonicIsValid(StringRef Mnemonic, unsigned VariantID);

  bool finishBundle(SMLoc IDLoc, MCStreamer &Out);
  // returns true if Tok is matched to a register and returns register in RegNo.
  MCRegister matchRegisterName(const AsmToken &Tok, unsigned &RegKind);

  ParseStatus matchPostriscAsmModifiers(const MCExpr *&EVal, SMLoc &EndLoc);

  SMLoc getLoc() const { return getParser().getTok().getLoc(); }

public:
  enum PostriscMatchResultTy : unsigned {
    Match_Dummy = FIRST_TARGET_MATCH_RESULT_TY,
#define GET_OPERAND_DIAGNOSTIC_TYPES
#include "PostriscGenAsmMatcher.inc"
#undef GET_OPERAND_DIAGNOSTIC_TYPES
  };

  PostriscAsmParser(const MCSubtargetInfo &sti, MCAsmParser &parser,
                 const MCInstrInfo &MII)
      : MCTargetAsmParser(sti, MII), Parser(parser),
        MRI(*Parser.getContext().getRegisterInfo()) {
    Parser.addAliasForDirective(".half", ".2byte");
    Parser.addAliasForDirective(".uahalf", ".2byte");
    Parser.addAliasForDirective(".word", ".4byte");
    Parser.addAliasForDirective(".uaword", ".4byte");
    Parser.addAliasForDirective(".nword", ".8byte");
    Parser.addAliasForDirective(".xword", ".8byte");

    // Initialize the set of available features.
    setAvailableFeatures(ComputeAvailableFeatures(getSTI().getFeatureBits()));
  }
};

/// PostriscOperand - Instances of this class represent a parsed Postrisc machine
/// instruction.
class PostriscOperand : public MCParsedAsmOperand {
public:
  enum RegisterKind {
    rk_None,
    rk_IntReg,
    rk_Special,
  };

private:
  enum KindTy {
    k_Token,
    k_Register,
    k_Immediate,
    k_MemoryReg,
    k_MemoryImm,
    k_AddressSpace,
    k_RoundingMode,
    k_MemoryOrdering,
  } Kind;

  SMLoc StartLoc, EndLoc;

  struct Token {
    const char *Data;
    unsigned Length;
  };

  struct RegOp {
    MCRegister Reg;
    RegisterKind Kind;
  };

  struct ImmOp {
    const MCExpr *Val;
  };

  struct AddressSpaceOp { llvm::postrisc::AddressSpace::Type addressSpace; };
  struct RoundingModeOp { llvm::postrisc::RoundingMode::Type roundingMode; };
  struct MemoryOrderingOp { llvm::postrisc::MemoryOrdering::Type memoryOrdering; };

  struct MemOp {
    MCRegister Base;
    MCRegister OffsetReg;
    const MCExpr *Off;
  };

  union {
    struct Token Tok;
    struct RegOp Reg;
    struct ImmOp Imm;
    struct MemOp Mem;
    struct AddressSpaceOp AddressSpace;
    struct RoundingModeOp RoundingMode;
    struct MemoryOrderingOp MemoryOrdering;
  };

public:
  PostriscOperand(KindTy K) : Kind(K) {}

  bool isToken() const override { return Kind == k_Token; }
  bool isReg() const override { return Kind == k_Register; }
  bool isImm() const override { return Kind == k_Immediate; }

  bool isCallTarget() const {
    if (!isImm())
      return false;

    if (const MCConstantExpr *CE = dyn_cast<MCConstantExpr>(Imm.Val))
      return CE->getValue() % 16 == 0;

    return true;
  }

  bool isAddressSpaceArg() const { return Kind == k_AddressSpace; }
  bool isRoundingModeArg() const { return Kind == k_RoundingMode; }
  bool isMemoryOrderingArg() const { return Kind == k_MemoryOrdering; }

  bool isMem() const override { return false; }
  bool isShiftAmtImm5() const {
    if (!isImm())
      return false;

    if (const MCConstantExpr *CE = dyn_cast<MCConstantExpr>(Imm.Val))
      return isUInt<5>(CE->getValue());

    return false;
  }

  bool isShiftAmtImm6() const {
    if (!isImm())
      return false;

    if (const MCConstantExpr *CE = dyn_cast<MCConstantExpr>(Imm.Val))
      return isUInt<6>(CE->getValue());

    return false;
  }

  bool isIntReg() const {
    return (Kind == k_Register && Reg.Kind == rk_IntReg);
  }

  StringRef getToken() const {
    assert(Kind == k_Token && "Invalid access!");
    return StringRef(Tok.Data, Tok.Length);
  }

  MCRegister getReg() const override {
    assert((Kind == k_Register) && "Invalid access!");
    return Reg.Reg;
  }

  const MCExpr *getImm() const {
    assert((Kind == k_Immediate) && "Invalid access!");
    return Imm.Val;
  }

  llvm::postrisc::AddressSpace::Type getAddressSpace() const {
    assert(Kind == k_AddressSpace && "Invalid type access!");
    return AddressSpace.addressSpace;
  }

  llvm::postrisc::RoundingMode::Type getRoundingMode() const {
    assert(Kind == k_RoundingMode && "Invalid type access!");
    return RoundingMode.roundingMode;
  }

  llvm::postrisc::MemoryOrdering::Type getMemoryOrdering() const {
    assert(Kind == k_MemoryOrdering && "Invalid type access!");
    return MemoryOrdering.memoryOrdering;
  }

  MCRegister getMemBase() const {
    assert((Kind == k_MemoryReg || Kind == k_MemoryImm) && "Invalid access!");
    return Mem.Base;
  }

  MCRegister getMemOffsetReg() const {
    assert((Kind == k_MemoryReg) && "Invalid access!");
    return Mem.OffsetReg;
  }

  const MCExpr *getMemOff() const {
    assert((Kind == k_MemoryImm) && "Invalid access!");
    return Mem.Off;
  }

  /// getStartLoc - Get the location of the first token of this operand.
  SMLoc getStartLoc() const override {
    return StartLoc;
  }
  /// getEndLoc - Get the location of the last token of this operand.
  SMLoc getEndLoc() const override {
    return EndLoc;
  }

  void print(raw_ostream &OS, const MCAsmInfo &MAI) const override {
    switch (Kind) {
    case k_Token:     OS << "Token: " << getToken() << "\n"; break;
    case k_Register:  OS << "Reg: #" << getReg() << "\n"; break;
    case k_Immediate: OS << "Imm: " << getImm() << "\n"; break;

    case k_AddressSpace:    OS << "as: " << llvm::postrisc::AddressSpace::toString(getAddressSpace()) << "\n";  break;
    case k_RoundingMode:    OS << "rm: " << llvm::postrisc::RoundingMode::toString(getRoundingMode()) << "\n";  break;
    case k_MemoryOrdering:  OS << "mo: " << llvm::postrisc::MemoryOrdering::toString(getMemoryOrdering()) << "\n";  break;

    case k_MemoryReg: OS << "Mem: " << getMemBase() << "+"
                         << getMemOffsetReg() << "\n"; break;
    case k_MemoryImm: assert(getMemOff() != nullptr);
      OS << "Mem: " << getMemBase() << "+";
      MAI.printExpr(OS, *getMemOff());
      OS << "\n";
      break;
    }
  }

  void addRegOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    Inst.addOperand(MCOperand::createReg(getReg()));
  }

  void addImmOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    const MCExpr *Expr = getImm();
    addExpr(Inst, Expr);
  }

  void addShiftAmtImm5Operands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    addExpr(Inst, getImm());
  }
  void addShiftAmtImm6Operands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    addExpr(Inst, getImm());
  }

  void addExpr(MCInst &Inst, const MCExpr *Expr) const{
    // Add as immediate when possible.  Null MCExpr = 0.
    LLVM_DEBUG(if (Expr) { dbgs() << "addExpr: "; Expr->dump(); dbgs() << "\n"; });
    if (!Expr)
      Inst.addOperand(MCOperand::createImm(0));
    else if (const MCConstantExpr *CE = dyn_cast<MCConstantExpr>(Expr))
      Inst.addOperand(MCOperand::createImm(CE->getValue()));
    else
      Inst.addOperand(MCOperand::createExpr(Expr));
  }

  void addCallTargetOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    addExpr(Inst, getImm());
  }

  static std::unique_ptr<PostriscOperand> CreateToken(StringRef Str, SMLoc S) {
    auto Op = std::make_unique<PostriscOperand>(k_Token);
    Op->Tok.Data = Str.data();
    Op->Tok.Length = Str.size();
    Op->StartLoc = S;
    Op->EndLoc = S;
    return Op;
  }

  static std::unique_ptr<PostriscOperand> CreateReg(MCRegister Reg, unsigned Kind,
                                                 SMLoc S, SMLoc E) {
    auto Op = std::make_unique<PostriscOperand>(k_Register);
    Op->Reg.Reg = Reg;
    Op->Reg.Kind   = (PostriscOperand::RegisterKind)Kind;
    Op->StartLoc = S;
    Op->EndLoc = E;
    return Op;
  }

  static std::unique_ptr<PostriscOperand> CreateImm(const MCExpr *Val, SMLoc S,
                                                 SMLoc E) {
    auto Op = std::make_unique<PostriscOperand>(k_Immediate);
    Op->Imm.Val = Val;
    Op->StartLoc = S;
    Op->EndLoc = E;
    return Op;
  }

  static std::unique_ptr<PostriscOperand>
  createAddressSpaceArg(llvm::postrisc::AddressSpace::Type addressSpace, SMLoc S) {
    auto Op = std::make_unique<PostriscOperand>(k_AddressSpace);
    Op->AddressSpace.addressSpace = addressSpace;
    Op->StartLoc = S;
    Op->EndLoc = S;
    return Op;
  }
  static std::unique_ptr<PostriscOperand>
  createRoundingModeArg(llvm::postrisc::RoundingMode::Type roundingMode, SMLoc S) {
    auto Op = std::make_unique<PostriscOperand>(k_RoundingMode);
    Op->RoundingMode.roundingMode = roundingMode;
    Op->StartLoc = S;
    Op->EndLoc = S;
    return Op;
  }
  static std::unique_ptr<PostriscOperand>
  createMemoryOrderingArg(llvm::postrisc::MemoryOrdering::Type memoryOrdering, SMLoc S) {
    auto Op = std::make_unique<PostriscOperand>(k_MemoryOrdering);
    Op->MemoryOrdering.memoryOrdering = memoryOrdering;
    Op->StartLoc = S;
    Op->EndLoc = S;
    return Op;
  }

  void addAddressSpaceArgOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    Inst.addOperand(MCOperand::createImm(getAddressSpace()));
  }
  void addRoundingModeArgOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    Inst.addOperand(MCOperand::createImm(getRoundingMode()));
  }
  void addMemoryOrderingArgOperands(MCInst &Inst, unsigned N) const {
    assert(N == 1 && "Invalid number of operands!");
    Inst.addOperand(MCOperand::createImm(getMemoryOrdering()));
  }
};

} // end anonymous namespace

#define GET_MATCHER_IMPLEMENTATION
#define GET_REGISTER_MATCHER
#define GET_MNEMONIC_SPELL_CHECKER
#include "PostriscGenAsmMatcher.inc"

// Use a custom function instead of the one from PostriscGenAsmMatcher
// so we can differentiate between unavailable and unknown instructions.
PostriscAsmParser::MatchResultTy
PostriscAsmParser::mnemonicIsValid(StringRef Mnemonic, unsigned VariantID) {
  // Process all MnemonicAliases to remap the mnemonic.
  applyMnemonicAliases(Mnemonic, getAvailableFeatures(), VariantID);

  // Find the appropriate table for this asm variant.
  const MatchEntry *Start, *End;
  switch (VariantID) {
  default:
    llvm_unreachable("invalid variant!");
  case 0:
    Start = std::begin(MatchTable0);
    End = std::end(MatchTable0);
    break;
  }

  // Search the table.
  auto MnemonicRange = std::equal_range(Start, End, Mnemonic, LessOpcode());

  if (MnemonicRange.first == MnemonicRange.second)
    return Match_MnemonicFail;

  for (const MatchEntry *it = MnemonicRange.first, *ie = MnemonicRange.second;
       it != ie; ++it) {
    const FeatureBitset &RequiredFeatures =
        FeatureBitsets[it->RequiredFeaturesIdx];
    if ((getAvailableFeatures() & RequiredFeatures) == RequiredFeatures)
      return Match_Success;
  }
  return Match_MissingFeature;
}

bool
PostriscAsmParser::finishBundle(SMLoc IDLoc, MCStreamer &Out)
{
  LLVM_DEBUG(dbgs() << "AP::finishBundle:" << MCB << "\n");
  MCB.setLoc(IDLoc);

  // const MCRegisterInfo *RI = getContext().getRegisterInfo();
  MCSubtargetInfo const &STI = getSTI();

  Out.emitInstruction(MCB, STI);
  return false; // No error
}
bool PostriscAsmParser::matchAndEmitInstruction(SMLoc IDLoc, unsigned &Opcode,
                                             OperandVector &Operands,
                                             MCStreamer &Out,
                                             uint64_t &ErrorInfo,
                                             bool MatchingInlineAsm) {
  if (bundle_size == 0) {
    MCB.clear();
    MCB.setOpcode(POSTRISC::BUNDLE);
    MCB.addOperand(MCOperand::createImm(0));
  }

  // PostriscOperand &FirstOperand = static_cast<PostriscOperand &>(*Operands[0]);
  MCInst *SubInst = getParser().getContext().createMCInst();
  if (matchOneInstruction(*SubInst, IDLoc, Operands, ErrorInfo, MatchingInlineAsm)) {
    return true;
  }

  const MCInstrDesc &Desc = MII.get(SubInst->getOpcode());
  if (PostriscII::isLong(Desc.TSFlags)) {
    bundle_size += 2;
  } else {
    bundle_size += 1;
  }

  MCSubtargetInfo const &STI = getSTI();
  // for in-bundle instructions we need just visit instruction
  // and register symbols inside operands, so use parent version
  Out.MCStreamer::emitInstruction(*SubInst, STI);

  MCB.addOperand(MCOperand::createInst(SubInst));
  LLVM_DEBUG(dbgs() << "AP::Bundle:" << MCB << "\n");
  if (bundle_size == 3) {
    bundle_size = 0;
    return finishBundle(IDLoc, Out);
  }
  return false;
}

bool PostriscAsmParser::matchOneInstruction(MCInst &Inst, SMLoc IDLoc,
                                             OperandVector &Operands,
                                             uint64_t &ErrorInfo,
                                             bool MatchingInlineAsm) {
  unsigned MatchResult = MatchInstructionImpl(Operands, Inst, ErrorInfo,
                                              MatchingInlineAsm);
  switch (MatchResult) {
  case Match_Success: {
    Inst.setLoc(IDLoc);
    LLVM_DEBUG(dbgs() << "AP::MatchInstructionImpl: " << Inst << "\n");
    return false;
  }

  case Match_MissingFeature:
    return Error(IDLoc,
                 "instruction requires a CPU feature not currently enabled");

  case Match_InvalidOperand: {
    SMLoc ErrorLoc = IDLoc;
    if (ErrorInfo != ~0ULL) {
      if (ErrorInfo >= Operands.size())
        return Error(IDLoc, "too few operands for instruction");

      ErrorLoc = ((PostriscOperand &)*Operands[ErrorInfo]).getStartLoc();
      if (ErrorLoc == SMLoc())
        ErrorLoc = IDLoc;
    }

    return Error(ErrorLoc, "invalid operand for instruction");
  }
  case Match_MnemonicFail:
    return Error(IDLoc, "invalid instruction mnemonic");
  }

#if 0 // there is no custom diagnostics
  // Operand diagnostics generated by TableGen from DiagnosticString.
  if (const char *Diag =
          getMatchKindDiag(static_cast<PostriscMatchResultTy>(MatchResult))) {
    SMLoc ErrorLoc = IDLoc;
    if (ErrorInfo != ~0ULL && ErrorInfo < Operands.size())
      ErrorLoc = Operands[ErrorInfo]->getStartLoc();
    return Error(ErrorLoc, Diag);
  }
#endif
  llvm_unreachable("Implement any new match types added!");
}

bool PostriscAsmParser::parseRegister(MCRegister &Reg, SMLoc &StartLoc,
                                   SMLoc &EndLoc) {
  if (!tryParseRegister(Reg, StartLoc, EndLoc).isSuccess())
    return Error(StartLoc, "invalid register name");
  return false;
}

ParseStatus PostriscAsmParser::tryParseRegister(MCRegister &Reg, SMLoc &StartLoc,
                                             SMLoc &EndLoc) {
  const AsmToken &Tok = Parser.getTok();
  StartLoc = Tok.getLoc();
  EndLoc = Tok.getEndLoc();
  Reg = Postrisc::NoRegister;
  if (getLexer().getKind() != AsmToken::Percent)
    return ParseStatus::NoMatch;
  Parser.Lex();
  unsigned RegKind = PostriscOperand::rk_None;
  Reg = matchRegisterName(Tok, RegKind);
  if (Reg) {
    Parser.Lex();
    return ParseStatus::Success;
  }

  getLexer().UnLex(Tok);
  return ParseStatus::NoMatch;
}

bool PostriscAsmParser::parseInstruction(ParseInstructionInfo &Info,
                                      StringRef Name, SMLoc NameLoc,
                                      OperandVector &Operands) {
  // Validate and reject unavailable mnemonics early before
  // running any operand parsing.
  // This is needed because some operands (mainly memory ones)
  // differ between V8 and V9 ISA and so any operand parsing errors
  // will cause IAS to bail out before it reaches matchAndEmitInstruction
  // (where the instruction as a whole, including the mnemonic, is validated
  // once again just before emission).
  // As a nice side effect this also allows us to reject unknown
  // instructions and suggest replacements.
  MatchResultTy MS = mnemonicIsValid(Name, 0);
  switch (MS) {
  case Match_Success:
    break;
  case Match_MissingFeature:
    return Error(NameLoc,
                 "instruction requires a CPU feature not currently enabled");
  case Match_MnemonicFail:
    return Error(NameLoc,
                 "invalid instruction mnemonic" +
                     PostriscMnemonicSpellCheck(Name, getAvailableFeatures(), 0));
  default:
    llvm_unreachable("invalid return status!");
  }

  // First operand in MCInst is instruction mnemonic.
  Operands.push_back(PostriscOperand::CreateToken(Name, NameLoc));

  // apply mnemonic aliases, if any, so that we can parse operands correctly.
  applyMnemonicAliases(Name, getAvailableFeatures(), 0);

  // An operand parser that fails has already reported an error. If nothing
  // matched, report a generic one.
  auto OperandFailed = [&](ParseStatus Res) {
    if (Res.isFailure())
      return true;
    return Error(getLexer().getLoc(), "unexpected token");
  };

  if (getLexer().isNot(AsmToken::EndOfStatement)) {
    // Read the first operand.
    ParseStatus Res = parseOperand(Operands, Name);
    if (!Res.isSuccess())
      return OperandFailed(Res);

    while (getLexer().is(AsmToken::Comma)) {
      Parser.Lex(); // Eat the comma
      // Parse and remember the operand.
      Res = parseOperand(Operands, Name);
      if (!Res.isSuccess())
        return OperandFailed(Res);
    }
  }
  if (getLexer().isNot(AsmToken::EndOfStatement)) {
    SMLoc Loc = getLexer().getLoc();
    return Error(Loc, "unexpected token");
  }
  Parser.Lex(); // Consume the EndOfStatement.
  return false;
}

/// parseDirectiveRegister
///  ::= .register %g[2367], {#scratch|#ignore|symbolname}
bool PostriscAsmParser::parseDirectiveRegister() {
  const char *Syntax =
      "register syntax is .register %g[2367],{#scratch|symbolname|#ignore}";

  SMLoc RegLoc = getLoc();
  MCRegister Reg;
  SMLoc S, E;
  if (!tryParseRegister(Reg, S, E).isSuccess() ||
      (Reg != POSTRISC::g0 && Reg != POSTRISC::g1 && Reg != POSTRISC::g2 && Reg != POSTRISC::g3))
    return Error(RegLoc, Syntax);
  if (parseToken(AsmToken::Comma, Syntax))
    return true;

  SMLoc NameLoc = getLoc();
  bool Ignore = false;
  StringRef Name;
  if (parseOptionalToken(AsmToken::Hash)) {
    StringRef Kind;
    if (Parser.parseIdentifier(Kind) || (Kind != "scratch" && Kind != "ignore"))
      return Error(NameLoc, Syntax);
    Ignore = Kind == "ignore";
  } else if (Parser.parseIdentifier(Name)) {
    return Error(NameLoc, Syntax);
  }
  if (parseEOL())
    return true;

  auto &TS = static_cast<PostriscTargetStreamer &>(
      *getParser().getStreamer().getTargetStreamer());

  // Like GNU as, a register may be declared again only in the same way, and
  // its symbol may not be defined elsewhere. Only 64-bit code records the
  // declaration.
  if (1) {
    unsigned RegNo = MRI.getEncodingValue(Reg);
    switch (TS.getRegisterDeclKind(RegNo, Ignore, Name)) {
    case PostriscTargetStreamer::RegisterDeclKind::Conflict:
      return Error(RegLoc, "redefinition of global register");
    case PostriscTargetStreamer::RegisterDeclKind::New:
      if (!Name.empty() && getContext().lookupSymbol(Name))
        return Error(NameLoc, "register symbol '" + Name + "' already defined");
      TS.declareRegister(RegNo, Ignore, Name);
      break;
    case PostriscTargetStreamer::RegisterDeclKind::Same:
      break;
    }
  }

  if (Ignore)
    TS.emitPostriscRegisterIgnore(Reg);
  else if (Name.empty())
    TS.emitPostriscRegisterScratch(Reg);
  else
    TS.emitPostriscRegisterName(Reg, Name);
  return false;
}

ParseStatus PostriscAsmParser::parseDirective(AsmToken DirectiveID) {
  StringRef IDVal = DirectiveID.getString();

  if (IDVal == ".register")
    return parseDirectiveRegister();
  if (IDVal == ".proc") {
    // For compatibility, ignore this directive.
    // (It's supposed to be an "optimization" in the Sun assembler)
    Parser.eatToEndOfStatement();
    return ParseStatus::Success;
  }
  if (IDVal == ".seg") {
    std::string Name;
    if (Parser.parseEscapedString(Name) || Parser.parseEOL())
      return ParseStatus::Failure;

    MCSection *Section;
    uint32_t Subsection = 0;
    const MCObjectFileInfo *MCOFI = getContext().getObjectFileInfo();
    if (Name == "text") {
      Section = MCOFI->getTextSection();
    } else if (Name == "data" || Name == "data1") {
      Section = MCOFI->getDataSection();
      Subsection = Name == "data1" ? 1 : 0;
    } else if (Name == "bss") {
      Section = MCOFI->getBSSSection();
    } else {
      return Error(DirectiveID.getLoc(), "unknown segment type");
    }
    getStreamer().switchSection(Section, Subsection);
    return ParseStatus::Success;
  }

  // Let the MC layer to handle other directives.
  return ParseStatus::NoMatch;
}

ParseStatus PostriscAsmParser::parseCallTarget(OperandVector &Operands) {
  SMLoc S = Parser.getTok().getLoc();
  SMLoc E = SMLoc::getFromPointer(S.getPointer() - 1);

  switch (getLexer().getKind()) {
  default:
    return ParseStatus::NoMatch;
  case AsmToken::LParen:
  case AsmToken::Integer:
  case AsmToken::Identifier:
  case AsmToken::Dot:
    break;
  }

  const MCExpr *DestValue;
  if (getParser().parseExpression(DestValue))
    return ParseStatus::Failure;

  Operands.push_back(PostriscOperand::CreateImm(DestValue, S, E));
  return ParseStatus::Success;
}

ParseStatus PostriscAsmParser::parseOperand(OperandVector &Operands,
                                         StringRef Mnemonic) {

  ParseStatus Res = MatchOperandParserImpl(Operands, Mnemonic);

  // If there wasn't a custom match, try the generic matcher below. Otherwise,
  // there was a match, but an error occurred, in which case, just return that
  // the operand parsing failed.
  if (Res.isSuccess() || Res.isFailure())
    return Res;

  if (getLexer().is(AsmToken::LBrac)) {
    // Memory operand
    Operands.push_back(PostriscOperand::CreateToken("[",
                                                 Parser.getTok().getLoc()));
    Parser.Lex(); // Eat the [

    if (Mnemonic == "cas" || Mnemonic == "casx" || Mnemonic == "casa") {
      SMLoc S = Parser.getTok().getLoc();
      if (getLexer().getKind() != AsmToken::Percent)
        return ParseStatus::NoMatch;
      Parser.Lex(); // eat %

      unsigned RegKind;
      MCRegister Reg = matchRegisterName(Parser.getTok(), RegKind);
      if (!Reg)
        return Error(getLoc(), "expected register name");

      Parser.Lex(); // Eat the identifier token.
      SMLoc E = SMLoc::getFromPointer(Parser.getTok().getLoc().getPointer()-1);
      Operands.push_back(PostriscOperand::CreateReg(Reg, RegKind, S, E));
      Res = ParseStatus::Success;
    } else {
      return ParseStatus::Failure;
      //Res = parseMEMOperand(Operands);
    }

    if (!Res.isSuccess())
      return Res;

    if (!getLexer().is(AsmToken::RBrac))
      return Error(getLoc(), "expected ']'");

    Operands.push_back(PostriscOperand::CreateToken("]",
                                                 Parser.getTok().getLoc()));
    Parser.Lex(); // Eat the ]

    // Parse an optional address-space identifier after the address.
    if (getLexer().is(AsmToken::Integer)) {
      std::unique_ptr<PostriscOperand> Op;
      Res = parsePostriscAsmOperand(Op);
      if (!Res.isSuccess() || !Op)
        return ParseStatus::Failure;
      Operands.push_back(std::move(Op));
    }
    return ParseStatus::Success;
  }

  std::unique_ptr<PostriscOperand> Op;

  Res = parsePostriscAsmOperand(Op);
  if (!Res.isSuccess())
    return Res;

  // Push the parsed operand into the list of operands
  Operands.push_back(std::move(Op));

  return ParseStatus::Success;
}

ParseStatus PostriscAsmParser::parseAddressSpaceArg(OperandVector &Operands) {
  if (getLexer().isNot(AsmToken::Identifier))
    return TokError(
        "operand must be a valid address space mnemonic");

  StringRef Str = getLexer().getTok().getIdentifier();
  const std::optional<llvm::postrisc::AddressSpace::Type> addressSpace = llvm::postrisc::AddressSpace::toEnum(Str);

  if (!addressSpace)
    return TokError("operand must be a valid address space mnemonic");

  Operands.push_back(PostriscOperand::createAddressSpaceArg(*addressSpace, getLoc()));
  Lex(); // Eat identifier token.
  return ParseStatus::Success;
}

ParseStatus PostriscAsmParser::parseRoundingModeArg(OperandVector &Operands) {
  if (getLexer().isNot(AsmToken::Identifier))
    return TokError(
        "operand must be a valid floating point rounding mode mnemonic");

  StringRef Str = getLexer().getTok().getIdentifier();
  const std::optional<llvm::postrisc::RoundingMode::Type> roundingMode = llvm::postrisc::RoundingMode::toEnum(Str);

  if (!roundingMode)
    return TokError("operand must be a valid floating point rounding mode mnemonic");

  Operands.push_back(PostriscOperand::createRoundingModeArg(*roundingMode, getLoc()));
  Lex(); // Eat identifier token.
  return ParseStatus::Success;
}

ParseStatus PostriscAsmParser::parseMemoryOrderingArg(OperandVector &Operands) {
  if (getLexer().isNot(AsmToken::Identifier))
    return TokError(
        "operand must be a valid memory ordering mnemonic");

  StringRef Str = getLexer().getTok().getIdentifier();
  const std::optional<llvm::postrisc::MemoryOrdering::Type> memoryOrdering = llvm::postrisc::MemoryOrdering::toEnum(Str);

  if (!memoryOrdering)
    return TokError("operand must be a valid memory ordering mnemonic");

  Operands.push_back(PostriscOperand::createMemoryOrderingArg(*memoryOrdering, getLoc()));
  Lex(); // Eat identifier token.
  return ParseStatus::Success;
}

std::unique_ptr<PostriscOperand> PostriscAsmParser::defaultAddressSpaceArgOp() const {
  return PostriscOperand::createAddressSpaceArg(llvm::postrisc::AddressSpace::el0,
                                    llvm::SMLoc());
}

std::unique_ptr<PostriscOperand> PostriscAsmParser::defaultRoundingModeArgOp() const {
  return PostriscOperand::createRoundingModeArg(llvm::postrisc::RoundingMode::RM_DYN,
                                    llvm::SMLoc());
}

std::unique_ptr<PostriscOperand> PostriscAsmParser::defaultMemoryOrderingArgOp() const {
  return PostriscOperand::createMemoryOrderingArg(llvm::postrisc::MemoryOrdering::RELAXED,
                                    llvm::SMLoc());
}

ParseStatus
PostriscAsmParser::parsePostriscAsmOperand(std::unique_ptr<PostriscOperand> &Op) {
  SMLoc S = Parser.getTok().getLoc();
  SMLoc E = SMLoc::getFromPointer(Parser.getTok().getLoc().getPointer() - 1);
  const MCExpr *EVal;

  Op = nullptr;
  switch (getLexer().getKind()) {
  default:
    return ParseStatus::NoMatch;

  case AsmToken::Percent: {
    Parser.Lex(); // Eat the '%'.
    unsigned RegKind;
    if (MCRegister Reg = matchRegisterName(Parser.getTok(), RegKind)) {
      Parser.Lex(); // Eat the identifier token.

      E = SMLoc::getFromPointer(Parser.getTok().getLoc().getPointer() - 1);
      Op = PostriscOperand::CreateReg(Reg, RegKind, S, E);
      return ParseStatus::Success;
    }
    ParseStatus Res = matchPostriscAsmModifiers(EVal, E);
    // Neither a register name nor a relocation specifier.
    if (Res.isNoMatch())
      return Error(getLoc(), "invalid register name");
    if (Res.isFailure())
      return Res;
    E = SMLoc::getFromPointer(Parser.getTok().getLoc().getPointer() - 1);
    Op = PostriscOperand::CreateImm(EVal, S, E);
    // LLVM_DEBUG(dbgs() << "parsePostriscAsmOperand: Op=" << (*Op.get()) << " EVal=" << (*EVal) << "\n");
    return ParseStatus::Success;
  }

  case AsmToken::Plus:
  case AsmToken::Minus:
  case AsmToken::Tilde:
  case AsmToken::Integer:
  case AsmToken::LParen:
  case AsmToken::Dot:
  case AsmToken::Identifier:
    if (getParser().parseExpression(EVal, E))
      return ParseStatus::Failure;

    Op = PostriscOperand::CreateImm(EVal, S, E);
    return ParseStatus::Success;
  }
}

ParseStatus PostriscAsmParser::parseExpression(int64_t &Val) {
  AsmToken Tok = getLexer().getTok();

  if (!isPossibleExpression(Tok))
    return ParseStatus::NoMatch;

  return getParser().parseAbsoluteExpression(Val);
}

MCRegister PostriscAsmParser::matchRegisterName(const AsmToken &Tok,
                                             unsigned &RegKind) {
  RegKind = PostriscOperand::rk_None;
  if (!Tok.is(AsmToken::Identifier))
    return Postrisc::NoRegister;

  StringRef Name = Tok.getString();
  // Register names are case-sensitive, as in GNU as.
  MCRegister Reg = MatchRegisterName(Name);
  if (!Reg) {
    Reg = MatchRegisterAltName(Name);
  }

  if (Reg) {
    // Some registers share a spelling (e.g. "f0" for F0/D0/Q0, "sp" for
    // O6/O6_O7). PositionOrder in PostriscRegisterInfo.td makes the generated
    // matcher return the canonical one.

    // See the note in PostriscRegisterInfo.td near ASRRegs register class.

    if (MRI.getRegClass(POSTRISC::GRRegClassID).contains(Reg)) {
      RegKind = PostriscOperand::rk_IntReg;
      return Reg;
    }
  }

  // If we still have no match, try custom parsing.
  // Not all registers and their spellings are modeled in td files.

  return Postrisc::NoRegister;
}

// Determine if an expression contains a reference to the symbol
// "_GLOBAL_OFFSET_TABLE_".
static bool hasGOTReference(const MCExpr *Expr) {
  switch (Expr->getKind()) {
  case MCExpr::Target:
    if (const MCSpecifierExpr *SE = dyn_cast<MCSpecifierExpr>(Expr))
      return hasGOTReference(SE->getSubExpr());
    break;

  case MCExpr::Constant:
    break;

  case MCExpr::Binary: {
    const MCBinaryExpr *BE = cast<MCBinaryExpr>(Expr);
    return hasGOTReference(BE->getLHS()) || hasGOTReference(BE->getRHS());
  }

  case MCExpr::SymbolRef: {
    const MCSymbolRefExpr &SymRef = *cast<MCSymbolRefExpr>(Expr);
    return (SymRef.getSymbol().getName() == "_GLOBAL_OFFSET_TABLE_");
  }

  case MCExpr::Unary:
    return hasGOTReference(cast<MCUnaryExpr>(Expr)->getSubExpr());

  case MCExpr::Specifier:
    llvm_unreachable("unused by this backend");
  }
  return false;
}

const MCSpecifierExpr *
PostriscAsmParser::adjustPICRelocation(Postrisc::Specifier RelType,
                                    const MCExpr *subExpr) {
  return MCSpecifierExpr::create(subExpr, RelType, getContext());
}

ParseStatus PostriscAsmParser::matchPostriscAsmModifiers(const MCExpr *&EVal,
                                                   SMLoc &EndLoc) {
  // A relocation specifier is an identifier followed by '('.
  AsmToken Tok = Parser.getTok();
  if (!Tok.is(AsmToken::Identifier) ||
      !getLexer().peekTok().is(AsmToken::LParen))
    return ParseStatus::NoMatch;

  StringRef name = Tok.getString();

  Postrisc::Specifier VK = Postrisc::parseSpecifier(name);
  switch (VK) {
  case Postrisc::S_NONE:
    return Error(getLoc(), "invalid relocation specifier");

  case Postrisc::S_TLS_GD_CALL:
    // These are special-cased at tablegen level and are only valid as the
    // trailing relocation operand, see parseTailRelocSym.
    return Error(getLoc(), "unexpected relocation specifier");

  default:
    LLVM_DEBUG(dbgs() << "matchPostriscAsmModifiers:Specifier=" << (int)VK << "\n");
    break;
  }

  // The location of the '%'.
  // SMLoc Loc = SMLoc::getFromPointer(Tok.getLoc().getPointer() - 1);
  Parser.Lex(); // Eat the identifier.
  Parser.Lex(); // Eat the LParen token.
  const MCExpr *subExpr;
  if (Parser.parseParenExpression(subExpr, EndLoc))
    return ParseStatus::Failure;

  // LLVM_DEBUG(dbgs() << "matchPostriscAsmModifiers=" << (*subExpr) << "\n");
  EVal = adjustPICRelocation(VK, subExpr);
  return ParseStatus::Success;
}

bool PostriscAsmParser::parseExprWithSpecifier(const MCExpr *&Res, SMLoc &E) {
  SMLoc Loc = getLoc();
  if (getLexer().getKind() != AsmToken::Identifier)
    return TokError("expected '%' relocation specifier");
  auto Spec = Postrisc::parseDataSpecifier(Parser.getTok().getIdentifier());
  if (!Spec)
    return TokError("invalid relocation specifier");

  Parser.Lex();
  if (parseToken(AsmToken::LParen, "expected '('"))
    return true;

  const MCExpr *SubExpr;
  if (Parser.parseParenExpression(SubExpr, E))
    return true;
  Res = MCSpecifierExpr::create(SubExpr, Spec, getContext(), Loc);
  return false;
}

bool PostriscAsmParser::parseDataExpr(const MCExpr *&Res) {
  SMLoc EndLoc;
  if (parseOptionalToken(AsmToken::Percent))
    return parseExprWithSpecifier(Res, EndLoc);
  return Parser.parseExpression(Res);
}

bool PostriscAsmParser::isPossibleExpression(const AsmToken &Token) {
  switch (Token.getKind()) {
  case AsmToken::LParen:
  case AsmToken::Integer:
  case AsmToken::Identifier:
  case AsmToken::Plus:
  case AsmToken::Minus:
  case AsmToken::Tilde:
    return true;
  default:
    return false;
  }
}

extern "C" LLVM_ABI LLVM_EXTERNAL_VISIBILITY void
LLVMInitializePostriscAsmParser() {
  RegisterMCAsmParser<PostriscAsmParser> A(getThePostriscTarget());
}
