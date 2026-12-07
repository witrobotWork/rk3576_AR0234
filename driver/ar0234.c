// SPDX-License-Identifier: GPL-2.0
/*
 * ON Semiconductor AR0234 MIPI CSI-2 sensor driver.
 *
 * The 1920x1080, 60 fps register sequence is from the DECXIN-3478V1
 * 24 MHz, two-lane, RAW10 vendor configuration. The module has its own
 * 24 MHz oscillator; xvclk, reset and vdd are therefore optional.
 */

#include <linux/clk.h>
#include <linux/compat.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/rk-camera-module.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#define AR0234_NAME             "ar0234"
#define AR0234_CHIP_ID_REG      0x3000
#define AR0234_CHIP_ID          0x0a56
#define AR0234_CTRL_REG         0x301a
#define AR0234_STANDBY          0x2058
#define AR0234_STREAMING        0x205c
#define AR0234_EXPOSURE_REG     0x3012
#define AR0234_GAIN_REG         0x3060
#define AR0234_FRAME_LEN_REG    0x300a
#define AR0234_DELAY_MS         0xfffe
#define AR0234_REG_END          0xffff

#define AR0234_WIDTH            1920
#define AR0234_HEIGHT           1080
#define AR0234_VTS              0x0448
#define AR0234_FLL_OVERHEAD     5
/* 680 sequencer clocks per line, expressed at the 180 MHz pixel rate. */
#define AR0234_LINE_PIXELS      (0x02a8 * 4)
#define AR0234_EXPOSURE_DEFAULT 0x01ce
#define AR0234_GAIN_DEFAULT     0x000d
#define AR0234_MBUS_CODE        MEDIA_BUS_FMT_SGRBG10_1X10

/* The sensor's 45 MHz sequencer clock is not the MIPI pixel rate. */
#define AR0234_PIXEL_RATE       180000000LL
#define AR0234_LINK_FREQ        450000000LL

static bool init_before_stream = true;
module_param(init_before_stream, bool, 0644);
MODULE_PARM_DESC(init_before_stream,
		 "Initialize in s_power before enabling the CSI receiver");
static bool mode_select_stream;
module_param(mode_select_stream, bool, 0644);
MODULE_PARM_DESC(mode_select_stream,
		 "Use the 8-bit SMIA MODE_SELECT register for stream control");

struct ar0234_reg {
	u16 addr;
	u16 val;
};

