#define _GNU_SOURCE
#define MODULE_TAG "ar0234_zero_copy"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <linux/videodev2.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define CAMERA_CONFIG_TYPES_ONLY
#include "mpp_zero_copy.h"
#undef CAMERA_CONFIG_TYPES_ONLY

#include <rk_mpi.h>
#include <mpp_buffer.h>
#include <mpp_frame.h>
#include <mpp_meta.h>
#include <mpp_packet.h>
#include <rk_venc_cfg.h>
#include <rk_venc_cmd.h>
#include <rk_venc_rc.h>

#define MAX_BUFFERS 16
#define NET_SLOTS 8
#define NET_MAX_BYTES (2U * 1024U * 1024U)

/* Raw frames are NEVER mapped/read/copied here. The only memcpy below copies
 * compressed H.264 so TCP can never retain a V4L2 DMA buffer or MPP packet.
 * One outstanding input (baseline, no B frames, no split) follows mpi_enc_test:
 * wait for complete output, deinit packet, then QBUF that input index.
 */
static volatile sig_atomic_t interrupted;
static void on_signal(int signo) { (void)signo; interrupted = 1; }
void mpp_stream_install_signal_handlers(void)
{
    interrupted = 0;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);
}
int mpp_stream_stop_requested(void)
{
    return interrupted != 0;
}
static double mono(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static double cpu_seconds(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6 +
           u.ru_stime.tv_sec + u.ru_stime.tv_usec / 1e6;
}
static int xioctl(int fd, unsigned long request, void *arg)
{
    int rc;
    do { rc = ioctl(fd, request, arg); } while (rc < 0 && errno == EINTR && !interrupted);
    if (rc < 0)
        fprintf(stderr, "ioctl request=0x%lx: %s\n", request, strerror(errno));
    return rc;
}

typedef struct { uint8_t *data; size_t size; bool key; } net_packet;
typedef struct {
    pthread_t thread;
    pthread_mutex_t mutex;
    net_packet packets[NET_SLOTS];
    unsigned head, count;
    size_t bytes;
    int listener;
    atomic_bool stop;
    atomic_bool request_idr;
    atomic_uint generation;
    atomic_ullong sent_bytes, discarded, connections;
    bool initialized, started;
} network;

static void net_clear_locked(network *n)
{
    while (n->count) {
        free(n->packets[n->head].data);
        n->packets[n->head] = (net_packet){0};
        n->head = (n->head + 1) % NET_SLOTS;
        --n->count;
    }
    n->bytes = 0;
}
static int send_bounded(network *n, int fd, const net_packet *p, unsigned generation)
{
    size_t offset = 0;
    double deadline = mono() + 0.2;
    while (offset < p->size && !atomic_load(&n->stop)) {
        if (atomic_load(&n->generation) != generation || mono() > deadline)
            return -1;
        ssize_t rc = send(fd, p->data + offset, p->size - offset, MSG_NOSIGNAL);
        if (rc > 0) {
            offset += (size_t)rc;
            atomic_fetch_add(&n->sent_bytes, (unsigned long long)rc);
        } else if (rc < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            struct pollfd pollfd = {.fd = fd, .events = POLLOUT};
            if (poll(&pollfd, 1, 10) < 0 && errno != EINTR)
                return -1;
        } else {
            return -1;
        }
    }
    return offset == p->size ? 0 : -1;
}
static void *net_worker(void *opaque)
{
    network *n = opaque;
    int client = -1;
    unsigned generation = atomic_load(&n->generation);
    bool wait_key = true;
    while (!atomic_load(&n->stop)) {
        int incoming = accept4(n->listener, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (incoming >= 0) {
            if (client >= 0) close(client);
            client = incoming;
            int one = 1, sndbuf = 131072;
            setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            setsockopt(client, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
            pthread_mutex_lock(&n->mutex);
            net_clear_locked(n);
            generation = atomic_load(&n->generation);
            pthread_mutex_unlock(&n->mutex);
            wait_key = true;
            atomic_store(&n->request_idr, true);
            atomic_fetch_add(&n->connections, 1);
            fprintf(stderr, "TCP client connected; wait SPS/PPS+IDR\n");
        }
        if (generation != atomic_load(&n->generation)) {
            if (client >= 0) close(client);
            client = -1;
            generation = atomic_load(&n->generation);
            wait_key = true;
        }
        net_packet p = {0};
        pthread_mutex_lock(&n->mutex);
        if (n->count) {
            p = n->packets[n->head];
            n->packets[n->head] = (net_packet){0};
            n->head = (n->head + 1) % NET_SLOTS;
            --n->count;
            n->bytes -= p.size;
        }
        pthread_mutex_unlock(&n->mutex);
        if (!p.data) {
            struct pollfd f = {.fd = n->listener, .events = POLLIN};
            poll(&f, 1, 2);
            continue;
        }
        if (client >= 0 && (!wait_key || p.key)) {
            if (send_bounded(n, client, &p, generation) < 0) {
                close(client);
                client = -1;
                wait_key = true;
                fprintf(stderr, "TCP client disconnected/slow; raw capture continues\n");
            } else {
                wait_key = false;
            }
        }
        free(p.data);
    }
    if (client >= 0) close(client);
    return NULL;
}
static int net_init(network *n, const char *host, unsigned port)
{
    int rc = pthread_mutex_init(&n->mutex, NULL);
    if (rc) { errno = rc; return -1; }
    n->initialized = true;
    n->listener = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (n->listener < 0) return -1;
    int one = 1;
    setsockopt(n->listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(port)};
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) { errno = EINVAL; return -1; }
    if (bind(n->listener, (struct sockaddr *)&addr, sizeof(addr)) || listen(n->listener, 2))
        return -1;
    rc = pthread_create(&n->thread, NULL, net_worker, n);
    if (rc) { errno = rc; return -1; }
    n->started = true;
    return 0;
}
static int net_push(network *n, const void *data, size_t size, bool key)
{
    if (size > NET_MAX_BYTES) { errno = EMSGSIZE; return -1; }
    uint8_t *copy = malloc(size);
    if (!copy) return -1;
    memcpy(copy, data, size); /* COMPRESSED output only, never NV12. */
    pthread_mutex_lock(&n->mutex);
    if (n->count == NET_SLOTS || n->bytes + size > NET_MAX_BYTES) {
        net_clear_locked(n);
        atomic_fetch_add(&n->discarded, 1);
        atomic_fetch_add(&n->generation, 1);
        atomic_store(&n->request_idr, true);
    }
    unsigned tail = (n->head + n->count) % NET_SLOTS;
    n->packets[tail] = (net_packet){copy, size, key};
    ++n->count;
    n->bytes += size;
    pthread_mutex_unlock(&n->mutex);
    return 0;
}
static void net_destroy(network *n)
{
    atomic_store(&n->stop, true);
    if (n->started) pthread_join(n->thread, NULL);
    if (n->listener >= 0) close(n->listener);
    if (n->initialized) {
        net_clear_locked(n);
        pthread_mutex_destroy(&n->mutex);
    }
}

typedef struct { int dma_fd; size_t length; MppBuffer imported; } capture_buffer;
typedef struct {
    int fd;
    const camera_config_t *config;
    const atomic_bool *stop_requested;
    unsigned width, height, stride, vstride, count;
    size_t sizeimage;
    bool streaming;
    capture_buffer buffers[MAX_BUFFERS];
    MppCtx ctx;
    MppApi *api;
    MppEncCfg cfg;
    unsigned char pat_cc, pmt_cc, video_cc;
    int64_t first_pts;
    network net;
    FILE *output;
} camera;

/* Minimal single-program MPEG-TS mux: only compressed output is copied.
 * PCR/PTS use capture timestamps, avoiding nominal-fps clock drift in ffplay.
 */
static uint32_t ts_crc(const uint8_t *p, size_t size)
{
    uint32_t crc = UINT32_MAX;
    while (size--) {
        crc ^= (uint32_t)*p++ << 24;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc << 1) ^ ((crc & 0x80000000U) ? 0x04c11db7U : 0);
    }
    return crc;
}
static void ts_table(uint8_t *dst, unsigned pid, unsigned char *cc,
                     const uint8_t *section, size_t size)
{
    memset(dst, 0xff, 188);
    dst[0] = 0x47; dst[1] = 0x40 | (pid >> 8); dst[2] = pid;
    dst[3] = 0x10 | ((*cc)++ & 15); dst[4] = 0;
    memcpy(dst + 5, section, size);
    uint32_t crc = ts_crc(section, size);
    for (unsigned i = 0; i < 4; ++i) dst[5 + size + i] = crc >> (24 - 8 * i);
}
static int network_packet(camera *c, const uint8_t *data, size_t size, bool key, int64_t pts)
{
    if (c->first_pts < 0) c->first_pts = pts;
    if (pts < c->first_pts || size > NET_MAX_BYTES - 4096) {
        errno = EINVAL; return -1;
    }
    uint64_t clock90 = (uint64_t)(pts - c->first_pts) * 9 / 100;
    /* PCR follows capture, presentation has a small fixed 100ms decode lead. */
    uint64_t pcr = clock90 & ((1ULL << 33) - 1);
    uint64_t presentation = (clock90 + 9000) & ((1ULL << 33) - 1);
    uint8_t pes[14] = {0, 0, 1, 0xe0, 0, 0, 0x80, 0x80, 5};
    pes[9] = 0x21 | (((presentation >> 30) & 7) << 1);
    pes[10] = presentation >> 22;
    pes[11] = (((presentation >> 15) & 127) << 1) | 1;
    pes[12] = presentation >> 7;
    pes[13] = ((presentation & 127) << 1) | 1;
    size_t capacity = ((size + sizeof(pes) + 175) / 176 + 2) * 188;
    uint8_t *transport = malloc(capacity);
    if (!transport) return -1;
    size_t used = 0;
    if (key) {
        const uint8_t pat[] = {0, 0xb0, 0x0d, 0, 1, 0xc1, 0, 0, 0, 1, 0xe1, 0};
        const uint8_t pmt[] = {2, 0xb0, 0x12, 0, 1, 0xc1, 0, 0, 0xe1, 1,
                               0xf0, 0, 0x1b, 0xe1, 1, 0xf0, 0};
        ts_table(transport + used, 0, &c->pat_cc, pat, sizeof(pat)); used += 188;
        ts_table(transport + used, 0x100, &c->pmt_cc, pmt, sizeof(pmt)); used += 188;
    }
    size_t offset = 0, total = sizeof(pes) + size;
    while (offset < total) {
        bool first = offset == 0;
        uint8_t *packet = transport + used;
        memset(packet, 0xff, 188);
        packet[0] = 0x47; packet[1] = 1 | (first ? 0x40 : 0); packet[2] = 1;
        packet[3] = 0x10 | (c->video_cc++ & 15);
        size_t max_payload = first ? 176 : 184;
        size_t count = total - offset < max_payload ? total - offset : max_payload;
        size_t payload_start = 4;
        if (first || count < 184) {
            packet[3] |= 0x20;
            packet[4] = 183 - count;
            if (packet[4]) packet[5] = first ? (0x10 | (key ? 0x40 : 0)) : 0;
            if (first) {
                packet[6] = pcr >> 25; packet[7] = pcr >> 17;
                packet[8] = pcr >> 9; packet[9] = pcr >> 1;
                packet[10] = ((pcr & 1) << 7) | 0x7e; packet[11] = 0;
            }
            payload_start = 5 + packet[4];
        }
        size_t header_bytes = offset < sizeof(pes) ? sizeof(pes) - offset : 0;
        if (header_bytes > count) header_bytes = count;
        if (header_bytes)
            memcpy(packet + payload_start, pes + offset, header_bytes);
        if (count > header_bytes)
            memcpy(packet + payload_start + header_bytes,
                   data + offset + header_bytes - sizeof(pes), count - header_bytes);
        offset += count;
        used += 188;
    }
    int rc = net_push(&c->net, transport, used, key);
    free(transport);
    return rc;
}

static bool camera_stopping(const camera *c)
{
    return interrupted || (c->stop_requested && atomic_load(c->stop_requested));
}

static int queue_buffer(camera *c, unsigned index)
{
    struct v4l2_plane plane = {0};
    struct v4l2_buffer buf = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
        .memory = V4L2_MEMORY_MMAP, .index = index, .length = 1, .m.planes = &plane};
    return xioctl(c->fd, VIDIOC_QBUF, &buf);
}
static int capture_init(camera *c, const char *device)
{
    c->fd = open(device, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (c->fd < 0) { perror(device); return -1; }
    struct v4l2_capability caps = {0};
    if (xioctl(c->fd, VIDIOC_QUERYCAP, &caps)) return -1;
    uint32_t flags = caps.capabilities & V4L2_CAP_DEVICE_CAPS ? caps.device_caps : caps.capabilities;
    if (!(flags & V4L2_CAP_VIDEO_CAPTURE_MPLANE) || !(flags & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "capture requires multiplanar streaming\n"); return -1;
    }
    struct v4l2_format fmt = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE};
    fmt.fmt.pix_mp.width = c->width;
    fmt.fmt.pix_mp.height = c->height;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(c->fd, VIDIOC_S_FMT, &fmt) || xioctl(c->fd, VIDIOC_G_FMT, &fmt)) return -1;
    struct v4l2_pix_format_mplane *p = &fmt.fmt.pix_mp;
    if (p->pixelformat != V4L2_PIX_FMT_NV12 || p->num_planes != 1 ||
        p->width != c->width || p->height != c->height) {
        fprintf(stderr, "format changed: require exact single-plane NV12 %ux%u\n", c->width, c->height);
        return -1;
    }
    c->stride = p->plane_fmt[0].bytesperline;
    c->sizeimage = p->plane_fmt[0].sizeimage;
    c->vstride = c->height;
    if (c->stride < c->width || c->sizeimage < (size_t)c->stride * c->height * 3 / 2) {
        fprintf(stderr, "invalid driver stride/sizeimage\n"); return -1;
    }
    /* S_FMT requested exactly 1080 lines; no hidden 1088 allocation negotiation.
     * The supported layout is Y=stride*height, UV immediately after Y.
     * Reject larger sizeimage to avoid guessing a hidden vertical plane offset.
     */
    if (c->sizeimage != (size_t)c->stride * c->height * 3 / 2) {
        fprintf(stderr, "unsupported padded layout sizeimage=%zu; explicit plane layout required\n", c->sizeimage);
        return -1;
    }
    fprintf(stderr, "FORMAT device=%s NV12 %ux%u planes=1 hstride=%u vstride=%u sizeimage=%zu\n",
            device, c->width, c->height, c->stride, c->vstride, c->sizeimage);
    struct v4l2_requestbuffers req = {.count = c->config->capture_buffers, .type = fmt.type, .memory = V4L2_MEMORY_MMAP};
    if (xioctl(c->fd, VIDIOC_REQBUFS, &req)) return -1;
    if (req.count < 4 || req.count > MAX_BUFFERS) {
        fprintf(stderr, "unsupported buffer count=%u\n", req.count); return -1;
    }
    c->count = req.count;
    for (unsigned i = 0; i < c->count; ++i) {
        struct v4l2_plane plane = {0};
        struct v4l2_buffer buf = {.type = fmt.type, .memory = V4L2_MEMORY_MMAP,
            .index = i, .length = 1, .m.planes = &plane};
        if (xioctl(c->fd, VIDIOC_QUERYBUF, &buf)) return -1;
        struct v4l2_exportbuffer exp = {.type = fmt.type, .index = i, .plane = 0,
            .flags = O_RDWR | O_CLOEXEC};
        if (xioctl(c->fd, VIDIOC_EXPBUF, &exp)) return -1;
        c->buffers[i].dma_fd = exp.fd;
        c->buffers[i].length = plane.length;
        if (plane.length < c->sizeimage) { fprintf(stderr, "short exported buffer\n"); return -1; }
        MppBufferInfo info = {.type = MPP_BUFFER_TYPE_EXT_DMA, .fd = exp.fd,
            .size = plane.length, .index = (int)i};
        MPP_RET ret = mpp_buffer_import_with_tag(NULL, &info, &c->buffers[i].imported,
                                               MODULE_TAG, __func__);
        if (ret) { fprintf(stderr, "mpp_buffer_import index=%u ret=%d\n", i, ret); return -1; }
        fprintf(stderr, "IMPORT index=%u export_fd=%d mpp_fd=%d length=%zu raw_map=NO\n",
                i, exp.fd, mpp_buffer_get_fd(c->buffers[i].imported), (size_t)plane.length);
        if (queue_buffer(c, i)) return -1;
    }
    return 0;
}
static int encoder_init(camera *c)
{
    MPP_RET ret = mpp_create(&c->ctx, &c->api);
    if (ret) { fprintf(stderr, "mpp_create ret=%d\n", ret); return -1; }
    RK_S64 timeout = 100;
    if (c->api->control(c->ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout)) return -1;
    if ((ret = mpp_init(c->ctx, MPP_CTX_ENC, MPP_VIDEO_CodingAVC))) {
        fprintf(stderr, "mpp_init ret=%d\n", ret); return -1;
    }
    if (mpp_enc_cfg_init(&c->cfg) || c->api->control(c->ctx, MPP_ENC_GET_CFG, c->cfg)) return -1;
#define SET_CFG(key, value) do { \
    MPP_RET cfg_ret = mpp_enc_cfg_set_s32(c->cfg, key, (value)); \
    if (cfg_ret) { fprintf(stderr, "config %s ret=%d\n", key, cfg_ret); return -1; } \
} while (0)
    SET_CFG("prep:width", c->width);
    SET_CFG("prep:height", c->height);
    SET_CFG("prep:hor_stride", c->stride);
    SET_CFG("prep:ver_stride", c->vstride);
    SET_CFG("prep:format", MPP_FMT_YUV420SP);
    SET_CFG("rc:mode", MPP_ENC_RC_MODE_CBR);
    SET_CFG("rc:bps_target", c->config->bitrate);
    SET_CFG("rc:bps_max", c->config->bitrate + c->config->bitrate / 16);
    SET_CFG("rc:bps_min", c->config->bitrate - c->config->bitrate / 16);
    SET_CFG("rc:fps_in_flex", 0);
    SET_CFG("rc:fps_in_num", c->config->fps_num);
    SET_CFG("rc:fps_in_denorm", c->config->fps_den);
    SET_CFG("rc:fps_out_flex", 0);
    SET_CFG("rc:fps_out_num", c->config->fps_num);
    SET_CFG("rc:fps_out_denorm", c->config->fps_den);
    SET_CFG("rc:gop", c->config->gop);
    SET_CFG("rc:drop_mode", 0);
    SET_CFG("codec:type", MPP_VIDEO_CodingAVC);
    SET_CFG("h264:profile", 66);
    SET_CFG("h264:level", 42);
    SET_CFG("h264:cabac_en", 0);
    SET_CFG("h264:trans8x8", 0);
    SET_CFG("split:mode", 0);
