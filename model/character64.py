"""TC4Dx 64x64 wide classifier."""
from _network import make_network

SIZE = 64
CHANNELS = (12, 24, 40, 64)
POOLED = (False, True, True, True)


def build_model():
    return make_network(SIZE, CHANNELS, POOLED)