static const struct ar0234_reg ar0234_1080p60_regs[] = {
	{ AR0234_DELAY_MS, 20 },
	{ AR0234_DELAY_MS, 600 },
	{ 0x301a, 0x2058 },
	{ 0x302a, 0x0005 },
	{ 0x302c, 0x0001 },
	{ 0x302e, 0x0008 },
	{ 0x3030, 0x0096 },
	{ 0x3036, 0x000a },
	{ 0x3038, 0x0001 },
	{ 0x30b0, 0x0028 },
	{ 0x31b0, 0x0082 },
	{ 0x31b2, 0x005c },
	{ 0x31b4, 0x4248 },
	{ 0x31b6, 0x4258 },
	{ 0x31b8, 0x904b },
	{ 0x31ba, 0x030b },
	{ 0x31bc, 0x8d89 },
	{ 0x3354, 0x002b },
	{ 0x31ae, 0x0202 },
	{ 0x3002, 0x0044 },
	{ 0x3004, 0x0008 },
	{ 0x3006, 0x047b },
	{ 0x3008, 0x0787 },
	{ 0x300a, 0x0448 },
	{ 0x300c, 0x02a9 },
	{ 0x3012, 0x01ce },
	{ 0x31ac, 0x0a0a },
	{ 0x306e, 0x9010 },
	{ 0x30a2, 0x0001 },
	{ 0x30a6, 0x0001 },
	{ 0x3082, 0x0003 },
	{ 0x3040, 0x0000 },
	{ 0x31d0, 0x0000 },
	{ 0x31ae, 0x0202 },
	{ 0x3088, 0x8050 },
	{ 0x3086, 0x9237 },
	{ 0x3096, 0x0280 },
	{ 0x31e0, 0x0003 },
	{ 0x30b0, 0x0028 },
	{ 0x3f4c, 0x121f },
	{ 0x3f4e, 0x121f },
	{ 0x3f50, 0x0b81 },
	{ 0x3780, 0x0000 },
	{ 0x3600, 0x00d0 },
	{ 0x3602, 0xee6a },
	{ 0x3604, 0x5d71 },
	{ 0x3606, 0x584b },
	{ 0x3608, 0x30ef },
	{ 0x360a, 0x00b0 },
	{ 0x360c, 0xf00a },
	{ 0x360e, 0x5db1 },
	{ 0x3610, 0x24ab },
	{ 0x3612, 0x284f },
	{ 0x3614, 0x00b0 },
	{ 0x3616, 0x91aa },
	{ 0x3618, 0x6611 },
	{ 0x361a, 0xa76d },
	{ 0x361c, 0x730f },
	{ 0x361e, 0x00d0 },
	{ 0x3620, 0xc16a },
	{ 0x3622, 0x65b1 },
	{ 0x3624, 0xab2d },
	{ 0x3626, 0x7eef },
	{ 0x3640, 0x4669 },
	{ 0x3642, 0x11ec },
	{ 0x3644, 0xa48f },
	{ 0x3646, 0x192d },
	{ 0x3648, 0x7910 },
	{ 0x364a, 0x4ce9 },
	{ 0x364c, 0x07ec },
	{ 0x364e, 0x9b2f },
	{ 0x3650, 0x490d },
	{ 0x3652, 0x6290 },
	{ 0x3654, 0x1b48 },
	{ 0x3656, 0x88ad },
	{ 0x3658, 0x9d8f },
	{ 0x365a, 0x4b6b },
	{ 0x365c, 0x0331 },
	{ 0x365e, 0x7328 },
	{ 0x3660, 0x894d },
	{ 0x3662, 0xb2af },
	{ 0x3664, 0x27eb },
	{ 0x3666, 0x18f1 },
	{ 0x3680, 0x3cf1 },
	{ 0x3682, 0xc790 },
	{ 0x3684, 0x22f1 },
	{ 0x3686, 0x226f },
	{ 0x3688, 0xc213 },
	{ 0x368a, 0x3df1 },
	{ 0x368c, 0xc170 },
	{ 0x368e, 0x0e71 },
	{ 0x3690, 0x7bce },
	{ 0x3692, 0xad33 },
	{ 0x3694, 0x3df1 },
	{ 0x3696, 0xdc2f },
	{ 0x3698, 0x29b1 },
	{ 0x369a, 0xa66f },
	{ 0x369c, 0xcfb3 },
	{ 0x369e, 0x3db1 },
	{ 0x36a0, 0xd40f },
	{ 0x36a2, 0x3531 },
	{ 0x36a4, 0xf2af },
	{ 0x36a6, 0xe393 },
	{ 0x36c0, 0xcacd },
	{ 0x36c2, 0xed8e },
	{ 0x36c4, 0x7392 },
	{ 0x36c6, 0x5d30 },
	{ 0x36c8, 0xf994 },
	{ 0x36ca, 0xd16d },
	{ 0x36cc, 0xabee },
	{ 0x36ce, 0x6a72 },
	{ 0x36d0, 0x240f },
	{ 0x36d2, 0xf234 },
	{ 0x36d4, 0x886e },
	{ 0x36d6, 0xadce },
	{ 0x36d8, 0x25d2 },
	{ 0x36da, 0x7010 },
	{ 0x36dc, 0xba14 },
	{ 0x36de, 0xacee },
	{ 0x36e0, 0xdbee },
	{ 0x36e2, 0x6a12 },
	{ 0x36e4, 0x3ad1 },
	{ 0x36e6, 0x8095 },
	{ 0x3700, 0x0271 },
	{ 0x3702, 0x786e },
	{ 0x3704, 0x2053 },
	{ 0x3706, 0x0d54 },
	{ 0x3708, 0xf3b7 },
	{ 0x370a, 0x6810 },
	{ 0x370c, 0xba2e },
	{ 0x370e, 0x5913 },
	{ 0x3710, 0x21d4 },
	{ 0x3712, 0x8198 },
	{ 0x3714, 0x7dd0 },
	{ 0x3716, 0x8bd1 },
	{ 0x3718, 0x4093 },
	{ 0x371a, 0x64b4 },
	{ 0x371c, 0xfb17 },
	{ 0x371e, 0x7c10 },
	{ 0x3720, 0xa5d1 },
	{ 0x3722, 0x4433 },
	{ 0x3724, 0x7a54 },
	{ 0x3726, 0xfdf7 },
	{ 0x3782, 0x03d8 },
	{ 0x3784, 0x0250 },
	{ 0x37c0, 0x1686 },
	{ 0x37c2, 0x2588 },
	{ 0x37c4, 0x7408 },
	{ 0x37c6, 0x41c8 },
	{ 0x3780, 0x8000 },
	{ 0x3088, 0x81ba },
	{ 0x3086, 0x3d02 },
	{ 0x3ed2, 0xfa86 },
	{ 0x3180, 0x824f },
	{ 0x3ecc, 0x0c42 },
	{ 0x3ecc, 0x0c42 },
	{ 0x30f0, 0x2283 },
	{ 0x3102, 0x5000 },
	{ 0x3060, 0x000d },
	{ 0x30ba, 0x7626 },
	{ 0x301a, 0x205c },
	{ AR0234_DELAY_MS, 200 },
	{ 0x301a, 0x2058 },
	{ AR0234_DELAY_MS, 50 },
	{ 0x301a, 0x205c },
	{ AR0234_DELAY_MS, 50 },
	{ AR0234_REG_END, 0 },
};

