#!/usr/bin/env bash
set -euo pipefail
if [[ $# -lt 1 || $# -gt 2 || ! -f "$1" || ! ${2:-0} =~ ^[0-9]+$ ]]; then
  echo "Usage: bash run.sh /path/to/yolov8s_int8_1b.bmodel [device_id]" >&2
  exit 2
fi
model=$(realpath "$1")
device=${2:-0}
cd "$(dirname "$0")"
if [[ $(sha256sum "$model" | cut -d " " -f1) != b09b7c5bc0a8c18c67f839c33551ba35fa37748d10eafb6a8f9d41ee87f086b4 ]]; then
  echo "This reference check needs the tested YOLOv8s BM1684X model. See the guide for custom models." >&2
  exit 2
fi
[[ -x build/detect ]] || bash build.sh
mkdir -p results
out=$(mktemp -d "results/dev${device}.XXXXXX")
echo "Results: $out"
if ! build/detect "$model" coco.names sample.mp4 "$device" "$out/detections.jsonl" >"$out/run.log" 2>&1; then
  tail -20 "$out/run.log" >&2
  exit 1
fi
python3 compare.py soc-reference.jsonl "$out/detections.jsonl" | tee "$out/check.txt"
