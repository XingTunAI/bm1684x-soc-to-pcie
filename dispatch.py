"""Dispatch local files to one process per BM1684X. Each file stays on one card."""
import argparse
import json
import multiprocessing
import os
import tempfile
import time
from collections import deque
from concurrent.futures import FIRST_COMPLETED, ProcessPoolExecutor, wait
from contextlib import ExitStack, closing
from pathlib import Path

from port_api import ROOT, detect


def process_video(model, names, video, device, target):
    started = time.monotonic()
    frames = boxes = 0
    partial = target.with_suffix(".partial")
    with partial.open("x", encoding="utf-8") as stream:
        with closing(detect(model, names, video, device)) as records:
            for row in records:
                stream.write(json.dumps(row, separators=(",", ":")) + "\n")
                frames += 1
                boxes += len(row["detections"])
    partial.rename(target)
    return dict(pid=os.getpid(), start=started, end=time.monotonic(),
                frames=frames, boxes=boxes, status="completed")


def devices_arg(value):
    try:
        ids = [int(part) for part in value.split(",")]
    except ValueError:
        raise argparse.ArgumentTypeError("Use comma-separated integer IDs")
    if len(set(ids)) != len(ids) or any(i < 0 or i > 2147483647 for i in ids):
        raise argparse.ArgumentTypeError("Use distinct nonnegative device IDs")
    if Path("/dev/bm-sophon0").exists():
        for i in ids:
            if not Path(f"/dev/bm-sophon{i}").exists():
                raise argparse.ArgumentTypeError(f"Missing /dev/bm-sophon{i}")
    elif Path("/dev/bm-tpu0").exists() and ids != [0]:
        raise argparse.ArgumentTypeError("Use device 0 on this SoC")
    return ids


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--names", type=Path, default=ROOT / "coco.names")
    parser.add_argument("--devices", type=devices_arg, default="0")
    parser.add_argument("--output", type=Path, default=ROOT / "results")
    parser.add_argument("videos", type=Path, nargs="+")
    args = parser.parse_args()
    for path in [ROOT / "build/libport.so", args.model, args.names, *args.videos]:
        if not path.is_file():
            parser.error(f"File missing: {path}")
    args.output.mkdir(parents=True, exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="dispatch-", dir=args.output))
    print(f"Results: {folder}", flush=True)
    jobs = [dict(job=i, video=str(video), status="queued") for i, video in enumerate(args.videos)]
    queue = deque(jobs)
    active = {}

    def save():
        temp = folder / "summary.tmp"
        temp.write_text(json.dumps(jobs, indent=2, ensure_ascii=False), encoding="utf-8")
        temp.replace(folder / "summary.json")

    def assign(device):
        if not queue:
            return
        job = queue.popleft()
        name = "job%03d-dev%d.jsonl" % (job["job"], device)
        job.update(device=device, output=name, status="running")
        future = pools[device].submit(process_video, args.model, args.names,
                                      job["video"], device, folder / name)
        active[future] = job

    with ExitStack() as stack:
        context = multiprocessing.get_context("spawn")
        pools = {i: stack.enter_context(ProcessPoolExecutor(1, mp_context=context))
                 for i in args.devices}
        for device in args.devices:
            assign(device)
        save()
        while active:
            done, _ = wait(active, return_when=FIRST_COMPLETED)
            for future in done:
                job = active.pop(future)
                try:
                    job.update(future.result())
                except Exception as exc:
                    job.update(status="failed", error=str(exc))
                else:
                    assign(job["device"])
                print(json.dumps(job, ensure_ascii=False), flush=True)
                save()
    for job in queue:
        job["status"] = "unassigned"
    save()
    return int(any(job["status"] != "completed" for job in jobs))


if __name__ == "__main__":
    raise SystemExit(main())
