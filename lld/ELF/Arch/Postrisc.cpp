//===- Postrisc.cpp --------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "RelocScan.h"
#include "Symbols.h"
#include "SyntheticSections.h"
#include "Target.h"
#include "lld/Common/ErrorHandler.h"
#include "llvm/BinaryFormat/ELF.h"
#include "llvm/Support/ELFAttributes.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/Postrisc/PostriscBundle.h"

#define DEBUG_TYPE "postrisc-elf-linker"

using namespace llvm;
using namespace llvm::object;
using namespace llvm::support::endian;
using namespace llvm::ELF;
using namespace lld;
using namespace lld::elf;

#define RELOC_ALL_CASES(NAME)       \
  case R_POSTRISC_A_##NAME:         \
  case R_POSTRISC_B_##NAME:         \
  case R_POSTRISC_C_##NAME:         \
  case R_POSTRISC_A_##NAME##_EXT:   \
  case R_POSTRISC_B_##NAME##_EXT:   \

namespace {
class Postrisc final : public TargetInfo {
public:
  Postrisc(Ctx& ctx);
  uint32_t calcEFlags() const override;
  RelExpr getRelExpr(RelType type, const Symbol &s,
                     const uint8_t *loc) const override;
  RelType getDynRel(RelType type) const override;
  int64_t getImplicitAddend(const uint8_t *buf, RelType type) const override;
  void writeGotHeader(uint8_t *buf) const override;
  void writePlt(uint8_t *buf, const Symbol &sym,
                uint64_t pltEntryAddr) const override;
  void scanSectionImpl(InputSection &sec, ArrayRef<Elf_Rela> rels,
                       unsigned shard) override;
  void relocate(uint8_t *loc, const Relocation &rel,
                uint64_t val) const override;
};

// debug mutex for ordering dbgs output
std::mutex dbgsMutex;

} // namespace

Postrisc::Postrisc(Ctx &ctx) : TargetInfo(ctx) {
  copyRel = R_POSTRISC_COPY;
  gotRel = R_POSTRISC_GLOB_DAT;
  pltRel = R_POSTRISC_JMP_SLOT;
  relativeRel = R_POSTRISC_RELATIVE;
  symbolicRel = R_POSTRISC_64;
  pltEntrySize = 32;
  pltHeaderSize = 4 * pltEntrySize;
  usesGotPlt = false;

  defaultCommonPageSize = 16 * 1024;
  defaultMaxPageSize = 64 * 1024;
  defaultImageBase = 0x2000000; // 32MiB
}

RelExpr Postrisc::getRelExpr(RelType type, const Symbol &s,
                            const uint8_t *loc) const {
  switch (type) {
  case R_POSTRISC_NONE:
    return R_NONE;

  case R_POSTRISC_8:
  case R_POSTRISC_16:
  case R_POSTRISC_32:
  case R_POSTRISC_64:
    return R_ABS;

  case R_POSTRISC_DISP8:
  case R_POSTRISC_DISP16:
  case R_POSTRISC_DISP32:
  case R_POSTRISC_DISP64:
    return R_PLT_PC;

  // FIXME: add some
    return R_GOT_OFF;

  RELOC_ALL_CASES(TLS_GD_GOT_OFFSET)
  RELOC_ALL_CASES(TLS_GD_CALL)
  RELOC_ALL_CASES(TLS_LD_GOT_OFFSET)
  RELOC_ALL_CASES(TLS_LD_CALL)
  RELOC_ALL_CASES(TLS_LD_OFFSET)
  RELOC_ALL_CASES(TLS_IE_OFFSET)
  RELOC_ALL_CASES(TLS_LE_OFFSET)

  case R_POSTRISC_COPY:
  case R_POSTRISC_GLOB_DAT:
  case R_POSTRISC_JMP_SLOT:
  case R_POSTRISC_RELATIVE:
  case R_POSTRISC_PLT64:
    return R_TPREL;

  //case R_POSTRISC_GOTDATA_OP:
  //  return R_GOT_OFF;

  RELOC_ALL_CASES(JUMP)
  RELOC_ALL_CASES(BRANCH)
  RELOC_ALL_CASES(PCREL_FWD)
  RELOC_ALL_CASES(PCREL_FWD_GOT)
  RELOC_ALL_CASES(PCREL_FWD_PLT)
    return R_PC;
  default:
    Err(ctx) << getErrorLoc(ctx, loc) << "unknown relocation (" << type.v
             << ") against symbol " << &s;
    return R_NONE;
  }
}