static const s64 ar0234_link_freq_menu[] = { AR0234_LINK_FREQ };

struct ar0234 {
	struct i2c_client *client;
	struct clk *xvclk;
	struct regulator *vdd;
	struct gpio_desc *reset_gpio;
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *vblank;
	struct mutex mutex;
	bool streaming;
	bool powered;
	bool initialized;
	u32 module_index;
	const char *module_facing;
	const char *module_name;
	const char *lens_name;
};

static inline struct ar0234 *to_ar0234(struct v4l2_subdev *sd)
{
	return container_of(sd, struct ar0234, sd);
}

static int ar0234_write_reg(struct ar0234 *sensor, u16 reg, u16 val)
{
	u8 buf[] = { reg >> 8, reg & 0xff, val >> 8, val & 0xff };
	int ret = i2c_master_send(sensor->client, buf, sizeof(buf));

	if (ret < 0)
		return ret;
	return ret == sizeof(buf) ? 0 : -EIO;
}

static int ar0234_read_reg(struct ar0234 *sensor, u16 reg, u16 *val)
{
	u8 addr[] = { reg >> 8, reg & 0xff };
	u8 data[2];
	struct i2c_msg msgs[] = {
		{ .addr = sensor->client->addr, .len = sizeof(addr), .buf = addr },
		{ .addr = sensor->client->addr, .flags = I2C_M_RD,
		  .len = sizeof(data), .buf = data },
	};
	int ret = i2c_transfer(sensor->client->adapter, msgs, ARRAY_SIZE(msgs));

	if (ret < 0)
		return ret;
	if (ret != ARRAY_SIZE(msgs))
		return -EIO;
	*val = (data[0] << 8) | data[1];
	return 0;
}

