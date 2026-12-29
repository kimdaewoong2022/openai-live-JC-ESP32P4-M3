"""Serialize full-resolution RGB565 frames from the offline P4 renderer."""
from pathlib import Path
from subprocess import PIPE, Popen
import sys

from PIL import Image

SIZE = (480, 800)
FRAME_BYTES = SIZE[0] * SIZE[1] * 2


def encode(name, duration_ms):
    raw = []
    with Popen([sys.argv[1], name], stdout=PIPE) as job:
        while frame := job.stdout.read(FRAME_BYTES):
            if len(frame) != FRAME_BYTES:
                raise RuntimeError("Incomplete RGB565 frame")
            raw.append(frame)
        if job.wait() or not raw:
            raise RuntimeError("Renderer regression")

    # One shared palette keeps the dithered sphere and control labels stable.
    # Odd stride samples every row over time without favoring a color band.
    samples = b"".join(memoryview(buf).cast("H")[i % 31::31].tobytes()
                       for i, buf in enumerate(raw))
    source = Image.frombytes("RGB", (256, len(samples)//512), samples, "raw", "BGR;16")
    palette = source.quantize(256, method=Image.Quantize.MEDIANCUT)
    frames = [Image.frombytes("RGB", SIZE, buf, "raw", "BGR;16").quantize(
        palette=palette, dither=Image.Dither.NONE) for buf in raw]
    del raw
    path = Path("results/screens") / f"motion-{name}.gif"
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=duration_ms,
                   loop=0, disposal=1, optimize=True)
    with Image.open(path) as gif:
        assert gif.size == SIZE and gif.info["loop"] == 0 and gif.n_frames > 30
        ms = 0
        for index in range(gif.n_frames):
            gif.seek(index)
            ms += gif.info["duration"]
        assert ms == len(frames)*duration_ms
        print(f"PASS  {path}   {SIZE[0]} × {SIZE[1]}   {gif.n_frames} frames   {ms / 1000:g} s")


if __name__ == "__main__":
    if sys.byteorder != "little":
        raise RuntimeError("Expected little-endian RGB565")
    encode("home", 70)
    encode("chat", 100)
