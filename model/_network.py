"""Shared Keras layers and export metadata for the two classifiers."""
import tensorflow as tf


def make_network(size, widths, pooled):
    source = tf.keras.Input((size, size, 3))
    x = source
    stages = []
    for index, channels in enumerate(widths):
        # Explicit symmetric padding keeps the training and exported strides identical.
        x = tf.keras.layers.ZeroPadding2D(1)(x)
        conv = tf.keras.layers.Conv2D(channels, 3, strides=1 if pooled[index] else 2, use_bias=False)
        bn = tf.keras.layers.BatchNormalization()
        x = tf.keras.layers.ReLU()(bn(conv(x)))
        stages.append((conv, bn, x, pooled[index]))
        if pooled[index]:
            x = tf.keras.layers.MaxPooling2D(2)(x)
    head = tf.keras.layers.Conv2D(10, size // 16)
    x = head(x)
    return tf.keras.Model(source, tf.keras.layers.Flatten()(x)), stages, head
