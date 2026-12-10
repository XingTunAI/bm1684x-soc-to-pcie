# BM1684X SoC 到 PCIe 算法迁移指南

日期：2026-12-10

适用平台：RK3588 主机与 BM1684X PCIe 算力卡。示例采用 YOLOv8s，开发语言为 C++ 和 Python。

## 目录

首次拿机看整机能力和画面，请先读《BM1684X PCIe EP 使用指南》，运行 [bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos)。进入迁移阶段，先读第 01 章开头的「迁移前：在原 SoC 上留一组对照数据」。目标机环境已就绪时，从该章第 2 节接入自己的工程；需要转换模型时，先查附录。

- [01　SoC 到 PCIe 的 C++ 迁移](./README.md)　第 2.3～2.5 节按解码、推理、编码迁移自己的工程，第 5.1 节验证单卡与多卡负载。
- [02　设备节点与 Device ID](./bm1684x-device-id.md)　按 PCIe 地址选卡，核对程序实际打开的设备。
- [03　Python 调用与多卡调度](./bm1684x-python-dispatch.md)　读取检测结果，按视频流或任务分配设备。
- [附录　自有模型的转换、量化与板端验证](./bm1684x-model-preparation.md)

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

在目标卡用相同输入复跑自己的算法，按业务容差对照结果，再测单卡吞吐和多卡分配。配套源码从 [XingTunAI/bm1684x-soc-to-pcie](https://github.com/XingTunAI/bm1684x-soc-to-pcie) 获取。参考模型从算能 [sophon-demo / YOLOv8_plus_det](https://github.com/sophgo/sophon-demo/tree/1d321406d134ef6cc6a645ed9786454cce9a86f5/sample/YOLOv8_plus_det) 下载，文件名和完整命令见第 01 章第 1.2 节。整机多路演示见 [XingTunAI/bm1684x-ep-demos](https://github.com/XingTunAI/bm1684x-ep-demos)。
