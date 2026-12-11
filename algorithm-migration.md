# BM1684X SoC 到 PCIe 算法迁移指南

适用平台：RK3588 主机与 BM1684X PCIe 算力卡。示例采用 YOLOv8s，开发语言为 C++ 和 Python。

**从 SoC 切换到 PCIe，必须使用目标主机固件配套的 PCIe SDK 重新编译并链接 C++ 应用。** 原 SoC 上已验证的 BM1684X 模型（.bmodel）可以直接复用。沿用同一模型和算法参数，先用一张 PCIe 卡复核结果，再由主机把视频流或离线任务分配到各张卡。首次使用设备时，可先阅读 [BM1684X PCIe EP 使用指南](https://github.com/XingTunAI/bm1684x-ep-demos/blob/master/docs/bm1684x-pcie-ep-guide.md)。

## 修订记录

| 日期 | 作者 | 版本 | 修改说明 |
| --- | --- | --- | --- |
| 2026-12-10 | PQ Qiu | 未编号 | 明确 PCIe SDK 重新编译要求，注明算能官方编译章节，按单卡验证与多卡调度编排目录。 |
| 2026-12-11 | PQ Qiu | V1.0.0 | 建立修订记录，统一标注发布日期、署名和文档版本。 |

## 目录

- [01　SoC 到 PCIe 的 C++ 迁移](./README.md)
  - [1　用参考模型验证 PCIe 运行环境](./README.md#1-用参考模型验证-pcie-运行环境)
  - [2　接入自己的 SoC 工程](./README.md#2-将自己的-soc-工程迁到-rk3588)
    - [2.3　解码迁移](./README.md#23-解码迁移先在目标卡解出同一段视频)
    - [2.4　推理迁移](./README.md#24-推理迁移用同一份输入张量验证自己的模型)
    - [2.5　编码迁移](./README.md#25-编码迁移验证交付给下游的视频)
  - [3　C++ 底层调用](./README.md#3-c-底层调用怎么接)
  - [4　验证迁移结果](./README.md#4-验证自己的迁移结果)
  - [5　实测结果与性能复现](./README.md#5-实测结果与性能复现)
    - [5.1　单卡与多卡压力测试](./README.md#51-单卡与多卡压力测试)
- [02　设备节点与 Device ID](./bm1684x-device-id.md)
  - [1　确定卡号](./bm1684x-device-id.md#1-先确定卡号)
  - [2　为各入口指定卡号](./bm1684x-device-id.md#2-同样是选-1-号卡各入口的参数怎么写)
  - [3　从命令行到 C++ 的完整路径](./bm1684x-device-id.md#3-从命令行到-c-的完整路径)
  - [4　验证任务运行在哪张卡](./bm1684x-device-id.md#4-验证任务确实运行在指定卡上)
- [03　Python 调用与多卡调度](./bm1684x-python-dispatch.md)
  - [1　准备 Python 环境](./bm1684x-python-dispatch.md#1-python-环境需要装什么)
  - [2　将逐帧结果接入 Python 业务](./bm1684x-python-dispatch.md#2-将逐帧结果接入-python-业务)
  - [3　两张卡之间怎样调度](./bm1684x-python-dispatch.md#3-两张卡之间怎样调度)
- [样例源码阅读顺序](#样例源码阅读顺序)
- [迁移验收](#迁移验收)

## 样例源码阅读顺序

| 源码（bm1684x-soc-to-pcie/） | 用途 |
| --- | --- |
| list_devices.py | 枚举设备，按 PCIe 地址查找当前卡号 |
| probe_device.cpp | 用 C++ 申请、查询并释放设备句柄 |
| probe_device.py | 用 Python 直接调用 BMLib |
| inspect_model.cpp | 查看模型网络、输入输出和量化参数 |
| port.cpp | 跟踪视频解码、检测和结果输出 |
| detector/yolov8_det.cpp | 检查预处理、推理、同步和后处理 |
| bridge.cpp | 了解 C++ 会话如何对外提供接口 |
| port_api.py | 在 Python 中读取逐帧检测结果 |
| dispatch.py | 分配任务，记录每个任务使用的卡号 |
| benchmark.py | 复测端到端吞吐量 |
| compare.py | 逐帧对照 SoC 参考结果 |

## 迁移验收

在目标卡用相同输入复跑自己的算法，按业务容差对照结果，再测单卡吞吐和多卡分配。配套源码从 [bm1684x-soc-to-pcie](https://github.com/XingTunAI/bm1684x-soc-to-pcie) 获取。参考模型从算能 [sophon-demo / YOLOv8_plus_det](https://github.com/sophgo/sophon-demo/tree/HEAD/sample/YOLOv8_plus_det) 下载，文件名和完整命令见第 01 章第 1.2 节。整机多路演示见 [bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos)。
