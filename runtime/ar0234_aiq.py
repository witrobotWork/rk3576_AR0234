#!/usr/bin/env python3
"""Run Rockchip AIQ for one AR0234 without changing other cameras."""
import ctypes as C
import errno
import fcntl
import json
import os
from pathlib import Path
import signal
import struct
import sys
import time

iq = Path(sys.argv[1]).resolve()
sensor = b'm00_b_ar0234 4-0010'
api = C.CDLL('librkaiq.so')

def bind(name, result, args):
    fn = getattr(api, name)
    fn.restype = result
    fn.argtypes = args
    return fn

preinit = bind('rk_aiq_uapi2_sysctl_preInit', C.c_int, [C.c_char_p, C.c_int, C.c_char_p])
initialize = bind('rk_aiq_uapi2_sysctl_init', C.c_void_p,
                  [C.c_char_p, C.c_char_p, C.c_void_p, C.c_void_p])
prepare = bind('rk_aiq_uapi2_sysctl_prepare', C.c_int,
               [C.c_void_p, C.c_uint32, C.c_uint32, C.c_int])
start = bind('rk_aiq_uapi2_sysctl_start', C.c_int, [C.c_void_p])
stop = bind('rk_aiq_uapi2_sysctl_stop', C.c_int, [C.c_void_p, C.c_bool])
deinit = bind('rk_aiq_uapi2_sysctl_deinit', None, [C.c_void_p])
set_wb_mode = bind('rk_aiq_uapi2_setWBMode', C.c_int, [C.c_void_p, C.c_int])

class WBGain(C.Structure):
    _fields_ = [(name, C.c_float) for name in ('r', 'gr', 'gb', 'b')]

set_wb_gain = bind('rk_aiq_uapi2_setMWBGain', C.c_int, [C.c_void_p, C.POINTER(WBGain)])

def checked(label, rc):
    print(label, rc, flush=True)
    if rc:
        raise RuntimeError(f'{label} failed: {rc}')

set_listen = bind('rk_aiq_uapi2_sysctl_setListenStrmStatus', None,
                  [C.c_void_p, C.c_bool])
get_wb_gain = bind('rk_aiq_uapi2_getWBGain', C.c_int,
                   [C.c_void_p, C.POINTER(WBGain)])
ctx = None
alive = True
settings_path = iq.parent / 'color-settings.json'
settings_mtime = None

def apply_settings():
    global settings_mtime
    if not settings_path.exists():
        return
    stamp = settings_path.stat().st_mtime_ns
    if stamp == settings_mtime:
        return
    settings = json.loads(settings_path.read_text())
    mode = settings.get('wb_mode', 'manual')
    checked('wb_mode', set_wb_mode(ctx, 0 if mode == 'auto' else 1))
    if mode == 'manual':
        values = settings.get('wb_gains', [1, 1, 1, 1])
        if len(values) != 4 or not all(0.5 <= float(x) <= 8 for x in values):
            raise ValueError('wb_gains must contain four gains in [0.5, 8]')
        checked('wb_gain', set_wb_gain(ctx, C.byref(WBGain(*values))))
    settings_mtime = stamp
    print('COLOR_SETTINGS', settings, flush=True)

def finish(_signum, _frame):
    global alive
    alive = False

signal.signal(signal.SIGTERM, finish)
signal.signal(signal.SIGINT, finish)
params = next('/dev/' + p.parent.name
              for p in Path('/sys/class/video4linux').glob('*/name')
              if p.read_text().strip() == 'rkisp-input-params')
fd = os.open(params, os.O_RDWR | os.O_NONBLOCK)
START, STOP = 0x08000001, 0x08000002

def subscription(event, enabled):
    fcntl.ioctl(fd, 0x4020565a if enabled else 0x4020565b,
                struct.pack('8I', event, 0, 0, 0, 0, 0, 0, 0))

def event_ready(expected):
    while True:
        event = bytearray(136)
        try:
            fcntl.ioctl(fd, 0x80885659, event)
        except OSError as error:
            # This vendor 6.1 tree returns ENOENT for an empty event queue.
            if error.errno in (errno.EAGAIN, errno.ENOENT):
                return False
            raise
        if struct.unpack_from('I', event)[0] == expected:
            return True

try:
    while alive:
        checked('preinit', preinit(sensor, 0, iq.name.encode()))
        ctx = initialize(sensor, str(iq.parent).encode(), None, None)
        if not ctx:
            raise RuntimeError('AIQ init returned NULL')
        running = False
        try:
            set_listen(ctx, False)
            checked('prepare', prepare(ctx, 1920, 1080, 0))
            subscription(START, True)
            subscription(STOP, True)
            settings_mtime = None
            print('AR0234_AIQ_WAITING', flush=True)
            while alive and not event_ready(START):
                time.sleep(0.05)
            if not alive:
                break
            checked('start', start(ctx))
            running = True
            apply_settings()
            print('AR0234_AIQ_READY', flush=True)
            while alive and not event_ready(STOP):
                apply_settings()
                time.sleep(0.05)
            wb = WBGain()
            if get_wb_gain(ctx, C.byref(wb)) == 0:
                print('FINAL_WB_GAINS', [wb.r, wb.gr, wb.gb, wb.b], flush=True)
        finally:
            if running:
                stop(ctx, False)
            subscription(START, False)
            subscription(STOP, False)
            deinit(ctx)
            ctx = None
finally:
    subscription(START, False)
    subscription(STOP, False)
    os.close(fd)
