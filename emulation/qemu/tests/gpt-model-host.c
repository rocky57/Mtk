/* Exercises the actual model C; QEMU glue only is adapted by stubs/gpt. */
#include "../overlay/hw/arm/pd10-gpt.c"
#include "../overlay/hw/arm/pd10-sysirq.c"

static void start(PD10GPTState *s)
{
    memset(s, 0, sizeof(*s));
    test_now = 0;
    pd10_gpt_init((Object *)s);
    pd10_gpt_reset((DeviceState *)s);
}
static void stop(PD10GPTState *s)
{
    pd10_gpt_finalize((Object *)s);
    free(s->irq);
}
static uint32_t rd(PD10GPTState *s, unsigned off)
{
    return pd10_gpt_read(s, off, 4);
}
static void wr(PD10GPTState *s, unsigned off, uint32_t v)
{
    pd10_gpt_write(s, off, v, 4);
}
static void count_and_read_phase(void)
{
    PD10GPTState s;
    start(&s);
    wr(&s, 0x24, 0);
    wr(&s, 0x20, 0x33);
    assert(rd(&s, 0x20) == 0x31); /* CLEAR is self-clearing */
    test_step(1000000);
    assert(rd(&s, 0x28) == 13000);
    for (unsigned i = 0; i < 10000; i++) {
        test_step(1);
        assert(rd(&s, 0x28) == muldiv64(test_now, 13000000, 1000000000));
    }
    stop(&s);
    puts("PASS GPT2 13MHz and sub-tick read phase");
}
static void stop_resume_clear_and_readonly(void)
{
    PD10GPTState s;
    uint32_t before;
    int64_t epoch;
    start(&s);
    wr(&s, 0x20, 0x33);
    test_step(1000000);
    wr(&s, 0x20, 0x30);
    before = rd(&s, 0x28);
    test_step(5000000);
    assert(rd(&s, 0x28) == before);
    wr(&s, 0x20, 0x31);
    test_step(1000000);
    assert(rd(&s, 0x28) == before + 13000);
    epoch = s.channel[1].epoch_ns;
    test_step(13);
    wr(&s, 0x28, 0xffffffff); /* counter is read-only */
    assert(s.channel[1].epoch_ns == epoch);
    wr(&s, 0x20, 0x33);
    assert(rd(&s, 0x28) == 0);
    stop(&s);
    puts("PASS GPT stop/resume/clear and ignored counter writes");
}
static void wrap_32_bits(void)
{
    PD10GPTState s;
    const uint64_t ns = ((1ULL << 32) * 1000000000ULL) / 13000000 + 1000;
    start(&s);
    wr(&s, 0x20, 0x33);
    test_step(ns);
    assert(rd(&s, 0x28) ==
           (uint32_t)muldiv64(test_now, 13000000, 1000000000));
    assert(rd(&s, 0x28) < 20);
    assert(rd(&s, 4) == 0);
    stop(&s);
    puts("PASS GPT2 32-bit wrap and no free-run IRQ");
}
static void oneshot_boundary_and_mask(void)
{
    PD10GPTState s;
    start(&s);
    wr(&s, 0x14, 0);
    wr(&s, 0x1c, 13000);
    wr(&s, 0x00, 1);
    wr(&s, 0x10, 1);
    test_step(999999);
    assert(rd(&s, 0x18) == 12999);
    assert(rd(&s, 4) == 0 && s.irq->level == 0);
    test_step(1);
    assert(rd(&s, 4) == 1 && s.irq->level == 1);
    assert(rd(&s, 0x18) == 13000 && !(rd(&s, 0x10) & 1));
    wr(&s, 0x00, 0);
    assert(rd(&s, 4) == 1 && s.irq->level == 0);
    wr(&s, 0x00, 1);
    assert(s.irq->level == 1);
    wr(&s, 0x08, 1);
    assert(rd(&s, 4) == 0 && s.irq->level == 0);
    test_step(1000000);
    assert(rd(&s, 4) == 0 && rd(&s, 0x18) == 13000);
    stop(&s);
    puts("PASS GPT1 one-shot exact boundary, mask, unmask, W1C and stop");
}
static void repeat_and_w1c_isolation(void)
{
    PD10GPTState s;
    start(&s);
    wr(&s, 0x1c, 13000);
    wr(&s, 0x2c, 26000);
    wr(&s, 0x10, 0x13);
    wr(&s, 0x20, 0x03);
    test_step(2000000);
    assert(rd(&s, 4) == 3 && s.irq->level == 0);
    wr(&s, 0, 3);
    assert(s.irq->level == 1);
    wr(&s, 8, 1);
    assert(rd(&s, 4) == 2 && s.irq->level == 1);
    wr(&s, 8, 2);
    assert(rd(&s, 4) == 0 && s.irq->level == 0);
    test_step(1000000);
    assert(rd(&s, 4) == 1 && s.irq->level == 1);
    assert(rd(&s, 0x18) == 0);
    stop(&s);
    puts("PASS GPT periodic delivery and independent channel W1C");
}
static void source_and_divider(void)
{
    PD10GPTState s;
    start(&s);
    wr(&s, 0x24, 1);
    wr(&s, 0x20, 0x33);
    test_step(1000000000);
    assert(rd(&s, 0x28) == 6500000);
    wr(&s, 0x24, 0x10);
    wr(&s, 0x20, 0x33);
    test_step(1000000000);
    assert(rd(&s, 0x28) == 32768);
    wr(&s, 0x24, 0x11);
    wr(&s, 0x20, 0x33);
    test_step(1000000000);
    assert(rd(&s, 0x28) == 16384);
    stop(&s);
    puts("PASS GPT SYS13M/RTC32K and DIV1/DIV2");
}
static void late_callback_no_drift(void)
{
    PD10GPTState s;
    QEMUTimer *t;
    start(&s);
    wr(&s, 0x1c, 13000);
    wr(&s, 0x10, 0x13);
    t = s.channel[0].timer;
    assert(t->deadline == 1000000);
    test_now = 17500000; /* scheduler-delayed delivery, not 17 duplicate IRQs */
    t->pending = false;
    t->callback(t->opaque);
    assert(rd(&s, 4) == 1);
    assert(rd(&s, 0x18) == 6500);
    assert(t->pending && t->deadline == 18000000);
    wr(&s, 8, 1);
    test_step(500000);
    assert(rd(&s, 4) == 1 && rd(&s, 0x18) == 0);
    stop(&s);
    puts("PASS GPT late delivery preserves periodic counter phase");
}
static void invalid_clock_and_reset(void)
{
    PD10GPTState s;
    int64_t epoch, deadline;
    start(&s);
    wr(&s, 0x1c, 13000);
    wr(&s, 0x10, 0x13);
    epoch = s.channel[0].epoch_ns;
    deadline = s.channel[0].timer->deadline;
    test_step(13);
    wr(&s, 0x14, 7); /* unsupported prescaler must not mutate time */
    assert(rd(&s, 0x14) == 0);
    assert(s.channel[0].epoch_ns == epoch);
    assert(s.channel[0].timer->deadline == deadline);
    pd10_gpt_reset((DeviceState *)&s);
    assert(rd(&s, 0) == 0 && rd(&s, 4) == 0);
    assert(rd(&s, 0x10) == 0 && rd(&s, 0x18) == 0);
    assert(!s.channel[0].timer->pending && !s.channel[1].timer->pending);
    assert(s.irq->level == 0);
    stop(&s);
    puts("PASS GPT unsupported clock leaves state intact and reset cancels IRQs");
}
static void sysirq_polarity(void)
{
    PD10SysirqState s = {0};
    pd10_sysirq_init((Object *)&s);
    pd10_sysirq_reset((DeviceState *)&s);
    pd10_sysirq_set_pin(&s, 57, 1);
    assert(s.out[57]->level == 1);
    pd10_sysirq_write(&s, 4, 1U << 25, 4);
    assert(s.out[57]->level == 0);
    assert(pd10_sysirq_read(&s, 4, 4) == (1U << 25));
    pd10_sysirq_set_pin(&s, 57, 0);
    assert(s.out[57]->level == 1);
    assert(s.out[56]->level == 0);
    pd10_sysirq_set_pin(&s, 127, 1);
    pd10_sysirq_write(&s, 12, 1U << 31, 4);
    assert(s.out[127]->level == 0 && s.out[57]->level == 1);
    pd10_sysirq_reset((DeviceState *)&s);
    assert(s.out[127]->level == 1 && s.out[57]->level == 0);
    for (unsigned i = 0; i < 128; i++) {
        free(s.out[i]);
    }
    puts("PASS SYSIRQ low/high polarity, word boundaries and reset pin retention");
}
int main(void)
{
    count_and_read_phase();
    stop_resume_clear_and_readonly();
    wrap_32_bits();
    oneshot_boundary_and_mask();
    repeat_and_w1c_isolation();
    source_and_divider();
    late_callback_no_drift();
    invalid_clock_and_reset();
    sysirq_polarity();
    puts("PASS: real GPT/SYSIRQ C with host QEMU-plumbing adapter (not QEMU boot)");
    return 0;
}
