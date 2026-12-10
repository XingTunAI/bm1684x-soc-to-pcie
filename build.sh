#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
sdk=/opt/sophon
lib=$sdk/libsophon-current
opencv=$sdk/sophon-opencv-latest
ffmpeg=$sdk/sophon-ffmpeg-latest
case ${1:-detect} in
    detect) target=detect; sources=(port.cpp) ;;
    python) target=libport.so; sources=(-fPIC -shared bridge.cpp) ;;
    *) echo "Usage: bash build.sh [detect|python]" >&2; exit 2 ;;
esac
mkdir -p build
binary=$(mktemp build/detect.XXXXXX)
trap 'rm -f -- "$binary"' EXIT
g++ -std=c++11 -O2 -UNDEBUG -Idetector \
  -I"$lib/include" -I"$opencv/include/opencv4" -I"$ffmpeg/include" \
  "${sources[@]}" detector/yolov8_det.cpp \
  -L"$opencv/lib" -L"$lib/lib" -L"$ffmpeg/lib" \
  -lopencv_imgcodecs -lopencv_imgproc -lopencv_videoio -lopencv_core \
  -lbmrt -lbmcv -lbmlib -lavcodec -lavformat -lavutil -lpthread -o "$binary"
chmod 755 "$binary"
mv "$binary" "build/$target"