RelType Postrisc::getDynRel(RelType type) const {
  if (type == R_POSTRISC_64
      // FIXME: add other dynamic (abs) relocations
      // || type == R_X86_64_PC64 || type == R_X86_64_SIZE32 || type == R_X86_64_SIZE64
    )
    return type;
  return R_POSTRISC_NONE;
}

uint32_t Postrisc::calcEFlags() const {
  // If there are only binary input files (from -b binary), use a
  // value of 0 for the ELF header flags.
  if (ctx.objectFiles.empty())
    return 0;

  uint32_t target = ctx.objectFiles.front()->eflags;
  for (InputFile *f : ctx.objectFiles) {
    uint32_t eflags = f->eflags;
    if (eflags & EF_POSTRISC_PIC)
      target |= EF_POSTRISC_PIC;

    if ((eflags & EF_POSTRISC_ARCH) != (target & EF_POSTRISC_ARCH))
      ErrAlways(ctx) << f << ": cannot link object files with different arch";
  }

  return target;
}

int64_t Postrisc::getImplicitAddend(const uint8_t *buf, RelType type) const {
  switch (type) {
  case R_POSTRISC_32:
  //case R_POSTRISC_TLS_DTPMOD32:
  //case R_POSTRISC_TLS_DTPREL32:
  //case R_POSTRISC_TLS_TPREL32:
    return SignExtend64<32>(read32le(buf));
  case R_POSTRISC_64:
  //case R_POSTRISC_TLS_DTPMOD64:
  //case R_POSTRISC_TLS_DTPREL64:
  //case R_POSTRISC_TLS_TPREL64:
    return read64le(buf);
  case R_POSTRISC_RELATIVE:
  //case R_POSTRISC_IRELATIVE:
    return ctx.arg.is64 ? read64le(buf) : read32le(buf);
  case R_POSTRISC_NONE:
  //case R_POSTRISC_JUMP_SLOT:
    // These relocations are defined as not having an implicit addend.
    return 0;
  default:
    InternalErr(ctx, buf) << "cannot read addend for relocation " << type;
    return 0;
  }
}

void Postrisc::scanSectionImpl(InputSection &sec, ArrayRef<Elf_Rela> rels,
                              unsigned shard) {
  RelocScan rs(ctx, &sec, shard);
  sec.relocations.reserve(rels.size());
  for (auto it = rels.begin(); it != rels.end(); ++it) {
    const Elf_Rela &rel = *it;
    uint32_t symIdx = rel.getSymbol(false);
    Symbol &sym = sec.file->getSymbol(symIdx);
    uint64_t offset = rel.r_offset;
    RelType type = rel.getType(false);
    if (sym.isUndefined() && symIdx != 0 &&
        rs.maybeReportUndefined(cast<Undefined>(sym), offset))
      continue;
    int64_t addend = rel.r_addend;
    RelExpr expr;
    switch (type) {
    case R_POSTRISC_NONE:
      continue;

    // Absolute relocations:
    case R_POSTRISC_8:
    case R_POSTRISC_16:
    case R_POSTRISC_32:
    case R_POSTRISC_64:
      expr = R_ABS;
      break;

    RELOC_ALL_CASES(JUMP)
    RELOC_ALL_CASES(BRANCH)
    RELOC_ALL_CASES(PCREL_FWD)
      rs.processR_PC(type, offset, addend, sym);
      continue;

    // PLT-generating relocations. R_POSTRISC_WDISP30 is only used by call.
    RELOC_ALL_CASES(PCREL_FWD_PLT)
      rs.processR_PLT_PC(type, offset, addend, sym);
      continue;

    // PC-relative relocations:
    case R_POSTRISC_DISP8:
    case R_POSTRISC_DISP16:
    case R_POSTRISC_DISP32:
    case R_POSTRISC_DISP64:
      rs.processR_PC(type, offset, addend, sym);
      continue;

    // GOT relocations:
    case R_POSTRISC_GOTOFF:
      expr = R_GOT_OFF;
      break;

    // Optimize the GOT load to an add of the symbol's GOT-relative address if
    // applicable. Exclude absolute symbol, which can be arbitrarily far. %l7
    // points at .got, which must be retained.
    RELOC_ALL_CASES(TLS_GD_GOT_OFFSET)
      if (sym.isPreemptible || isAbsolute(sym)) {
        expr = R_GOT_OFF;
      } else {
        ctx.in.got->hasGotOffRel.store(true, std::memory_order_relaxed);
        expr = R_GOTREL;
      }
      break;

    // TLS LE relocations:
    RELOC_ALL_CASES(TLS_LE_OFFSET)
      if (rs.checkTlsLe(offset, sym, type))
        continue;
      expr = R_TPREL;
      break;

    // TLS IE relocations. In an executable, a non-preemptible symbol is
    // optimized to Local Exec: the add becomes an xor and the load becomes a
    // register move.
    RELOC_ALL_CASES(TLS_IE_OFFSET)
      rs.handleTlsIe(R_GOT_OFF, type, offset, addend, sym);
      continue;
    RELOC_ALL_CASES(TLS_LD_OFFSET)
      if (!ctx.arg.shared && !sym.isPreemptible)
        sec.addReloc({R_TPREL, type, offset, addend, &sym});
      continue;

    default:
      Err(ctx) << getErrorLoc(ctx, sec.content().data() + offset)
               << "unknown relocation (" << type.v << ") against symbol "
               << &sym;
      continue;
    }
    rs.process(expr, type, offset, sym, addend);
  }
}

