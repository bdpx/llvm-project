//===---------------- PostriscAddressSpace.h --*- C++ -*------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_SUPPORT_POSTRISC_ADDRESS_SPACE_H
#define LLVM_SUPPORT_POSTRISC_ADDRESS_SPACE_H

#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSwitch.h"

namespace llvm {
namespace postrisc {
namespace AddressSpace {

#define GET_AddressSpace_DECL
#include "PostriscGenSearchableTables.inc"
#undef GET_AddressSpace_DECL

using Type = AddressSpace;

inline static StringRef toString(Type value) {
  switch (value) {
  case el0: return "el0";
  case el1: return "el1";
  case el2: return "el2";
  case el3: return "el3";
  case elp: return "elp";
  }
  llvm_unreachable("Unknown address space");
  return "!invalid_asi";
}

inline static std::optional<Type> toEnum(StringRef Str) {
  return StringSwitch<std::optional<Type>>(Str)
      .Case("el0", el0)
      .Case("el1", el1)
      .Case("el2", el2)
      .Case("el3", el3)
      .Case("elp", elp)
      .Default(std::nullopt);
}

inline static bool isValid(unsigned value) {
  switch (value) {
  case el0:
  case el1:
  case el2:
  case el3:
  case elp:
    return true;
  }
  return false;
}

}}} // end namespace llvm::postrisc::AddressSpace

#endif
