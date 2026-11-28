// SPDX-License-Identifier: GPL-2.0-only
/*
 * V4L2 subdevice driver for Samsung S5K3T1 20MP CMOS Image Sensor
 * (Xiaomi POCO F1 / beryllium front camera).
 *
 * Copyright (C) 2026
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>

#include <media/v4l2-cci.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#include "s5k3t1_regs.h"

#define S5K3T1_CHIP_ID			0x3141

#define S5K3T1_REG_CHIP_ID		CCI_REG16(0x0000)
#define S5K3T1_REG_FRAME_COUNT		CCI_REG8(0x0005)
#define S5K3T1_REG_MODE_SELECT		CCI_REG8(0x0100)
#define S5K3T1_MODE_STANDBY		0x00
#define S5K3T1_MODE_STREAMING		0x01

#define S5K3T1_REG_ORIENTATION		CCI_REG8(0x0101)
#define S5K3T1_REG_EXPOSURE		CCI_REG16(0x0202)
#define S5K3T1_REG_ANALOGUE_GAIN	CCI_REG16(0x0204)
#define S5K3T1_REG_VTS			CCI_REG16(0x0340)
#define S5K3T1_REG_HTS			CCI_REG16(0x0342)
#define S5K3T1_REG_TEST_PATTERN		CCI_REG16(0x0600)

#define S5K3T1_XCLK_FREQ		24000000
#define S5K3T1_LINK_FREQ_300MHZ		300000000ULL
#define S5K3T1_PIXEL_RATE		800000000ULL

#define S5K3T1_NATIVE_WIDTH		5184
#define S5K3T1_NATIVE_HEIGHT		3880

#define S5K3T1_EXPOSURE_MIN		4
#define S5K3T1_EXPOSURE_STEP		1
#define S5K3T1_EXPOSURE_DEFAULT		1000
#define S5K3T1_EXPOSURE_MARGIN		8

#define S5K3T1_AGAIN_MIN		32	/* 1x (0x0020) */
#define S5K3T1_AGAIN_MAX		512	/* 16x (0x0200) */
#define S5K3T1_AGAIN_STEP		1
#define S5K3T1_AGAIN_DEFAULT		32

#define S5K3T1_VTS_MAX			0xffff

static const char * const s5k3t1_supply_names[] = {
	"vana",		/* Analog 2.8V */
	"vdig",		/* Digital core 1.05V-1.35V */
	"vddio",	/* I/O 1.8V */
};

static const s64 s5k3t1_link_freqs[] = {
	S5K3T1_LINK_FREQ_300MHZ,
};

static const char * const s5k3t1_test_pattern_menu[] = {
	"Disabled",
	"Solid Color",
	"100% Color Bars",
	"Fade to Grey Color Bars",
	"PN9",
};

static const u32 s5k3t1_mbus_codes[] = {
	MEDIA_BUS_FMT_SGRBG10_1X10,	/* Normal */
	MEDIA_BUS_FMT_SRGGB10_1X10,	/* H-flip */
	MEDIA_BUS_FMT_SBGGR10_1X10,	/* V-flip */
	MEDIA_BUS_FMT_SGBRG10_1X10,	/* HV-flip */
};

struct s5k3t1_mode {
	u32 width;
	u32 height;
	u32 hts;
	u32 vts_def;
	u64 pixel_rate;
	u32 link_freq_idx;
	const struct cci_reg_sequence *regs;
	unsigned int num_regs;
};

static const struct s5k3t1_mode s5k3t1_supported_modes[] = {
	{
		.width = 2592,
		.height = 1940,
		.hts = 9216,
		.vts_def = 2880,
		.pixel_rate = S5K3T1_PIXEL_RATE,
		.link_freq_idx = 0,
		.regs = s5k3t1_mode_2592x1940_regs,
		.num_regs = ARRAY_SIZE(s5k3t1_mode_2592x1940_regs),
	},
};

struct s5k3t1 {
	struct device *dev;
	struct regmap *regmap;
	struct v4l2_subdev sd;
	struct media_pad pad;

	struct clk *xclk;
	struct gpio_desc *reset_gpio;
	struct regulator_bulk_data supplies[ARRAY_SIZE(s5k3t1_supply_names)];

	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *hflip;
	struct v4l2_ctrl *vflip;

