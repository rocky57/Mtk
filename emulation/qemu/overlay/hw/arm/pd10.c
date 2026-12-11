/*
 * Experimental FreeLander PD10 / MT6575 Linux laboratory machine.
 *
 * This implements the observed Linux address map, not the MediaTek boot ROM,
 * preloader, PMIC, radio, display, or a complete SoC.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "qemu/module.h"
#include "qemu/units.h"
#include "hw/boards.h"
#include "hw/arm/boot.h"
#include "hw/cpu/a9mpcore.h"
#include "hw/irq.h"
#include "hw/qdev-properties.h"
#include "hw/qdev-properties-system.h"
#include "hw/sysbus.h"
#include "system/address-spaces.h"
#include "system/block-backend.h"
#include "system/system.h"
#include "target/arm/cpu-qom.h"

#define TYPE_PD10_MACHINE MACHINE_TYPE_NAME("mt6575-pd10")
OBJECT_DECLARE_SIMPLE_TYPE(PD10MachineState, PD10_MACHINE)

#define PD10_RAM_BASE       0x01600000
#define PD10_RAM_SIZE       (480 * MiB)
#define PD10_PRIVATE_BASE   0xc000a000
#define PD10_SPI_COUNT      128
#define PD10_GIC_IRQ_COUNT  (32 + PD10_SPI_COUNT)

struct PD10MachineState {
    MachineState parent_obj;
    struct arm_boot_info bootinfo;
};

static DeviceState *pd10_child(MachineState *ms, const char *name,
                               const char *type)
{
    DeviceState *dev = qdev_new(type);

    object_property_add_child(OBJECT(ms), name, OBJECT(dev));
    return dev;
}

static void pd10_msdc(MachineState *ms, DeviceState *sysirq, const char *name,
                      bool emmc, bool sdio,
                      hwaddr addr, unsigned int spi)
{
    DeviceState *dev = pd10_child(ms, name, "pd10-msdc");
    BlockBackend *blk = sdio ? NULL : blk_by_name(name);

    qdev_prop_set_bit(dev, "emmc", emmc);
    qdev_prop_set_bit(dev, "sdio", sdio);
    if (blk) {
        qdev_prop_set_drive(dev, "drive", blk);
    }
    sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(dev), 0, addr);
    /* Device IRQs are normalized active-high; MTK peripheral pins are low. */
    sysbus_connect_irq(SYS_BUS_DEVICE(dev), 0,
                       qemu_irq_invert(qdev_get_gpio_in(sysirq, spi)));
}

