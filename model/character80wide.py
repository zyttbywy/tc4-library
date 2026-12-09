"""TC4Dx 80x80 wide classifier."""
from _network import make_network

SIZE = 80
CHANNELS = (8, 16, 48, 96)
POOLED = (False, True, True, True)


def build_model():
    return make_network(SIZE, CHANNELS, POOLED)