	const struct s5k3t1_mode *cur_mode;
};

static inline struct s5k3t1 *to_s5k3t1(struct v4l2_subdev *sd)
{
	return container_of(sd, struct s5k3t1, sd);
}

static u32 s5k3t1_get_format_code(struct s5k3t1 *s5k3t1)
{
	unsigned int idx = 0;

	if (s5k3t1->hflip && s5k3t1->hflip->val)
		idx |= BIT(0);
	if (s5k3t1->vflip && s5k3t1->vflip->val)
		idx |= BIT(1);

	return s5k3t1_mbus_codes[idx];
}

static int s5k3t1_power_on(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);
	int ret;

	gpiod_set_value_cansleep(s5k3t1->reset_gpio, 1);

	ret = regulator_bulk_enable(ARRAY_SIZE(s5k3t1->supplies),
				    s5k3t1->supplies);
	if (ret) {
		dev_err(dev, "failed to enable regulators: %d\n", ret);
		return ret;
	}

	ret = clk_prepare_enable(s5k3t1->xclk);
	if (ret) {
		dev_err(dev, "failed to enable xclk: %d\n", ret);
		regulator_bulk_disable(ARRAY_SIZE(s5k3t1->supplies),
				       s5k3t1->supplies);
		return ret;
	}

	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(s5k3t1->reset_gpio, 0);
	usleep_range(5000, 6000);

	return 0;
}

static int s5k3t1_power_off(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);

	gpiod_set_value_cansleep(s5k3t1->reset_gpio, 1);
	clk_disable_unprepare(s5k3t1->xclk);
	regulator_bulk_disable(ARRAY_SIZE(s5k3t1->supplies),
			       s5k3t1->supplies);

	return 0;
}

static int s5k3t1_identify_module(struct s5k3t1 *s5k3t1)
{
	u64 chip_id = 0;
	int ret;

	ret = cci_read(s5k3t1->regmap, S5K3T1_REG_CHIP_ID, &chip_id, NULL);
	if (ret) {
		dev_err(s5k3t1->dev, "failed to read chip ID: %d\n", ret);
		return ret;
	}

	if (chip_id != S5K3T1_CHIP_ID) {
		dev_err(s5k3t1->dev, "chip ID mismatch: got 0x%04llx, expected 0x%04x\n",
			chip_id, S5K3T1_CHIP_ID);
		return -ENXIO;
	}

	dev_info(s5k3t1->dev, "identified Samsung S5K3T1 (chip ID 0x%04llx)\n",
		 chip_id);
	return 0;
}

static int s5k3t1_init_sensor(struct s5k3t1 *s5k3t1)
{
	static const struct cci_reg_sequence pre_reset_regs[] = {
		{ CCI_REG16(0x6028), 0x4000 },
		{ CCI_REG16(0x0000), 0x0005 },
		{ CCI_REG16(0x0000), 0x3141 },
		{ CCI_REG16(0x6010), 0x0001 },
	};
	static const struct cci_reg_sequence post_reset_regs[] = {
		{ CCI_REG16(0x6214), 0x7971 },
		{ CCI_REG16(0x6218), 0x7150 },
		{ CCI_REG16(0x0a02), 0x007c },
	};
	int ret = 0;

	cci_multi_reg_write(s5k3t1->regmap, pre_reset_regs,
			    ARRAY_SIZE(pre_reset_regs), &ret);
	if (ret)
		return ret;

	usleep_range(3000, 4000);

	cci_multi_reg_write(s5k3t1->regmap, post_reset_regs,
			    ARRAY_SIZE(post_reset_regs), &ret);
	cci_multi_reg_write(s5k3t1->regmap, s5k3t1_init_regs,
			    ARRAY_SIZE(s5k3t1_init_regs), &ret);

	return ret;
}

static int s5k3t1_wait_streamoff(struct s5k3t1 *s5k3t1)
{
	u64 frame_cnt = 0;
	int i, ret;

	usleep_range(5000, 6000);
	for (i = 0; i < 50; i++) {
		ret = cci_read(s5k3t1->regmap, S5K3T1_REG_FRAME_COUNT,
			       &frame_cnt, NULL);
		if (ret)
			return ret;
		if (frame_cnt == 0xff)
			return 0;
		usleep_range(1000, 1500);
	}

	dev_warn(s5k3t1->dev, "streamoff timeout (frame_cnt=0x%02llx)\n",
		 frame_cnt);
	return 0;
}

