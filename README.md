# TC4库

面向 AURIX TC4Dx 的驱动、视觉处理和 PPU 推理库，附带当前应用工程。仓库保持 ACS 的原生工程结构，可直接编译现有应用，也可按模块复用。

配套工具 **TC4Assistant** 支持选择工程、仅主控 / 仅 PPU / 同时下载、地址预览、读回校验及编译；源码与说明在 [tools/TC4Assistant](tools/TC4Assistant/README.md)。

PPU 已分为通信主循环、模型适配器和分类解析器；当前模型规格、转换限制与替换流程见 [PPU 模型说明](TC4_PPU/README.md)。

板上内存分区、摄像头和屏幕的外设分配见 [TC4Dx 资源分配](MEMORY_LAYOUT.md)。 管脚明细见 [PINOUT.txt](PINOUT.txt)。

## 上电屏幕与摄像头例程

当前默认启动 `TC4/Examples/camera_screen.c`：屏幕横向 320×240，中间实时显示 SCC8660 的 160×120 RGB565 图像，等比例放大到 256×192；左右显示测试色块，底部显示屏幕刷新帧率、已显示帧数、采集帧数和丢帧数。屏幕文字使用现有 ASCII 字库。

摄像头配置失败会显示 `SCCB CONFIG FAILED` 或 `VSYNC NOT DETECTED`；初始化后连续 2 秒没有新画面会显示 `NO FRAME`。`LCD FPS` 是显示刷新率，不等于摄像头配置的 60 FPS；显示较慢时丢帧计数可能增长。

当前例程同时把摄像头帧提交给 PPU。主控把摄像头画面中心的正方形送给 PPU，并在屏幕显示预测类别序号。硬件引脚沿用当前驱动，见库使用说明。

## 快速使用

工具链：AURIX Configuration Studio **1.0.22**，包含 TriCore GCC 11 和 ARC LLVM。编译不需要 Python，也不需要重新训练模型。

在当前目录运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

其他安装位置可用 `-ACSPath 'D:\Infineon\ACS\eclipse'` 指定。脚本先清理旧构建，再依次构建 `TC4_PPU` 和 `TC4`；遇到编译错误或警告会失败。日志在 `.build/build.log`，固件在两个工程各自的 `Debug/` 目录。

也可在 ACS 中通过 **File → Import → Existing Projects into Workspace** 导入 `TC4` 和 `TC4_PPU`，然后构建 `TC4`。主工程引用 PPU 工程，两者必须同时导入。烧录时为当前调试器新建调试配置，并添加 PPU 的 ELF；调试配置含本机路径与调试器序列号，已加入 `.gitignore`。

## 库结构

| 目录 | 内容 |
| --- | --- |
| `TC4/Devices/` | 板级驱动和算法，每个模块有独立公开头文件 |
| `TC4/tc4_libs.h` | 统一公开头文件，仅汇总接口，不自动初始化硬件 |
| `TC4/Libraries/` | Infineon iLLD、寄存器定义、启动及服务代码 |
| `TC4/Dave/Generated/` | 当前板卡的时钟、定时器和中断等生成配置 |
| `TC4/Dave/Model/` | ACS 配置模型，重新生成配置时使用 |
| `TC4/Configurations/` | 芯片、启动和异常处理配置 |
| `TC4/App_Main.c` | 摄像头、屏幕和 PPU 例程入口 |
| `TC4_PPU/` | PPU 推理程序、链接脚本和部署工具 |
| [`model/`](model/README.md) | 分类架构、参考 ONNX、训练入口和本地训练记录 |
| `docs/库使用说明.md` | 模块入口、引脚、迁移及使用约束 |

应用里可以 `#include "tc4_libs.h"`，也可以只包含需要的模块头文件。移植时需要一起保留依赖的 iLLD、配置、生成代码和链接脚本；不能只复制 `Devices` 后直接按普通 PC C 库编译。

当前摄像头例程接入 [新版 80×80 加宽分类模型](TC4_PPU/README.md)。

## 本地配置说明

- Wi-Fi 私有参数放在 `TC4/Devices/WifiSpi/wifi_spi_local.h`（已忽略）。首次使用时可从同目录 `wifi_spi_local.example.h` 复制并填写；未配置时默认关闭 Wi-Fi，不影响编译。
- `Debug/`、`.metadata/`、`.build/`、本地资料及调试器配置均不纳入版本控制。
- 重新导出 `TC4_PPU/model.c` 后建议执行一次 `build.ps1` 检查编译警告。

## 第三方代码

各源文件保留原有版权与许可声明，Infineon iLLD、器件驱动及模型工具代码均遵循各自原始条款，详见 [第三方说明](docs/第三方说明.md)。


