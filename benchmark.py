"""Measure a fresh detect process including file I/O; verify its results after timing."""
import json
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

if len(sys.argv) not in (2, 3):
    sys.exit("Usage from kit directory: python3 benchmark.py MODEL [DEVICE]")
model = Path(sys.argv[1]).resolve(strict=True)
device = str(int(sys.argv[2])) if len(sys.argv) == 3 else "0"
Path("results").mkdir(exist_ok=True)
folder = Path(tempfile.mkdtemp(prefix="bench-", dir="results"))
print(folder, flush=True)
rates = []
for i in range(4):
    output = folder / f"run{i}.jsonl"
    command = ["build/detect", str(model), "coco.names", "sample.mp4", device, str(output)]
    with (folder / f"run{i}.log").open("wb") as log:
        start = time.monotonic()
        subprocess.run(command, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=120)
        seconds = time.monotonic() - start
    subprocess.run([sys.executable, "compare.py", "soc-reference.jsonl", str(output)], check=True)
    fps = 100 / seconds
    row = {"run": i, "warmup": i == 0, "seconds": seconds, "fps": fps}
    (folder / f"run{i}.json").write_text(json.dumps(row), encoding="utf-8")
    print(json.dumps(row), flush=True)
    if i > 0:
        rates.append(fps)
print(f"Median FPS = {statistics.median(rates):.2f}")