static int s5k3t1_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct s5k3t1 *s5k3t1 = container_of(ctrl->handler, struct s5k3t1,
					     ctrl_handler);
	const struct s5k3t1_mode *mode = s5k3t1->cur_mode;
	int ret = 0;

	if (ctrl->id == V4L2_CID_VBLANK) {
		int exp_max = mode->height + ctrl->val - S5K3T1_EXPOSURE_MARGIN;
		int exp_val = min(s5k3t1->exposure->val, exp_max);

		__v4l2_ctrl_modify_range(s5k3t1->exposure,
					 s5k3t1->exposure->minimum,
					 exp_max, 1, exp_val);
	}

	if (!pm_runtime_get_if_in_use(s5k3t1->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_ANALOGUE_GAIN:
		cci_write(s5k3t1->regmap, S5K3T1_REG_ANALOGUE_GAIN,
			  ctrl->val, &ret);
		break;
	case V4L2_CID_EXPOSURE:
		cci_write(s5k3t1->regmap, S5K3T1_REG_EXPOSURE,
			  ctrl->val, &ret);
		break;
	case V4L2_CID_VBLANK:
		cci_write(s5k3t1->regmap, S5K3T1_REG_VTS,
			  mode->height + ctrl->val, &ret);
		break;
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
		cci_write(s5k3t1->regmap, S5K3T1_REG_ORIENTATION,
			  (s5k3t1->vflip->val << 1) | s5k3t1->hflip->val, &ret);
		break;
	case V4L2_CID_TEST_PATTERN:
		cci_write(s5k3t1->regmap, S5K3T1_REG_TEST_PATTERN,
			  ctrl->val, &ret);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	pm_runtime_put(s5k3t1->dev);
	return ret;
}

static const struct v4l2_ctrl_ops s5k3t1_ctrl_ops = {
	.s_ctrl = s5k3t1_set_ctrl,
};

static int s5k3t1_init_controls(struct s5k3t1 *s5k3t1)
{
	struct v4l2_ctrl_handler *hdl = &s5k3t1->ctrl_handler;
	struct v4l2_fwnode_device_properties props;
	const struct s5k3t1_mode *mode = s5k3t1->cur_mode;
	u32 vblank_def, hblank;
	int ret;

	ret = v4l2_ctrl_handler_init(hdl, 10);
	if (ret)
		return ret;

	s5k3t1->link_freq = v4l2_ctrl_new_int_menu(hdl, &s5k3t1_ctrl_ops,
						   V4L2_CID_LINK_FREQ,
						   ARRAY_SIZE(s5k3t1_link_freqs) - 1,
						   0, s5k3t1_link_freqs);
	if (s5k3t1->link_freq)
		s5k3t1->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	s5k3t1->pixel_rate = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					       V4L2_CID_PIXEL_RATE,
					       mode->pixel_rate,
					       mode->pixel_rate, 1,
					       mode->pixel_rate);

	hblank = mode->hts - mode->width;
	s5k3t1->hblank = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					   V4L2_CID_HBLANK, hblank, hblank,
					   1, hblank);
	if (s5k3t1->hblank)
		s5k3t1->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	s5k3t1->vblank = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					   V4L2_CID_VBLANK, vblank_def,
					   S5K3T1_VTS_MAX - mode->height,
					   1, vblank_def);

	s5k3t1->exposure = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					     V4L2_CID_EXPOSURE,
					     S5K3T1_EXPOSURE_MIN,
					     mode->vts_def - S5K3T1_EXPOSURE_MARGIN,
					     S5K3T1_EXPOSURE_STEP,
					     S5K3T1_EXPOSURE_DEFAULT);

	v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops, V4L2_CID_ANALOGUE_GAIN,
			  S5K3T1_AGAIN_MIN, S5K3T1_AGAIN_MAX,
			  S5K3T1_AGAIN_STEP, S5K3T1_AGAIN_DEFAULT);

	s5k3t1->hflip = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					  V4L2_CID_HFLIP, 0, 1, 1, 0);
	if (s5k3t1->hflip)
		s5k3t1->hflip->flags |= V4L2_CTRL_FLAG_MODIFY_LAYOUT;

	s5k3t1->vflip = v4l2_ctrl_new_std(hdl, &s5k3t1_ctrl_ops,
					  V4L2_CID_VFLIP, 0, 1, 1, 0);
	if (s5k3t1->vflip)
		s5k3t1->vflip->flags |= V4L2_CTRL_FLAG_MODIFY_LAYOUT;

	v4l2_ctrl_new_std_menu_items(hdl, &s5k3t1_ctrl_ops,
				     V4L2_CID_TEST_PATTERN,
				     ARRAY_SIZE(s5k3t1_test_pattern_menu) - 1,
				     0, 0, s5k3t1_test_pattern_menu);

	ret = v4l2_fwnode_device_parse(s5k3t1->dev, &props);
	if (ret)
		goto err_free;

	ret = v4l2_ctrl_new_fwnode_properties(hdl, &s5k3t1_ctrl_ops, &props);
	if (ret)
		goto err_free;

	if (hdl->error) {
		ret = hdl->error;
		goto err_free;
	}

	s5k3t1->sd.ctrl_handler = hdl;
	return 0;

