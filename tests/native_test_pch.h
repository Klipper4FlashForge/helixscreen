// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the native clang build precompiles for test sources (mk/pch.mk): the app's
// set, plus Catch2. The rules of include/native_pch.h apply here too.

#pragma once

#include "native_pch.h"

#include "catch_amalgamated.hpp"