#undef SET_CFG
    if ((ret = c->api->control(c->ctx, MPP_ENC_SET_CFG, c->cfg))) {
        fprintf(stderr, "MPP_ENC_SET_CFG ret=%d\n", ret); return -1;
    }
    MppEncHeaderMode header = MPP_ENC_HEADER_MODE_EACH_IDR;
    if (c->api->control(c->ctx, MPP_ENC_SET_HEADER_MODE, &header)) return -1;
    fprintf(stderr, "ENCODER %s baseline level4.2 bps=%u gop=%u fps=%u/%u no-RGA one-inflight\n",
            c->config->device, c->config->bitrate, c->config->gop,
            c->config->fps_num, c->config->fps_den);
    return 0;
}
static bool annexb_has_idr(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i + 4 < size; ++i) {
        if (!data[i] && !data[i + 1]) {
            size_t pos = data[i + 2] == 1 ? i + 3 :
                         (!data[i + 2] && data[i + 3] == 1 ? i + 4 : size);
            if (pos < size && (data[pos] & 31) == 5) return true;
        }
    }
    return false;
}
static int encode_one(camera *c, unsigned index, int64_t pts, double *encode_ms)
{
    MppFrame frame = NULL;
    if (mpp_frame_init(&frame)) return -1;
    mpp_frame_set_width(frame, c->width);
    mpp_frame_set_height(frame, c->height);
    mpp_frame_set_hor_stride(frame, c->stride);
    mpp_frame_set_ver_stride(frame, c->vstride);
    mpp_frame_set_fmt(frame, MPP_FMT_YUV420SP);
    mpp_frame_set_pts(frame, pts);
    mpp_frame_set_buffer(frame, c->buffers[index].imported);
    if (atomic_exchange(&c->net.request_idr, false))
        c->api->control(c->ctx, MPP_ENC_SET_IDR_FRAME, NULL);
    double start = mono();
    MPP_RET ret = c->api->encode_put_frame(c->ctx, frame);
    mpp_frame_deinit(&frame);
    if (ret) { fprintf(stderr, "encode_put_frame ret=%d\n", ret); return -1; }
    /* Baseline single-inflight: no second input until complete output received.
     * Never return the current raw buffer on a timeout; destroy MPP first.
     */
    for (;;) {
        MppPacket packet = NULL;
        ret = c->api->encode_get_packet(c->ctx, &packet);
        if (ret) { fprintf(stderr, "encode_get_packet error ret=%d\n", ret); return -1; }
        if (!packet) {
            if (mono() - start < 2.0 && !camera_stopping(c)) continue;
            fprintf(stderr, "encode_get_packet timeout\n"); return -1;
        }
        bool end = !mpp_packet_is_partition(packet) || mpp_packet_is_eoi(packet);
        if (!end) {
            fprintf(stderr, "unexpected split packet; refusing premature QBUF\n");
            mpp_packet_deinit(&packet); return -1;
        }
        const uint8_t *data = mpp_packet_get_pos(packet);
        size_t size = mpp_packet_get_length(packet);
        if (!data || !size || mpp_packet_get_pts(packet) != pts) {
            fprintf(stderr, "invalid packet size/PTS (input=%" PRId64 ", packet=%" PRId64 ")\n",
                    pts, (int64_t)mpp_packet_get_pts(packet));
            mpp_packet_deinit(&packet); return -1;
        }
        int failed = 0;
        if (c->output && fwrite(data, 1, size, c->output) != size) failed = 1;
        if (!failed && network_packet(c, data, size, annexb_has_idr(data, size), pts)) failed = 1;
        mpp_packet_deinit(&packet);
        *encode_ms = (mono() - start) * 1000;
        return failed ? -1 : 0;
    }
}
static void cleanup(camera *c)
{
    net_destroy(&c->net);
    /* Reset/destroy encoder before driver buffers can be reused/freed. */
    if (c->ctx) { c->api->reset(c->ctx); mpp_destroy(c->ctx); c->ctx = NULL; }
    if (c->cfg) mpp_enc_cfg_deinit(c->cfg);
    if (c->streaming) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        ioctl(c->fd, VIDIOC_STREAMOFF, &type);
    }
    for (unsigned i = 0; i < c->count; ++i) {
        if (c->buffers[i].imported) mpp_buffer_put(c->buffers[i].imported);
        if (c->buffers[i].dma_fd >= 0) close(c->buffers[i].dma_fd);
    }
    if (c->fd >= 0) {
        struct v4l2_requestbuffers req = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
            .memory = V4L2_MEMORY_MMAP, .count = 0};
        ioctl(c->fd, VIDIOC_REQBUFS, &req);
        close(c->fd);
    }
    if (c->output) fclose(c->output);
}
static int run_stream(const camera_config_t *config,
                      const atomic_bool *stop_requested,
                      unsigned long limit, const char *output)
{
    /* This minimal adapter preserves the validated 1080p60 baseline profile.
     * Reject unsupported modes rather than silently ignoring config fields.
     */
    if (!config || !config->device || !config->bind_host || !config->tcp_port ||
        config->width != 1920 || config->height != 1080 ||
        config->fps_num != 60 || config->fps_den != 1 ||
        config->pixel_format != V4L2_PIX_FMT_NV12 ||
        config->bitrate == 0 || config->bitrate > 100000000 ||
        config->gop == 0 || config->gop > 10000 ||
        config->capture_buffers < 4 || config->capture_buffers > MAX_BUFFERS ||
        config->max_pending < 1 || config->max_pending > 16) {
        /* max_pending validated for future multi-inflight support;
         * current baseline profile uses single inflight only. */
        fprintf(stderr, "invalid/unsupported camera configuration\n");
        return EXIT_FAILURE;
    }
    const char *device = config->device, *host = config->bind_host;
    unsigned long port = config->tcp_port;
    camera c = {.fd = -1, .config = config, .stop_requested = stop_requested,
                .width = config->width, .height = config->height, .first_pts = -1,
                .net = {.listener = -1}};
    atomic_init(&c.net.stop, false);
    atomic_init(&c.net.request_idr, false);
    atomic_init(&c.net.generation, 0);
    atomic_init(&c.net.sent_bytes, 0);
    atomic_init(&c.net.discarded, 0);
    atomic_init(&c.net.connections, 0);
    for (unsigned i = 0; i < MAX_BUFFERS; ++i) c.buffers[i].dma_fd = -1;
    int result = 1;
    uint64_t encoded = 0, capture_errors = 0, sequence_gaps = 0;
    uint32_t last_seq = 0;
    bool got_seq = false;
    double start = mono(), start_cpu = cpu_seconds(), last = start, last_cpu = start_cpu;
    double enc_sum = 0, enc_max = 0;
    if (output) {
        c.output = fopen(output, "wbx");
        if (!c.output) { perror(output); goto done; }
    }
    if (net_init(&c.net, host, (unsigned)port)) { perror("net_init"); goto done; }
    if (capture_init(&c, device) || encoder_init(&c)) goto done;
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(c.fd, VIDIOC_STREAMON, &type)) goto done;
    c.streaming = true;
    start = last = mono();
    start_cpu = last_cpu = cpu_seconds();
    fprintf(stderr, "START pid=%d tcp=%s:%lu mpegts-h264 buffers=%u; no CPU NV12 access\n",
            getpid(), host, port, c.count);
    while (!camera_stopping(&c) && (!limit || encoded < limit)) {
        struct pollfd pfd = {.fd = c.fd, .events = POLLIN};
        int rc = poll(&pfd, 1, 3000);
        if (rc < 0 && errno == EINTR) continue;
        if (rc <= 0 || (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            fprintf(stderr, "capture poll timeout/error rc=%d revents=%x\n", rc, pfd.revents);
            goto done;
        }
        struct v4l2_plane plane = {0};
        struct v4l2_buffer buf = {.type = type, .memory = V4L2_MEMORY_MMAP,
            .length = 1, .m.planes = &plane};
        if (xioctl(c.fd, VIDIOC_DQBUF, &buf)) goto done;
        if (buf.index >= c.count || plane.data_offset || plane.bytesused < c.sizeimage ||
            (buf.flags & V4L2_BUF_FLAG_ERROR)) {
            fprintf(stderr, "capture invalid index=%u bytes=%u offset=%u flags=%x\n",
                    buf.index, plane.bytesused, plane.data_offset, buf.flags);
            ++capture_errors;
            goto done;
        }
        if (got_seq && buf.sequence != last_seq + 1) sequence_gaps += (uint32_t)(buf.sequence - last_seq - 1);
        got_seq = true;
        last_seq = buf.sequence;
        int64_t pts = (int64_t)buf.timestamp.tv_sec * 1000000 + buf.timestamp.tv_usec;
        double enc_ms = 0;
        if (encode_one(&c, buf.index, pts, &enc_ms)) goto done;
        if (queue_buffer(&c, buf.index)) goto done;
        ++encoded;
        enc_sum += enc_ms;
        if (enc_ms > enc_max) enc_max = enc_ms;
        if (encoded % 100 == 0) {
            double now = mono(), cpu = cpu_seconds();
            fprintf(stderr, "METRIC cpu_scope=process device=%s frames=%" PRIu64 " fps=%.3f cpu_pct=%.2f enc_mean_ms=%.3f enc_max_ms=%.3f seq_gaps=%" PRIu64 " tcp_bytes=%llu net_resets=%llu\n",
                    device, encoded, 100.0 / (now - last), 100 * (cpu - last_cpu) / (now - last),
                    enc_sum / 100, enc_max, sequence_gaps,
                    atomic_load(&c.net.sent_bytes), atomic_load(&c.net.discarded));
            last = now; last_cpu = cpu; enc_sum = enc_max = 0;
        }
    }
    result = 0;
done:
    {
        double elapsed = mono() - start;
        fprintf(stderr, "FINAL device=%s result=%d frames=%" PRIu64 " elapsed=%.3f fps=%.3f cpu_pct=%.2f capture_errors=%" PRIu64 " seq_gaps=%" PRIu64 "\n",
                device, result, encoded, elapsed, elapsed > 0 ? encoded / elapsed : 0,
                elapsed > 0 ? 100 * (cpu_seconds() - start_cpu) / elapsed : 0,
                capture_errors, sequence_gaps);
    }
    cleanup(&c);
    return result;
}