err_free:
	v4l2_ctrl_handler_free(hdl);
	return ret;
}

static void s5k3t1_update_pad_format(struct s5k3t1 *s5k3t1,
				     const struct s5k3t1_mode *mode,
				     struct v4l2_mbus_framefmt *fmt)
{
	fmt->width = mode->width;
	fmt->height = mode->height;
	fmt->code = s5k3t1_get_format_code(s5k3t1);
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->xfer_func = V4L2_XFER_FUNC_NONE;
}

static int s5k3t1_init_state(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *state)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);
	struct v4l2_mbus_framefmt *fmt = v4l2_subdev_state_get_format(state, 0);

	s5k3t1_update_pad_format(s5k3t1, &s5k3t1_supported_modes[0], fmt);
	return 0;
}

static int s5k3t1_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);

	if (code->index > 0)
		return -EINVAL;

	code->code = s5k3t1_get_format_code(s5k3t1);
	return 0;
}

static int s5k3t1_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);

	if (fse->index >= ARRAY_SIZE(s5k3t1_supported_modes))
		return -EINVAL;

	if (fse->code != s5k3t1_get_format_code(s5k3t1))
		return -EINVAL;

	fse->min_width = s5k3t1_supported_modes[fse->index].width;
	fse->max_width = fse->min_width;
	fse->min_height = s5k3t1_supported_modes[fse->index].height;
	fse->max_height = fse->min_height;

	return 0;
}

static int s5k3t1_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);
	const struct s5k3t1_mode *mode;
	struct v4l2_mbus_framefmt *framefmt;

	mode = v4l2_find_nearest_size(s5k3t1_supported_modes,
				      ARRAY_SIZE(s5k3t1_supported_modes),
				      width, height,
				      fmt->format.width, fmt->format.height);

	s5k3t1_update_pad_format(s5k3t1, mode, &fmt->format);
	framefmt = v4l2_subdev_state_get_format(state, fmt->pad);
	*framefmt = fmt->format;

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE)
		s5k3t1->cur_mode = mode;

	return 0;
}

static int s5k3t1_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	switch (sel->target) {
	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_BOUNDS:
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = S5K3T1_NATIVE_WIDTH;
		sel->r.height = S5K3T1_NATIVE_HEIGHT;
		return 0;
	default:
		return -EINVAL;
	}
}

