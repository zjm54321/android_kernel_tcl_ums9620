// SPDX-License-Identifier: GPL-2.0-only
/*
 * Spreadtrum T508N one-wire GPIO backlight
 * Copyright (C) 2020 Unisoc Inc.
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/gpio/consumer.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/property.h>
#include <linux/slab.h>

#define SPRD_1WIRE_LEVELS		16
#define SPRD_1WIRE_BRIGHTNESS_STEP	16

struct sprd_gpio_1wire_bl {
	struct gpio_desc *gpio;
	struct mutex lock;
	int old_level;
};

static int sprd_gpio_1wire_bl_update_status(struct backlight_device *bd)
{
	struct sprd_gpio_1wire_bl *bl = bl_get_data(bd);
	int brightness = backlight_get_brightness(bd);
	int level = brightness ? (SPRD_1WIRE_LEVELS + 1 -
		DIV_ROUND_UP(brightness, SPRD_1WIRE_BRIGHTNESS_STEP)) : 0;
	unsigned long flags;
	int pulses;

	mutex_lock(&bl->lock);

	if (!level) {
		gpiod_set_value(bl->gpio, 0);
		bl->old_level = 0;
		goto out;
	}

	if (bl->old_level < 0) {
		/* U-Boot left the backlight on at step 13. */
		bl->old_level = 13;
		goto out;
	}

	if (!bl->old_level) {
		msleep(50);
		pulses = level;
	} else {
		pulses = (level + SPRD_1WIRE_LEVELS - bl->old_level) %
			 SPRD_1WIRE_LEVELS;
	}

	if (pulses) {
		local_irq_save(flags);
		while (pulses--) {
			udelay(100);
			gpiod_set_value(bl->gpio, 0);
			udelay(100);
			gpiod_set_value(bl->gpio, 1);
		}
		local_irq_restore(flags);
	}
	bl->old_level = level;

out:
	mutex_unlock(&bl->lock);
	return 0;
}

static const struct backlight_ops sprd_gpio_1wire_bl_ops = {
	.options = BL_CORE_SUSPENDRESUME,
	.update_status = sprd_gpio_1wire_bl_update_status,
};

static int sprd_gpio_1wire_bl_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct backlight_properties props = {
		.type = BACKLIGHT_RAW,
		.scale = BACKLIGHT_SCALE_LINEAR,
		.power = FB_BLANK_UNBLANK,
	};
	struct sprd_gpio_1wire_bl *bl;
	struct backlight_device *bd;
	u32 max_brightness, default_brightness;

	if (device_property_read_u32(dev, "max-brightness", &max_brightness))
		max_brightness = 255;
	if (device_property_read_u32(dev, "default-brightness-level",
				     &default_brightness))
		default_brightness = 128;
	if (!max_brightness ||
	    max_brightness > SPRD_1WIRE_LEVELS * SPRD_1WIRE_BRIGHTNESS_STEP)
		return dev_err_probe(dev, -EINVAL, "invalid max-brightness\n");

	props.max_brightness = max_brightness;
	props.brightness = min(default_brightness, max_brightness);

	bl = devm_kzalloc(dev, sizeof(*bl), GFP_KERNEL);
	if (!bl)
		return -ENOMEM;

	mutex_init(&bl->lock);
	bl->old_level = -1;

	bl->gpio = devm_gpiod_get(dev, NULL, GPIOD_OUT_HIGH);
	if (IS_ERR(bl->gpio))
		return dev_err_probe(dev, PTR_ERR(bl->gpio),
				     "failed to get backlight GPIO\n");
	if (gpiod_cansleep(bl->gpio))
		return dev_err_probe(dev, -EINVAL,
				     "backlight GPIO must not sleep\n");

	bd = devm_backlight_device_register(dev, "sprd_backlight", dev, bl,
					    &sprd_gpio_1wire_bl_ops, &props);
	if (IS_ERR(bd))
		return dev_err_probe(dev, PTR_ERR(bd),
				     "failed to register backlight\n");

	return backlight_update_status(bd);
}

static const struct of_device_id sprd_gpio_1wire_bl_of_match[] = {
	{ .compatible = "sprd,gpio-1wire-backlight" },
	{ }
};
MODULE_DEVICE_TABLE(of, sprd_gpio_1wire_bl_of_match);

static struct platform_driver sprd_gpio_1wire_bl_driver = {
	.probe = sprd_gpio_1wire_bl_probe,
	.driver = {
		.name = "sprd-gpio-1wire-backlight",
		.of_match_table = sprd_gpio_1wire_bl_of_match,
	},
};
module_platform_driver(sprd_gpio_1wire_bl_driver);

MODULE_DESCRIPTION("Spreadtrum T508N one-wire GPIO backlight driver");
MODULE_LICENSE("GPL");