static int ar0234_write_array(struct ar0234 *sensor,
			      const struct ar0234_reg *regs)
{
	int ret;

	for (; regs->addr != AR0234_REG_END; regs++) {
		if (regs->addr == AR0234_DELAY_MS) {
			msleep(regs->val);
			continue;
		}
		ret = ar0234_write_reg(sensor, regs->addr, regs->val);
		if (ret)
			return ret;
	}
	return 0;
}

static int ar0234_power_on(struct device *dev)
{
	struct ar0234 *sensor = to_ar0234(dev_get_drvdata(dev));
	int ret;

	if (sensor->vdd) {
		ret = regulator_enable(sensor->vdd);
		if (ret)
			return ret;
	}
	ret = clk_prepare_enable(sensor->xvclk);
	if (ret)
		goto disable_vdd;
	if (sensor->reset_gpio)
		gpiod_set_value_cansleep(sensor->reset_gpio, 0);
	usleep_range(10000, 12000);
	return 0;

disable_vdd:
	if (sensor->vdd)
		regulator_disable(sensor->vdd);
	return ret;
}

static int ar0234_power_off(struct device *dev)
{
	struct ar0234 *sensor = to_ar0234(dev_get_drvdata(dev));

	sensor->initialized = false;
	if (sensor->reset_gpio)
		gpiod_set_value_cansleep(sensor->reset_gpio, 1);
	clk_disable_unprepare(sensor->xvclk);
	if (sensor->vdd)
		regulator_disable(sensor->vdd);
	return 0;
}

static int ar0234_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ar0234 *sensor = container_of(ctrl->handler, struct ar0234,
					       ctrl_handler);
	struct device *dev = &sensor->client->dev;
	int ret;

	if (ctrl->id == V4L2_CID_VBLANK)
		__v4l2_ctrl_modify_range(sensor->exposure, 1,
			AR0234_HEIGHT + ctrl->val - AR0234_FLL_OVERHEAD - 4, 1,
			min(sensor->exposure->val,
			    AR0234_HEIGHT + ctrl->val - AR0234_FLL_OVERHEAD - 4));

	ret = pm_runtime_get_if_in_use(dev);
	if (ret <= 0)
		return ret < 0 ? ret : 0;

	switch (ctrl->id) {
	case V4L2_CID_VBLANK:
		ret = ar0234_write_reg(sensor, AR0234_FRAME_LEN_REG,
				       AR0234_HEIGHT + ctrl->val - AR0234_FLL_OVERHEAD);
		break;
	case V4L2_CID_EXPOSURE:
		ret = ar0234_write_reg(sensor, AR0234_EXPOSURE_REG, ctrl->val);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		ret = ar0234_write_reg(sensor, AR0234_GAIN_REG, ctrl->val);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	pm_runtime_put(dev);
	return ret;
}

static const struct v4l2_ctrl_ops ar0234_ctrl_ops = {
	.s_ctrl = ar0234_set_ctrl,
};

static int ar0234_init_controls(struct ar0234 *sensor)
{
	struct v4l2_ctrl_handler *handler = &sensor->ctrl_handler;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *hblank;
	int ret;

	ret = v4l2_ctrl_handler_init(handler, 6);
	if (ret)
		return ret;
	handler->lock = &sensor->mutex;
	link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
		V4L2_CID_LINK_FREQ, 0, 0, ar0234_link_freq_menu);
	if (link_freq)
		link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE,
		AR0234_PIXEL_RATE, AR0234_PIXEL_RATE, 1,
		AR0234_PIXEL_RATE);
	hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
		AR0234_LINE_PIXELS - AR0234_WIDTH,
		AR0234_LINE_PIXELS - AR0234_WIDTH, 1,
		AR0234_LINE_PIXELS - AR0234_WIDTH);
	if (hblank)
		hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	sensor->vblank = v4l2_ctrl_new_std(handler, &ar0234_ctrl_ops,
		V4L2_CID_VBLANK, AR0234_VTS + AR0234_FLL_OVERHEAD - AR0234_HEIGHT,
		0xffff + AR0234_FLL_OVERHEAD - AR0234_HEIGHT, 1,
		AR0234_VTS + AR0234_FLL_OVERHEAD - AR0234_HEIGHT);
	sensor->exposure = v4l2_ctrl_new_std(handler, &ar0234_ctrl_ops,
		V4L2_CID_EXPOSURE, 1, AR0234_VTS - 4, 1,
		AR0234_EXPOSURE_DEFAULT);
	v4l2_ctrl_new_std(handler, &ar0234_ctrl_ops,
		V4L2_CID_ANALOGUE_GAIN, 0, 0x3f, 1,
		AR0234_GAIN_DEFAULT);
	if (handler->error) {
		ret = handler->error;
		v4l2_ctrl_handler_free(handler);
		return ret;
	}
	sensor->sd.ctrl_handler = handler;
	return 0;
}

