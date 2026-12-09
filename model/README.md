# TC4 分类模型

`character64.py` 定义 64×64 加宽版，`character80wide.py` 定义新版 80×80 加宽版。目录中的两份 `tc4_character*_int8.onnx` 可以直接交给 TC4Assistant 的模型部署页面。

在装有 TensorFlow、NumPy、Pillow、ONNX 和 ONNX Runtime 的 Python 环境中，从工程根目录运行以下命令。

```powershell
python .\model\train.py "你的数据集目录" --architecture character64
python .\model\train.py "你的数据集目录" --architecture character80wide --epochs 32
```

数据集通过命令行传入。脚本读取现有的 `train/<类别>/` 和 `val/<类别>/`，要求两边各有十个同名类别，按类别目录名排序确定序号。

每次训练会在 `runs/` 下创建带时间和架构名的目录，自动保存每轮日志 `training.csv`、类别顺序 `labels.txt`、训练权重 `model.weights.h5`、验证报告 `metrics.json` 和量化模型 `model_int8.onnx`。Git 忽略 `runs/` 下的训练产物。

训练使用 TensorFlow/Keras。训练结束后，脚本把权重导出为 ONNX opset 13 的量化图，并用 ONNX Runtime 跑验证集。部署时选择 `model_int8.onnx`，下载助手会将其转换为 PPU 固件使用的 C 代码。
