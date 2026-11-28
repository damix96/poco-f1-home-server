/* Mobian platform bindings for the Beryllium EBBG touchscreen. */
#include <linux/pinctrl/consumer.h>
#include <linux/of_irq.h>
struct beryllium_ts {
	struct fts_ts_data fts;
	struct fts_ts_platform_data pdata;
	struct drm_panel_follower panel;
	struct gpio_desc *reset;
	struct regulator_bulk_data rails[2];
	bool identified;
	bool ready;
};

static int release_panel_rails(struct beryllium_ts *ts)
{
	int ret = regulator_disable(ts->rails[0].consumer);
	if (ret)
		return ret;
	ret = regulator_disable(ts->rails[1].consumer);
	if (ret)
		regulator_enable(ts->rails[0].consumer);
	return ret;
}

static int panel_on(struct drm_panel_follower *panel)
{
	struct beryllium_ts *ts = container_of(panel, struct beryllium_ts, panel);
	int ret;

	if (ts->ready)
		return 0;
	ret = regulator_enable(ts->rails[0].consumer);
	if (ret)
		return ret;
	ret = regulator_enable(ts->rails[1].consumer);
	if (ret) {
		regulator_disable(ts->rails[0].consumer);
		return ret;
	}
	ret = pinctrl_pm_select_default_state(&ts->fts.client->dev);
	if (ret)
		goto disable_rails;
	if (!ts->identified) {
		ret = gpiod_direction_output(ts->reset, 1);
		if (ret)
			goto disable_rails;
		msleep(20);
		gpiod_set_value_cansleep(ts->reset, 0);
		ret = fts_get_ic_information(&ts->fts);
		if (ret)
			goto disable_rails;
		ts->identified = true;
	} else {
		/* E10 is incell and its vendor DT has no reset-when-resume flag. */
		fts_release_all_finger();
		ret = fts_wait_tp_to_valid(ts->fts.client);
		if (ret)
			goto disable_rails;
		fts_ex_mode_recovery(ts->fts.client);
	}
	enable_irq(ts->fts.irq);
	ts->ready = true;
	dev_info(&ts->fts.client->dev, "FocalTech input ready, chip %04x\n",
		 (unsigned short)ts->fts.chipid);
	return 0;
disable_rails:
	release_panel_rails(ts);
	return dev_err_probe(&ts->fts.client->dev, ret, "FT8719 panel power-up failed\n");
}

static int panel_off(struct drm_panel_follower *panel)
{
	struct beryllium_ts *ts = container_of(panel, struct beryllium_ts, panel);
	int ret;

	if (ts->ready) {
		disable_irq(ts->fts.irq);
		fts_release_all_finger();
		/* E10 has focaltech,cutoff-power; sleep-register command is the other branch. */
		ret = release_panel_rails(ts);
		if (ret) {
			enable_irq(ts->fts.irq);
			return ret;
		}
		pinctrl_pm_select_sleep_state(&ts->fts.client->dev);
		ts->ready = false;
	}
	return 0;
}

static const struct drm_panel_follower_funcs panel_ops = {
	.panel_prepared = panel_on,
	.panel_unpreparing = panel_off,
};

static void release_input(void *data)
{
	struct fts_ts_data *fts = data;
	input_unregister_device(fts->input_dev);
	kfree(fts->events);
	kfree(fts->point_buf);
}

static void clear_vendor_instance(void *data)
{
	fts_data = NULL;
}

static int beryllium_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct beryllium_ts *ts;
	int ret;

	if (!of_machine_is_compatible("xiaomi,beryllium-ebbg") || fts_data)
		return -ENODEV;
	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->rails[0].supply = "iovcc";
	ts->rails[1].supply = "vcc";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ts->rails), ts->rails);
	if (ret)
		return ret;
	ts->reset = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ts->reset))
		return PTR_ERR(ts->reset);
	ts->pdata.max_touch_number = 10;
	ts->pdata.timeout_read_reg = 1000;
	if (device_property_read_u32(dev, "touchscreen-size-x", &ts->pdata.x_max) ||
	    device_property_read_u32(dev, "touchscreen-size-y", &ts->pdata.y_max))
		return -EINVAL;
	ts->fts.client = client;
	ts->fts.irq = client->irq;
	if (ts->fts.irq <= 0) {
		struct of_phandle_args spec;
		struct irq_domain *domain;
		ret = of_irq_parse_one(dev->of_node, 0, &spec);
		if (ret)
			return ret;
		domain = irq_find_host(spec.np);
		if (domain && spec.args_count == 2)
			ts->fts.irq = irq_find_mapping(domain, spec.args[0]);
		of_node_put(spec.np);
		if (ts->fts.irq <= 0)
			return -EPROBE_DEFER;
	}
	ts->fts.pdata = &ts->pdata;
	mutex_init(&ts->fts.report_mutex);
	spin_lock_init(&ts->fts.irq_lock);
	init_completion(&ts->fts.dev_pm_suspend_completion);
	i2c_set_clientdata(client, &ts->fts);
	fts_data = &ts->fts;
	ret = devm_add_action_or_reset(dev, clear_vendor_instance, NULL);
	if (ret)
		return ret;
	ret = fts_input_init(&ts->fts);
	if (ret)
		return ret;
	ret = devm_add_action_or_reset(dev, release_input, &ts->fts);
	if (ret)
		return ret;
	ret = devm_request_threaded_irq(dev, ts->fts.irq, NULL, fts_ts_interrupt,
		IRQF_TRIGGER_FALLING | IRQF_ONESHOT | IRQF_NO_AUTOEN, "fts_ts", &ts->fts);
	if (ret)
		return ret;
	ts->panel.funcs = &panel_ops;
	return devm_drm_panel_add_follower(dev, &ts->panel);
}

static int fts_pm_suspend(struct device *dev)
{
	struct fts_ts_data *ts_data = dev_get_drvdata(dev);
	int ret = 0;

	ts_data->dev_pm_suspend = true;

	if (ts_data->lpwg_mode) {
		ret = enable_irq_wake(ts_data->irq);
		if (ret) {
			FTS_INFO("enable_irq_wake(irq:%d) failed", ts_data->irq);
		}
	}

	reinit_completion(&ts_data->dev_pm_suspend_completion);

	return ret;
}

static int fts_pm_resume(struct device *dev)
{
	struct fts_ts_data *ts_data = dev_get_drvdata(dev);
	int ret = 0;

	ts_data->dev_pm_suspend = false;

	if (ts_data->lpwg_mode) {
		ret = disable_irq_wake(ts_data->irq);
		if (ret) {
			FTS_INFO("disable_irq_wake(irq:%d) failed", ts_data->irq);
		}
	}

	complete(&ts_data->dev_pm_suspend_completion);

	return 0;
}

static const struct dev_pm_ops fts_dev_pm_ops = {
	.suspend = fts_pm_suspend,
	.resume = fts_pm_resume,
};

static const struct of_device_id beryllium_match[] = {
	{ .compatible = "focaltech,ft8719" }, {}
};
MODULE_DEVICE_TABLE(of, beryllium_match);
static struct i2c_driver beryllium_driver = {
	.driver = { .name = "xiaomi_ft8719", .of_match_table = beryllium_match, .pm = &fts_dev_pm_ops },
	.probe = beryllium_probe,
};
module_i2c_driver(beryllium_driver);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("FocalTech Driver Team; Mobian platform adaptation");
MODULE_VERSION("beryllium-2");
