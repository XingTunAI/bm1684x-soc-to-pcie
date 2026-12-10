# 附录    自有模型的转换、量化与板端验证

## 按手头的模型选择起点

先确认推理在哪颗芯片上执行。下面以 BM1684X 为目标，RK3588 运行主程序。客户自己的模型也可以部署，是否需要转换取决于现有模型格式和目标芯片。

| 已有文件 | 迁到 BM1684X 的做法 |
| --- | --- |
| 面向 BM1684X 的 .bmodel | 直接到第三步，用目标卡和厂商固件配套的 BMRuntime 验证。 |
| ONNX（.onnx） | 按第一步用 TPU-MLIR 编译浮点 BModel。导出时若有外部权重文件，一并提供。 |
| PyTorch 训练权重（.pt、.pth） | 用原工程的网络定义和配置加载权重、切换到推理模式，导出 ONNX。先用相同输入比对 PyTorch 与 ONNX 输出，再进入第一步。 |
| TFLite 或 Caffe | 核对所用 TPU-MLIR 版本的前端和算子支持。TFLite 准备 .tflite；Caffe 准备网络定义 .prototxt 和对应的 .caffemodel 权重。 |
| 瑞芯微 .rknn 或其他芯片的部署文件 | 向算法提供方索取编译前的 ONNX，或取得可重新导出的原工程和权重。原设备保留一组测试输入与输出，作为迁移基线。 |

**从 RK3588 NPU 迁到 BM1684X。** 常见原流程是 ONNX 经 RKNN-Toolkit2 编译成 .rknn。TPU-MLIR 的标准输入格式不包含 .rknn；拿到同一份原始 ONNX 后，从它重新编译面向 BM1684X 的 .bmodel。同步记录 RKNN 转换时配置的通道顺序、均值、缩放系数和应用端后处理，以免漏做或重复预处理。只有 .rknn 且无法取得源模型时，这条标准转换路径缺少输入。[瑞芯微 RKNN-Toolkit2](https://github.com/airockchip/rknn-toolkit2) · [TPU-MLIR 模型转换前端](https://github.com/sophgo/tpu-mlir/blob/master/python/tools/model_transform.py)

模型编译在配置好 TPU-MLIR 的开发机上进行，板端负责加载和验证。源码和安装说明见 [sophgo/tpu-mlir](https://github.com/sophgo/tpu-mlir)。需要查看编译器源码时，在开发机执行：

```bash
git clone https://github.com/sophgo/tpu-mlir.git
```

<a id="section-1"></a>

## 第一步    从 ONNX 生成可对照的浮点模型

[算能《TPU-MLIR 快速入门》1.6   /   第 3 章  编译 ONNX 模型](https://doc.sophgo.com/sdk-docs/v24.04.01/docs_latest_release/docs/tpu-mlir/quick_start/html/03_onnx.html)

先用 model_transform.py 生成 MLIR 中间文件，保留一组输入与参考输出。再用 model_deploy.py 面向 bm1684x 生成浮点 .bmodel。先对同一组输入比较数值，方便在量化之前找出预处理或模型转换问题。

以下命令按上述 TPU-MLIR 1.6 教程的命令名和参数编写，示例假设单个 FP32 输入、NCHW、固定尺寸 640×640。在开发机的工作目录准备 model.onnx 和 input.npz；NPZ 中用 ONNX 输入名保存原工程预处理后的张量。按实际模型替换输入形状，其他工具版本用本机 --help 核对目标芯片参数。

```bash
model_transform --model_name customer --model_def model.onnx \
  --input_shapes '[[1,3,640,640]]' --test_input input.npz \
  --test_result reference.npz --mlir customer.mlir
model_deploy --mlir customer.mlir --processor bm1684x --quantize F16 \
  --test_input input.npz --test_reference reference.npz \
  --model customer_bm1684x_f16.bmodel
```

将生成的模型复制到目标主机。先用相同输入对照原框架和 BModel 的输出，再按检测、分类或分割任务对照原设备的业务结果。若原设备使用 INT8，保留同一验证集，分别记录浮点转换和后续 INT8 量化引入的误差。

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
