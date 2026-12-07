#!/bin/bash
# Keep capture on the v4l2-ctl path validated for this RK3576 BSP.
# Run under a process-group supervisor so either child can be stopped together.
set -euo pipefail
BOARD_ADDRESS=${BOARD_ADDRESS:-169.254.27.40}
PORT=${PORT:-5000}
DEVICE=${DEVICE:-/dev/video11}
COUNT=${COUNT:-0}
DESTINATION=${DESTINATION:-tcp}
test -c "$DEVICE"
sink=(tcpserversink "host=$BOARD_ADDRESS" "port=$PORT" sync=false)
if [ "$DESTINATION" = probe ]; then
    sink=(fakesink sync=false)
fi
capture=(v4l2-ctl -d "$DEVICE"
    --set-fmt-video=width=1920,height=1080,pixelformat=NV12
    --stream-mmap=4 --stream-to=-)
if [ "$COUNT" -gt 0 ]; then
    capture+=("--stream-count=$COUNT")
fi
export GST_REGISTRY_FORK=no
"${capture[@]}" |
gst-launch-1.0 -e fdsrc fd=0 blocksize=3110400 ! \
    rawvideoparse format=nv12 width=1920 height=1080 framerate=60/1 ! \
    queue max-size-buffers=2 max-size-bytes=0 max-size-time=0 leaky=downstream ! \
    mpph264enc bps=8000000 gop=15 max-pending=2 profile=baseline \
        level=4.2 header-mode=each-idr ! \
    h264parse config-interval=-1 ! mpegtsmux alignment=7 ! "${sink[@]}"