static int ar0234_initialize(struct ar0234 *sensor)
{
	int ret, stop_ret;

	ret = ar0234_write_array(sensor, ar0234_1080p60_regs);
	stop_ret = ar0234_write_reg(sensor, AR0234_CTRL_REG, AR0234_STANDBY);
	if (ret)
		return ret;
	if (stop_ret)
		return stop_ret;
	/* Let the final calibration frame finish before the receiver starts. */
	usleep_range(20000, 21000);
	sensor->initialized = true;
	return 0;
}

static int ar0234_s_power(struct v4l2_subdev *sd, int on)
{
	struct ar0234 *sensor = to_ar0234(sd);
	struct device *dev = &sensor->client->dev;
	int ret = 0;

	on = !!on;
	mutex_lock(&sensor->mutex);
	if (sensor->powered == on)
		goto unlock;
	if (on) {
		ret = pm_runtime_resume_and_get(dev);
		if (ret)
			goto unlock;
		if (init_before_stream) {
			ret = ar0234_initialize(sensor);
			if (ret) {
				pm_runtime_put(dev);
				goto unlock;
			}
		}
		sensor->powered = true;
	} else {
		if (sensor->streaming) {
			ret = -EBUSY;
			goto unlock;
		}
		sensor->powered = false;
		sensor->initialized = false;
		pm_runtime_put(dev);
	}
unlock:
	mutex_unlock(&sensor->mutex);
	return ret;
}

static int ar0234_set_stream(struct ar0234 *sensor, bool on)
{
	u8 buf[] = { 0x30, 0x1c, on };
	int ret;

	if (!mode_select_stream)
		return ar0234_write_reg(sensor, AR0234_CTRL_REG,
					on ? AR0234_STREAMING : AR0234_STANDBY);
	ret = i2c_master_send(sensor->client, buf, sizeof(buf));
	return ret == sizeof(buf) ? 0 : (ret < 0 ? ret : -EIO);
}

static int ar0234_s_stream(struct v4l2_subdev *sd, int on)
{
	struct ar0234 *sensor = to_ar0234(sd);
	struct device *dev = &sensor->client->dev;
	int ret = 0;

	on = !!on;
	mutex_lock(&sensor->mutex);
	if (sensor->streaming == on)
		goto unlock;
	if (on) {
		ret = pm_runtime_resume_and_get(dev);
		if (ret)
			goto unlock;
		if (!sensor->initialized) {
			ret = ar0234_initialize(sensor);
			if (ret)
				goto stop_and_put;
		}
		/* The control handler shares sensor->mutex, which is held here. */
		ret = __v4l2_ctrl_handler_setup(&sensor->ctrl_handler);
		if (ret)
			goto stop_and_put;
		ret = ar0234_set_stream(sensor, true);
		if (ret)
			goto stop_and_put;
	} else {
		ret = ar0234_set_stream(sensor, false);
		if (ret)
			goto unlock;
		pm_runtime_put(dev);
	}
	sensor->streaming = on;
	goto unlock;

stop_and_put:
	ar0234_write_reg(sensor, AR0234_CTRL_REG, AR0234_STANDBY);
	pm_runtime_put(dev);
unlock:
	mutex_unlock(&sensor->mutex);
	return ret;
}

