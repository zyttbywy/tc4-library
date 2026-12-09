"""Train and export a TC4Dx character classifier on train/val class folders."""
import argparse
from datetime import datetime
import json
import os
from pathlib import Path

os.environ.setdefault("TF_CPP_MIN_LOG_LEVEL", "2")
os.environ.setdefault("OMP_NUM_THREADS", "8")
import numpy as np
import onnx
from onnx import TensorProto as T, helper as h, numpy_helper as n
import onnxruntime as ort
from PIL import Image
import tensorflow as tf

import character64
import character80wide

ARCHITECTURES = {
    'character64': character64,
    'character80wide': character80wide,
}
RUNS = Path(__file__).resolve().parent / 'runs'


def load_data(samples, size):
    # Match the MCU path: RGB565 channel expansion and top-left nearest resize.
    images, labels = [], []
    for label, path in samples:
        with Image.open(path) as source:
            rgb = np.asarray(source.convert("RGB"))
        height, width = rgb.shape[:2]
        ys, xs = np.arange(size) * height // size, np.arange(size) * width // size
        rgb = rgb[ys[:, None], xs]
        shift = np.array([3, 2, 3], dtype=np.uint8)
        quant = rgb >> shift
        images.append((quant << shift) | (quant >> (8 - 2 * shift)))
        labels.append(label)
    return np.stack(images), np.asarray(labels)


def export_quantized(network, stages, head, calibration, size, path):
    features = tf.keras.Model(network.input, [stage[2] for stage in stages] + [network.output])
    activation_scales = [max(float(np.max(a)), 1e-6) / 255
                         for a in features.predict(calibration, batch_size=32, verbose=0)[:-1]]
    logits = network.predict(calibration, batch_size=32, verbose=0)
    output_scale = max(float(np.max(np.abs(logits))), 1e-6) / 127
    initializers, nodes = [], []

    def init(name, value, dtype):
        initializers.append(n.from_array(np.asarray(value, dtype=dtype), name))
        return name

    def qparams(name, scale, zero, dtype):
        return [init(name + "_scale", scale, np.float32), init(name + "_zero", zero, dtype)]

    current = "rgb"
    input_scale = 1 / 255
    nodes.append(h.make_node("DequantizeLinear", ["input", *qparams("input", input_scale, 0, np.uint8)], [current]))
    for index, conv in enumerate([stage[0] for stage in stages] + [head]):
        name = f"conv{index + 1}"
        weights = conv.get_weights()[0]
        is_head = index == len(stages)
        if is_head:
            bias = head.get_weights()[1]
        else:
            bn = stages[index][1]
            gamma, beta, mean, variance = bn.get_weights()
            factor = gamma / np.sqrt(variance + bn.epsilon)
            weights = weights * factor
            bias = beta - mean * factor
        weights = weights.transpose(3, 2, 0, 1)
        weight_scale = max(float(np.max(np.abs(weights))), 1e-8) / 127
        weight_q = init(name + "_wq", np.clip(np.rint(weights / weight_scale), -127, 127), np.int8)
        nodes.append(h.make_node("DequantizeLinear", [weight_q, *qparams(name + "_w", weight_scale, 0, np.int8)], [name + "_wf"]))
        bias_scale = input_scale * weight_scale
        bias_q = init(name + "_bq", np.rint(bias / bias_scale), np.int32)
        nodes.append(h.make_node("DequantizeLinear", [bias_q, *qparams(name + "_b", bias_scale, 0, np.int32)], [name + "_bf"]))
        pool = not is_head and stages[index][3]
        padding, stride = (0, 1) if is_head else (1, 1 if pool else 2)
        nodes.append(h.make_node("Conv", [current, name + "_wf", name + "_bf"], [name + "_raw"], name=name,
                                 kernel_shape=list(weights.shape[2:]), pads=[padding] * 4, strides=[stride] * 2))
        output_scale_here = output_scale if is_head else activation_scales[index]
        params = qparams(name + "_out", output_scale_here, 0, np.int8 if is_head else np.uint8)
        # UINT8 saturation at zero encodes ReLU and leaves Conv/Q/DQ adjacent for fusion.
        nodes.append(h.make_node("QuantizeLinear", [name + "_raw", *params], [name + "_q"]))
        current = name + "_f"
        nodes.append(h.make_node("DequantizeLinear", [name + "_q", *params], [current]))
        if pool:
            nodes.append(h.make_node("MaxPool", [current], [name + "_pool"], name=name + "_pool",
                                     kernel_shape=[2, 2], strides=[2, 2]))
            nodes.append(h.make_node("QuantizeLinear", [name + "_pool", *params], [name + "_pool_q"]))
            current = name + "_pool_f"
            nodes.append(h.make_node("DequantizeLinear", [name + "_pool_q", *params], [current]))
        input_scale = output_scale_here
    nodes.append(h.make_node("Flatten", [current], ["scores"], axis=1))
    graph = h.make_graph(nodes, "tc4_digits", [h.make_tensor_value_info("input", T.UINT8, [1, 3, size, size])],
                         [h.make_tensor_value_info("scores", T.FLOAT, [1, 10])], initializers)
    model = h.make_model(graph, ir_version=8, opset_imports=[h.make_opsetid("", 13)])
    onnx.checker.check_model(model, full_check=True)
    onnx.save(model, path)