void Postrisc::relocate(uint8_t *loc, const Relocation &rel,
                       uint64_t val) const {
  postrisc::CBundle *bundle = reinterpret_cast<postrisc::CBundle*>(loc);
  std::lock_guard<std::mutex> lock(dbgsMutex);

  int64_t sval = (int64_t)val;

  int const Kind = rel.type;
  switch (Kind) {
  case R_POSTRISC_NONE:
    dbgs() << "reloc: NONE\n";
    break;
  case R_POSTRISC_COPY:
    dbgs() << "reloc: COPY\n";
    break;
  case R_POSTRISC_JMP_SLOT:
    dbgs() << "reloc: JMP_SLOT\n";
    break;
  case R_POSTRISC_RELATIVE:
    LLVM_DEBUG(dbgs() << "reloc: RELATIVE\n");
    break;
  case R_POSTRISC_DISP8:
    dbgs() << "reloc: DISP8\n";
    break;
  case R_POSTRISC_DISP16:
    dbgs() << "reloc: DISP16\n";
    break;
  case R_POSTRISC_GLOB_DAT:
    dbgs() << "reloc: GLOB_DAT\n";
    break;
  case R_POSTRISC_PLT64:
    dbgs() << "reloc: PLT64\n";
    break;

  case R_POSTRISC_8:
  case R_POSTRISC_16:
  case R_POSTRISC_32:
    dbgs() << "reloc: 8/16/32\n";
    // V-word32
    checkUInt(ctx, loc, val, 32, rel);
    write32le(loc, val);
    break;

  case R_POSTRISC_R_DISP32:
  case R_POSTRISC_DISP32:
    LLVM_DEBUG(dbgs() << "reloc: (R_)(DISP)32\n");
    // V-disp32
    checkInt(ctx, loc, val, 32, rel);
    write32le(loc, val);
    break;

  case R_POSTRISC_64:
  case R_POSTRISC_DISP64:
    LLVM_DEBUG(dbgs() << "reloc: (DISP)64 " << format_hex(val,8) << "\n");
    // V-xword64
    write64le(loc, val);
    break;

  RELOC_ALL_CASES(JUMP)
    LLVM_DEBUG(dbgs() << "reloc: JUMP (" << Kind << "): " << sval << " offset=" << rel.offset << " addend=" << rel.addend << "\n");
    checkAlignment(ctx, loc, val, sizeof(postrisc::CBundle), rel);
    if (!bundle->FixupBranch<int64_t>(val, Kind, llvm::postrisc::InstructionFieldType::Call)) {
      Err(ctx) << "bundle relocation failed (call)";
    }
    break;
  RELOC_ALL_CASES(BRANCH)
    LLVM_DEBUG(dbgs() << "reloc: BRANCH: " << sval << "\n");
    checkAlignment(ctx, loc, val, sizeof(postrisc::CBundle), rel);
    if (!bundle->FixupBranch<int64_t>(val, Kind, llvm::postrisc::InstructionFieldType::Branch)) {
      Err(ctx) << "bundle relocation failed (branch)";
    }
    break;
  RELOC_ALL_CASES(PCREL_FWD)
    LLVM_DEBUG(dbgs() << "reloc: PCREL_FWD (" << Kind << "): " << sval << " offset=" << rel.offset << " addend=" << rel.addend << "\n");
    if (!bundle->FixupOffset<uint64_t>(val, Kind, llvm::postrisc::InstructionFieldType::ForwardData)) {
      Err(ctx) << "bundle relocation failed (forward-data)";
    }
    break;
  RELOC_ALL_CASES(PCREL_FWD_GOT)
    dbgs() << "reloc: PCREL_FWD_GOT: " << sval << "\n";
    break;
  RELOC_ALL_CASES(PCREL_FWD_PLT)
    dbgs() << "reloc: PCREL_FWD_PLT: " << sval << "\n";
    break;
  RELOC_ALL_CASES(LD_IMM)
    dbgs() << "reloc: LDI: " << sval << "\n";
    break;
  RELOC_ALL_CASES(OFFSET)
    dbgs() << "reloc: OFFSET: " << sval << "\n";
    break;

  /******************************************************************************
  * TLS
  ******************************************************************************/
  RELOC_ALL_CASES(TLS_GD_GOT_OFFSET)
    dbgs() << "reloc: TLS_GD_GOT_OFFSET: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_GD_CALL)
    dbgs() << "reloc: TLS_GD_CALL: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_LD_GOT_OFFSET)
    dbgs() << "reloc: TLS_LD_GOT_OFFSET: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_LD_CALL)
    dbgs() << "reloc: TLS_LD_CALL: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_LD_OFFSET)
    dbgs() << "reloc: TLS_LD_OFFSET: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_IE_OFFSET)
    dbgs() << "reloc: TLS_IE_OFFSET: " << sval << "\n";
    break;
  RELOC_ALL_CASES(TLS_LE_OFFSET)
    dbgs() << "reloc: TLS_LE_OFFSET: " << sval << "\n";
    break;

  default:
    dbgs() << "relocate: Kind=" << Kind << " val=" << sval << "\n";
    llvm_unreachable("unknown relocation");
  }
}

