# BM1684X 如何指定 Device ID 并确认实际使用的卡

[本手册修订记录](algorithm-migration.md#修订记录)

**指定 1 号卡时，先确认 RK3588 上存在 `/dev/bm-sophon1`，再把整数 `1` 传给所用接口。** 本文以 RK3588 加两张 BM1684X 卡为例，样例包目录为 `bm1684x-soc-to-pcie`。

[C++ 迁移与模型准备](./README.md) · [Python 调用与多卡调度](./bm1684x-python-dispatch.md)

**源码里谁打开节点？** 算法程序向 BMLib 传整数 ID，BMLib 在进程内打开对应的字符设备，并把设备句柄交给调用方。例如 `bm_dev_request(&handle, 1)` 对应本机的 `/dev/bm-sophon1`。无需自行调用 `open()` 或 `ioctl()`。Linux 文件描述符不能当作 `bm_handle_t` 传给 BMRuntime。第 3 节提供不依赖模型的 C++ 和 Python 验证程序。

## 1. 先确定卡号

在目标主机运行下面的命令。设备号属于当前主机。若两台机器各有一块卡，两台都可能使用 ID 0，业务调度时应同时记录主机标识和卡号。

```bash
ls -l /dev/bm-sophon*
bm-smi --noloop
```

两张卡时常见的设备节点是 `/dev/bm-sophon0` 和 `/dev/bm-sophon1`。按实际枚举结果选号，避免只根据卡的数量推算编号。SoC 测试板使用 `/dev/bm-tpu0` 和设备号 0。

| 标识 | 本次 1 号卡举例 | 用途 |
| --- | --- | --- |
| Device ID，也常写为 `dev_id` | `1` | 传给 SDK 或程序的本机设备编号 |
| Linux 设备节点 | `/dev/bm-sophon1` | 核对驱动枚举和设备访问权限 |
| PCIe 地址，域、总线、设备和功能号 | `0001:11:00.0` | 对照 PCIe 拓扑与实际插槽。驱动的 `dbdf` 在本机显示为 `001:11:00.0` |
| 运行模式 `pcie_soc_mode` | `0` | 本次 SDK 中 0 表示 PCIe、1 表示 SoC。两张 PCIe 卡读到的模式值都为 0 |
| 视频流编号 `stream_id` | 由业务定义，如 `camera-08` | 标识输入流，一张卡可承接多条流 |
| 进程 PID | 每次启动分配 | 用于定位进程和日志，重启后可能改变 |

### 从驱动注册的接口确定物理位置

在 RK3588 主机上，先查驱动注册的字符设备，再沿 sysfs 的 `device` 链接查 PCIe 父设备。以下为 Linux 5.10.198、`sophon-driver 0.5.1-LTS-rk3588fix2` 的实测结果。在其他设备上，请按厂商为该机型和固件提供的驱动说明核对设备类名、节点命名和 PCI 驱动名。SoC 不使用此 PCIe 查询流程。

| SDK Device ID | 字符设备 | 主号:次号 | PCIe 地址（完整 BDF） | RK3588 控制器 | 协商链路 |
| ---: | --- | --- | --- | --- | --- |
| 0 | `/dev/bm-sophon0` | `234:0` | `0004:41:00.0` | `fe190000.pcie` | Gen2 ×1 |
| 1 | `/dev/bm-sophon1` | `234:1` | `0001:11:00.0` | `fe160000.pcie` | Gen3 ×2 |

**不能把 `lspci` 输出的行号当作卡号。** 本机地址较小的设备恰好是 1 号卡。两张卡的 PCI 厂商 ID 和设备 ID 都是 `1f1c:1686`，这个值只能识别设备类型。另一个节点 `/dev/bmdev-ctl`（本机 `511:0`）是控制接口，不参与选卡。

```bash
ls -l /dev/bm-sophon* /dev/bmdev-ctl
ls -l /sys/bus/pci/drivers/bmdrv/
for d in /sys/class/bm-sophon/bm-sophon[0-9]*; do
  [ -r "$d/dev" ] || continue
  printf '%s  %s\n' "/dev/${d##*/}" "$(cat "$d/dev")"
  readlink -f "$d/device"
  readlink -f "$d/device/driver"
done
```

例如 `bm-sophon1/device` 指向 `/sys/devices/platform/fe160000.pcie/pci0001:10/0001:10:00.0/0001:11:00.0`。最后一级是端点地址，前一级是上游桥。驱动链接应指向 `/sys/bus/pci/drivers/bmdrv`。若 PCI 总线可见端点但没有对应字符设备，先检查驱动绑定、初始化日志及节点创建。若节点存在但业务用户无法打开，检查读写权限及容器设备映射。

#### 为什么节点后缀可以传给 SDK

本机内核模块名为 `bmsophon`，PCI 驱动名为 `bmdrv`，字符设备类名为 `bm-sophon`。可在板端 `/usr/src/bmsophon-0.5.1/` 按以下函数复核。

1. `bm_pcie_drv.c` 中的 `bmdrv_alloc_dev_index()` 先查驱动当前记录中的完整 PCI 地址。已有记录则复用索引，新地址分配首个空记录的索引。探测函数将结果保存到 `bmdi->dev_index`。
2. `bm_drv.c` 用 `alloc_chrdev_region()` 动态申请主设备号，次设备号从 0 起。部署脚本不要写死主号 234。
3. `bm_fops.c` 中的 `bmdev_register_device()` 用基准次号加 `dev_index` 构造设备号，用同一个索引生成 `bm-sophonN`，并通过 `device_create()` 关联父设备、`cdev_add()` 注册字符设备。此版本的节点后缀、次设备号与 SDK 传入的编号一致。

#### 按部署位置启动任务

在样例目录内，以实际运行业务的账号执行。先按第 3 节设置 `MODEL` 并编译 Python 接口。脚本仅使用 Python 标准库，核对驱动名、字符设备类型、主次号和读写权限。找不到唯一可访问的目标时返回非零状态，启动脚本应停止，避免误用默认卡。

```bash
python3 -S list_devices.py
TARGET_BDF=0001:11:00.0
DEV=$(python3 -S list_devices.py --bdf "$TARGET_BDF") || exit 1
python3 -S dispatch.py --model "$MODEL" --devices "$DEV" sample.mp4
```

本机返回 `1`。使用完整地址，保留域号和前导零。`/proc/bmsophon/card*/bmsophon*/dbdf` 可辅助核对，本机显示的 `001:11:00.0` 对应 sysfs 的 `0001:11:00.0`。脚本以 sysfs 格式匹配。

地址标识当前 PCI 拓扑中的位置。首次部署时应对照硬件资料确认控制器与板上插槽的对应关系。换槽、升级固件或重新枚举后复核映射。若业务要跟随同一块板卡移动，另行核对板卡唯一序列号。

## 2. 同样是选 1 号卡，各入口的参数怎么写

| 入口 | 选 1 号卡的写法 | 省略设备号时 |
| --- | --- | --- |
| 算能模型测试工具 | `bmrt_test --bmodel "$MODEL" --devid 1` | 建议显式传入 |
| 官方 YOLOv8 C++ | `./yolov8_bmcv.pcie --dev_id=1`，另传输入、模型和类别表 | 该示例默认 0，参数采用等号 |
| 官方 YOLOv8 Python BMCV | `python3 yolov8_bmcv.py --dev_id 1`，另传输入和模型 | 该示例默认 0，依赖 SAIL |
| 配套参考校验 | `bash run.sh "$MODEL" 1` | 最后一个位置参数默认 0 |
| 配套 C++ 业务程序 | `build/detect "$MODEL" coco.names sample.mp4 1 out.jsonl` | 设备号为第 4 个业务参数，必填 |
| 配套模型检查 | `build/inspect_model "$MODEL" 1` | 设备号必填，编译命令见 C++ 指南第 3 节 |
| 配套性能测试 | `python3 benchmark.py "$MODEL" 1` | 默认 0 |
| 配套 Python 调度器 | `python3 dispatch.py --model "$MODEL" --devices 1 sample.mp4` | 默认只用 0 号卡 |
| 配套 Python 函数 | `detect(model, names, video, device=1)` | 设备号必填 |
| EP 的 YOLOv8、YOLO26 启动脚本 | `--devices 1` | 默认 0，列表中编号须唯一，当前入口接受 0–3 |
| EP 的 YOLOv8 C++ worker | `--device=1` | 默认 0，通常由外层启动器传入 |
| EP 独立解码测试 | `--device 1` | 底层解码脚本默认 0 |
| 算能 FFmpeg 硬解 | `-sophon_idx 1 -c:v h264_bm -i sample.mp4` | 为每个输入显式指定，放到对应 `-i` 前 |

命令中的 `DEV=1` 只定义 Shell 变量。把 `"$DEV"` 传给每个需要选卡的接口才会生效。每个程序都有自己的参数解析方式，`--devid`、`--dev_id`、`--device` 和 `--devices` 不能互换。

## 3. 从命令行到 C++ 的完整路径

### 3.1 先单独验证设备访问

按迁移指南第 1.2 节克隆[迁移样例仓库](https://github.com/XingTunAI/bm1684x-soc-to-pcie) 后进入 `bm1684x-soc-to-pcie`。以下两个程序只依赖 BMLib，均不加载模型。C++ 需要开发头文件和编译器，Python 使用标准库 `ctypes`，无需安装 SAIL 或编译 `libport.so`。

```bash
L=/opt/sophon/libsophon-current
export LD_LIBRARY_PATH="$L/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p build
g++ -std=c++11 -I"$L/include" probe_device.cpp -L"$L/lib" -lbmlib -o build/probe_device
DEV=1
build/probe_device "$DEV"
python3 -S probe_device.py "$DEV"
```

两条命令都应输出 `requested=1 actual=1`。前者来自启动参数，后者来自 `bm_get_devid(handle)`。本机对两张卡分别运行两个程序，并用 `strace` 核对了四次节点访问，见 `evidence/pcie/probe-device.txt`。这一步只验证设备访问，推理验证见第 4 节。

**C++ 接入点**　以下是 `probe_device.cpp` 中的关键逻辑，`id` 已由命令行解析。自行封装推理时，在句柄有效期内调用 `bmrt_create(handle)`，结束时先销毁上下文，再释放句柄。

```cpp
bm_handle_t handle = nullptr;
const auto rc = bm_dev_request(&handle, id);
if (rc != BM_SUCCESS) return 1;
const int actual = bm_get_devid(handle);
bm_dev_free(handle);
return actual == id ? 0 : 1;
```

**Python 接入点**　`probe_device.py` 用 `ct.CDLL("libbmlib.so")` 加载库。先按文件中的声明设置三个函数的 `argtypes` 和 `restype`，再执行以下逻辑。申请时传句柄的地址，查询和释放时直接传句柄。

```python
handle = ct.c_void_p()
rc = lib.bm_dev_request(ct.byref(handle), device)
if rc != 0:
    raise SystemExit(f"bm_dev_request failed, rc={rc}")
try:
    print(lib.bm_get_devid(handle))
finally:
    lib.bm_dev_free(handle)
```

### 3.2 已有 YOLOv8 工程改哪里

| 工程入口 | 查找这些文件与调用 | 需要传入的值 |
| --- | --- | --- |
| [bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos) | `demos/yolov8/runner.py` 生成 `--device=1`，`main.cpp` 用 `args.get<int>("device")` 读取 | 同一个 `device` 传给 `YoloV8_det net`、`VideoCapture cap`、重连的 `cap.open` 和启用编码时的 `writer.open` |
| 样例包 C++ | `port.cpp` 从 `argv[4]` 读取设备号 | 把 `device` 传给检测器和解码器 |
| 样例包 Python | `port_api.py` 的 `detect()` 调用 `lib.port_open(..., device)`，`bridge.cpp` 创建 `Session` | `Session` 将同一编号传给检测器和解码器，生成器结束时由 `port_close` 销毁会话 |

三条路径的检测器都在各自的 `detector/yolov8_det.hpp` 中调用 `bm_dev_request(&handle, dev_id)`。复用检测器时，在构造位置传入 ID 即可，不必把前面的独立测试再嵌入业务。Python 的 `port_open` 返回 C++ 会话指针，只能交给配套接口管理，禁止对它调用 `bm_dev_free`。

### 3.3 加载模型并运行检测

在迁移仓库根目录执行。参考模型按迁移指南第 1.2 节从算能 [sophon-demo](https://github.com/sophgo/sophon-demo/tree/HEAD/sample/YOLOv8_plus_det) 下载。模型位于其他路径时修改 MODEL。运行前确认设备空闲，并使用实际枚举到的卡号。

```bash
DEV=1
YOLO="$HOME/sophon-demo/sample/YOLOv8_plus_det"
MODEL="$YOLO/models/BM1684X/yolov8s_int8_1b.bmodel"
bmrt_test --bmodel "$MODEL" --devid "$DEV"
bash run.sh "$MODEL" "$DEV"
bash build.sh python
python3 -S dispatch.py --model "$MODEL" --devices "$DEV" sample.mp4
```

本机卡 1 的 C++ 和 Python 两条路径均完成 100 帧，得到 1,062 个框，逐项通过 SoC 参考校验。Python 的实际任务记录见 `evidence/pcie/python-device1.json`。

### C++ 代码里，哪些地方要传 Device ID

以下是选卡位置的示意。实际工程需检查每次调用的返回值，完整实现见 `inspect_model.cpp`、`port.cpp` 和 `detector/yolov8_det.hpp`。

```cpp
const int dev_id = 1;
YoloV8_det detector(model, names, dev_id, 0.25f, 0.70f);
cv::VideoCapture cap(input, cv::CAP_FFMPEG, dev_id);
// 文件循环或 RTSP 重连时仍用原设备号。
// cap.open(input, cv::CAP_FFMPEG, dev_id);
```

| 阶段 | 设备号如何生效 |
| --- | --- |
| 设备初始化 | 检测器内部调用 `bm_dev_request(&handle, dev_id)` 申请目标卡句柄 |
| 模型加载 | `bmrt_create(handle)` 创建该卡上下文，`bmrt_load_bmodel(ctx, path)` 将模型加载到该上下文 |
| 解码 | 算能 OpenCV 的第三个参数传 `dev_id`。直接调用算能 FFmpeg 时，在 `avcodec_open2` 之前调用 `av_dict_set_int(&options, "sophon_idx", dev_id, 0)` |
| 图像处理 | 创建 `bm_image`、分配显存、调用 BMCV 时传同卡句柄。取帧后保留图像所有者直到处理结束 |
| 推理与结果读取 | `bmrt_launch_tensor` 使用该卡上下文，`bm_thread_sync` 和 `bm_memcpy_d2s_partial` 使用对应句柄 |
| 编码 | EP 的算能 OpenCV 入口使用 `writer.open(output, fourcc, fps, size, enc, true, dev_id)`，最后一个参数显式选卡 |

复用 `YoloV8_det` 时，其构造函数已经创建推理句柄和上下文。若自行封装 BMRuntime，在创建句柄时选卡即可。修改整数变量不会迁移已经加载的模型或已分配的显存。需要换卡时，完成当前帧、释放旧卡资源，再在新卡重建会话。

### Python 业务如何固定卡号

```python
from contextlib import closing
from port_api import detect

device_by_stream = {"camera-A": 1, "camera-B": 0}
stream = "camera-A"
with closing(detect("my.bmodel", "my.names", "a.mp4",
                    device=device_by_stream[stream])) as frames:
    for frame in frames:
        print(stream, device_by_stream[stream], frame["frame"])
```

配套 `port_api.py` 通过 `port_open(..., device)` 将编号传给 C++。上例只处理 camera-A。两个任务要分别固定到两张卡时，按 [双卡调度指南](./bm1684x-python-dispatch.md) 启动两个单卡进程。

**注意两个入口对多卡的定义。** 配套 `dispatch.py --devices 0,1` 在两卡之间分发文件，一个文件只由一张卡处理。EP 的 `demos/yolov8/run.sh --devices 0,1 --streams 2` 则在每张卡分别启动两路，共四路，四路各自读取同一个输入文件。两者都不会自动将单帧推理拆到两张卡。

## 4. 验证任务确实运行在指定卡上

先看程序配置。Python 结果目录下的 `summary.json` 中应有 `"device": 1`，输出文件名包含 `dev1`。再分别核对进程打开的节点与推理期间的活动。

### 确认 SDK 打开的字符设备

安装了 `strace` 的主机可在样例目录运行下列命令。实测传入 0 和 1 时，`inspect_model` 分别打开 `/dev/bm-sophon0` 和 `/dev/bm-sophon1`。原始记录见样例包中的 `evidence/pcie/device-map.txt`。

```bash
strace -e trace=open,openat build/inspect_model "$MODEL" 1 2>&1 | grep -E 'bm-sophon[0-9]+|device='
# openat(AT_FDCWD, "/dev/bm-sophon1", O_RDWR) = 3
# device=1 mode=0
```

这里的 3 是进程分配的文件描述符，0 是 PCIe 模式值。打开成功只能证明进程访问了该节点。要确认实际推理落卡，继续检查下面的计数器。

### 确认指定卡完成了计算

以下方法适用于提供这些计数器的驱动，在其他业务空闲时执行。

```bash
show_counts() {
  for path in /proc/bmsophon/card*/bmsophon*/completed_api_counter; do
    [ -r "$path" ] && printf '%s  %s\n' "$path" "$(cat "$path")"
  done
}
show_counts
bmrt_test --bmodel "$MODEL" --devid 1
show_counts
```

本机连续执行三次独立检查，得到以下结果。计数器为累计完成的 API 调用次数，增量不等于视频帧数。

| 操作 | 卡 0 前后值 | 卡 1 前后值 |
| --- | ---: | ---: |
| `bmrt_test --devid 0` | 1945 → 1953 | 664 → 664 |
| `bmrt_test --devid 1` | 1953 → 1953 | 664 → 672 |
| `dispatch.py --devices 1` | 1953 → 1953 | 672 → 779 |

**容易误判的日志**　该版 `bmrt_test` 在分别传入 0 和 1 时，均打印了 `device_index=0` 和张量的 `device_id=0`。实测两次增长的是各自指定卡的计数器。排查时结合启动参数、设备映射和计数变化判断。若其他进程正在使用同一卡，计数也会随之变化。

若推理已在卡 1 运行，卡 0 也有负载，重点核对视频解码、文件重新打开和编码时有没有遗漏卡号。可先单独检查算能硬解。以下命令已在卡 1 对配套 H.264 样片解出 100 帧。

```bash
ffmpeg -hide_banner -extra_frame_buffer_num 5 -output_format 0 \
  -zero_copy 1 -sophon_idx 1 -c:v h264_bm -i sample.mp4 \
  -map 0:v:0 -an -sn -dn -vsync 0 -f null /dev/null
```
