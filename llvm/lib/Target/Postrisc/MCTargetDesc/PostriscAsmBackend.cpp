//===-- PostriscAsmBackend.cpp - Postrisc Assembler Backend ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "MCTargetDesc/PostriscFixupKinds.h"
#include "MCTargetDesc/PostriscMCAsmInfo.h"
#include "MCTargetDesc/PostriscMCTargetDesc.h"
#include "Postrisc.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/MC/MCAsmBackend.h"
#include "llvm/MC/MCContext.h"
#include "llvm/MC/MCELFObjectWriter.h"
#include "llvm/MC/MCExpr.h"
#include "llvm/MC/MCObjectWriter.h"
#include "llvm/MC/MCSubtargetInfo.h"
#include "llvm/MC/MCValue.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/Postrisc/PostriscBundle.h"

using namespace llvm;

#define DEBUG_TYPE "postrisc-asmbackend"

#define SINGLE_CASES(NAME)               \
  case ELF::R_POSTRISC_A_##NAME:         \
  case ELF::R_POSTRISC_B_##NAME:         \
  case ELF::R_POSTRISC_C_##NAME:         \

#define DOUBLE_CASES(NAME)               \
  case ELF::R_POSTRISC_A_##NAME##_EXT:   \
  case ELF::R_POSTRISC_B_##NAME##_EXT:   \

#define ALL_CASES(NAME) SINGLE_CASES(NAME) DOUBLE_CASES(NAME)


/// Return the number of bits in the word displacement of a branch fixup, or 0
/// for any other fixup.
static unsigned getBranchDispBits(MCFixupKind Kind) {
  switch (Kind) {
  SINGLE_CASES(JUMP) return llvm::postrisc::InstructionFieldSize::CallDisp;
  DOUBLE_CASES(JUMP) return llvm::postrisc::LongInstructionFieldSize::CallDisp;
  SINGLE_CASES(BRANCH) return llvm::postrisc::InstructionFieldSize::BranchDisp;
  DOUBLE_CASES(BRANCH) return llvm::postrisc::LongInstructionFieldSize::BranchDisp;
  default:
    return 0;
  }
}

static unsigned getPcrelDataDispBits(MCFixupKind Kind) {
  switch (Kind) {
  SINGLE_CASES(PCREL_FWD) return llvm::postrisc::InstructionFieldSize::ForwardDisp;
  DOUBLE_CASES(PCREL_FWD) return llvm::postrisc::LongInstructionFieldSize::ForwardDisp;
  default:
    return 0;
  }
}

/// getFixupKindNumBytes - The number of bytes the fixup may change.
static unsigned getFixupKindNumBytes(unsigned Kind) {
    switch (Kind) {
  default:
    return 4;
  case FK_Data_1:
    return 1;
  case FK_Data_2:
    return 2;
  case FK_Data_8:
    return 8;
  }
}

namespace {
class PostriscAsmBackend : public MCAsmBackend {
protected:
  bool Is64Bit;

public:
  PostriscAsmBackend(const MCSubtargetInfo &STI)
      : MCAsmBackend(llvm::endianness::little),
        Is64Bit(true) {}

  MCFixupKindInfo getFixupKindInfo(MCFixupKind Kind) const override;
  void applyFixup(const MCFragment &, const MCFixup &, const MCValue &Target,
                  uint8_t *Data, uint64_t Value, bool IsResolved) override;

    void relaxInstruction(MCInst &Inst,
                          const MCSubtargetInfo &STI) const override {
      // FIXME.
      llvm_unreachable("relaxInstruction() unimplemented");
    }

  bool writeNopData(raw_ostream &OS, uint64_t Count,
                    const MCSubtargetInfo *STI) const override {
    if (Count == 0)
      return true;
    // Cannot emit NOP with size not multiple of bundle.
    return false;

    llvm_unreachable("writeNopData() unimplemented");
    if (Count % 16 != 0)
      return false;

    uint64_t NumNops = Count / 4;
    for (uint64_t i = 0; i != NumNops; ++i)
      support::endian::write<uint32_t>(OS, 0x01000000, Endian);

    return true;
  }
};

class ELFPostriscAsmBackend : public PostriscAsmBackend {
  Triple::OSType OSType;

public:
  ELFPostriscAsmBackend(const MCSubtargetInfo &STI, Triple::OSType OSType)
      : PostriscAsmBackend(STI), OSType(OSType) {
    constexpr EnumStringDef<uint16_t> RelocKindDefs[] = {
#define ELF_RELOC(X, Y) {{#X}, Y},
#include "llvm/BinaryFormat/ELFRelocs/Postrisc.def"
#undef ELF_RELOC
        {{"BFD_RELOC_NONE"}, ELF::R_POSTRISC_NONE},
        {{"BFD_RELOC_8"}, ELF::R_POSTRISC_8},
        {{"BFD_RELOC_16"}, ELF::R_POSTRISC_16},
        {{"BFD_RELOC_32"}, ELF::R_POSTRISC_32},
        {{"BFD_RELOC_64"}, ELF::R_POSTRISC_64},
    };
    static constexpr auto RelocKinds = BUILD_ENUM_STRINGS(RelocKindDefs);
    TargetRelocKinds = RelocKinds;
  }

