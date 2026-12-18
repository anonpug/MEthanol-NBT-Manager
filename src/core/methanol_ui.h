/* SPDX-License-Identifier: MIT */
#ifndef METHANOL_UI_H
#define METHANOL_UI_H
#include "methanol_state.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Text IDs shared with native layout; bounded, ASCII, no heap allocations. */
enum { ME_UI_ETHANOL, ME_UI_REMAINING, ME_UI_TARGET, ME_UI_PUMPS, ME_UI_CAPACITY, ME_UI_FLEX, ME_UI_GAS, ME_UI_TOTAL, ME_UI_STATUS, ME_UI_SOURCE, ME_UI_COUNT };
typedef struct { char label[ME_UI_COUNT][96]; unsigned gauge, preset; } me_ui;
void me_render(const me_state *state,uint64_t now,me_ui *ui);
#ifdef __cplusplus
}
#endif
#endif
