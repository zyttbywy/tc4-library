# TC4库

面向 AURIX TC4Dx 的驱动、视觉处理和 PPU 推理库，附带当前应用工程。仓库保持 ACS 的原生工程结构，可直接编译现有应用，也可按模块复用。

桌面 **TC4下载助手** 支持选择工程、仅主控 / 仅 PPU / 同时下载、地址预览、读回校验及编译；源码与说明在 [tools/TC4Downloader](tools/TC4Downloader/README.md)。

## 上电屏幕与摄像头例程

当前默认启动 `TC4/Examples/camera_screen.c`：屏幕横向 320×240，中间实时显示 SCC8660 的 160×120 RGB565 图像，等比例放大到 256×192；左右显示测试色块，底部显示屏幕刷新帧率、已显示帧数、采集帧数和丢帧数。屏幕文字使用现有 ASCII 字库。

摄像头配置失败会显示 `SCCB CONFIG FAILED` 或 `VSYNC NOT DETECTED`；初始化后连续 2 秒没有新画面会显示 `NO FRAME`。`LCD FPS` 是显示刷新率，不等于摄像头配置的 60 FPS；显示较慢时丢帧计数可能增长。

例程仅运行屏幕和摄像头，不启动 PPU 推理、Wi-Fi 或运动命令发送。原识别应用仍在 `Cpu0_Main.c` 的 `app_vision_main()` 中。将 `TC4/app_startup.h` 的 `APP_STARTUP_CAMERA_SCREEN` 改为 `0U` 可恢复原应用，再重新编译。硬件引脚沿用当前驱动，见库使用说明。

## 快速使用

工具链：AURIX Configuration Studio **1.0.22**，包含 TriCore GCC 11 和 ARC LLVM。编译不需要 Python，也不需要重新训练模型。

在当前目录运行：

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

其他安装位置可用 `-ACSPath 'D:\Infineon\ACS\eclipse'` 指定。脚本先清理旧构建，再依次构建 `TC4_PPU` 和 `TC4`；遇到编译错误或警告会失败。日志在 `.build/build.log`，固件在两个工程各自的 `Debug/` 目录。

也可在 ACS 中通过 **File → Import → Existing Projects into Workspace** 导入 `TC4` 和 `TC4_PPU`，然后构建 `TC4`。主工程引用 PPU 工程，两者必须同时导入。烧录时为当前调试器新建调试配置，并添加 PPU 的 ELF；本机已有的调试配置保留在本地，不提交硬件序列号和绝对路径。

## 库结构

| 目录 | 内容 |
| --- | --- |
| `TC4/Devices/` | 板级驱动和算法，每个模块有独立公开头文件 |
| `TC4/tc4_libs.h` | 统一公开头文件，仅汇总接口，不自动初始化硬件 |
| `TC4/Libraries/` | Infineon iLLD、寄存器定义、启动及服务代码 |
| `TC4/Dave/Generated/` | 当前板卡的时钟、定时器和中断等生成配置 |
| `TC4/Dave/Model/` | ACS 配置模型，重新生成配置时使用 |
| `TC4/Configurations/` | 芯片、启动和异常处理配置 |
| `TC4/Cpu0_Main.c` | 当前应用示例和初始化顺序 |
| `TC4_PPU/` | PPU 程序、模型、链接脚本、模型工具 |
| `docs/库使用说明.md` | 模块入口、引脚、迁移及使用约束 |

应用里可以 `#include "tc4_libs.h"`，也可以只包含需要的模块头文件。移植时需要一起保留依赖的 iLLD、配置、生成代码和链接脚本；不能只复制 `Devices` 后直接按普通 PC C 库编译。

当前默认卡片识别模式为 `APP_CARD_MODE_BLOB_CLASSIFIER`（色块定位 + PPU 分类），在 `TC4/app_card_mode.h` 中选择。Wi-Fi、IMU 等启用开关与引脚说明见使用说明。PPU 当前模型是六类卡片分类器，八输出通道中的最后两通道用于填充；YOLO 分支不是当前模型已实现的检测能力。

## 本机配置与资料

- Wi-Fi 私有参数放在 `TC4/Devices/WifiSpi/wifi_spi_local.h`，已忽略。首次使用时从同目录的 `wifi_spi_local.example.h` 复制并填写；不填也能编译，默认 Wi-Fi 关闭。
- `资料/` 中的三份硬件 PDF 留在当前工作区，作为本机参考，不纳入本次源码提交。
- `Debug/`、`.metadata/`、`.build/`、日志、缓存和调试器配置不纳入版本控制。
- 当前仓库保留原有 Git 历史；旧版本中的文件仍可从历史查阅。

## 警告修复

Shell 的 Backspace/Delete 原来使用 `strncpy` 搬移重叠内存，已改为 `memmove`，保留原有长度计算和字符串终止操作。PPU 自动生成模型删除了四个未使用的尺寸变量与三个未使用别名；量化常量和推理表达式保持不变。重新导出 `model.c` 后应再次编译检查。

硬件行为需要在对应接线的实板上验证，编译通过不等同于实板功能验证。

## 第三方代码

保留各源文件原有版权和许可说明。Infineon、器件驱动及模型相关代码分别遵循其原始条款，见 [第三方说明](docs/第三方说明.md)。本仓库未为全部第三方代码统一改授许可证。
