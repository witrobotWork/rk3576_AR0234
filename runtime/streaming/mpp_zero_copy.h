#ifndef AR0234_MPP_ZERO_COPY_H
#define AR0234_MPP_ZERO_COPY_H
#include <stdatomic.h>
#include "camera_config.h"
/* Install once in main(), before any camera threads. */
void mpp_stream_install_signal_handlers(void);
int mpp_stream_stop_requested(void);
int mpp_zero_copy_run(const camera_config_t *config,
                      const atomic_bool *stop_requested);
#endif
