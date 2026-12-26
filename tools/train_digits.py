# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy", "torch"]
# ///
"""Trains the network in app/src/main/cpp/digits.bin, and makes test data for it.

Run with `uv run tools/train_digits.py`. It takes about a minute and needs a C++
compiler, because strokes are turned into images by the app's own code.

Training data is MNIST (images) and the UCI pen-based digits (strokes, by E.
Alpaydin and F. Alimoglu, CC BY 4.0). The pen test set was written by people who
aren't in the training set, and goes through the same steps as the app.
"""

import ctypes
import gzip
import hashlib
import math
import pathlib
import struct
import subprocess
import sys
import tempfile
import urllib.request

import numpy as np
import torch

HIDDEN = 128
EPOCHS = 14
CPP = pathlib.Path(__file__).resolve().parent.parent / "app/src/main/cpp"
SAMPLES = CPP.parent.parent / "androidTest/assets/digit_samples.bin"
CACHE = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(tempfile.gettempdir()) / "digits-data"
MNIST = "https://storage.googleapis.com/cvdf-datasets/mnist/"
PEN = "https://archive.ics.uci.edu/ml/machine-learning-databases/pendigits/"
FILES = {
    "train-images-idx3-ubyte.gz": (MNIST, "440fcabf73cc546fa21475e81ea370265605f56be210a4024d2ca8f203523609"),
    "train-labels-idx1-ubyte.gz": (MNIST, "3552534a0a558bbed6aed32b30c495cca23d567ec52cac8be1a0730e8010255c"),
    "t10k-images-idx3-ubyte.gz": (MNIST, "8d422c7b0a1c1c79245a5bcf07fe86e33eeafee792b84584aec276f5a2dbc4e6"),
    "t10k-labels-idx1-ubyte.gz": (MNIST, "f7ae60f92e00ec6debd23a6088c31dbd2371eca3ffa0defaefb259924204aec6"),
    "pendigits-orig.tra.Z": (PEN, "ceae25d05f1ccfed4d27ca2e5766370fb32ddd685a647567e84cf7685aa7ac8b"),
    "pendigits-orig.tes.Z": (PEN, "55ff1032e789eae273d0a4a1831dd61a2418f36ec5c0647457aa767b36d65960"),
}


def fetch(name: str) -> bytes:
    url, digest = FILES[name]
    path = CACHE / name
    if not path.exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        path.write_bytes(urllib.request.urlopen(url + name, timeout=60).read())
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"{path} is damaged or has changed; delete it and try again")
    return data


def mnist(name: str) -> tuple[np.ndarray, np.ndarray]:
    images = np.frombuffer(gzip.decompress(fetch(f"{name}-images-idx3-ubyte.gz")), np.uint8, offset=16)
    labels = np.frombuffer(gzip.decompress(fetch(f"{name}-labels-idx1-ubyte.gz")), np.uint8, offset=8)
    return images.reshape(-1, 784).astype(np.float32) / 255, labels.astype(np.int64)


def pen(name: str) -> tuple[list[np.ndarray], np.ndarray]:
    """Returns each digit's strokes as rows of x0, y0, x1, y1, with y pointing down."""
    text = subprocess.run(["gzip", "-dc"], input=fetch(name), capture_output=True, check=True).stdout.decode("latin-1")
    digits, labels = [], []
    previous = None
    for line in text.splitlines():
        if line.startswith(".SEGMENT DIGIT"):
            digits.append([])
            labels.append(int(line.split('"')[1]))
        elif line.startswith("."):
            previous = None
        elif digits and len(fields := line.split()) == 2:
            point = (float(fields[0]), -float(fields[1]))
            digits[-1].append((*(previous or point), *point))
            previous = point
    return [np.array(d, np.float32) for d in digits], np.array(labels)


