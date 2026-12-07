#define _GNU_SOURCE
/* Proposed integration; compile with mpp_zero_copy.c -DMPP_ZERO_COPY_LIBRARY. */
#include "mpp_zero_copy.h"
#include <string.h>
#include <sys/stat.h>

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct camera_runtime camera_runtime_t;
typedef struct captured_frame captured_frame_t;
typedef struct encoded_packet encoded_packet_t;

typedef struct {
    const camera_config_t *config; /* Immutable, valid until all joins complete. */
    atomic_bool stop_requested;
    int result;                    /* Written by worker; read after pthread_join. */
    /* TODO: per-channel counters, failure reason, monotonic timestamps. */
} camera_worker_args_t;

/* Future lifecycle interfaces: no definitions in this design-only file. */
int camera_config_validate(const camera_config_t *items, size_t count);
int camera_runtime_create(const camera_config_t *config, camera_runtime_t **out);
int camera_aiq_attach(camera_runtime_t *runtime);
int camera_v4l2_init(camera_runtime_t *runtime);
int camera_mpp_init(camera_runtime_t *runtime);
int camera_tcp_listen(camera_runtime_t *runtime);
int camera_capture_start(camera_runtime_t *runtime);
int camera_capture_dequeue(camera_runtime_t *runtime, captured_frame_t **out);
int camera_mpp_submit(camera_runtime_t *runtime, captured_frame_t *frame);
int camera_mpp_drain(camera_runtime_t *runtime, encoded_packet_t **out);
int camera_capture_requeue_completed(camera_runtime_t *runtime);
int camera_tcp_send_nonblocking(camera_runtime_t *runtime,
                                const encoded_packet_t *packet);
int camera_collect_metrics(camera_runtime_t *runtime);
void camera_runtime_destroy(camera_runtime_t *runtime);
void *camera_worker(void *opaque); /* Fixed pthread entry point for every slot. */

void *camera_worker(void *opaque)
{
    camera_worker_args_t *args = opaque;
    /* Per-channel V4L2/MPP/TCP state lives inside run_stream().
     * AIQ/DTS must already be configured; no automatic ISP reset here.
     */
    args->result = mpp_zero_copy_run(args->config, &args->stop_requested);
    return NULL;
}

int main(void)
{
    pthread_t threads[CAMERA_MAX_CHANNELS];
    camera_worker_args_t workers[CAMERA_MAX_CHANNELS];
    int started[CAMERA_MAX_CHANNELS] = {0};
    int result = EXIT_SUCCESS;

    /* Reject duplicate devices and bind endpoints before opening any camera. */
    for (size_t i = 0; i < CAMERA_CONFIG_COUNT; ++i) {
        if (!camera_config[i].enable) continue;
        const camera_config_t *a = &camera_config[i];
        struct stat sa;
        if (!a->device || !a->bind_host || !a->tcp_port ||
            stat(a->device, &sa) || !S_ISCHR(sa.st_mode))
            return EXIT_FAILURE;
        for (size_t j = 0; j < i; ++j) {
            if (!camera_config[j].enable) continue;
            const camera_config_t *b = &camera_config[j];
            struct stat sb;
            if (stat(b->device, &sb) || sa.st_rdev == sb.st_rdev ||
                (a->tcp_port == b->tcp_port &&
                 (!strcmp(a->bind_host, b->bind_host) ||
                  !strcmp(a->bind_host, "0.0.0.0") ||
                  !strcmp(b->bind_host, "0.0.0.0"))))
                return EXIT_FAILURE;
        }
    }
    mpp_stream_install_signal_handlers();
    for (size_t i = 0; i < CAMERA_CONFIG_COUNT; ++i) {
        if (!camera_config[i].enable)
            continue;
        workers[i].config = &camera_config[i];
        atomic_init(&workers[i].stop_requested, 0);
        workers[i].result = -ENOSYS;
        int rc = pthread_create(&threads[i], NULL, camera_worker, &workers[i]);
        if (rc != 0) {
            fprintf(stderr, "%s: pthread_create error=%d\n", camera_config[i].name, rc);
            result = EXIT_FAILURE;
            continue;
        }
        started[i] = 1;
    }
    /* SIGINT/SIGTERM stops all workers; one failed lane does not stop siblings. */
    for (size_t i = 0; i < CAMERA_CONFIG_COUNT; ++i) {
        if (!started[i])
            continue;
        int rc;
        do {
            struct timespec deadline;
            if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
                rc = errno;
                break;
            }
            deadline.tv_sec += 5;
            rc = pthread_timedjoin_np(threads[i], NULL, &deadline);
            /* A live stream is unbounded; enforce the timeout only on stop. */
        } while (rc == ETIMEDOUT && !mpp_stream_stop_requested());
        if (rc != 0) {
            if (rc == ETIMEDOUT)
                fprintf(stderr, "%s: join timeout; worker may be stuck\n",
                        camera_config[i].name);
            else
                fprintf(stderr, "%s: join error=%d\n", camera_config[i].name, rc);
            atomic_store(&workers[i].stop_requested, true);
            result = EXIT_FAILURE;
            continue; /* result is not safe to read until the worker is joined. */
        }
        if (workers[i].result != 0) {
            fprintf(stderr, "%s: join=%d worker=%d\n",
                    camera_config[i].name, rc, workers[i].result);
            result = EXIT_FAILURE;
        }
    }
    return result;
}