int mpp_zero_copy_run(const camera_config_t *config,
                      const atomic_bool *stop_requested)
{
    return run_stream(config, stop_requested, 0, NULL);
}

#ifndef MPP_ZERO_COPY_LIBRARY
static void usage(const char *name)
{
    fprintf(stderr, "Usage: %s [-d /dev/video11] [-p 5100] [-H 169.254.27.40] [-n frames] [-o test.h264]\n"
        "TCP server: MPEG-TS/H264 with capture PTS; default infinite capture.\n", name);
}
static int number(const char *text, unsigned long max, unsigned long *out)
{
    char *end;
    errno = 0;
    unsigned long v = strtoul(text, &end, 10);
    if (!*text || *text == '-' || *end || errno || v > max) return -1;
    *out = v;
    return 0;
}
int main(int argc, char **argv)
{
    const char *device = "/dev/video11", *host = "169.254.27.40", *output = NULL;
    unsigned long port = 5100, limit = 0;
    int opt;
    while ((opt = getopt(argc, argv, "d:p:H:n:o:h")) != -1) {
        switch (opt) {
        case 'd': device = optarg; break;
        case 'H': host = optarg; break;
        case 'o': output = optarg; break;
        case 'p': if (number(optarg, 65535, &port) || !port) return 2; break;
        case 'n': if (number(optarg, 1000000000, &limit)) return 2; break;
        default: usage(argv[0]); return opt == 'h' ? 0 : 2;
        }
    }
    if (optind != argc) { usage(argv[0]); return 2; }
    mpp_stream_install_signal_handlers();
    const camera_config_t config = {
        .enable = 1, .device = device, .bind_host = host, .tcp_port = port,
        CAMERA_VIDEO_DEFAULTS,
    };
    /* Preserve the original standalone program's four-buffer default. */
    camera_config_t standalone = config;
    standalone.capture_buffers = 4;
    return run_stream(&standalone, NULL, limit, output);
}
#endif
