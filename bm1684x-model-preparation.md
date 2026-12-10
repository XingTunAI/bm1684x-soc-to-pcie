# 附录    自有模型的转换、量化与板端验证

已有兼容 BM1684X 的 .bmodel 时，可直接从第三步开始。需要转换模型时，在配置好 TPU-MLIR 的开发环境完成前两步，再把生成的 .bmodel 复制到 RK3588。源码和安装说明见 [sophgo/tpu-mlir](https://github.com/sophgo/tpu-mlir)。需要查看编译器源码时，在模型转换开发机执行：

```bash
git clone https://github.com/sophgo/tpu-mlir.git
```

<a id="section-1"></a>

## 第一步    从 ONNX 生成可对照的浮点模型

[算能《TPU-MLIR 快速入门》1.6   /   第 3 章  编译 ONNX 模型](https://doc.sophgo.com/sdk-docs/v24.04.01/docs_latest_release/docs/tpu-mlir/quick_start/html/03_onnx.html)

先用 model_transform.py 生成 MLIR 中间文件，保留一组输入与参考输出。再用 model_deploy.py 面向 bm1684x 生成浮点 .bmodel。先对同一组输入比较数值，方便在量化之前找出预处理或模型转换问题。

官方教程使用 YOLOv5s，本手册的板端样例使用 YOLOv8s。输入尺寸、通道顺序、归一化、输出名称和后处理均以自己的模型为准。已在编译时融合的预处理，应用端不要重复执行。

<a id="section-2"></a>

## 第二步    需要 INT8 时，准备校准集并复核精度

[算能《TPU-MLIR 开发参考手册》1.16   /   第 3.1.3 节  INT8 对称和非对称量化](https://doc.sophgo.com/sdk-docs/v25.03.01/docs_latest_release/docs/tpu-mlir/developer_manual/html/03_user_interface.html)

原文摘录　“如果需要转INT8模型, 则需要进行calibration。”

在该教程的训练后量化流程中，用覆盖业务场景的样本运行 run_calibration.py 生成校准表，再交给 model_deploy.py。用独立验证集比较浮点与 INT8 的检测精度和漏检情况，按项目指标验收。

<a id="section-3"></a>

## 第三步    在 RK3588 上选卡、加载并检查输出

[算能《BMRuntime》SDK v23.10.01   /   BMLIB Interface 与 C Interface](https://doc.sophgo.com/sdk-docs/v23.10.01/docs_latest_release/docs/tpu-runtime/reference/html/bmruntime/runtime.html)

关于 bm_dev_request，原文摘录　“用于请求一个设备，得到设备句柄handle。”

结合本机示例，先用 list_devices.py 确认 ID，再调用 bm_dev_request。用 bmrt_test 验证模型可执行，用 inspect_model 检查各张量的形状、数据类型和 scale。若只验证模型，无需先接入视频解码。

[算能《BMCV API》SDK v23.09.01-lts   /   BM1684 与 BM1684X 的图像接口对照](https://doc.sophgo.com/sdk-docs/v23.09.01-lts/docs_latest_release/docs/bmcv/reference/html/api/api_introduct.html)

接入视频后，对照 BM1684X 一列检查图像处理接口。若模型能运行但检测框偏移，先比较补边大小与坐标还原。第 01 章第 3.2 节给出了本样例的实际处理顺序。

版本提示　以上是官方资料摘编。工具参数以所装版本的 --help 为准，接口签名以设备厂商为目标固件配套的 SDK 头文件为准；编译模型时按厂商说明确认工具链与板端 BMRuntime 的兼容性。本手册的板端实测使用配套 YOLOv8s，未对客户自有模型做量化验收。
