# 用 Python 调用 BM1684X C++ 算法并调度多张 PCIe 卡

[本手册修订记录](algorithm-migration.md#修订记录)

适合已有 C++ 检测器、希望用 Python 接入业务和分配任务的团队。此示例由 Python 标准库 `ctypes` 加载 `libport.so`，库内使用算能 OpenCV、BMCV、BMRuntime 和 BMLib。Python 接收结构化检测框，视频像素和模型张量留在原生处理路径中。

[获取迁移样例源码](https://github.com/XingTunAI/bm1684x-soc-to-pcie) · [环境准备、模型下载与 C++ 底层调用](./README.md)

**只在 1 号卡上运行**，命令行使用 `--devices 1`，Python 函数使用 `device=1`。先用 [Device ID 选卡与核验](./bm1684x-device-id.md) 确认当前主机上有这张卡。下文中的 `device=0` 为示例选值，调用 `detect()` 时必须显式传入设备号。

## 1. Python 环境需要装什么

若只想验证 Python 能否访问 `/dev/bm-sophon1`，在样例目录执行 `python3 -S probe_device.py 1`。它通过 `ctypes` 直接调用 BMLib，预期输出 `requested=1 actual=1`。库路径设置和完整调用见 [Device ID 指南第 3 节](./bm1684x-device-id.md)。业务检测使用下文的 `detect(..., device=1)`，由 C++ 会话负责申请和释放设备。

| 运行位置 | 实测解释器 | 原生依赖 |
| --- | --- | --- |
| BM1684X SoC | Python 3.8.10 | libsophon 0.5.3，算能多媒体库 0.15.0 |
| RK3588 + PCIe | Python 3.10.12 | libsophon 0.5.1，算能多媒体库 0.14.0，匹配内核的 PCIe 驱动 |

表中版本为两台样机的实测值。分别按设备厂商为原 SoC 和目标主机固件提供的 SDK 编译 libport.so，并与本机运行库配套使用。两端均使用系统 Python 和 C++11 编译器。示例无需 pip 安装 SAIL、NumPy 或 Python OpenCV。多卡调度与推理封装可以独立选择。如果现有 Python 项目直接调用 `sophon.sail.Engine`、`sail.BMImage` 等 API，沿用原代码时仍需匹配主机架构、PCIe SDK 和 Python 版本的 [SAIL](https://github.com/sophgo/sophon-sail)。这里提供的是通过 C ABI 复用 C++ 检测器的方案。

### 编译一次，在当前设备上验证

按迁移指南第 1.2 节克隆仓库后，在 `bm1684x-soc-to-pcie` 中运行。参考模型按迁移指南第 1.2 节从算能 [sophon-demo](https://github.com/sophgo/sophon-demo/tree/HEAD/sample/YOLOv8_plus_det) 下载。模型已放在其他目录时修改 MODEL。两台主机分别构建各自的共享库。

```bash
cd bm1684x-soc-to-pcie
YOLO="$HOME/sophon-demo/sample/YOLOv8_plus_det"
MODEL="$YOLO/models/BM1684X/yolov8s_int8_1b.bmodel"
python3 -S -c 'import ctypes, multiprocessing, concurrent.futures'
bash build.sh python
ldd build/libport.so | grep -E 'not found|libbm|opencv'
python3 -S dispatch.py --model "$MODEL" --devices 0 sample.mp4
```

`-S` 跳过 Python 的 site 初始化，用于验证标准库路径。正常业务中可以直接用 `python3`。若已编译过命令行版 `build/detect`，仍需运行 `bash build.sh python` 生成共享库。

终端首行 `Results:` 给出本次目录。使用该目录的实际路径执行下列比对。

```bash
RUN=results/dispatch-实际目录名
python3 compare.py soc-reference.jsonl "$RUN/job000-dev0.jsonl"
```

参考模型和样片应显示 `PASS frames=100 boxes=1062`。严格比对用于相同输入和相同模型，自有模型请替换为它自己的 SoC 结果。

## 2. 将逐帧结果接入 Python 业务

把下面的代码放在与 `port_api.py` 同目录的 Python 文件中。每次迭代返回一个字典，包含 `frame` 和 `detections`。业务可据此做计数、告警、存储或跟踪。

```python
from contextlib import closing
from pathlib import Path
from port_api import detect

model = Path("/data/my-yolov8.bmodel")
with closing(detect(model, "my.names", "input.mp4", device=0)) as frames:
    for row in frames:
        for box in row["detections"]:
            print(row["frame"], box["class_id"], box["score"], box["xyxy"])
```

输入为本地文件。当前检测器使用 batch 1、置信度 0.25 和 NMS 0.70。换成不同输出头的模型时，先在 `bridge.cpp` 替换检测器与 JSON 序列化逻辑。目标检测结果中的 `xyxy` 是原图像素坐标。

### 2.1 Python 如何调用共享库

`bridge.cpp` 导出的四个函数是本样例的 C 接口。Python 侧在 `port_api.py` 中声明类型，底层 SDK 由 C++ 调用。

| 接口 | Python 返回类型 | 调用与生命周期 |
| --- | --- | --- |
| `port_open(model, names, video, device)` | `c_void_p` | 在指定卡上创建检测器和解码器，空指针表示失败 |
| `port_next(handle, &record)` | `c_int` | 返回 1 表示得到一帧，0 表示读完，-1 表示可报告的错误 |
| `port_error()` | `c_char_p` | 同一线程读取最后一次错误信息 |
| `port_close(handle)` | `None` | 释放当前会话，每个成功打开的句柄只关闭一次 |

以下摘录展示指针和返回值的声明。完整版本还包含参数检查、文件检查和异常处理。

```python
import ctypes as ct
import json

lib = ct.CDLL("./build/libport.so")
lib.port_open.argtypes = [ct.c_char_p, ct.c_char_p, ct.c_char_p, ct.c_int]
lib.port_open.restype = ct.c_void_p
lib.port_next.argtypes = [ct.c_void_p, ct.POINTER(ct.c_char_p)]
lib.port_next.restype = ct.c_int
lib.port_error.argtypes = []
lib.port_error.restype = ct.c_char_p
lib.port_close.argtypes = [ct.c_void_p]
lib.port_close.restype = None

handle = lib.port_open(b"my.bmodel", b"my.names", b"input.mp4", 0)
if not handle:
    raise RuntimeError(lib.port_error().decode())
try:
    record = ct.c_char_p()
    while True:
        status = lib.port_next(handle, ct.byref(record))
        if status == 0:
            break
        if status != 1:
            raise RuntimeError(lib.port_error().decode())
        row = json.loads(record.value)
        print(row["frame"], len(row["detections"]))
finally:
    lib.port_close(handle)
```

ARM64 上的会话指针为 64 位，必须显式声明 `restype = c_void_p`。返回的字符串归 C++ 会话所有，下一次读取或关闭句柄前要完成解析。不要把句柄、设备地址或 C++ 指针传给另一进程。应用可能提前退出循环时使用 `closing`，确保生成器中的 `finally` 及时执行。

### 2.2 每一帧在卡上做什么

1. `port_open` 将同一个设备号传给 `YoloV8_det` 和 `cv::VideoCapture`。检测器申请设备句柄并加载模型，解码器请求设备 YUV 帧。
2. `port_next` 读取一帧，通过 `cv::bmcv::toMAT` 转换为设备 BGR，再用 `toBMI` 获得 `bm_image`。图像引用随当前帧使用完毕而释放。
3. `Detect` 执行 BMCV 预处理、BMRuntime 推理和同步。SoC 映射输出，PCIe 将输出读到主机。C++ 完成后处理并返回检测框 JSON。
4. Python 解析 JSON 并交给业务逻辑。若已有 C++ 的分类或分割算法，可继续沿用会话管理，按任务改变返回结构和验收指标。

## 3. 两张卡之间怎样调度

两张卡可以加载同一份 BM1684X .bmodel。实时视频在打开时分配卡号，同一路的解码、预处理和推理使用这张卡，重连时沿用原卡号。独立视频文件按任务分配，先空闲的卡可以接下一个文件。

### 固定卡号与自动分配

| 业务要求 | 如何设置 | 结果 |
| --- | --- | --- |
| 所有文件都在卡 1 上执行 | `--devices 1 a.mp4 b.mp4` | 两个任务在卡 1 上依次执行 |
| A 只用卡 1，B 只用卡 0 | 分别启动两个单卡命令，见下文 | 每个进程只使用自己指定的卡 |
| 两张卡共同处理一批文件 | `--devices 0,1 a.mp4 b.mp4 c.mp4` | 首批按设备列表分配，后续文件交给先空闲的卡 |

固定每个任务的卡号时，可在同一个终端并行启动两个任务。把文件名换成真实路径，两个程序会各自打印结果目录。任一进程失败时，在日志中保留对应的卡号和退出码。

```bash
python3 dispatch.py --model "$MODEL" --devices 1 a.mp4 &
pid_a=$!
python3 dispatch.py --model "$MODEL" --devices 0 b.mp4 &
pid_b=$!
wait "$pid_a" && rc_a=0 || rc_a=$?
wait "$pid_b" && rc_b=0 || rc_b=$?
echo "a.mp4 device=1 exit=$rc_a | b.mp4 device=0 exit=$rc_b"
```

`--devices` 接收允许使用的卡号列表，每个编号只能出现一次。两个独立命令的调度队列互相独立，重复指定同一张卡会造成并发竞争。若同一批任务希望每卡一次只运行一个文件，请用一个 `dispatch.py` 进程管理这批文件。

### 3.1 本地文件任务按空闲卡分配

先确认两个设备节点都可用。以下命令把同一个样片作为四个独立任务，用于复现调度。实际使用时可以换成四个不同的本地视频路径。

```bash
ls -l /dev/bm-sophon*
python3 -S dispatch.py --model "$MODEL" --devices 0,1 \
  sample.mp4 sample.mp4 sample.mp4 sample.mp4
```

父进程持有待处理文件队列。每张卡对应一个独立子进程，首次加载共享库发生在子进程内。父进程按设备列表分发首批任务，随后用 `wait(..., return_when=FIRST_COMPLETED)` 等待任一任务结束。先完成的卡先接下一个文件。每个文件从第一帧到最后一帧都使用同一张卡。

进程会复用，但每个文件重新打开模型和解码会话。大量短文件会重复支付初始化开销。要复用模型，可把检测器提到常驻进程的生命周期内，每次切换文件只重建解码器，保持同卡串行使用。

### 3.2 实测分配结果

测试主机上卡 0 为 Gen2 ×1，卡 1 为 Gen3 ×2。表中时间以最早的任务开始时间为零点，包含本任务的初始化、解码、检测、写出和收尾。原始数据见 `evidence/pcie/python-dual.json`。

| 任务 | 卡号 | 子进程 PID | 开始（秒） | 结束（秒） | 逐框校验 |
| --- | ---: | ---: | ---: | ---: | --- |
| 0 | 0 | 7707 | 0.007 | 3.978 | 100 帧，1,062 框，通过 |
| 1 | 1 | 7710 | 0.000 | 2.691 | 100 帧，1,062 框，通过 |
| 2 | 1 | 7710 | 2.694 | 5.459 | 100 帧，1,062 框，通过 |
| 3 | 0 | 7707 | 3.981 | 7.865 | 100 帧，1,062 框，通过 |

卡 1 在约 2.69 秒完成任务 1，立即接走任务 2。此时卡 0 还在处理任务 0。不同卡的执行时间重叠，每张卡内部顺序执行。四个任务共处理 400 帧，使用的都是同一段 100 帧样片。

### 3.3 怎么判断成功，失败时怎么办

查看 `summary.json` 中每个任务的 `device`、`pid`、`status`、`output`、`frames` 和 `boxes`。同次运行的文件名带任务号与卡号，避免重名。仅在文件完整写入后才将 `.partial` 改名为 `.jsonl`。同一批任务可按下面的方式复核。

```bash
RUN=results/dispatch-实际目录名
cat "$RUN/summary.json"
for file in "$RUN"/job*.jsonl; do
  python3 compare.py soc-reference.jsonl "$file" || break
done
```

示例采用保守的失败策略。任务报错后标为 `failed`，本轮停止向该进程派发新文件；其他卡继续处理排队任务。所有可用进程均退出时，剩余任务标为 `unassigned`。存在失败或未分配任务时程序退出码为 1。故障测试使用一个无效视频和两个有效视频，卡 0 报解码错误，卡 1 完成两个有效任务，详见 `evidence/pcie/python-failure.json`。

排查时先区分输入损坏和设备错误。修正后仅重新提交失败及未分配的文件。示例没有硬件故障自动接管、超时强杀或断点续跑机制。

### 3.4 摄像头与盒子之间如何分配

| 场景 | 建议的调度边界 |
| --- | --- |
| 同一 RK3588 下的多张 PCIe 卡 | 根据任务的设备号在对应子进程创建解码器、检测器和缓冲区。不同卡之间传文件路径、流地址或检测结果 |
| 常驻摄像头、RTSP、跟踪任务 | 用 `stream_id → dev_id` 保存固定映射，按卡的实测剩余容量接入新流。需要换卡时在帧边界停止旧流，重建解码和推理上下文，处理跟踪状态和重复结果 |
| 独立 SoC 盒子与 RK3588 主机 | 两台主机的设备号各自从本机枚举。上层服务用 `host_id + dev_id` 指派任务，各主机在本地调用 SDK。跨主机需要额外的队列或 RPC 服务 |

本次实测覆盖 SoC 本地单任务和 RK3588 本地双卡文件队列。摄像头重连、跨主机分发及故障切换属于业务系统集成范围。
