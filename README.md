# BM1684X 算法从 SoC 迁移到 PCIe 算力卡

本指南适用于 RK3588 Linux ARM64 主机和 BM1684X PCIe 算力卡。本次验证使用 BTB（板对板）算力卡，通过 PCIe 与 RK3588 主机通信。装卡数量以本机配置为准，程序按主机实际枚举的设备 ID 选卡。本文以算能 YOLOv8s C++ BMCV 为例，带你在 RK3588 上编译应用、使用原有模型完成推理，再与 SoC 的逐帧结果比对。

[迁移手册目录](algorithm-migration.md) · [下载完整 PDF](bm1684x-soc-to-pcie.pdf) · [自有模型的转换与量化](bm1684x-model-preparation.md)

## 迁移前：在原 SoC 上留一组对照数据

选一段能稳定复现业务结果的本地输入，在原 SoC 上用当前发布的算法跑一次。以视频检测为例，把下面三组资料放在一起，后面在 RK3588 上复用。

| 需要带走的资料 | 要记录什么 |
| --- | --- |
| 模型和输入 | 实际加载的 .bmodel、类别表和同一份测试视频。记录文件的 SHA-256，方便两端确认拿到的是同一份文件。 |
| 运行条件 | 保存启动命令、模型输入尺寸、颜色顺序、缩放补边方式、归一化参数，以及检测和 NMS 阈值。 |
| 原始结果 | 保存每个已处理帧的源帧号、类别、置信度和原图坐标。若原程序会跳帧，两端按同一源帧比对。分类或分割算法保存对应的分类输出或掩码。 |

第一次迁移先选一张 PCIe 卡，用同一模型、输入和参数对照结果。想先验证目标机的编译和推理环境，可按第 1 节运行配套 YOLOv8s 样例。已有工程且环境已就绪，可直接从第 2 节开始。整机能力展示见 [bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos)。