static int ar0234_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct ar0234 *sensor = to_ar0234(sd);

	fi->interval.numerator = AR0234_LINE_PIXELS *
		(AR0234_HEIGHT + READ_ONCE(sensor->vblank->val));
	fi->interval.denominator = AR0234_PIXEL_RATE;
	return 0;
}

static int ar0234_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = AR0234_MBUS_CODE;
	return 0;
}

static int ar0234_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index || fse->code != AR0234_MBUS_CODE)
		return -EINVAL;
	fse->min_width = fse->max_width = AR0234_WIDTH;
	fse->min_height = fse->max_height = AR0234_HEIGHT;
	return 0;
}

static int ar0234_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
{
	if (fie->index || (fie->code && fie->code != AR0234_MBUS_CODE) ||
	    (fie->width && fie->width != AR0234_WIDTH) ||
	    (fie->height && fie->height != AR0234_HEIGHT))
		return -EINVAL;
	/* Rockchip's CIF queries mode dimensions with zero input fields. */
	fie->code = AR0234_MBUS_CODE;
	fie->width = AR0234_WIDTH;
	fie->height = AR0234_HEIGHT;
	fie->interval.numerator = AR0234_LINE_PIXELS *
		(AR0234_VTS + AR0234_FLL_OVERHEAD);
	fie->interval.denominator = AR0234_PIXEL_RATE;
	return 0;
}

static void ar0234_fill_fmt(struct v4l2_mbus_framefmt *fmt)
{
	fmt->width = AR0234_WIDTH;
	fmt->height = AR0234_HEIGHT;
	fmt->code = AR0234_MBUS_CODE;
	fmt->field = V4L2_FIELD_NONE;
}

static int ar0234_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		fmt->format = *v4l2_subdev_get_try_format(sd, state, fmt->pad);
		return 0;
	}
	ar0234_fill_fmt(&fmt->format);
	return 0;
}

static int ar0234_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	ar0234_fill_fmt(&fmt->format);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		*v4l2_subdev_get_try_format(sd, state, fmt->pad) = fmt->format;
	return 0;
}

static int ar0234_get_mbus_config(struct v4l2_subdev *sd, unsigned int pad,
				  struct v4l2_mbus_config *config)
{
	config->type = V4L2_MBUS_CSI2_DPHY;
	config->bus.mipi_csi2.num_data_lanes = 2;
	return 0;
}

static long ar0234_ioctl(struct v4l2_subdev *sd, unsigned int cmd, void *arg)
{
	struct ar0234 *sensor = to_ar0234(sd);
	struct rkmodule_inf *inf = arg;
	int ret;

	if (cmd == RKMODULE_SET_QUICK_STREAM) {
		mutex_lock(&sensor->mutex);
		if (!sensor->streaming)
			ret = *(u32 *)arg ? -EPIPE : 0;
		else
			ret = ar0234_set_stream(sensor, !!*(u32 *)arg);
		mutex_unlock(&sensor->mutex);
		return ret;
	}

	if (cmd != RKMODULE_GET_MODULE_INFO)
		return -ENOIOCTLCMD;
	memset(inf, 0, sizeof(*inf));
	strscpy(inf->base.sensor, AR0234_NAME, sizeof(inf->base.sensor));
	strscpy(inf->base.module, sensor->module_name,
		sizeof(inf->base.module));
	strscpy(inf->base.lens, sensor->lens_name, sizeof(inf->base.lens));
	return 0;
}

