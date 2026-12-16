"""One camera, two MediaPipe Tasks. No outside network or frame recording."""
import argparse
import ctypes
import json
import math
import os
from pathlib import Path
import socket
import threading
import time

ROOT = Path(__file__).resolve().parent


class Sender:
    def __init__(self, port):
        self.address = ("127.0.0.1", port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.seq = 0

    def send(self, state, **data):
        self.seq += 1
        packet = dict(v=1, seq=self.seq, ts=time.time_ns() // 1000000, state=state, **data)
        self.sock.sendto(json.dumps(packet, allow_nan=False, separators=(",", ":")).encode(), self.address)


def watch_parent(pid):
    dll = ctypes.WinDLL("kernel32")
    dll.OpenProcess.restype = ctypes.c_void_p
    handle = dll.OpenProcess(0x100000, False, pid)
    if handle:
        dll.WaitForSingleObject(ctypes.c_void_p(handle), 0xffffffff)
    os._exit(0)


def frames(cv2, args):
    """Do not queue old webcam frames when inference is slower than capture."""
    if args.video:
        source = cv2.VideoCapture(args.video)
        if not source.isOpened():
            raise RuntimeError("video")
        period = 1 / max(1, source.get(cv2.CAP_PROP_FPS) or 30)
        due = time.monotonic()
        while True:
            ok, image = source.read()
            if not ok:
                source.release()
                source = cv2.VideoCapture(args.video)
                ok, image = source.read()
                if not ok:
                    raise RuntimeError("video")
            time.sleep(max(0, due - time.monotonic()))
            due = max(due + period, time.monotonic())
            yield image
    else:
        source = cv2.VideoCapture(args.camera, cv2.CAP_DSHOW)
        if not source.isOpened():
            source = cv2.VideoCapture(args.camera, cv2.CAP_MSMF)
        if not source.isOpened():
            raise RuntimeError("camera")
        source.set(cv2.CAP_PROP_FRAME_WIDTH, 1280)
        source.set(cv2.CAP_PROP_FRAME_HEIGHT, 720)
        source.set(cv2.CAP_PROP_FPS, 30)
        ready = threading.Condition()
        latest = []

        def grab():
            while True:
                ok, frame = source.read()
                with ready:
                    latest[:] = [frame if ok else None]
                    ready.notify()
                if not ok:
                    return

        threading.Thread(target=grab, daemon=True).start()
        while True:
            with ready:
                if not ready.wait_for(lambda: latest, timeout=5):
                    raise RuntimeError("lost")
                frame = latest.pop()
            if frame is None:
                raise RuntimeError("lost")
            yield frame


def infer(args, sender):
    import cv2
    import mediapipe as mp
    from mediapipe.tasks.python import vision

    def base(name):
        return mp.tasks.BaseOptions(model_asset_buffer=(ROOT / (name + ".task")).read_bytes())

    mode = vision.RunningMode.VIDEO
    face = vision.FaceLandmarkerOptions(base_options=base("face_landmarker"), running_mode=mode,
                                        output_face_blendshapes=True, output_facial_transformation_matrixes=True)
    pose = vision.PoseLandmarkerOptions(base_options=base("pose_landmarker_lite"), running_mode=mode)
    with vision.FaceLandmarker.create_from_options(face) as faces, vision.PoseLandmarker.create_from_options(pose) as poses:
        previous = 0
        sender.send("opening")
        for frame in frames(cv2, args):
            stamp = max(previous + 1, time.monotonic_ns() // 1000000)
            previous = stamp
            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
            image = mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb)
            f = faces.detect_for_video(image, stamp)
            p = poses.detect_for_video(image, stamp)
            head, blend, body = [], {}, []
            if f.face_blendshapes and f.facial_transformation_matrixes:
                mat = f.facial_transformation_matrixes[0]
                head = [round(float(x), 6) for x in mat[:3, :3].flat]
                blend = {item.category_name: round(item.score, 4) for item in f.face_blendshapes[0]}
            if p.pose_world_landmarks:
                for i in (11, 12, 13, 14, 15, 16, 23, 24):
                    pt = p.pose_world_landmarks[0][i]
                    screen = p.pose_landmarks[0][i]
                    quality = min(pt.visibility, pt.presence) if 0 <= screen.x <= 1 and 0 <= screen.y <= 1 else 0
                    body.append([round(x, 5) for x in (pt.x, pt.y, pt.z, quality)])
            sender.send("frame", head=head, face=int(bool(head)), blend=blend, body=body)


def demo(sender):
    start = time.monotonic()
    while True:
        t = time.monotonic() - start
        angle = .55 * math.sin(t * 1.8)
        c, s = math.cos(angle), math.sin(angle)
        blink = max(0, 1 - abs(t % 2 - 1) * 11)
        sender.send("frame", head=[c, 0, s, 0, 1, 0, -s, 0, c], face=1,
                    blend=dict(jawOpen=.45 + .4 * math.sin(7*t), eyeBlinkLeft=blink, eyeBlinkRight=blink),
                    body=[[.18,-.5,0,1],[-.18,-.5,0,1],[.39,-.34,0,1],[-.25,-.2,0,1],
                          [.44 + .12*math.sin(t*5),-.57,-.09,1],[-.2,0,-.08,1],[.11,0,0,1],[-.11,0,0,1]])
        time.sleep(1/30)


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("--port", type=int, required=True)
    cli.add_argument("--parent", type=int)
    cli.add_argument("--camera", type=int, default=0)
    cli.add_argument("--video")
    cli.add_argument("--demo", action="store_true")
    args = cli.parse_args()
    if args.parent:
        threading.Thread(target=watch_parent, args=(args.parent,), daemon=True).start()
    sender = Sender(args.port)
    sender.send("init")
    try:
        if args.demo:
            demo(sender)
        else:
            infer(args, sender)
    except Exception as exc:
        code = str(exc)
        sender.send(code if code in ("video", "camera", "lost") else "error")
        raise


if __name__ == "__main__":
    main()
