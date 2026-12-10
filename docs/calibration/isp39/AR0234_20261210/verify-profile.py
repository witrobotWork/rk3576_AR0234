#!/usr/bin/env python3
"""Read-only boot verification; never reapplies settings during live tuning."""
import argparse
import json
from pathlib import Path
import socket
import struct
import time
import zlib

HERE = Path(__file__).resolve().parent

class Client:
    def __enter__(self):
        self.s = socket.create_connection(("127.0.0.1", 5543), timeout=4)
        self.s.settimeout(4)
        return self
    def __exit__(self, *args):
        self.s.close()
    def take(self, count):
        data = b""
        while len(data) < count:
            part = self.s.recv(count - len(data))
            if not part:
                raise RuntimeError("ToolServer disconnected")
            data += part
        return data
    def get(self, path):
        payload = json.dumps([{"op": "get", "path": path}],
                             separators=(",", ":")).encode()
        data = struct.pack("<IIIH", 1, len(payload), zlib.crc32(payload) & 0xffffffff, 0)
        self.s.sendall(struct.pack("<8sHH8sH48sH", b"ISP_ON", 0x11, 0,
                       b"v3.5.5", len(data), data.ljust(48, b"\0"), sum(data) & 65535))
        self.s.sendall(payload)
        tag, typ, cid, ver, length, data, checksum = struct.unpack(
            "<8sHH8sH48sH", self.take(72))
        error, aiq, count, crc = struct.unpack_from("<HHII", data)
        if typ != 0x11 or error != 0xe0 or aiq != 0xff00 or not 0 < count < 1048576:
            raise RuntimeError("Unexpected ToolServer response header")
        body, note = self.take(count), self.take(128)
        if zlib.crc32(body + note) & 0xffffffff != crc:
            raise RuntimeError("ToolServer response CRC mismatch")
        # Manual CCM returns uninitialized bytes in its automatic illumination
        # status string. Do not use accmStatus; numeric stMan is verified below.
        result = json.loads(body.decode("utf-8", errors="replace"), strict=False)
        if result[0]["path"] != path:
            raise RuntimeError("ToolServer response path mismatch")
        return result[0]["value"]

def same(a, b):
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return abs(a - b) <= 0.00001
    return a == b

def collect(expected):
    checks = {}
    with Client() as c:
        a = c.get("/uapi/0/ae_uapi/attr/commCtrl")
        e = c.get("/uapi/0/ae_uapi/queryExpInfo")
        b = c.get("/uapi/0/blc_uapi/attr")
        bi = c.get("/uapi/0/blc_uapi/info")
        w = c.get("/uapi/0/awb_uapi/attr/wbGainCtrl")
        g = c.get("/uapi/0/gamma_uapi/attr")
        gi = c.get("/uapi/0/gamma_uapi/info")
        m = c.get("/uapi/0/ccm_uapi/attr")
        mi = c.get("/uapi/0/ccm_uapi/info")
        d = c.get("/uapi/0/drc_uapi/attr")
        di = c.get("/uapi/0/drc_uapi/info")
    exp = e["linExpInfo"]["expParam"]
    checks["ae_manual"] = a["sw_aeT_opt_mode"] == expected["ae_mode"]
    checks["ae_manual_parameters"] = same(a["meCtrl"]["linMe"], expected["ae_manual"])
    checks["actual_time"] = abs(exp["integration_time"] - 0.01) < 0.0001
    checks["actual_gains"] = all(abs(exp[k] - 1) < 0.00001
                               for k in ("analog_gain", "digital_gain", "isp_dgain"))
    checks["fps"] = abs(e["fps"] - expected["fps"]) < 0.2
    checks["wb"] = (w["byPass"] == 0 and w["opMode"] == "RK_AIQ_OP_MODE_MANUAL"
                    and w["manualPara"]["mode"] == "mwb_mode_wbgain"
                    and same(w["manualPara"]["cfg"]["manual_wbgain"], expected["wb_gains"]))
    for name, attr, info in (("blc", b, bi), ("gamma", g, gi), ("drc", d, di)):
        checks[name + "_control"] = all(
            x["en"] == 1 and x["bypass"] == 0 and x["opMode"] == "RK_AIQ_OP_MODE_AUTO"
            for x in (attr, info))
    checks["blc_config"] = same(b["stAuto"]["dyn"][0], expected["blc_dyn50"])
    checks["blc_actual"] = same(bi["stMan"]["dyn"], expected["blc_dyn50"])
    gd = expected["gamma_dyn50"]
    checks["gamma_config"] = same(g["stAuto"]["dyn"][0], gd)
    checks["gamma_actual"] = same(
        gi["stMan"]["dyn"], {k: v for k, v in gd.items() if k != "iso"})
    checks["ccm_control"] = all(
        x["en"] == 1 and x["bypass"] == 0 and x["opMode"] == "RK_AIQ_OP_MODE_MANUAL"
        for x in (m, mi))
    checks["ccm_config"] = same(m["stMan"], expected["ccm_stMan"])
    checks["ccm_actual"] = same(mi["stMan"], expected["ccm_stMan"])
    checks["drc_config"] = same(d["stAuto"]["dyn"][0], expected["drc_dyn50"])
    checks["drc_tone_actual"] = same(
        di["stMan"]["dyn"]["preProc"]["toneCurveCtrl"],
        expected["drc_dyn50"]["preProc"]["toneCurveCtrl"])
    return {"checks": checks, "all_passed": all(checks.values()),
            "exposure": exp, "fps": e["fps"]}

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--timeout", type=float, default=25)
    args = parser.parse_args()
    expected = json.loads((HERE / "expected-profile.json").read_text())
    deadline = time.monotonic() + args.timeout
    result = {}
    while True:
        try:
            result = collect(expected)
            if result["all_passed"]:
                result["boot_id"] = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
                tmp = HERE / "last-verified.json.tmp"
                tmp.write_text(json.dumps(result, indent=2) + "\n")
                tmp.replace(HERE / "last-verified.json")
                print("PROFILE_VERIFIED", json.dumps(result), flush=True)
                return
            print("PROFILE_PENDING", json.dumps(result["checks"]), flush=True)
        except (OSError, RuntimeError, ValueError, KeyError) as exc:
            print("PROFILE_WAIT", str(exc), flush=True)
        if time.monotonic() >= deadline:
            raise SystemExit("Boot profile verification failed: " + json.dumps(result))
        time.sleep(0.5)

if __name__ == "__main__":
    main()
