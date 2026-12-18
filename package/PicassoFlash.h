// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void picasso_flash_start(void);
int picasso_flash_set(uint32_t mode, uint32_t total_ma, uint32_t duration_ms);
bool picasso_flash_status(uint32_t *mode, uint32_t *current_ma, uint32_t *overheated);
void picasso_flash_shutdown(void);

#ifdef __cplusplus
}
#endif