#ifdef CONFIG_COMPAT
static long ar0234_compat_ioctl32(struct v4l2_subdev *sd, unsigned int cmd,
				  unsigned long arg)
{
	struct rkmodule_inf *inf;
	long ret;
	u32 on;

	if (cmd == RKMODULE_SET_QUICK_STREAM) {
		if (copy_from_user(&on, compat_ptr(arg), sizeof(on)))
			return -EFAULT;
		return ar0234_ioctl(sd, cmd, &on);
	}

	if (cmd != RKMODULE_GET_MODULE_INFO)
		return -ENOIOCTLCMD;
	inf = kzalloc(sizeof(*inf), GFP_KERNEL);
	if (!inf)
		return -ENOMEM;
	ret = ar0234_ioctl(sd, cmd, inf);
	if (!ret && copy_to_user(compat_ptr(arg), inf, sizeof(*inf)))
		ret = -EFAULT;
	kfree(inf);
	return ret;
}
#endif

static const struct v4l2_subdev_core_ops ar0234_core_ops = {
	.s_power = ar0234_s_power,
	.ioctl = ar0234_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = ar0234_compat_ioctl32,
#endif
};

static const struct v4l2_subdev_video_ops ar0234_video_ops = {
	.s_stream = ar0234_s_stream,
	.g_frame_interval = ar0234_g_frame_interval,
};

static const struct v4l2_subdev_pad_ops ar0234_pad_ops = {
	.enum_mbus_code = ar0234_enum_mbus_code,
	.enum_frame_size = ar0234_enum_frame_size,
	.enum_frame_interval = ar0234_enum_frame_interval,
	.get_fmt = ar0234_get_fmt,
	.set_fmt = ar0234_set_fmt,
	.get_mbus_config = ar0234_get_mbus_config,
};

static const struct v4l2_subdev_ops ar0234_subdev_ops = {
	.core = &ar0234_core_ops,
	.video = &ar0234_video_ops,
	.pad = &ar0234_pad_ops,
};

