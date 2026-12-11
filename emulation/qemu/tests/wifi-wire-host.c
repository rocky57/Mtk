/* SPDX-License-Identifier: GPL-2.0-only */
/* Pipe adapter for scenario checks against actual model C; NOT QEMU/qtest. */
#define PD10_SDIO_TEST_MAIN pd10_sdio_test_main
#include "sdio-model-host.c"

int main(int argc, char **argv)
{
    PD10MSDCState s;
    char line[256], op[32];
    long long address, value;
    if (argc != 3) return 2;
    wifi_open(&s, argv[1], !strcmp(argv[2], "on"));
    while (fgets(line, sizeof(line), stdin)) {
        if (!strcmp(line, "quit\n")) break;
        int fields = sscanf(line, "%31s %lli %lli", op, &address, &value);
        if (fields < 2) return 3;
        if (!strcmp(op, "clock_step")) {
            if (address < 0 || address > 10000000000LL) return 4;
            step(address); puts("OK 0");
        } else {
            if (address < 0xc1240000 || address >= 0xc1241000) return 5;
            if (!strcmp(op, "readl")) {
                printf("OK 0x%llx\n", (unsigned long long)pd10_msdc_read(&s, address - 0xc1240000, 4));
            } else if (fields == 3 && (!strcmp(op, "writel") || !strcmp(op, "writeb"))) {
                pd10_msdc_write(&s, address - 0xc1240000, value, !strcmp(op, "writel") ? 4 : 1);
                puts("OK");
            } else return 6;
        }
        fflush(stdout);
    }
    wifi_close(&s);
    return 0;
}
