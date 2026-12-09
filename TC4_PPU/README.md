# PPU 推理模块与模型替换

当前固件运行 **新版 80×80 加宽分类模型**。它接收主控提供的图像，执行已编译进固件的网络，再通过共享内存返回分类结果。它不会运行时加载 `.onnx` 或 `.pt` 文件。

## 代码分层

| 文件 | 职责 | 换模型时如何处理 |
| --- | --- | --- |
| `Ppu_Main.c` | 启动握手、双缓冲取帧、计时、共享内存发布 | 相同通信协议下通常不改 |
| `ppu_model.h/.c` | 调用生成的 `entry()`、管理向量输出内存 | 换入口签名、数据类型或任务时修改 |
| `ppu_classifier.h/.c` | 分类排序、前两名差值和评分 | 同规格分类器可复用；检测/分割需要新解析器 |
| `model.c` | ONNX2C 生成的网络计算与权重常量 | 更换网络或权重后重新生成 |
| `onnx2c_ppu_inline.h` | 生成代码依赖的 PPU 向量运算实现 | 与使用的转换器版本匹配 |
| `../TC4/Devices/Ppu/ppu_model_config.h` | 主控、PPU 和 Python 工具共用的输入输出常量 | 改尺寸或类别时统一修改并重新构建两端 |
| `../TC4/Devices/Ppu/ppu_protocol.h` | 双缓冲、结果和状态的共享内存布局 | 改协议时同步更新主控与 PPU |
| [`check_model.py`](../tools/TC4Assistant/model_tools/check_model.py) | ONNX 接口、量化参数和已验证算子集合检查 | 转换前使用；不代替转换器或精度验证 |

PPU 主循环只调用两个模型接口：

```c
ppu_model_run(input);                 /* 执行网络；计时只包含这一段 */
bool valid = ppu_model_read_result(&result); /* 解码结果 */
```

适配器当前是单调用者、非重入接口。输出缓冲放在 PPU 向量内存；分类解析使用普通标量数组，便于在电脑上测试。有效结果发布 `resultCount=1`；非法输出发布无效结果，主控读取接口会拒绝它。

## 保留的分类模型

| 版本 | 卷积通道 | 参数量 | INT8 验证集 | ONNX |
| --- | --- | ---: | ---: | --- |
| 64×64 加宽版 | 12 → 24 → 40 → 64 | 44,986 | 1,656/1,668 | [64×64 加宽版](../model/tc4_character64_int8.onnx) |
| 新版 80×80 加宽（默认） | 8 → 16 → 48 → 96 | 73,930 | 1,657/1,668 | [新版 80×80 加宽](../model/tc4_character80wide_int8.onnx) |

两版共享同一份[类别顺序](../model/tc4_character64_labels.txt)。[训练入口](../model/README.md) 的 `--architecture` 支持 `character64` 和 `character80wide`，直接读取数据集原有的 `train/` 和 `val/`。切换时在下载助手选择对应的 ONNX 并部署，然后编译主控和 PPU。

## 当前默认模型的规格

- 摄像头中心区域经主控缩放和 RGB565 展开后输入 `uint8 [1,3,80,80]`，NCHW，`scale=1/255`、`zero_point=0`。
- 输出 `float32 [1,10]`，十个分数按上表所用的类别顺序排列。
- 返回的 `scoreQ15` 是前两名分数差经过 fast-sigmoid 的映射，**不是 softmax 概率**。`outputChecksum` 为兼容已有诊断协议仍保存第一个 logit 的采样值，不是完整输出 CRC。
- 推理耗时按入口中的 450 MHz 常量估算；若 PPU 实际时钟改变，需要同步更新计时换算。

## 模型转换与架构说明

需要区分三层：

1. **训练脚本提供上表两种架构。** 两版都用首层步长为 2 的卷积、三组卷积和最大池化，最后用卷积输出 10 个类别分数。
2. **ONNX2C 是转换环节。** 当前工程保留的生成结果来自 ONNX2C V1.0.7，目标为 ARC PPU256。转换器能否处理其他网络取决于其算子、量化形式、静态形状及内存占用，需先通过检查脚本与转换器验证。
3. **生成的 `model.c` 对应一次具体转换。** 网络结构、尺寸、量化常数和权重都已固化；只替换 `.onnx` 或 `.pt` 不会改变板上推理。换训练权重也要重新生成 `model.c` 并重编译 PPU。

## 可靠的替换流程

**换同输入输出规格的分类网络或新权重：**

1. 训练并导出 ONNX，按主控的实际预处理做量化和验证，保持类别顺序。
2. 在下载助手的「模型部署」选择 ONNX，先检查，再部署生成代码和共享配置。
3. 编译并检查链接后的 CSM、VCCM 和 Flash 占用，使用固定输入比对 ONNX Runtime 与板上结果。
4. 两端烧录同一次部署生成的固件，确保模型契约一致。当前摄像头例程通过 `ppu_vision_init()` 启动 PPU。

**换输入尺寸、通道数、类别数、输出布局或任务类型：**还需修改共享模型配置、主控预处理、输出适配层；共享内存大小变化时必须一起检查链接脚本，并构建、下载兼容的主控和 PPU。检测模型需要框解码等后处理，不能复用分类器的 top-1 解析。

## 当前内存余量

实际占用见 `TC4_PPU/Debug/TC4_PPU.map`。

## 验证

```powershell
python -m unittest discover -s tools/TC4Assistant/tests -v
gcc -std=c99 -Wall -Wextra -Werror TC4_PPU/ppu_classifier.c tests/ppu/test_classifier.c -o .build/ppu_classifier_test.exe -lm
.\.build\ppu_classifier_test.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

模型检查依赖 `onnx` 和 `numpy`，训练另需 TensorFlow、ONNX Runtime 和 Pillow；普通固件编译仅依赖 ACS。更换网络结构后建议在板端与 ONNX Runtime 之间核对一次固定输入输出。

## 主控调用库

主控包含 `Devices/Ppu/ppu_vision.h` 即可使用。初始化外设时调用一次 `ppu_vision_init()`，提交相机帧后在主循环轮询结果。ROM 中的主控和 PPU 镜像需要来自同一次部署构建。

```c
PpuVisionResult result;

if (ppu_vision_init() == PPU_VISION_OK)
{
    /* 对每一帧，stride 的单位是像素。SCC8660 的 RGB565 需要交换字节。 */
    ppu_vision_submit(rgb565, width, height, stride, TRUE);
}

/* 在主循环调用。可以先做其他工作，再轮询 PPU。 */
if (ppu_vision_poll(&result) == PPU_VISION_OK)
{
    if (result.task == PPU_TASK_CLASSIFICATION)
    {
        /* result.classification.classIndex 是从 0 开始的类号。 */
    }
    else
    {
        /* result.detections.boxes 中的坐标已经换算为原图像素。 */
    }
}
```

同一主控任务使用这组函数，一次等待一帧。提交成功后可立即归还摄像头缓冲区。设备端分类分数来自前两类的 logit 分差，检测分数来自模型输出。检测到零个框也是成功结果。

