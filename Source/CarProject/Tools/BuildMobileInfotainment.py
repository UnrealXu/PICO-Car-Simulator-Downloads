"""Pack the original PC infotainment video into independent, lossless Android texture frames."""
from pathlib import Path
import struct
import subprocess
import zlib

PROJECT = Path(__file__).resolve().parents[3]
VIDEO = PROJECT / "Content/Movies/Video_HMI_01.mp4"
OUTPUT = PROJECT / "Content/CarConfigurator/VRInfotainment/HmiFrames.bin"
WIDTH, HEIGHT, FPS = 640, 360, 30
FRAME_BYTES = WIDTH * HEIGHT * 4


def main():
    command = [
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-i", str(VIDEO),
        "-map", "0:v:0", "-vf", f"fps={FPS},scale={WIDTH}:{HEIGHT}:flags=lanczos",
        "-pix_fmt", "bgra", "-f", "rawvideo", "-",
    ]
    frames = []
    with subprocess.Popen(command, stdout=subprocess.PIPE) as process:
        while raw := process.stdout.read(FRAME_BYTES):
            if len(raw) != FRAME_BYTES:
                raise RuntimeError("The source video ended on an incomplete frame")
            frames.append(zlib.compress(raw, 6))
        if process.wait() != 0 or not frames:
            raise RuntimeError("Could not decode the original infotainment video")
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with OUTPUT.open("wb") as output:
        output.write(struct.pack("<4s4I", b"HMI1", WIDTH, HEIGHT, FPS, len(frames)))
        for frame in frames:
            output.write(struct.pack("<I", len(frame)))
            output.write(frame)
    print(f"{len(frames)} source frames at {WIDTH}x{HEIGHT}, {OUTPUT.stat().st_size:,} bytes")


if __name__ == "__main__":
    main()
