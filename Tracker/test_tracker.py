"""Run the distributed exe against a generated clip, no real camera required."""
import json
from pathlib import Path
import socket
import subprocess
import tempfile
import unittest
import cv2
import numpy as np

EXE = Path(__file__).parent / "dist/LiveTracker/LiveTracker.exe"


class Integration(unittest.TestCase):
    def packets(self, *args):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind(("127.0.0.1", 0))
            s.settimeout(18)
            child = subprocess.Popen([str(EXE), "--port", str(s.getsockname()[1]), *args])
            try:
                for number in range(1, 6):
                    data, addr = s.recvfrom(8192)
                    self.assertEqual(addr[0], "127.0.0.1")
                    p = json.loads(data)
                    self.assertEqual((p["v"], p["seq"]), (1, number))
                    self.assertIn(p["state"], ("init", "opening", "frame", "video"))
                    if p["state"] == "video":
                        return p
                return p
            finally:
                child.terminate()
                child.wait(timeout=5)

    def test_blank(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp) / "blank.avi")
            stream = cv2.VideoWriter(path, cv2.VideoWriter_fourcc(*"MJPG"), 30, (640,480))
            for _ in range(12):
                stream.write(np.zeros((480,640,3), np.uint8))
            stream.release()
            self.assertEqual(self.packets("--video", path)["face"], 0)

    def test_invalid(self):
        self.assertEqual(self.packets("--video", "does-not-exist.mp4")["state"], "video")

    def test_portrait(self):
        # A bundled matplotlib example, not a camera image. Never staged with the app.
        from matplotlib import get_data_path
        image = cv2.imread(str(Path(get_data_path()) / "sample_data/grace_hopper.jpg"))
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp) / "portrait.avi")
            writer = cv2.VideoWriter(path, cv2.VideoWriter_fourcc(*"MJPG"), 30, image.shape[1::-1])
            for _ in range(6):
                writer.write(image)
            writer.release()
            p = self.packets("--video", path)
            self.assertEqual(p["face"], 1)
            self.assertEqual(len(p["head"]), 9)
            self.assertEqual(len(p["blend"]), 52)
            self.assertEqual(len(p["body"]), 8)

    def test_demo(self):
        frame = self.packets("--demo")
        self.assertEqual(len(frame["head"]), 9)
        self.assertEqual(len(frame["body"]), 8)
        self.assertIn("jawOpen", frame["blend"])


if __name__ == "__main__":
    unittest.main()
