#ifndef AR0234_CAMERA_CONFIG_H
#define AR0234_CAMERA_CONFIG_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <linux/videodev2.h>

/* Design only: this table is NOT read by ar0234-preview.sh. */
#define CAMERA_MAX_CHANNELS 4U
#define CAMERA_VIDEO_DEFAULTS \
    .width = 1920, .height = 1080, .fps_num = 60, .fps_den = 1, \
    .pixel_format = V4L2_PIX_FMT_NV12, .capture_buffers = 6, \
    .bitrate = 8000000, .gop = 15, .max_pending = 2

typedef struct {
    unsigned int id;
    int enable;
    const char *name;
    const char *device;          /* Capture node; NULL until physically verified. */
    const char *media_device;    /* Discovery hint; numbering may change. */
    const char *sensor_entity;   /* Match actual media-ctl entity, not a guess. */
    const char *isp_resource;    /* Shared ISP/AIQ group; NOT a throughput promise. */
    uint32_t width;
    uint32_t height;
    uint32_t fps_num;
    uint32_t fps_den;
    uint32_t pixel_format;
    unsigned int capture_buffers; /* Request; use actual returned REQBUFS count. */
    unsigned int bitrate;
    unsigned int gop;
    unsigned int max_pending;
    const char *bind_host;       /* TCP server bind address, not client address. */
    uint16_t tcp_port;
} camera_config_t;

#ifndef CAMERA_CONFIG_TYPES_ONLY
static const camera_config_t camera_config[CAMERA_MAX_CHANNELS] = {
    {
        .id = 0, .enable = 1, .name = "cam0",
        .device = "/dev/video11", .media_device = "/dev/media1",
        .sensor_entity = "m00_b_ar0234 4-0010", .isp_resource = "rkisp-vir0",
        CAMERA_VIDEO_DEFAULTS,
        .bind_host = "169.254.27.40", .tcp_port = 5100,
    },
    {
        .id = 1, .enable = 0, .name = "cam1",
        .device = NULL, .media_device = NULL,
        .sensor_entity = NULL, .isp_resource = NULL,
        CAMERA_VIDEO_DEFAULTS,
        .bind_host = "169.254.27.40", .tcp_port = 5101,
    },
    {
        .id = 2, .enable = 0, .name = "cam2",
        .device = NULL, .media_device = NULL,
        .sensor_entity = NULL, .isp_resource = NULL,
        CAMERA_VIDEO_DEFAULTS,
        .bind_host = "169.254.27.40", .tcp_port = 5102,
    },
    {
        .id = 3, .enable = 0, .name = "cam3",
        .device = NULL, .media_device = NULL,
        .sensor_entity = NULL, .isp_resource = NULL,
        CAMERA_VIDEO_DEFAULTS,
        .bind_host = "169.254.27.40", .tcp_port = 5103,
    },
};

#define CAMERA_CONFIG_COUNT (sizeof(camera_config) / sizeof(camera_config[0]))

#endif /* CAMERA_CONFIG_TYPES_ONLY */

#endif