static int ar0234_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct v4l2_fwnode_endpoint ep = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	struct fwnode_handle *endpoint;
	struct ar0234 *sensor;
	u16 chip_id;
	char facing;
	int ret;

	sensor = devm_kzalloc(dev, sizeof(*sensor), GFP_KERNEL);
	if (!sensor)
		return -ENOMEM;
	sensor->client = client;
	sensor->module_facing = "back";
	sensor->module_name = "DECXIN-3478V1";
	sensor->lens_name = "unknown";
	of_property_read_u32(dev->of_node, RKMODULE_CAMERA_MODULE_INDEX,
			     &sensor->module_index);
	of_property_read_string(dev->of_node, RKMODULE_CAMERA_MODULE_FACING,
				&sensor->module_facing);
	of_property_read_string(dev->of_node, RKMODULE_CAMERA_MODULE_NAME,
				&sensor->module_name);
	of_property_read_string(dev->of_node, RKMODULE_CAMERA_LENS_NAME,
				&sensor->lens_name);

	endpoint = fwnode_graph_get_endpoint_by_id(dev_fwnode(dev), 0, 0,
					   FWNODE_GRAPH_ENDPOINT_NEXT);
	if (!endpoint)
		return dev_err_probe(dev, -EINVAL, "missing CSI-2 endpoint\n");
	ret = v4l2_fwnode_endpoint_parse(endpoint, &ep);
	fwnode_handle_put(endpoint);
	if (ret)
		return dev_err_probe(dev, ret, "invalid CSI-2 endpoint\n");
	if (ep.bus_type != V4L2_MBUS_CSI2_DPHY ||
	    ep.bus.mipi_csi2.num_data_lanes != 2)
		return dev_err_probe(dev, -EINVAL, "requires two CSI-2 lanes\n");

	sensor->xvclk = devm_clk_get_optional(dev, "xvclk");
	if (IS_ERR(sensor->xvclk))
		return dev_err_probe(dev, PTR_ERR(sensor->xvclk),
				     "cannot get xvclk\n");
	if (sensor->xvclk && clk_get_rate(sensor->xvclk) != 24000000)
		return dev_err_probe(dev, -EINVAL, "xvclk must be 24 MHz\n");
	sensor->vdd = devm_regulator_get_optional(dev, "vdd");
	if (IS_ERR(sensor->vdd)) {
		if (PTR_ERR(sensor->vdd) == -ENODEV)
			sensor->vdd = NULL;
		else
			return dev_err_probe(dev, PTR_ERR(sensor->vdd),
					     "cannot get vdd\n");
	}
	sensor->reset_gpio = devm_gpiod_get_optional(dev, "reset",
						    GPIOD_OUT_HIGH);
	if (IS_ERR(sensor->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(sensor->reset_gpio),
				     "cannot get reset gpio\n");

	mutex_init(&sensor->mutex);
	v4l2_i2c_subdev_init(&sensor->sd, client, &ar0234_subdev_ops);
	ret = ar0234_init_controls(sensor);
	if (ret)
		goto destroy_mutex;
	sensor->pad.flags = MEDIA_PAD_FL_SOURCE;
	sensor->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	sensor->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ret = media_entity_pads_init(&sensor->sd.entity, 1, &sensor->pad);
	if (ret)
		goto free_controls;
	facing = !strcmp(sensor->module_facing, "back") ? 'b' : 'f';
	snprintf(sensor->sd.name, sizeof(sensor->sd.name), "m%02d_%c_%s %s",
		 sensor->module_index, facing, AR0234_NAME, dev_name(dev));

	ret = ar0234_power_on(dev);
	if (ret)
		goto clean_entity;
	ret = ar0234_read_reg(sensor, AR0234_CHIP_ID_REG, &chip_id);
	if (ret)
		goto power_off;
	if (chip_id != AR0234_CHIP_ID) {
		dev_err(dev, "unexpected chip ID 0x%04x\n", chip_id);
		ret = -ENODEV;
		goto power_off;
	}
	ret = v4l2_async_register_subdev_sensor(&sensor->sd);
	if (ret)
		goto power_off;
	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);
	pm_runtime_idle(dev);
	dev_info(dev, "AR0234 detected, 1920x1080 RAW10 / 2 lanes\n");
	return 0;

power_off:
	ar0234_power_off(dev);
clean_entity:
	media_entity_cleanup(&sensor->sd.entity);
free_controls:
	v4l2_ctrl_handler_free(&sensor->ctrl_handler);
destroy_mutex:
	mutex_destroy(&sensor->mutex);
	return ret;
}

static void ar0234_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ar0234 *sensor = to_ar0234(sd);

	v4l2_async_unregister_subdev(sd);
	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		ar0234_power_off(&client->dev);
	pm_runtime_set_suspended(&client->dev);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&sensor->ctrl_handler);
	mutex_destroy(&sensor->mutex);
}

static const struct dev_pm_ops ar0234_pm_ops = {
	SET_RUNTIME_PM_OPS(ar0234_power_off, ar0234_power_on, NULL)
};

static const struct of_device_id ar0234_of_match[] = {
	{ .compatible = "onnn,ar0234" },
	{ }
};
MODULE_DEVICE_TABLE(of, ar0234_of_match);

static const struct i2c_device_id ar0234_i2c_ids[] = {
	{ AR0234_NAME, 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, ar0234_i2c_ids);

static struct i2c_driver ar0234_i2c_driver = {
	.driver = {
		.name = AR0234_NAME,
		.pm = &ar0234_pm_ops,
		.of_match_table = ar0234_of_match,
	},
	.probe_new = ar0234_probe,
	.remove = ar0234_remove,
	.id_table = ar0234_i2c_ids,
};
module_i2c_driver(ar0234_i2c_driver);

MODULE_DESCRIPTION("ON Semiconductor AR0234 CSI-2 sensor driver");
MODULE_LICENSE("GPL");