def load_draw_digit_image():
    library = pathlib.Path(tempfile.mkdtemp()) / "digit_image.so"
    wrapper = """
        #include "digit_image.h"
        extern "C" void draw(const Segment *s, size_t n, float *out) {
          const DigitImage image = draw_digit_image({s, n});
          for (size_t i = 0; i < image.size(); ++i) out[i] = image[i];
        }"""
    subprocess.run(
        ["c++", "-std=c++20", "-O2", "-shared", "-fPIC", f"-I{CPP}", "-o", library, CPP / "digit_image.cpp", "-xc++", "-"],
        input=wrapper.encode(), check=True)
    function = ctypes.CDLL(str(library)).draw
    pointer = ctypes.POINTER(ctypes.c_float)

    def draw(segments: np.ndarray) -> np.ndarray:
        segments = np.ascontiguousarray(segments, np.float32)
        image = np.empty(784, np.float32)
        function(segments.ctypes.data_as(pointer), ctypes.c_size_t(len(segments)), image.ctypes.data_as(pointer))
        return image

    return draw


def distort(segments: np.ndarray, random: np.random.Generator) -> np.ndarray:
    """Rotates, slants and stretches a digit slightly."""
    angle, slant = random.uniform(-0.25, 0.25), random.uniform(-0.25, 0.25)
    stretch = random.uniform(0.75, 1.3)
    turn = np.array([[math.cos(angle), -math.sin(angle)], [math.sin(angle), math.cos(angle)]])
    matrix = (turn @ np.array([[stretch, slant], [0, 1]])).astype(np.float32)
    return (segments.reshape(-1, 2) @ matrix.T).reshape(-1, 4)


def main() -> None:
    torch.manual_seed(0)
    random = np.random.default_rng(0)
    draw = load_draw_digit_image()

    mnist_images, mnist_labels = mnist("train")
    pen_strokes, pen_labels = pen("pendigits-orig.tra.Z")
    copies = [np.stack([draw(s) for s in pen_strokes])]
    copies += [np.stack([draw(distort(s, random)) for s in pen_strokes]) for _ in range(9)]
    images = torch.from_numpy(np.concatenate([mnist_images, *copies]))
    labels = torch.from_numpy(np.concatenate([mnist_labels, *[pen_labels] * len(copies)]))

    network = torch.nn.Sequential(
        torch.nn.Linear(784, HIDDEN), torch.nn.ReLU(), torch.nn.Dropout(0.1), torch.nn.Linear(HIDDEN, 10))
    optimizer = torch.optim.AdamW(network.parameters(), lr=2e-3, weight_decay=0.02)
    batches = len(images) // 256
    schedule = torch.optim.lr_scheduler.OneCycleLR(optimizer, 4e-3, total_steps=EPOCHS * batches)
    for _ in range(EPOCHS):
        for batch in torch.randperm(len(images))[: batches * 256].view(batches, 256):
            optimizer.zero_grad()
            torch.nn.functional.cross_entropy(network(images[batch]), labels[batch], label_smoothing=0.05).backward()
            optimizer.step()
            schedule.step()

    network.eval()

    def accuracy(test_images: np.ndarray, test_labels: np.ndarray) -> float:
        with torch.no_grad():
            return (network(torch.from_numpy(test_images)).argmax(1).numpy() == test_labels).mean()

    test_strokes, test_labels = pen("pendigits-orig.tes.Z")
    print(f"Pen strokes by new writers: {accuracy(np.stack([draw(s) for s in test_strokes]), test_labels):.2%}")
    print(f"MNIST test set: {accuracy(*mnist('t10k')):.2%}")

    # Row-major weights as inputs x outputs, which is how matmul() wants them.
    first, last = network[0], network[3]
    parts = [first.weight.T, first.bias, last.weight.T, last.bias]
    data = b"".join(p.detach().contiguous().numpy().astype("<f4").tobytes() for p in parts)
    (CPP / "digits.bin").write_bytes(data)
    print(f"Wrote {len(data)} bytes to {CPP / 'digits.bin'}")

    # One of each digit from the pen test set, for the app's tests: the number of
    # segments, the segments, and the scores that the app should come up with.
    samples = b""
    for digit in range(10):
        strokes = test_strokes[int(np.argmax(test_labels == digit))]
        with torch.no_grad():
            scores = network(torch.from_numpy(draw(strokes)))
        samples += struct.pack("<i", len(strokes)) + strokes.astype("<f4").tobytes() + scores.numpy().astype("<f4").tobytes()
        print(f"Sample {digit} looks like {scores.argmax()}")
    SAMPLES.parent.mkdir(exist_ok=True)
    SAMPLES.write_bytes(samples)


main()
