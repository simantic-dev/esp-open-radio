/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright 2026 The esp-open-radio contributors */
#include <stdio.h>

#include "regprobe.h"

void app_main(void)
{
    printf("regprobe: app_main\n");

    regprobe_run();

    printf("regprobe: idle\n");
}