void Postrisc::writeGotHeader(uint8_t *buf) const {
  // _GLOBAL_OFFSET_TABLE_[0] = _DYNAMIC
  write64le(buf, ctx.in.dynamic->getVA());
}

void Postrisc::writePlt(uint8_t *buf, const Symbol& sym,
                       uint64_t pltEntryAddr) const {
  const uint8_t pltData[] = {
      0x03, 0x00, 0x00, 0x00, // sethi   (. - .PLT0), %g1
      0x30, 0x68, 0x00, 0x00, // ba,a    %xcc, .PLT1
      0x01, 0x00, 0x00, 0x00, // nop
      0x01, 0x00, 0x00, 0x00, // nop
      0x01, 0x00, 0x00, 0x00, // nop
      0x01, 0x00, 0x00, 0x00, // nop
      0x01, 0x00, 0x00, 0x00, // nop
      0x01, 0x00, 0x00, 0x00  // nop
  };
  memcpy(buf, pltData, sizeof(pltData));

  dbgs() << "writePlt:"
         << " pltEntryAddr=" << pltEntryAddr
         << " sym=" << sym.getName() << "\n";

  uint64_t off = pltEntryAddr - ctx.in.plt->getVA();
  // FIXME:
  //relocateNoSym(buf, R_POSTRISC_WDISP_HI20, off);
  //relocateNoSym(buf + 4, R_POSTRISC_WDISP27, -(off + 4 - pltEntrySize));
}

void elf::setPostriscTargetInfo(Ctx &ctx) { ctx.target.reset(new Postrisc(ctx)); }
