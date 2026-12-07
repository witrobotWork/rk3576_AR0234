#!/bin/bash
# Run only after an unexpected MPP service failure, never after a normal stop.
set -euo pipefail
echo 'AR0234 MPP failed: restoring existing ar0234-preview.sh on TCP port 5000' >&2
sleep 2
if systemctl is-active --quiet ar0234-preview.service; then
    exit 0
fi
if systemctl cat ar0234-preview.service >/dev/null 2>&1; then
    systemctl start ar0234-preview.service
else
    systemd-run --unit=ar0234-preview --collect \
        --property=KillMode=control-group --property=TimeoutStopSec=8 \
        /bin/bash /opt/ar0234/ar0234-preview.sh
fi
systemctl is-active ar0234-preview.service
