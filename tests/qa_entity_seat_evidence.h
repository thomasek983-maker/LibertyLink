// SPDX-License-Identifier: GPL-3.0-only
// Explicit QA fixture opt-in; production sources never define the macro.
#pragma once
#ifndef LLMP_QA_ENTITY_EVIDENCE
#define LLMP_QA_ENTITY_EVIDENCE 1
#endif
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
namespace llmp_qa=llmp_native::qa;
