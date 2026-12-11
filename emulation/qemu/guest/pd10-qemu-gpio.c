// SPDX-License-Identifier: GPL-2.0-only
/* Lab-only software GPIO provider. These are stored output levels, not the
 * MT6575 GPIO bank, PMIC, physical power rails or MT6620 reset circuitry. */
#include <linux/bitops.h>
#include <linux/gpio/driver.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

struct pd10_lab_gpio {
    struct gpio_chip chip;
    unsigned long values, inputs;
};

static int pd10_lab_gpio_get(struct gpio_chip *chip, unsigned int line)
{
    struct pd10_lab_gpio *gpio = gpiochip_get_data(chip);
    return test_bit(line, &gpio->values);
}

static void pd10_lab_gpio_set(struct gpio_chip *chip, unsigned int line, int value)
{
    struct pd10_lab_gpio *gpio = gpiochip_get_data(chip);
    assign_bit(line, &gpio->values, !!value);
}

static int pd10_lab_gpio_direction(struct gpio_chip *chip, unsigned int line)
{
    struct pd10_lab_gpio *gpio = gpiochip_get_data(chip);
    return test_bit(line, &gpio->inputs);
}

static int pd10_lab_gpio_input(struct gpio_chip *chip, unsigned int line)
{
    struct pd10_lab_gpio *gpio = gpiochip_get_data(chip);
    set_bit(line, &gpio->inputs);
    return 0;
}

static int pd10_lab_gpio_output(struct gpio_chip *chip, unsigned int line, int value)
{
    struct pd10_lab_gpio *gpio = gpiochip_get_data(chip);
    pd10_lab_gpio_set(chip, line, value);
    clear_bit(line, &gpio->inputs);
    return 0;
}

static int pd10_lab_gpio_probe(struct platform_device *pdev)
{
    struct pd10_lab_gpio *gpio;
    if (!of_machine_is_compatible("yecon,pd10-qemu-lab"))
        return -ENODEV;
    gpio = devm_kzalloc(&pdev->dev, sizeof(*gpio), GFP_KERNEL);
    if (!gpio)
        return -ENOMEM;
    gpio->inputs = 7;
    gpio->chip.label = "pd10-qemu-software-radio-lines";
    gpio->chip.parent = &pdev->dev;
    gpio->chip.owner = THIS_MODULE;
    gpio->chip.base = -1;
    gpio->chip.ngpio = 3;
    gpio->chip.of_node = pdev->dev.of_node;
    gpio->chip.of_gpio_n_cells = 2;
    gpio->chip.get = pd10_lab_gpio_get;
    gpio->chip.set = pd10_lab_gpio_set;
    gpio->chip.get_direction = pd10_lab_gpio_direction;
    gpio->chip.direction_input = pd10_lab_gpio_input;
    gpio->chip.direction_output = pd10_lab_gpio_output;
    dev_info(&pdev->dev, "software GPIO levels only; no physical radio power validation\n");
    return devm_gpiochip_add_data(&pdev->dev, &gpio->chip, gpio);
}

static const struct of_device_id pd10_lab_gpio_ids[] = {
    { .compatible = "yecon,pd10-qemu-radio-lines" }, { }
};
static struct platform_driver pd10_lab_gpio_driver = {
    .probe = pd10_lab_gpio_probe,
    .driver = { .name = "pd10-qemu-radio-lines", .of_match_table = pd10_lab_gpio_ids },
};
module_platform_driver(pd10_lab_gpio_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("PD10 QEMU laboratory software GPIO provider, not MT6575 hardware");