  std::unique_ptr<MCObjectTargetWriter>
  createObjectTargetWriter() const override {
    uint8_t OSABI = MCELFObjectTargetWriter::getOSABI(OSType);
    return createPostriscELFObjectWriter(Is64Bit, OSABI);
  }
};
} // end anonymous namespace

MCFixupKindInfo PostriscAsmBackend::getFixupKindInfo(MCFixupKind Kind) const {
  // clang-format off
  const static MCFixupKindInfo InfosBE[Postrisc::NumTargetFixupKinds] = {
      // name                    offset bits flags
      {"fixup_postrisc_dummy",       0,     0,  0},
};
  const static MCFixupKindInfo InfosLE[Postrisc::NumTargetFixupKinds] = {
      // name                    offset bits flags
      {"fixup_postrisc_dummy",       0,     0,  0},
  };
  // clang-format on

  if (!mc::isRelocation(Kind)) {
    if (Kind < FirstTargetFixupKind)
      return MCAsmBackend::getFixupKindInfo(Kind);
    assert(unsigned(Kind - FirstTargetFixupKind) < Postrisc::NumTargetFixupKinds &&
           "Invalid kind!");
    if (Endian == llvm::endianness::little)
      return InfosLE[Kind - FirstTargetFixupKind];

    return InfosBE[Kind - FirstTargetFixupKind];
  }

  MCFixupKindInfo Info{};
  switch (uint16_t(Kind)) {

#define KIND_INFO_ALL_CASES(NAME, OFFSET, LENGTH)                                                                         \
  case ELF::R_POSTRISC_A_ ## NAME        :  Info = { "fixup_A_" #NAME       , 0*42+OFFSET, LENGTH, 0 }; break;  \
  case ELF::R_POSTRISC_B_ ## NAME        :  Info = { "fixup_B_" #NAME       , 1*42+OFFSET, LENGTH, 0 }; break;  \
  case ELF::R_POSTRISC_C_ ## NAME        :  Info = { "fixup_C_" #NAME       , 2*42+OFFSET, LENGTH, 0 }; break;  \
  case ELF::R_POSTRISC_A_ ## NAME ## _EXT:  Info = { "fixup_A_" #NAME "_EXT", 0*42+OFFSET, LENGTH, 0 }; break;  \
  case ELF::R_POSTRISC_B_ ## NAME ## _EXT:  Info = { "fixup_B_" #NAME "_EXT", 1*42+OFFSET, LENGTH, 0 }; break;  \

  KIND_INFO_ALL_CASES(JUMP,               0, 28)
  KIND_INFO_ALL_CASES(BRANCH,             0, 17)
  KIND_INFO_ALL_CASES(PCREL_FWD,          0, 28)
  KIND_INFO_ALL_CASES(PCREL_FWD_GOT,      0, 28)
  KIND_INFO_ALL_CASES(PCREL_FWD_PLT,      0, 28)
  KIND_INFO_ALL_CASES(LD_IMM,             0, 28)
  KIND_INFO_ALL_CASES(OFFSET,             0, 28)
  KIND_INFO_ALL_CASES(TLS_GD_GOT_OFFSET,  0, 28)
  KIND_INFO_ALL_CASES(TLS_GD_CALL,        0, 28)
  KIND_INFO_ALL_CASES(TLS_LD_GOT_OFFSET,  0, 28)
  KIND_INFO_ALL_CASES(TLS_LD_CALL,        0, 28)
  KIND_INFO_ALL_CASES(TLS_LD_OFFSET,      0, 28)
  KIND_INFO_ALL_CASES(TLS_IE_OFFSET,      0, 28)
  KIND_INFO_ALL_CASES(TLS_LE_OFFSET,      0, 28)
  }
#undef KIND_INFO_ALL_CASES
  assert(Endian == llvm::endianness::little && "little endian only!");
  return Info;
}

static void
FixupData(uint8_t *Data, uint64_t Value, unsigned NumBytes, bool littleEndian)
{
  LLVM_DEBUG(dbgs() << "FixupData: NumBytes=" << NumBytes << "\n");
  for (unsigned i = 0; i != NumBytes; ++i) {
    unsigned Idx = littleEndian ? i : (NumBytes - 1) - i;
    Data[Idx] |= uint8_t((Value >> (i * 8)) & 0xff);
  }
}