static void pd10_init(MachineState *ms)
{
    PD10MachineState *s = PD10_MACHINE(ms);
    Object *cpuobj;
    ARMCPU *cpu;
    DeviceState *priv, *sysirq, *gpt, *uart, *l2;
    unsigned int i;

    if (ms->ram_size != PD10_RAM_SIZE || ms->smp.cpus != 1) {
        error_report("mt6575-pd10 requires one CPU and exactly 480 MiB RAM");
        exit(EXIT_FAILURE);
    }
    if (ms->kernel_filename && !ms->dtb) {
        error_report("mt6575-pd10 Linux boot requires an explicit lab -dtb");
        exit(EXIT_FAILURE);
    }

    memory_region_add_subregion(get_system_memory(), PD10_RAM_BASE, ms->ram);

    cpuobj = object_new(ms->cpu_type);
    object_property_add_child(OBJECT(ms), "cpu0", cpuobj);
    /* No firmware or secure-monitor emulation is provided by this machine. */
    object_property_set_bool(cpuobj, "has_el3", false, &error_fatal);
    object_property_set_int(cpuobj, "reset-cbar", PD10_PRIVATE_BASE,
                            &error_fatal);
    qdev_realize(DEVICE(cpuobj), NULL, &error_fatal);
    cpu = ARM_CPU(cpuobj);
    object_unref(cpuobj);

    priv = pd10_child(ms, "a9-peripherals", TYPE_A9MPCORE_PRIV);
    qdev_prop_set_uint32(priv, "num-cpu", 1);
    qdev_prop_set_uint32(priv, "num-irq", PD10_GIC_IRQ_COUNT);
    sysbus_realize_and_unref(SYS_BUS_DEVICE(priv), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(priv), 0, PD10_PRIVATE_BASE);
    sysbus_connect_irq(SYS_BUS_DEVICE(priv), 0,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_IRQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(priv), 1,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_FIQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(priv), 2,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_VIRQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(priv), 3,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_VFIQ));

    sysirq = pd10_child(ms, "sysirq", "pd10-sysirq");
    sysbus_realize_and_unref(SYS_BUS_DEVICE(sysirq), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(sysirq), 0, 0xc0009050);
    for (i = 0; i < PD10_SPI_COUNT; i++) {
        qdev_connect_gpio_out(sysirq, i, qdev_get_gpio_in(priv, i));
    }

    gpt = pd10_child(ms, "gpt", "pd10-gpt");
    sysbus_realize_and_unref(SYS_BUS_DEVICE(gpt), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(gpt), 0, 0xc1002000);
    sysbus_connect_irq(SYS_BUS_DEVICE(gpt), 0,
                       qemu_irq_invert(qdev_get_gpio_in(sysirq, 57)));

    uart = pd10_child(ms, "uart", "pd10-uart");
    qdev_prop_set_chr(uart, "chardev", serial_hd(0));
    sysbus_realize_and_unref(SYS_BUS_DEVICE(uart), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(uart), 0, 0xc100c000);
    sysbus_connect_irq(SYS_BUS_DEVICE(uart), 0,
                       qemu_irq_invert(qdev_get_gpio_in(sysirq, 54)));

    l2 = pd10_child(ms, "l2", "l2x0");
    sysbus_realize_and_unref(SYS_BUS_DEVICE(l2), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(l2), 0, 0xc000e000);

    /* Non-FPGA MT6575 vendor mt6575_irq.h: MSDC0=47, MSDC1=44,
     * MSDC3=45 (SPI numbers, excluding the 32 private GIC signals).
     * MSDC3 address/name follows the production PD10 DT. */
    pd10_msdc(ms, sysirq, "emmc", true, false, 0xc1220000, 47);
    pd10_msdc(ms, sysirq, "sd", false, false, 0xc1230000, 44);
    pd10_msdc(ms, sysirq, "wifi", false, true, 0xc1240000, 45);

    s->bootinfo.ram_size = ms->ram_size;
    s->bootinfo.loader_start = PD10_RAM_BASE;
    s->bootinfo.board_id = -1;
    s->bootinfo.gic_cpu_if_addr = PD10_PRIVATE_BASE + 0x100;
    s->bootinfo.secure_boot = false;
    arm_load_kernel(cpu, ms, &s->bootinfo);
}

static void pd10_machine_class_init(ObjectClass *oc, const void *data)
{
    static const char * const cpu_types[] = {
        ARM_CPU_TYPE_NAME("cortex-a9"), NULL,
    };
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->desc = "Experimental MT6575 PD10 Linux laboratory (partial SoC)";
    mc->init = pd10_init;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-a9");
    mc->valid_cpu_types = cpu_types;
    mc->min_cpus = 1;
    mc->max_cpus = 1;
    mc->default_cpus = 1;
    mc->default_ram_size = PD10_RAM_SIZE;
    mc->default_ram_id = "pd10.ram";
    mc->block_default_type = IF_NONE;
    mc->no_parallel = true;
    mc->no_floppy = true;
    mc->no_cdrom = true;
    mc->default_display = "none";
    mc->ignore_memory_transaction_failures = false;
}

static const TypeInfo pd10_machine_type = {
    .name = TYPE_PD10_MACHINE,
    .parent = TYPE_MACHINE,
    .instance_size = sizeof(PD10MachineState),
    .class_init = pd10_machine_class_init,
};

static void pd10_machine_register(void)
{
    type_register_static(&pd10_machine_type);
}
type_init(pd10_machine_register)