static int s5k3t1_enable_streams(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 u32 pad, u64 streams_mask)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);
	const struct s5k3t1_mode *mode = s5k3t1->cur_mode;
	int ret;

	ret = pm_runtime_resume_and_get(s5k3t1->dev);
	if (ret < 0)
		return ret;

	ret = s5k3t1_init_sensor(s5k3t1);
	if (ret) {
		dev_err(s5k3t1->dev, "sensor init failed: %d\n", ret);
		goto err_pm;
	}

	ret = cci_multi_reg_write(s5k3t1->regmap, mode->regs,
				  mode->num_regs, NULL);
	if (ret) {
		dev_err(s5k3t1->dev, "mode reg write failed: %d\n", ret);
		goto err_pm;
	}

	ret = __v4l2_ctrl_handler_setup(&s5k3t1->ctrl_handler);
	if (ret)
		goto err_pm;

	usleep_range(5000, 6000);
	ret = cci_write(s5k3t1->regmap, S5K3T1_REG_MODE_SELECT,
			S5K3T1_MODE_STREAMING, NULL);
	if (ret)
		goto err_pm;

	return 0;

err_pm:
	pm_runtime_put(s5k3t1->dev);
	return ret;
}

static int s5k3t1_disable_streams(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  u32 pad, u64 streams_mask)
{
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);
	int ret;

	ret = cci_write(s5k3t1->regmap, S5K3T1_REG_MODE_SELECT,
			S5K3T1_MODE_STANDBY, NULL);
	if (!ret)
		s5k3t1_wait_streamoff(s5k3t1);

	pm_runtime_put(s5k3t1->dev);
	return ret;
}

static const struct v4l2_subdev_core_ops s5k3t1_core_ops = {
	.subscribe_event = v4l2_ctrl_subdev_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops s5k3t1_video_ops = {
	.s_stream = v4l2_subdev_s_stream_helper,
};

static const struct v4l2_subdev_pad_ops s5k3t1_pad_ops = {
	.enum_mbus_code = s5k3t1_enum_mbus_code,
	.enum_frame_size = s5k3t1_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = s5k3t1_set_fmt,
	.get_selection = s5k3t1_get_selection,
	.enable_streams = s5k3t1_enable_streams,
	.disable_streams = s5k3t1_disable_streams,
};

static const struct v4l2_subdev_ops s5k3t1_subdev_ops = {
	.core = &s5k3t1_core_ops,
	.video = &s5k3t1_video_ops,
	.pad = &s5k3t1_pad_ops,
};

static const struct v4l2_subdev_internal_ops s5k3t1_internal_ops = {
	.init_state = s5k3t1_init_state,
};

static int s5k3t1_check_hwcfg(struct device *dev)
{
	struct fwnode_handle *ep;
	struct v4l2_fwnode_endpoint ep_cfg = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	unsigned int i;
	int ret;

	ep = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!ep)
		return dev_err_probe(dev, -EINVAL, "no endpoint node found\n");

	ret = v4l2_fwnode_endpoint_alloc_parse(ep, &ep_cfg);
	fwnode_handle_put(ep);
	if (ret)
		return dev_err_probe(dev, ret, "failed to parse endpoint\n");

	if (ep_cfg.bus.mipi_csi2.num_data_lanes != 4) {
		ret = dev_err_probe(dev, -EINVAL,
				    "unsupported lane count: %u (expected 4)\n",
				    ep_cfg.bus.mipi_csi2.num_data_lanes);
		goto out_free;
	}

	if (!ep_cfg.nr_of_link_frequencies) {
		ret = dev_err_probe(dev, -EINVAL, "no link-frequencies specified\n");
		goto out_free;
	}

	ret = -EINVAL;
	for (i = 0; i < ep_cfg.nr_of_link_frequencies; i++) {
		if (ep_cfg.link_frequencies[i] == S5K3T1_LINK_FREQ_300MHZ) {
			ret = 0;
			break;
		}
	}
	if (ret)
		dev_err(dev, "unsupported link-frequency (expected %llu Hz)\n",
			S5K3T1_LINK_FREQ_300MHZ);

out_free:
	v4l2_fwnode_endpoint_free(&ep_cfg);
	return ret;
}

