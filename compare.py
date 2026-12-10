"""Exact per-frame parity check for a fixed model and input."""
import json
import sys
from pathlib import Path


def load(path):
    records = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        row = json.loads(line)
        frame = row["frame"]
        if frame in records:
            raise ValueError(f"{path}: duplicate frame {frame}")
        records[frame] = sorted((box["class_id"], tuple(box["xyxy"]), box["score"])
                                for box in row["detections"])
    if not records:
        raise ValueError(f"{path}: empty result")
    return records


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("Usage: python3 compare.py reference.jsonl actual.jsonl")
    expected = load(sys.argv[1])
    actual = load(sys.argv[2])
    different = sorted(i for i in expected.keys() | actual.keys()
                       if expected.get(i) != actual.get(i))
    if different:
        sys.exit(f"Mismatch: {len(different)} frames. First IDs: {different[:10]}")
    print(f"PASS frames={len(actual)} boxes={sum(map(len, actual.values()))}")
