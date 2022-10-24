//===- PostriscBaseInfo.h - Top level definitions for Postrisc MC *- C++ -===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file contains small standalone enum definitions for the Postrisc target
// useful for the compiler back-end and the MC libraries.
// WARNING: enumeration should be synced with emulator!
//
//===----------------------------------------------------------------------===//
#ifndef LLVM_LIB_TARGET_POSTRISC_MCTARGETDESC_POSTRISCBASEINFO_H
#define LLVM_LIB_TARGET_POSTRISC_MCTARGETDESC_POSTRISCBASEINFO_H

#include "MCTargetDesc/PostriscMCTargetDesc.h"
#include "llvm/ADT/APFloat.h"
#include "llvm/ADT/APInt.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/MC/MCInstrDesc.h"
// support classes
#include "llvm/Support/Postrisc/PostriscBundle.h"
#include "llvm/Support/Postrisc/PostriscAddressSpace.h"
#include "llvm/Support/Postrisc/PostriscMemoryOrdering.h"
//#include "llvm/Support/Postrisc/PostriscSpecialRegister.h"
#include "llvm/Support/Postrisc/PostriscRoundingMode.h"
#include "llvm/Support/Postrisc/PostriscFloatClassifyMask.h"

namespace llvm {

namespace PostriscOp {

enum OperandType : unsigned {
  OPERAND_FIRST_POSTRISC = MCOI::OPERAND_FIRST_TARGET,
  OPERAND_ROUNDING_MODE = OPERAND_FIRST_POSTRISC,
  OPERAND_ADDRESS_SPACE,
  OPERAND_MEMORY_ORDERING,
};
} // namespace PostriscOp

// PostriscII - this namespace holds all of the target specific flags that instruction info tracks.
namespace PostriscII {
  enum {
    POSTRISC_IS_LONG               = 0x01,
    POSTRISC_IS_POST_INC           = 0x02,
    POSTRISC_IS_PRE_INC            = 0x04,
    POSTRISC_IS_INDEXED_MEM_ACCESS = 0x08,
    POSTRISC_IS_BASE_MEM_ACCESS    = 0x10,
  };

  inline bool isLong             (uint64_t TSFlags) { return (TSFlags & POSTRISC_IS_LONG) != 0; }
  inline bool isPostIncrement    (uint64_t TSFlags) { return (TSFlags & POSTRISC_IS_POST_INC) != 0; }
  inline bool isPreIncrement     (uint64_t TSFlags) { return (TSFlags & POSTRISC_IS_PRE_INC) != 0; }
  inline bool isIndexedMemAccess (uint64_t TSFlags) { return (TSFlags & POSTRISC_IS_INDEXED_MEM_ACCESS) != 0;}
  inline bool isBaseMemAccess    (uint64_t TSFlags) { return (TSFlags & POSTRISC_IS_BASE_MEM_ACCESS) != 0; }
} // namespace PostriscII

} // namespace llvm

#endif
