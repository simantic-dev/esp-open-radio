/* SPDX-License-Identifier: MIT */
/* Copyright 2026 The esp-open-radio contributors */
#include <stdio.h>

#include "regprobe.h"

void app_main(void)
{
    printf("regprobe: app_main\n");

    regprobe_run();

    printf("regprobe: idle\n");
}
