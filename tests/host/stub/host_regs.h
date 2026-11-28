/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
/* conn.c on the host: the register accessors become functions this test defines. */
#pragma once
#define blecore_rd real_blecore_rd
#define blecore_wr real_blecore_wr
#include "../../../components/blecore/blecore_regs.h"
#undef blecore_rd
#undef blecore_wr
uint32_t blecore_rd(uint32_t off);
void blecore_wr(uint32_t off, uint32_t v);
