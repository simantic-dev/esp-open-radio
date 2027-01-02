/* SPDX-License-Identifier: MIT */
/* FE CTRL +0x30. Only report bit transitions, never contents. */
static unsigned complete[2], any[2], every[2], edges[2];

static void sample_activity(int ready)
{
    unsigned last = REG(0x600a0830), mask = 0, count = 0;
    for (int n = 0; n < 512; n++) {
        unsigned v = REG(0x600a0830);
        mask |= v ^ last;
        count += v != last;
        last = v;
    }
    if (ready && MAC(0x10c)) return;
    any[ready] |= mask;
    every[ready] = complete[ready] ? every[ready] & mask : mask;
    edges[ready] += count;
    complete[ready]++;
}

static void report_activity(void)
{
    for (int i = 0; i < 2; i++) {
        printf("move %d %u %08x %08x %u\n", i, complete[i], any[i], every[i], edges[i]);
        complete[i] = any[i] = edges[i] = 0;
    }
}