def evaluate(network, model_path, images, labels):
    fp = network.predict(images.astype(np.float32) / 255, batch_size=32, verbose=0).argmax(axis=1)
    options = ort.SessionOptions()
    options.intra_op_num_threads = 1
    session = ort.InferenceSession(model_path.read_bytes(), options, providers=["CPUExecutionProvider"])
    quant = np.asarray([session.run(None, {"input": image.transpose(2, 0, 1)[None].copy()})[0][0]
                        for image in images]).argmax(axis=1)
    return {"samples": len(labels), "float_correct": int(np.sum(fp == labels)),
            "quant_correct": int(np.sum(quant == labels)),
            "confusion": np.bincount(labels * 10 + quant, minlength=100).reshape(10, 10).tolist()}


def read_splits(root):
    classes = sorted(p.name for p in (root / 'train').iterdir() if p.is_dir())
    if len(classes) != 10 or {p.name for p in (root / 'val').iterdir() if p.is_dir()} != set(classes):
        raise ValueError('Expected ten matching class folders in train and val')
    splits = {}
    for split in ('train', 'val'):
        splits[split] = [(index, path) for index, label in enumerate(classes)
                         for path in sorted((root / split / label).iterdir())
                         if path.is_file() and path.suffix.lower() in ('.jpg', '.jpeg', '.png', '.webp')]
    print({name: len(samples) for name, samples in splits.items()}, flush=True)
    return classes, splits


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('--architecture', choices=ARCHITECTURES, default='character64')
    parser.add_argument('--epochs', type=int, default=32)
    args = parser.parse_args()
    tf.config.threading.set_intra_op_parallelism_threads(8)
    tf.config.threading.set_inter_op_parallelism_threads(2)
    tf.keras.utils.set_random_seed(2026)
    classes, splits = read_splits(args.dataset)
    architecture = ARCHITECTURES[args.architecture]
    size, channels, pooled = architecture.SIZE, architecture.CHANNELS, architecture.POOLED
    run = RUNS / f"{datetime.now():%Y%m%d_%H%M%S_%f}_{args.architecture}"
    run.mkdir(parents=True, exist_ok=False)
    print(f"Run directory: {run}", flush=True)
    (run / 'labels.txt').write_text('\n'.join(classes) + '\n', encoding='utf-8')
    train_x, train_y = load_data(splits['train'], size)
    val_x, val_y = load_data(splits['val'], size)
    train_float = train_x.astype(np.float32) / 255
    val_float = val_x.astype(np.float32) / 255
    network, stages, head = architecture.build_model()
    augment = tf.keras.Sequential([
        tf.keras.layers.RandomFlip('horizontal'),
        tf.keras.layers.RandomTranslation(0.08, 0.08, fill_mode='nearest'),
        tf.keras.layers.RandomZoom(0.12, fill_mode='nearest'),
        tf.keras.layers.RandomContrast(0.15),
        tf.keras.layers.RandomBrightness(0.12, value_range=(0, 1)),
    ])
    trainer = tf.keras.Sequential([tf.keras.Input((size, size, 3)), augment, network])
    trainer.compile(optimizer=tf.keras.optimizers.Adam(0.002),
                    loss=tf.keras.losses.SparseCategoricalCrossentropy(from_logits=True), metrics=['accuracy'])
    history = trainer.fit(train_float, train_y, batch_size=64, epochs=args.epochs, verbose=2,
                          validation_data=(val_float, val_y), callbacks=[
                              tf.keras.callbacks.CSVLogger(str(run / 'training.csv')),
                              tf.keras.callbacks.ReduceLROnPlateau(monitor='val_loss', patience=3, factor=0.5),
                              tf.keras.callbacks.EarlyStopping(monitor='val_loss', patience=8, restore_best_weights=True),
                          ])
    weights = run / 'model.weights.h5'
    network.save_weights(weights)
    model_path = run / 'model_int8.onnx'
    rng = np.random.default_rng(2026)
    calibration = rng.choice(len(train_float), size=min(768, len(train_float)), replace=False)
    export_quantized(network, stages, head, train_float[calibration], size, model_path)
    macs = sum((size // 2**(i + 1))**2 * cin * cout * 9 * (4 if pooled[i] else 1)
               for i, (cin, cout) in enumerate(zip((3, *channels), channels))) + (size // 16)**2 * channels[-1] * 10
    report = {'architecture': args.architecture, 'size': size, 'channels': channels,
              'pooled': pooled, 'macs': macs, 'train_images': len(train_y), 'classes': classes,
              'best_epoch_by_validation_loss': int(np.argmin(history.history['val_loss'])) + 1,
              'history': history.history, 'validation': evaluate(network, model_path, val_x, val_y)}
    (run / 'metrics.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(f"INT8 validation: {report['validation']['quant_correct']}/{len(val_y)}", flush=True)


if __name__ == '__main__':
    main()
