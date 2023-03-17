//===-------------- PostriscSpecialRegisters.h --*- C++ -*-----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_SUPPORT_POSTRISC_SPECIAL_REGISTERS_H
#define LLVM_SUPPORT_POSTRISC_SPECIAL_REGISTERS_H

#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSwitch.h"

namespace llvm {
namespace postrisc {
namespace SpecialRegister {

struct spr_reg {
  unsigned value;
  unsigned mnem;
};

#define GET_SpecialRegister_DECL
#define GET_SpecialRegisterTable_DECL
#define GET_SpecialRegisterTable_IMPL
#include "PostriscGenSearchableTables.inc"
#define GET_SpecialRegister_DECL
#undef GET_SpecialRegisterTable_DECL
#undef GET_SpecialRegisterTable_IMPL

using Type = SpecialRegister;

template <typename VisitorFn>
void visitAllSpecialRegisters(VisitorFn &&Fn) {
  for (const auto &Entry : SpecialRegisterTable) {
    Fn(static_cast<Type>(Entry.value), SpecialRegisterTableStringsStorage + Entry.mnem);
  }
}

/*
inline static const char *toString(Type RndMode) {
  switch (RndMode) {
#define X(NAME) case spr_reg_ ## NAME:   return #NAME;
DEFINE_POSTRISC_SPECIAL_REGISTERS_TABLE(X)
#undef X
  }
  return nullptr;
}

inline static std::optional<Type> toEnum(StringRef Str) {
  return StringSwitch<std::optional<Type>>(Str)
#define X(NAME) .Case(#NAME, spr_reg_ ## NAME)
DEFINE_POSTRISC_SPECIAL_REGISTERS_TABLE(X)
#undef X
   .Default(std::nullopt);
}

inline static bool isValid(unsigned number) {
  return toString(static_cast<Type>(number)) != nullptr;
}
*/

}}}  // end namespace llvm::postrisc::SpecialRegister

#endif