**配套资料**　[迁移样例源码、样片与实测记录](https://github.com/XingTunAI/bm1684x-soc-to-pcie) · [获取参考模型的官方下载脚本](https://github.com/sophgo/sophon-demo/blob/HEAD/sample/YOLOv8_plus_det/scripts/download.sh)

**Python 项目**　完成第 1 节环境准备后，阅读 [Python 调用 C++ 与双卡调度](./bm1684x-python-dispatch.md)。示例用标准库 `ctypes` 调用同一套 C++ 检测器。Python 进程负责选卡、派发任务和消费结果。

**指定某张卡**　[Device ID 选卡与核验](./bm1684x-device-id.md) 以指定 1 号卡为例，列出各入口的参数、设备节点、物理卡映射和核验方法。本文默认使用 0 号卡，切换时将下面的 `DEV=0` 改为 `DEV=1`，并将同一编号传给视频解码、检测和编码。

## 1. 用参考模型验证 PCIe 运行环境

### 1.1 准备运行环境

**先确认设备固件版本。** 在原 SoC 和目标 PCIe 主机上分别核对机型与固件版本，按设备厂商为各自固件提供的配套清单准备软件。PCIe 驱动须匹配目标主机正在运行的内核；libsophon、算能 FFmpeg、OpenCV 及编译用的头文件和库按同一套 SDK 配置。版本不确定时，向设备厂商核实。

下表记录两台样机的实测配置。实际部署以本机固件的配套清单为准。以下命令在 RK3588 的 Bash 终端执行，示例使用 g++ 编译，使用 Python 3 比对结果。

| 项目 | 本次验证环境 |
| --- | --- |
| 原 SoC | BM1684X，libsophon 0.5.3，算能多媒体库 0.15.0 |
| PCIe 主机 | RK3588，Linux 5.10.198，卡 0 的协商链路为 Gen2 ×1 |
| PCIe 驱动与库 | 0.5.1-LTS-rk3588fix2，libsophon 0.5.1，算能多媒体库 0.14.0 |
| 参考源码 | [算能 YOLOv8 C++ BMCV，提交 1d32140](https://github.com/sophgo/sophon-demo/tree/1d321406d134ef6cc6a645ed9786454cce9a86f5/sample/YOLOv8_plus_det/cpp/yolov8_bmcv) |
| EP 实测版本 | [单路视频入口，提交 c55cce6](https://github.com/XingTunAI/bm1684x-ep-demos/tree/c55cce64107107703a7ae3d01531a295c86ce650/demos/yolov8) |

先检查设备节点、编译器及硬解码器。以下以卡 0 为例，多卡主机请选一张空闲卡，并在后续命令中统一设备号。

```bash
ls -l /dev/bm-sophon*
command -v g++ python3 bmrt_test ffmpeg
ffmpeg -hide_banner -decoders 2>&1 | grep h264_bm
```

预期能看到 `/dev/bm-sophon0`、各工具路径及 `h264_bm`。构建脚本从 `/opt/sophon` 下的 `libsophon-current`、`sophon-opencv-latest` 和 `sophon-ffmpeg-latest` 查找开发文件。自定义安装位置时，修改 `build.sh` 开头的路径变量。

### 1.2 获取迁移样例和官方 YOLOv8s 模型

**迁移样例**提供 C++ 源码、100 帧 H.264 样片、类别表和 SoC 参考结果。在可写目录克隆迁移仓库；设备已有目录时直接进入。后续命令在同一个 Bash 终端执行。

```bash
git clone https://github.com/XingTunAI/bm1684x-soc-to-pcie.git
cd bm1684x-soc-to-pcie
KIT="$PWD"
```

**参考模型**由算能 [sophon-demo 的 YOLOv8_plus_det 样例](https://github.com/sophgo/sophon-demo/tree/HEAD/sample/YOLOv8_plus_det)提供。迁移测试使用 BM1684X 版 YOLOv8s INT8、batch 1，文件名为 `yolov8s_int8_1b.bmodel`。首次获取时，把官方仓库克隆到主目录，运行样例自带的下载脚本。脚本通过 pip3 安装 dfss，并下载测试数据和 BM1684X 模型包。

```bash
git clone https://github.com/sophgo/sophon-demo.git "$HOME/sophon-demo"
YOLO="$HOME/sophon-demo/sample/YOLOv8_plus_det"
(cd "$YOLO" && bash scripts/download.sh --BM1684X)
```

下载后，模型在官方样例的 `models/BM1684X/` 下。下面选取所需文件，核对 SHA-256，再验证它能在指定卡上运行。已有同一模型时可直接从这里开始，把 MODEL 设为实际绝对路径。DEV 填 bm-smi 的 card 列编号，下例选卡 0。

```bash
YOLO="$HOME/sophon-demo/sample/YOLOv8_plus_det"
MODEL="$YOLO/models/BM1684X/yolov8s_int8_1b.bmodel"
DEV=0
EXPECTED=b09b7c5bc0a8c18c67f839c33551ba35fa37748d10eafb6a8f9d41ee87f086b4
printf '%s  %s\n' "$EXPECTED" "$MODEL" | sha256sum -c - &&
  bmrt_test --bmodel "$MODEL" --devid "$DEV"
```

校验通过时，sha256sum 显示模型路径和 `OK`。成功加载后，日志应显示网络 `yolov8s`、输入 `[1,3,640,640]` 和输出 `[1,8400,84]`。文件名中的 INT8 表示量化版本，本模型的输入和输出张量均为 FP32。

#### 模型下载失败时怎样处理

先看第一条与目标文件有关的错误。能看到服务器测速和压缩包大小，说明本次已连上至少一台下载服务器。随后若出现 `cannot write meta file BM1684X.tar.gz.dfss.meta`，先排查板端写入。后面的 `tar: Cannot open` 表示解压时找不到压缩包；即使脚本又打印了 `models/BM1684X download!`，仍要检查模型文件和哈希。

| 日志或现象 | 检查与处理 |
| --- | --- |
| 无法写入 .dfss.meta | 模型包写到官方样例的 models 目录，coco.names 写到 datasets 目录。核对实际目录、已有文件的所有者、只读挂载、可用空间和 inode。可在当前账号可写的分区换一个新目录重试。 |
| 个别服务器超时或 SSH 握手失败 | 若后续已选出候选服务器并读到文件大小，先处理后续具体报错。若所有节点持续超时，请检查板端到日志所示地址和端口的出站连接；也可在能连接的电脑上下载，再将模型复制到板端。 |
| 重试时提示目录已存在，模型仍缺失 | 官方脚本按目录是否存在决定是否跳过下载。中断后可能留下空目录或不完整文件。可按下方命令在新目录只取参考模型，保留已有数据。 |

**检查实际写入位置。** 将 YOLO 设为板端实际使用的官方样例目录。下面以模型下载为例；若报错文件是 coco.names，将 DIR 改为 "$YOLO/datasets"。若目录尚未创建，先检查其父目录是否可写。

```bash
DIR="$YOLO/models"
(
  cd "$DIR" || exit 1
  pwd
  ls -ld .
  ls -la -- *.dfss.meta 2>/dev/null
  df -h .
  df -i .
  findmnt -T . -o TARGET,OPTIONS
  probe=$(mktemp .dfss-write-test.XXXXXX) && rm -- "$probe"
)
```

**只重试模型包。** 迁移仓库已提供类别表和样片。若 dfss 已安装，在同一个 Bash 终端执行下列命令。BASE 默认使用主目录；若空间不足，改为有足够空间存放整个模型压缩包、且当前用户可写的分区。每次创建独立目录，无需 sudo。解包使用 GNU tar，只取本例所需的模型。

```bash
BASE="$HOME"
WORK=$(mktemp -d "$BASE/bm1684x-model.XXXXXX") && (
  cd "$WORK" || exit 1
  python3 -m dfss --url=open@sophgo.com:sophon-demo/YOLOv8_plus_det/BM1684X.tar.gz &&
    tar -xzOf BM1684X.tar.gz --wildcards --no-anchored \
      yolov8s_int8_1b.bmodel > yolov8s_int8_1b.bmodel
)
```

下载和解包成功后，执行下面的校验。若改用其他电脑下载，先将 .bmodel 复制到板端，再将 MODEL 设为文件在板端的实际路径。看到 `OK` 且 bmrt_test 成功后，沿用 MODEL 和 DEV 进入第 1.3 节。

```bash
MODEL="$WORK/yolov8s_int8_1b.bmodel"
DEV=0
EXPECTED=b09b7c5bc0a8c18c67f839c33551ba35fa37748d10eafb6a8f9d41ee87f086b4
printf '%s  %s\n' "$EXPECTED" "$MODEL" | sha256sum -c - &&
  bmrt_test --bmodel "$MODEL" --devid "$DEV"
```

### 1.3 编译、运行并对照 SoC 结果

```bash
cd "$KIT"
bash run.sh "$MODEL" "$DEV"
```

首次运行会自动编译。终端打印本次结果目录，最后应显示：

```text
PASS frames=100 boxes=1062
```

每次运行都会在 `results/` 下新建目录。查看 `run.log` 获取程序日志，查看 `detections.jsonl` 获取逐帧结果，查看 `check.txt` 获取比对结论。这里的 PASS 只验收配套模型和样片。接入自有算法后，使用开头保存的 SoC 输出，按业务允许的误差逐项比对。

## 2. 将自己的 SoC 工程迁到 RK3588

对照下表定位自己工程要改的代码。如果跳过了参考样例，先按第 1.2 节取得仓库，在仓库根目录执行 `KIT="$PWD"`，供后续示例引用。

| 在 SoC 工程里搜索 | 在 PCIe 主机上怎么改 | 样例中的位置 |
| --- | --- | --- |
| `soc-sdk`、交叉编译器路径 | 换用 RK3588 的 PCIe 版 SDK 头文件和动态库，在新构建目录重新编译 | `build.sh` |
| `bm_dev_request`、硬编码的设备 0 | 从启动参数读入设备号，将它传给解码、检测和编码模块 | `port.cpp`、`detector/yolov8_det.hpp` |
| SoC 摄像头、显示、文件路径 | 将采集和显示接到 RK3588，先用本地文件验证，再接摄像头或 RTSP | `port.cpp` 的取帧循环 |
| `bm_mem_mmap_device_mem`、物理地址或指针强转 | 检查封装是否已有 PCIe 分支。自写 CPU 后处理时，先同步，再把输出读入主机内存 | `detector/yolov8_det.cpp` 的 `get_cpu_data` |
| 模型输入和后处理 | 同一模型沿用颜色顺序、归一化、补边、阈值及坐标还原规则 | `pre_process`、`post_process` |

### 2.1 重新链接主机库

即使两台板都是 ARM64，也需要用目标主机对应的 SDK 重新构建应用。在样例中，`build.sh` 给出了完整的编译与链接命令。修改源码、切换主机或更换 SDK 后主动重新编译。

```bash
cd "$KIT"
bash build.sh
ldd build/detect | grep -E 'not found|libbm|opencv|avcodec'
```

检查 `libbmrt`、`libbmlib`、`libbmcv` 和算能 OpenCV 的解析路径。如果出现 `not found`，先补齐对应库并检查动态库搜索路径。

使用官方 CMake 工程时，进入 `sample/YOLOv8_plus_det/cpp/yolov8_bmcv`，新建 PCIe 构建目录。官方目标名为 `yolov8_bmcv.pcie`，本文配套样例生成 `build/detect`。[官方 CMake 配置](https://github.com/sophgo/sophon-demo/blob/HEAD/sample/YOLOv8_plus_det/cpp/yolov8_bmcv/CMakeLists.txt)

```bash
cmake -S . -B build_pcie -DTARGET_ARCH=pcie
cmake --build build_pcie -j2
```

### 2.2 改成自己的模型和输入

先在 RK3588 的同一个 Bash 终端设置自有模型和设备号。把模型路径换成实际绝对路径，设备号填 bm-smi 的 card 列编号。以下用卡 0 举例。

```bash
MY_MODEL=/data/my-model.bmodel
DEV=0
bmrt_test --bmodel "$MY_MODEL" --devid "$DEV"
```

确认模型能在这张卡上执行，再核对各输入输出张量。下面是参考 YOLOv8s 的约定。

| 检查项 | 参考 YOLOv8s | 替换模型时要核对 |
| --- | --- | --- |
| 输入 | FP32，NCHW，`[1,3,640,640]`，scale 为 1 | batch、布局、尺寸、dtype、scale |
| 预处理 | RGB 平面，等比缩放、居中补 114，乘 `input_scale / 255` | RGB/BGR、插值、补边取整、归一化 |
| 输出 | FP32，`[1,8400,84]`，每行为 xywh 和 80 个类别分数 | 张量数量、维度顺序、坐标单位、量化参数、是否已做 NMS |
| 后处理 | 置信度 0.25，NMS 0.70，允许同一候选命中多类 | 类别文件顺序、筛框规则、坐标还原 |

`run.sh` 会检查参考模型哈希。**自有 YOLOv8 模型符合检测器约定时，直接调用 `build/detect`**。参数依次为模型、类别表、视频、设备号和输出文件。将以下路径替换为实际文件。

```bash
cd "$KIT"
# 沿用上一步已验证的 MY_MODEL 和 DEV
MY_NAMES=/data/my-classes.names
MY_VIDEO=/data/my-video.mp4
mkdir -p results
OUT=$(mktemp -d results/custom.XXXXXX)
build/detect "$MY_MODEL" "$MY_NAMES" "$MY_VIDEO" "$DEV" "$OUT/pcie.jsonl"
python3 compare.py /data/my-soc.jsonl "$OUT/pcie.jsonl"
```

如果原模型是分类、分割、多输出检测头或内置 NMS 的模型，保留原任务的预处理与输出解析。把下节的设备选择、推理同步和回读方式接入现有工程。例如 `[1,N,6]` 已包含最终框时，按该模型定义解析坐标、置信度和类别，避免重复筛框。

### 2.3 解码迁移：先在目标卡解出同一段视频

在原 SoC 上记录输入编码、分辨率、帧率，以及解码后交给预处理的像素格式和有效区域。迁到 PCIe 时，由主机打开输入，为每路解码器传入该路的设备号。文件循环或网络重连时，重新打开解码器也要传入该号。

在迁移仓库根目录执行以下命令。先看本机算能 FFmpeg 是否列出 H.264 硬件解码器和编码器，再用配套样片单测解码。前两条命令只查询能力；第三条实际在指定卡上解码。

```bash
cd "$KIT"
ffmpeg -hide_banner -decoders 2>&1 | grep -w h264_bm
ffmpeg -hide_banner -encoders 2>&1 | grep -w h264_bm
ffmpeg -hide_banner -extra_frame_buffer_num 5 -output_format 0 \
  -zero_copy 1 -sophon_idx "$DEV" -c:v h264_bm -i sample.mp4 \
  -map 0:v:0 -an -sn -dn -vsync 0 -f null /dev/null
```

配套样片应解出 100 帧。换成业务输入后，用同一源帧号或时间戳在两端取帧，按每个平面的实际步长提取可见像素，核对宽高、色彩范围和像素值。随后接回第 3.1 节的设备图像路径。若原工程在主机解码，则保留该入口，按第 3.1 节上传像素，并将上传时间计入性能结果。

### 2.4 推理迁移：用同一份输入张量验证自己的模型

先从原 SoC 工程选一帧，在预处理完成、提交推理之前，保存各输入张量的有效数据，并记录网络名、stage、shape、dtype、布局和量化参数。同步完成后，在反量化、筛框或其他后处理之前，保存每个输出的名称、实际形状和原始值。这样目标机可以单独回放一次推理。

| 操作 | 在 PCIe 工程中怎么做 | 如何判断结果 |
| --- | --- | --- |
| 加载同一模型 | 核对模型哈希，用目标卡句柄创建 BMRuntime 并加载模型。用第 3 节的 inspect_model 核对网络与输入输出 | 网络、stage 和所有张量与 SoC 记录对应 |
| 回放一次推理 | 按实际 dtype 和 shape 分配各输入，用 bm_memcpy_s2d 将保存的紧凑张量写入对应卡缓冲，再按第 3.2 节提交、同步 | 提交和同步均成功；多输入模型的顺序、尺寸与该次提交一致 |
| 对照原始输出 | 按第 3.3 节将每个输出回读到主机，按名称与实际 shape 配对。量化输出先核对原始整数和 scale，浮点输出记录最大绝对误差 | 按该模型预先约定的精度容差验收，保存首个超差张量及位置 |

张量回放通过后，让两端各自预处理同一帧，再比较送入模型的数据。输入已出现差异时，检查颜色顺序、缩放补边和归一化；原始输出已对齐但业务结果有差异时，检查后处理和坐标还原。上述张量保存和回放需接进自有工程，配套检测程序默认输出逐帧检测框。

### 2.5 编码迁移：验证交付给下游的视频

业务只返回结构化结果时，验收到第 2.4 节和第 4 节的结果比对即可。业务需要录像或推流时，在目标主机创建编码器，显式传入本路设备号。沿用业务的帧率、编码格式、码率和 GOP 设置，核对编码输入图像的尺寸、像素格式和所在设备。结束时排空编码器并关闭封装器，再检查最后一帧。

使用算能 OpenCV 的工程可参考第 4 节的 H.264 写文件示例：编码器在 writer.open 的最后一个参数接收设备号，逐帧写入标注图像。对自己的程序，先输出一个本地文件，用下面的命令读取整段视频；把路径替换为本次生成的文件。

```bash
VIDEO_OUT=/data/result.mp4
ffprobe -v error -select_streams v:0 -count_frames \
  -show_entries stream=codec_name,width,height,avg_frame_rate,nb_read_frames \
  -of json "$VIDEO_OUT"
```

核对编码格式、尺寸、帧率和实际可读帧数。无抽帧的流程应与送编码的帧数一致。回看开头、中间和结尾，检查颜色、框的位置与时间顺序。推流项目再接入实际协议，由接收端记录可解码帧数、间断和重连恢复时间。

## 3. C++ 底层调用怎么接

### 先验证设备和模型，暂时跳过视频解码

配套 `inspect_model.cpp` 是可直接运行的 BMRuntime 示例。它只链接 BMRuntime 和 BMLib，依次申请设备、加载模型、枚举所有网络与 stage、打印每个输入输出张量的名称、形状、数据类型枚举值和 scale。自有模型也可以用它查看接口。

```bash
cd "$KIT"
L=/opt/sophon/libsophon-current
mkdir -p build
g++ -std=c++11 -I"$L/include" inspect_model.cpp -L"$L/lib" \
  -lbmrt -lbmlib -o build/inspect_model
build/inspect_model "$MY_MODEL" "$DEV"
```

在 SoC 测试板上得到 `device=0 mode=1`。在 RK3588 上分别传入 0 和 1，得到 `device=0 mode=0` 和 `device=1 mode=0`。三次查询都返回以下网络定义，当前 SDK 中的 `dtype=0` 对应该模型的 `BM_FLOAT32`。

```text
yolov8s stage=0 dynamic=0
  images shape=[1,3,640,640] dtype=0 scale=1
  output0_Transpose_f32 shape=[1,8400,84] dtype=0 scale=1
```

### 管理设备、模型和张量的生命周期

| 时机 | 调用位置与顺序 | 成功条件和资源归属 |
| --- | --- | --- |
| 进程选卡 | `bm_dev_request(&handle, dev_id)` → `bm_get_misc_info(handle, &info)` | 两次均返回 `BM_SUCCESS`。从 `info.pcie_soc_mode` 判断模式。设备号和运行模式是两个不同字段 |
| 加载一次模型 | `bmrt_create(handle)` → `bmrt_load_bmodel(ctx, path)` | 上下文非空且加载返回 true。失败时停止使用上下文 |
| 选网络和 stage | `bmrt_get_network_number` → `bmrt_get_network_names` → `bmrt_get_network_info` | 对照业务网络名称、输入输出数量和 shape。样例只处理静态单输入 batch 1；多 stage 项目按实际输入选择 |
| 每帧构建输入 | `bmrt_tensor` → `bm_image_attach_contiguous_mem` → `bmcv_image_convert_to` | 将转换目标绑定到输入显存。转换完成后解除图像绑定，保留输入显存直到推理同步成功 |
| 每帧提交和读取 | `bmrt_launch_tensor` → `bm_thread_sync` → `get_cpu_data` | 提交返回 true，同步返回 `BM_SUCCESS`。CPU 后处理结束后释放当帧独立分配的输出 |
| 结束会话 | 释放网络名称数组、`bmrt_destroy(ctx)`、`bm_dev_free(handle)` | 先结束在途任务，确保借用对象不再访问显存。模型信息指针随上下文失效 |

检查返回值时注意，BMRuntime 的加载和提交返回布尔值，BMLib 的申请、同步和复制返回状态码。完整资源清理示例见 `inspect_model.cpp` 的 `Runtime` 析构函数。

### 3.1 让解码器和检测器使用同一张卡

**从设备节点接入源码**　要使用 `/dev/bm-sophon1`，向 BMLib 调用 `bm_dev_request(&handle, 1)`，由库打开节点。可先运行样例包中的 `probe_device.cpp` 独立验证。编译命令与 EP 工程改动位置见 [Device ID 指南第 3 节](./bm1684x-device-id.md)。

例如要将一路视频固定在 1 号卡上，令 `const int device = 1;`。下游检测器用这个值执行 `bm_dev_request(&handle, device)`，解码器用它打开视频。BMCV 和 BMRuntime 继续使用同卡句柄及其派生的上下文。若中途重连或重新打开文件，仍需再次传入原设备号。

样例构造函数依次调用 `bm_dev_request`、`bm_get_misc_info`、`bmrt_create`、`bmrt_load_bmodel`，再通过 `bmrt_get_network_info` 获取模型信息。复用官方封装时，把同一个设备号传给检测器和视频解码器即可。

以下节选自 `port.cpp`，其中 `ImageView` 是样例定义的图像生命周期管理类。

```cpp
YoloV8_det detector(model, names, device, 0.25f, 0.70f);
cv::VideoCapture capture(input, cv::CAP_FFMPEG, device);
if (!capture.isOpened() || !capture.set(cv::CAP_PROP_OUTPUT_YUV, 1) ||
    capture.get(cv::CAP_PROP_OUTPUT_YUV) != 1)
    throw std::runtime_error("Check SOPHON decoder and device ID");

cv::Mat yuv;
while (capture.read(yuv) && !yuv.empty()) {
    cv::Mat bgr;
    if (cv::bmcv::toMAT(yuv, bgr, false) != BM_SUCCESS)
        throw std::runtime_error("Device YUV to BGR failed");
    ImageView image(bgr);
    std::vector<YoloV8BoxVec> boxes;
    if (detector.Detect({image.value}, boxes) != 0 || boxes.size() != 1)
        throw std::runtime_error("Detection failed");
    // 在这里消费 boxes.front()，或保存到业务队列。
}
```

`ImageView` 通过 `cv::bmcv::toBMI(bgr, &value, false)` 借用设备图像，析构时调用 `bm_image_destroy`。让解码帧和 BGR 图像一直存活到本帧推理完成。若输入已经是 RK3588 主机内存里的像素，按真实格式、平面和 stride 分配设备图像，再用 `bm_image_copy_host_to_device` 上传。

**已有 RK3588 采集程序时**，例如相机给出 CPU 可读的 BGR 交错图像，可按下面的方式传给已有检测器。片段限定为连续的 `CV_8UC3` 数据，`handle` 与 `detector` 使用相同设备号。NV12、带行填充的图像或 DMA-BUF 需要按真实内存布局适配。

```cpp
if (frame.empty() || frame.type() != CV_8UC3 || !frame.isContinuous())
    throw std::invalid_argument("Expected packed contiguous BGR");
int stride[] = {static_cast<int>(frame.step[0])};
bm_image image{};
if (bm_image_create(handle, frame.rows, frame.cols, FORMAT_BGR_PACKED,
                    DATA_TYPE_EXT_1N_BYTE, &image, stride) != BM_SUCCESS)
    throw std::runtime_error("bm_image_create failed");
struct ImageGuard {
    bm_image& image;
    ~ImageGuard() { bm_image_destroy(image); }
} guard{image};
void* planes[] = {frame.data};
if (bm_image_alloc_dev_mem(image, BMCV_IMAGE_FOR_IN) != BM_SUCCESS ||
    bm_image_copy_host_to_device(image, planes) != BM_SUCCESS)
    throw std::runtime_error("Upload failed");
std::vector<YoloV8BoxVec> boxes;
if (detector.Detect({image}, boxes) != 0 || boxes.size() != 1)
    throw std::runtime_error("Detection failed");
```

配套 `host_input.cpp` 包含上述片段。已在 RK3588 的 0 号卡上用 1920×1080 的灰色 BGR 测试帧跑通上传和推理，输出为 0 个框。这个检查验证内存路径。第 5 节及 Python 示例使用算能设备解码，性能数据不含上述主机上传。

### 3.2 预处理、提交推理和同步

在 `detector/yolov8_det.cpp` 中，`pre_process` 调用 `bmcv_image_vpp_convert_padding` 等比缩放补边，使用 `bmrt_tensor` 分配输入，调用 `bm_image_attach_contiguous_mem` 将转换后的图像缓冲绑定到输入显存，再由 `bmcv_image_convert_to` 执行数值转换。

自行调用 BMRuntime 时，在输出张量数组已按 `output_num` 分配、输入已准备好的前提下，按下面的顺序提交并同步。

```cpp
bool ok = bmrt_launch_tensor(bmrt, netinfo->name, &input_tensor,
    netinfo->input_num, output_tensors.data(), netinfo->output_num);
if (!ok || bm_thread_sync(handle) != BM_SUCCESS)
    throw std::runtime_error("Inference failed");
```

这里对应单输入模型。多输入模型应传入包含全部输入的张量数组。同步成功后再读取输出，并按缓冲区所有权释放或复用资源。

### 3.3 将 SoC 输出映射改成 PCIe 回读

两端实际执行的分支如下，调用日志位于样例的 `evidence/soc/sample.mp4.log` 和 `evidence/pcie/sample.mp4.log`。

| 运行模式 | 实测 `pcie_soc_mode` | CPU 后处理前后的操作 |
| --- | --- | --- |
| SoC | 1 | `bm_mem_mmap_device_mem` 映射，`bm_mem_invalidate_device_mem` 使缓存失效，读完后调用 `bm_mem_unmap_device_mem` |
| PCIe | 0 | 分配主机缓冲，调用 `bm_memcpy_d2s_partial` 回读，CPU 解析主机缓冲 |

如果已使用官方 `get_cpu_data`，函数内部已有上述分支。自行读取单个 FP32 输出时，可在同步成功后使用以下片段。

```cpp
auto &t = output_tensors.at(0);
if (t.dtype != BM_FLOAT32)
    throw std::runtime_error("Expected FP32 output");
std::vector<float> host(bmrt_shape_count(&t.shape));
auto rc = bm_memcpy_d2s_partial(handle, host.data(),
    t.device_mem, host.size() * sizeof(float));
if (rc != BM_SUCCESS) throw std::runtime_error("D2H failed");
// 将 host.data() 交给原有 CPU 后处理，保持 host 存活至解析结束。
```

本模型每帧读取 `8400 × 84 × 4 = 2,822,400` 字节。INT8 或 UINT8 输出应按实际类型读取，再按模型量化参数转换。官方示例在消费完成后用 `bm_free_device` 释放本次分配的输出显存。使用预分配缓冲的项目由缓冲持有者统一释放。

### 3.4 从一张卡扩到多张卡

把业务的 `stream_id` 映射到一个 `dev_id`。在该卡进程内创建解码器、检测器和缓冲区，结果携带流号和帧号返回。两张卡的 `device_mem` 和 `bm_image` 归各自设备管理，不能把卡 0 上的设备地址直接交给卡 1。对独立视频文件，可将待处理文件放入队列，让空闲卡领取下一个文件。详细代码和实测任务表见 [Python 调用与调度指南](./bm1684x-python-dispatch.md)。

## 4. 验证自己的迁移结果

两端输入使用同一个文件，从同一帧开始，先关闭抽帧和丢帧策略。原 SoC 程序可以在画框前按以下 JSONL 格式记录输出。帧号从 0 开始，坐标为原图像素，空帧也写一行。

```jsonl
{"frame":0,"detections":[{"class_id":2,"score":0.9,"xyxy":[3,5,28,42]}]}
{"frame":1,"detections":[]}
```

`compare.py` 按帧号匹配，忽略同帧内检测框顺序，严格比较类别、坐标和分数。若客户算法允许浮点误差，应按业务约定设置同类框 IoU、分数偏差、漏检和多检的验收标准。分类或分割使用原任务的指标。

| 现象 | 先看什么 |
| --- | --- |
| 无法打开卡 | 检查设备节点、访问权限、设备号和驱动版本，单独跑 `bmrt_test` |
| 找不到 `cv::bmcv` 或 `CAP_PROP_OUTPUT_YUV` | 核对编译时头文件和 `ldd` 输出，确认使用算能 OpenCV |
| 模型哈希不匹配 | 对照 `evidence/soc/hashes.txt`。自有模型按第 2.2 节直接运行 |
| 第一帧就有差异 | 固定该帧，按解码像素、模型输入、原始输出、后处理的顺序比对 |
| 坐标整体偏移 | 核对 letterbox 的缩放比例、补边方向及坐标还原时的取整 |
| 单帧正确，但视频速度低 | 分开计时取帧、图像桥接、推理、结果回读、画框和编码 |

### 接入 bm1684x-ep-demos 的单路视频入口

完成基础验证后，可使用 [bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos) 的统一入口。设备已部署 EP 时将 EP 设为该工程的绝对路径（例如 `EP=/userdata/1684X-EP-demo`）；首次获取时可克隆到当前用户的主目录，按仓库 README 准备依赖和资源。

```bash
git clone https://github.com/XingTunAI/bm1684x-ep-demos.git "$HOME/bm1684x-ep-demos"
EP="$HOME/bm1684x-ep-demos"
```

下列命令沿用第 1.2 节的 KIT、MODEL 和 DEV，直接传入已经取得的模型。构建脚本需要 CMake 3.13+ 和 `third_party/sophon-demo`。该入口要求本地 H.264、1920×1080、25 FPS，配套样片满足要求。

```bash
cd "$EP"
bash demos/yolov8/build.sh
bash demos/yolov8/run.sh --devices "$DEV" --streams 1 --duration 10 \
  --warmup 2 --score-gate off --input "$KIT/sample.mp4" \
  --bmodel "$MODEL" --classnames "$KIT/coco.names"
```

终端打印的目录内，外层 `summary.json` 应为 `completed` 且各卡退出码为 0。卡级目录下的 `stages.csv` 给出测量结果。普通入口会循环播放文件，使用首轮 100 帧与参考结果对齐。

修改检测器时注意链接目标。普通视频入口在 `demos/yolov8/main.cpp`，实际编译的是 `demos/hdmi_wall/detector/yolov8_det.cpp`。同名的 `demos/yolov8/detector/` 用于诊断对照。[EP 构建配置](https://github.com/XingTunAI/bm1684x-ep-demos/blob/HEAD/demos/yolov8/CMakeLists.txt)

## 5. 实测结果与性能复现

2026-12-09 使用相同模型、类别表、3 张图片和一段 4 秒视频进行验证。官方示例两端的 3 张图片共 11 个框，100 帧视频共 1,062 个框，逐项一致。配套样例两端也都通过了严格比对。EP 单卡单路入口首轮 100 帧结果一致。现场 EP 后端使用 g++ 直接链接，运行使用对应的 `run.sh`。

| 单路、batch 1、设备 0 | BM1684X SoC | RK3588 + BM1684X PCIe |
| --- | ---: | ---: |
| 官方原版，解码、检测、画框、编码并写 MP4 | 38.86 FPS | 4.37 FPS |
| 配套样例，设备帧桥接、检测并写 JSONL | 68.02 FPS | 24.17 FPS |
| 官方原版推理调用 | 3.117 ms/帧 | 2.980 ms/帧 |
| 官方原版后处理，含输出访问 | 3.229 ms/帧 | 41.244 ms/帧 |

每组先运行一次预热，再独立启动三次，取三轮 FPS 中位数。每次以 100 帧除以进程启动到退出的时间，包含模型初始化和收尾。两种流程输出内容不同，请按表中同一行比较。可在样例目录复测 JSONL 流程。

```bash
cd "$KIT"
python3 benchmark.py "$MODEL" "$DEV"
```

在另一次分段计时中，PCIe 官方视频流程平均每帧取帧 58.02 ms、图像桥接 19.32 ms、写视频 93.18 ms。单独跟踪 100 次结果回读，平均 39.01 ms，已计入后处理路径。以上为主机侧调用耗时，包含可能的等待时间。

只消费检测框的项目可以从 `port.cpp` 开始。需要输出标注视频的项目应保留画框和编码，按照完整链路验收。两端 SDK、主机和图像处理路径均有差异，四秒短片的测量值不能直接外推到长期运行或多路摄像头。

**复核记录**　样例内的 `evidence/soc/` 与 `evidence/pcie/` 保存了输入哈希、各轮日志、阶段计时和逐帧检测结果。`kit-bench.log` 对应配套样例，`run1.log` 至 `run3.log` 对应官方原版。样片来源和第三方许可见 `NOTICE.txt`。

### 5.1 单卡与多卡压力测试

先确定业务目标：每路输入的编码、分辨率和帧率，每卡路数，允许的丢帧率和 P95 延迟，以及连续运行时长。以下按同一模型、输入和输出设置逐级加压。单独记录预热与正式测量的起止时间。

| 测试阶段 | 固定什么、增加什么 | 记录什么 |
| --- | --- | --- |
| 单卡纯推理 | 在一张卡上加载一次模型，复用已准备好的设备输入，预热后重复提交。每次在同步完成处结束计时 | 记录 batch、完成样本数、总耗时、单次 P50/P95。每秒样本数等于完成样本数除以实测秒数 |
| 解码与编码 | 同一段素材先只解码，再按业务参数编码并写本地文件。保持输入速率和每卡路数一致 | 每路解码帧数、编码提交帧数、文件可读帧数和错误。推流时另记接收端帧数 |
| 单卡完整业务 | 从一路开始，逐次增加该卡并发路数。每路都走业务实际使用的解码、预处理、推理、后处理与输出 | 每路有效 FPS、端到端 P95、丢帧数、队列峰值。另记主机 CPU、内存和卡显存 |
| 一拖二或一拖四 | 按 bm-smi 枚举的卡号分流。先每卡一路，再保持每卡相同负载同步加压 | 分别列出每卡每路结果和整机总吞吐。检查最慢一路、主机 I/O 与输出是否跟得上 |

在一拖二上，可先并发复测仓库的参考模型，两张卡各处理同一个 100 帧样片。以下 Bash 命令为每张卡保留独立日志；任一卡失败，整组返回失败。测试一拖四时，将循环中的卡号替换为本机实际枚举的四个编号。

```bash
cd "$KIT"
mkdir -p results
(
  logs=$(mktemp -d results/multicard.XXXXXX) || exit 1
  echo "Logs: $logs"
  pids=()
  for dev in 0 1; do
    python3 benchmark.py "$MODEL" "$dev" >"$logs/card-$dev.log" 2>&1 &
    pids+=("$!")
  done
  rc=0
  for pid in "${pids[@]}"; do wait "$pid" || rc=1; done
  exit "$rc"
)
```

该命令每卡独立启动四轮短任务，并逐轮核对 JSONL。验收长稳时，改用常驻业务进程，保持模型已加载，在约定时长内持续送入目标路数。用同一测量窗口内各路实际完成的帧数之和除以窗口秒数，得到整机吞吐。结束后核对逐路产出、队列是否持续增长、显存与主机内存是否持续上涨，以及有无超时或重连。记录满足全部指标的最高实测路数。
