/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
#include <stdio.h>

#include "openble.h"
#include "regprobe.h"

void app_main(void)
{
    printf("openble: app_main\n");

    openble_init();
    regprobe_run();

    printf("openble: idle\n");
}