void PostriscAsmBackend::applyFixup(const MCFragment &F, const MCFixup &Fixup,
                                 const MCValue &Target, uint8_t *Data,
                                 uint64_t Value, bool IsResolved) {
  maybeAddReloc(F, Fixup, Target, Value, IsResolved);
  if (!IsResolved)
    return;

  // A data relocation specifier asks for a relocation. Like GNU as, reject
  // one whose operand folds to a constant instead of writing the constant.
  switch (Target.getSpecifier()) {
  case ELF::R_POSTRISC_DISP8:
  case ELF::R_POSTRISC_DISP16:
  case ELF::R_POSTRISC_DISP32:
  case ELF::R_POSTRISC_DISP64:
  case ELF::R_POSTRISC_PLT32:
  case ELF::R_POSTRISC_PLT64:
  case ELF::R_POSTRISC_TLS_DTPOFF32:
  case ELF::R_POSTRISC_TLS_DTPOFF64:
    getContext().reportError(
        Fixup.getLoc(), "%" + Postrisc::getSpecifierName(Target.getSpecifier()) +
                            " cannot be applied to a constant");
    return;
  default:
    break;
  }

  // A branch displacement resolved here leaves no relocation for the linker
  // to check, so reject one that does not fit instead of truncating it.
  if (unsigned Bits = getBranchDispBits(Fixup.getKind())) {
    int64_t Disp = Value;
    if (Disp % sizeof(postrisc::CBundle) != 0) {
      getContext().reportError(Fixup.getLoc(),
                               "branch target is not 16-byte aligned");
      return;
    }
    Disp /= int64_t(sizeof(postrisc::CBundle));
    if (!isIntN(Bits, Disp)) {
      LLVM_DEBUG(dbgs() << "branch target out of range:"
             << " bits=" << Bits
             << " disp=" << Disp
             << " kind=" << Fixup.getKind()
             << " specifier=" << Target.getSpecifier() << "\n");
      getContext().reportError(Fixup.getLoc(), "branch target out of range");
      return;
    }
  }

  if (unsigned Bits = getPcrelDataDispBits(Fixup.getKind())) {
    if (!isUIntN(Bits, Value)) {
      getContext().reportError(Fixup.getLoc(), "pcrel data target out of range");
      return;
    }
  }

  const MCFixupKind Kind = Fixup.getKind();

  LLVM_DEBUG(dbgs()
         << "applyFixup: Kind=" << Kind
         << " " << getFixupKindInfo(Kind).Name
         << " Value=" << (int64_t)Value << "\n");

  postrisc::CBundle *bundle = reinterpret_cast<postrisc::CBundle*>(Data);

  switch (Kind) {
  default:
    LLVM_DEBUG(dbgs() << "Unknown fixup kind: " << Fixup.getKind() << "\n");
    llvm_unreachable("Unknown fixup kind!");
  case FK_Data_1: FixupData(Data, Value, 1, Endian == llvm::endianness::little);  break;
  case FK_Data_2: FixupData(Data, Value, 2, Endian == llvm::endianness::little);  break;
  case FK_Data_4: FixupData(Data, Value, 4, Endian == llvm::endianness::little);  break;
  case FK_Data_8: FixupData(Data, Value, 8, Endian == llvm::endianness::little);  break;

  ALL_CASES(JUMP)      bundle->FixupBranch< int64_t>(Value, Kind, llvm::postrisc::InstructionFieldType::Call);        break;
  ALL_CASES(BRANCH)    bundle->FixupBranch< int64_t>(Value, Kind, llvm::postrisc::InstructionFieldType::Branch);      break;
  ALL_CASES(PCREL_FWD) bundle->FixupOffset<uint64_t>(Value, Kind, llvm::postrisc::InstructionFieldType::ForwardData); break;

  ALL_CASES(TLS_GD_GOT_OFFSET)
  ALL_CASES(TLS_LD_GOT_OFFSET)
  ALL_CASES(TLS_LD_OFFSET)
  ALL_CASES(TLS_IE_OFFSET)
  ALL_CASES(TLS_LE_OFFSET)
    assert(Value == 0 && "Postrisc TLS relocs expect zero Value");
    break;

  ALL_CASES(TLS_GD_CALL)
  ALL_CASES(TLS_LD_CALL)
    llvm_unreachable("Unsupported fixup kind!");
    break;
  }
}

MCAsmBackend *llvm::createPostriscAsmBackend(const Target &T,
                                          const MCSubtargetInfo &STI,
                                          const MCRegisterInfo &MRI,
                                          const MCTargetOptions &Options) {
  return new ELFPostriscAsmBackend(STI, STI.getTargetTriple().getOS());
}