static int s5k3t1_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct s5k3t1 *s5k3t1;
	u32 xclk_freq = S5K3T1_XCLK_FREQ;
	unsigned int i;
	int ret;

	ret = s5k3t1_check_hwcfg(dev);
	if (ret)
		return ret;

	s5k3t1 = devm_kzalloc(dev, sizeof(*s5k3t1), GFP_KERNEL);
	if (!s5k3t1)
		return -ENOMEM;

	s5k3t1->dev = dev;
	s5k3t1->cur_mode = &s5k3t1_supported_modes[0];

	s5k3t1->regmap = devm_cci_regmap_init_i2c(client, 16);
	if (IS_ERR(s5k3t1->regmap))
		return dev_err_probe(dev, PTR_ERR(s5k3t1->regmap),
				     "failed to init CCI regmap\n");

	s5k3t1->xclk = devm_clk_get(dev, "xvclk");
	if (IS_ERR(s5k3t1->xclk))
		return dev_err_probe(dev, PTR_ERR(s5k3t1->xclk),
				     "failed to get xvclk\n");

	device_property_read_u32(dev, "clock-frequency", &xclk_freq);
	ret = clk_set_rate(s5k3t1->xclk, xclk_freq);
	if (ret)
		return dev_err_probe(dev, ret, "failed to set xvclk rate %u\n",
				     xclk_freq);

	s5k3t1->reset_gpio = devm_gpiod_get_optional(dev, "reset",
						     GPIOD_OUT_HIGH);
	if (IS_ERR(s5k3t1->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(s5k3t1->reset_gpio),
				     "failed to get reset gpio\n");

	for (i = 0; i < ARRAY_SIZE(s5k3t1_supply_names); i++)
		s5k3t1->supplies[i].supply = s5k3t1_supply_names[i];

	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(s5k3t1->supplies),
				      s5k3t1->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get regulators\n");

	v4l2_i2c_subdev_init(&s5k3t1->sd, client, &s5k3t1_subdev_ops);
	s5k3t1->sd.internal_ops = &s5k3t1_internal_ops;
	s5k3t1->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE |
			    V4L2_SUBDEV_FL_HAS_EVENTS;
	s5k3t1->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	s5k3t1->pad.flags = MEDIA_PAD_FL_SOURCE;

	ret = s5k3t1_power_on(dev);
	if (ret)
		return ret;

	ret = s5k3t1_identify_module(s5k3t1);
	if (ret)
		goto err_power_off;

	ret = s5k3t1_init_controls(s5k3t1);
	if (ret)
		goto err_power_off;

	ret = media_entity_pads_init(&s5k3t1->sd.entity, 1, &s5k3t1->pad);
	if (ret)
		goto err_ctrl_free;

	s5k3t1->sd.state_lock = s5k3t1->ctrl_handler.lock;
	ret = v4l2_subdev_init_finalize(&s5k3t1->sd);
	if (ret)
		goto err_entity_cleanup;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);

	ret = v4l2_async_register_subdev_sensor(&s5k3t1->sd);
	if (ret) {
		dev_err_probe(dev, ret, "failed to register v4l2 subdev\n");
		goto err_pm_disable;
	}

	return 0;

err_pm_disable:
	pm_runtime_disable(dev);
	pm_runtime_set_suspended(dev);
	v4l2_subdev_cleanup(&s5k3t1->sd);
err_entity_cleanup:
	media_entity_cleanup(&s5k3t1->sd.entity);
err_ctrl_free:
	v4l2_ctrl_handler_free(&s5k3t1->ctrl_handler);
err_power_off:
	s5k3t1_power_off(dev);
	return ret;
}

static void s5k3t1_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct s5k3t1 *s5k3t1 = to_s5k3t1(sd);

	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&s5k3t1->ctrl_handler);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		s5k3t1_power_off(&client->dev);
	pm_runtime_set_suspended(&client->dev);
}

static DEFINE_RUNTIME_DEV_PM_OPS(s5k3t1_pm_ops, s5k3t1_power_off,
				 s5k3t1_power_on, NULL);

static const struct of_device_id s5k3t1_of_match[] = {
	{ .compatible = "samsung,s5k3t1" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, s5k3t1_of_match);

static struct i2c_driver s5k3t1_i2c_driver = {
	.driver = {
		.name = "s5k3t1",
		.pm = pm_ptr(&s5k3t1_pm_ops),
		.of_match_table = s5k3t1_of_match,
	},
	.probe = s5k3t1_probe,
	.remove = s5k3t1_remove,
};
module_i2c_driver(s5k3t1_i2c_driver);

MODULE_DESCRIPTION("Samsung S5K3T1 20MP camera sensor driver");
MODULE_LICENSE("GPL");
