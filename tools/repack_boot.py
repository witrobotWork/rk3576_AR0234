#!/usr/bin/env python3
"""Replace only the kernel in an unsigned Rockchip FIT backup."""
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys


def run(*args):
    return subprocess.check_output(args, text=True).strip()


def prop(image, node, name):
    return run("fdtget", str(image), node, name)


def payloads(image):
    raw = image.read_bytes()
    out = {}
    for name in run("fdtget", "-l", str(image), "/images").splitlines():
        node = "/images/" + name
        pos = int(prop(image, node, "data-position"))
        size = int(prop(image, node, "data-size"))
        if pos < 0 or size <= 0 or pos + size > len(raw):
            raise ValueError("Invalid FIT payload bounds: " + name)
        out[name] = raw[pos:pos + size]
        for child in run("fdtget", "-l", str(image), node).splitlines():
            child_node = node + "/" + child
            algo = prop(image, child_node, "algo")
            if algo != "sha256":
                raise ValueError("Unsupported FIT hash/signature: " + algo)
            expected = bytes(int(x, 16) for x in run(
                "fdtget", "-t", "bx", str(image), child_node, "value"
            ).split())
            if hashlib.sha256(out[name]).digest() != expected:
                raise ValueError("FIT hash mismatch: " + name)
    return out


source, kernel, mkimage, output, work = map(Path, sys.argv[1:])
if output.exists() or work.exists():
    raise SystemExit("Output/work directory already exists; refusing overwrite")
for conf in run("fdtget", "-l", str(source), "/configurations").splitlines():
    node = "/configurations/" + conf
    for child in run("fdtget", "-l", str(source), node).splitlines():
        properties = run("fdtget", "-p", str(source), node + "/" + child).splitlines()
        if not child.startswith("signature") or "value" in properties:
            raise SystemExit("Signed/nested FIT configuration requires separate handling")
original = payloads(source)
if "kernel" not in original:
    raise SystemExit("No kernel payload")
work.mkdir(parents=True)
template = work / "template.dtb"
template.write_bytes(source.read_bytes())
for name, data in original.items():
    if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
        raise ValueError("Unsafe FIT payload name")
    (work / name).write_bytes(kernel.read_bytes() if name == "kernel" else data)
    subprocess.run(["fdtput", "-t", "s", str(template), "/images/" + name,
                    "data", "INCBIN_" + name], check=True)
its = run("dtc", "-I", "dtb", "-O", "dts", str(template))
its = re.sub(r"^\s*(timestamp|data-size|data-position|value)\s*=.*?;\s*$",
             "", its, flags=re.MULTILINE)
for name in original:
    its = its.replace('"INCBIN_' + name + '"',
                      '/incbin/("' + str(work / name) + '")')
its_path = work / "boot.its"
its_path.write_text(its)
subprocess.run([str(mkimage), "-E", "-p", "0x1000", "-f", str(its_path),
                str(output)], check=True)
updated = payloads(output)
assert updated.keys() == original.keys()
for name, data in updated.items():
    assert data == (kernel.read_bytes() if name == "kernel" else original[name])
if output.stat().st_size > source.stat().st_size:
    raise ValueError("New FIT exceeds backed-up boot partition size")
report = {
    "output": str(output),
    "size": output.stat().st_size,
    "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
    "payload_sha256": {name: hashlib.sha256(data).hexdigest()
                       for name, data in updated.items()},
    "unchanged_payloads": [name for name in original if name != "kernel"],
}
output.with_suffix(".json").write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps(report, indent=2))
