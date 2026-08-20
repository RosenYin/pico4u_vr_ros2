#!/usr/bin/env python3
"""Send a ROS camera topic to the XRoboToolkit/PICO TCP H.264 receiver.

Protocol compatibility:
  image topic -> BGR frame -> H.264 Annex-B packet -> 4-byte big-endian length
  prefix -> TCP payload. This matches VideoTransferPC's CameraDataSender usage.
"""

from __future__ import annotations

import argparse
import queue
import signal
import socket
import struct
import sys
import threading
import time
from fractions import Fraction
from typing import Optional


class StopFlag:
    def __init__(self) -> None:
        self._event = threading.Event()

    def set(self, *_args) -> None:
        self._event.set()

    def is_set(self) -> bool:
        return self._event.is_set()


class H264TcpSender:
    def __init__(self, host: str, port: int, bind_ip: str = "", reconnect_delay: float = 2.0) -> None:
        self.host = host
        self.port = port
        self.bind_ip = bind_ip
        self.reconnect_delay = reconnect_delay
        self._sock: Optional[socket.socket] = None

    def connect(self, stop: StopFlag) -> None:
        while not stop.is_set():
            try:
                sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
                if self.bind_ip:
                    sock.bind((self.bind_ip, 0))
                sock.connect((self.host, self.port))
                self._sock = sock
                print(f"Connected to {self.host}:{self.port}")
                return
            except OSError as exc:
                print(f"Connect failed: {exc}; retrying in {self.reconnect_delay:.1f}s", file=sys.stderr)
                time.sleep(self.reconnect_delay)
        raise RuntimeError("Stopped before TCP connection was established")

    def send_h264_packet(self, payload: bytes, stop: StopFlag) -> None:
        if not payload:
            return
        if self._sock is None:
            self.connect(stop)

        packet = struct.pack(">I", len(payload)) + payload
        try:
            self._sock.sendall(packet)  # type: ignore[union-attr]
        except OSError as exc:
            print(f"Send failed: {exc}; reconnecting", file=sys.stderr)
            self.close()
            self.connect(stop)
            self._sock.sendall(packet)  # type: ignore[union-attr]

    def close(self) -> None:
        if self._sock is not None:
            try:
                self._sock.close()
            finally:
                self._sock = None


class H264Encoder:
    def __init__(self, width: int, height: int, fps: int, bitrate: int) -> None:
        import av

        self.av = av
        self.width = width
        self.height = height

        codec_name = "libx264"
        try:
            self.codec = av.CodecContext.create(codec_name, "w")
        except Exception:
            codec_name = "h264"
            self.codec = av.CodecContext.create(codec_name, "w")

        self.codec.width = width
        self.codec.height = height
        self.codec.time_base = Fraction(1, fps)
        self.codec.framerate = Fraction(fps, 1)
        self.codec.bit_rate = bitrate
        self.codec.gop_size = fps * 2
        self.codec.max_b_frames = 0
        self.codec.pix_fmt = "yuv420p"
        self.codec.options = {
            "preset": "ultrafast",
            "tune": "zerolatency",
            "profile": "baseline",
            "annexb": "1",
            "repeat_headers": "1",
            "sc_threshold": "0",
        }
        self.codec.open()
        print(f"H.264 encoder: {codec_name}, {width}x{height}, {fps} FPS, {bitrate} bps")

    def encode_bgr(self, bgr_frame):
        frame = self.av.VideoFrame.from_ndarray(bgr_frame, format="bgr24")
        frame = frame.reformat(width=self.width, height=self.height, format="yuv420p")
        return [bytes(packet) for packet in self.codec.encode(frame)]

    def flush(self):
        return [bytes(packet) for packet in self.codec.encode(None)]


class FrameConverter:
    def __init__(self, target_width: int, target_height: int) -> None:
        self.target_width = target_width
        self.target_height = target_height

    def from_image_msg(self, msg):
        frame = self._manual_image_to_bgr(msg)
        return self._resize_and_even(frame)

    def from_compressed_msg(self, msg):
        import cv2
        import numpy as np

        data = np.frombuffer(msg.data, dtype=np.uint8)
        frame = cv2.imdecode(data, cv2.IMREAD_COLOR)
        if frame is None:
            raise ValueError("Failed to decode CompressedImage payload")
        return self._resize_and_even(frame)

    def _manual_image_to_bgr(self, msg):
        import cv2
        import numpy as np

        encoding = msg.encoding.lower()
        height = int(msg.height)
        width = int(msg.width)
        data = np.frombuffer(msg.data, dtype=np.uint8)

        if encoding in ("bgr8", "8uc3"):
            return data.reshape(height, int(msg.step))[:, : width * 3].reshape(height, width, 3)
        if encoding == "rgb8":
            rgb = data.reshape(height, int(msg.step))[:, : width * 3].reshape(height, width, 3)
            return cv2.cvtColor(rgb, cv2.COLOR_RGB2BGR)
        if encoding == "bgra8":
            bgra = data.reshape(height, int(msg.step))[:, : width * 4].reshape(height, width, 4)
            return cv2.cvtColor(bgra, cv2.COLOR_BGRA2BGR)
        if encoding == "rgba8":
            rgba = data.reshape(height, int(msg.step))[:, : width * 4].reshape(height, width, 4)
            return cv2.cvtColor(rgba, cv2.COLOR_RGBA2BGR)
        if encoding == "mono8":
            gray = data.reshape(height, int(msg.step))[:, :width]
            return cv2.cvtColor(gray, cv2.COLOR_GRAY2BGR)
        if encoding in ("mono16", "16uc1"):
            gray16 = np.frombuffer(msg.data, dtype=np.uint16).reshape(height, int(msg.step) // 2)[:, :width]
            gray8 = cv2.convertScaleAbs(gray16, alpha=255.0 / max(float(gray16.max()), 1.0))
            return cv2.cvtColor(gray8, cv2.COLOR_GRAY2BGR)
        if encoding in ("yuv422", "yuyv", "yuyv422"):
            yuv = data.reshape(height, int(msg.step))[:, : width * 2].reshape(height, width, 2)
            return cv2.cvtColor(yuv, cv2.COLOR_YUV2BGR_YUY2)

        raise ValueError(f"Unsupported image encoding without cv_bridge: {msg.encoding}")

    def _resize_and_even(self, frame):
        import cv2
        import numpy as np

        if self.target_width > 0 and self.target_height > 0:
            frame = cv2.resize(frame, (self.target_width, self.target_height), interpolation=cv2.INTER_AREA)

        height, width = frame.shape[:2]
        even_width = width - (width % 2)
        even_height = height - (height % 2)
        if even_width != width or even_height != height:
            frame = frame[:even_height, :even_width]
        return np.ascontiguousarray(frame)


class StreamWorker:
    def __init__(self, args: argparse.Namespace, stop: StopFlag) -> None:
        self.args = args
        self.stop = stop
        self.converter = FrameConverter(args.width, args.height)
        self.sender = H264TcpSender(args.ip, args.port, args.bind_ip, args.reconnect_delay)
        self.frames: "queue.Queue[object]" = queue.Queue(maxsize=1)
        self.encoder: Optional[H264Encoder] = None
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.sender.connect(self.stop)
        self.thread.start()

    def push_image(self, msg) -> None:
        self._push(("image", msg))

    def push_compressed(self, msg) -> None:
        self._push(("compressed", msg))

    def _push(self, item) -> None:
        if self.frames.full():
            try:
                self.frames.get_nowait()
            except queue.Empty:
                pass
        try:
            self.frames.put_nowait(item)
        except queue.Full:
            pass

    def _run(self) -> None:
        sent_frames = 0
        last_report = time.monotonic()
        while not self.stop.is_set():
            try:
                kind, msg = self.frames.get(timeout=0.2)
            except queue.Empty:
                continue

            try:
                if kind == "compressed":
                    frame = self.converter.from_compressed_msg(msg)
                else:
                    frame = self.converter.from_image_msg(msg)
                frame = self._compose_for_vr(frame)

                height, width = frame.shape[:2]
                if self.encoder is None:
                    self.encoder = H264Encoder(width, height, self.args.fps, self.args.bitrate)

                for payload in self.encoder.encode_bgr(frame):
                    self.sender.send_h264_packet(payload, self.stop)
                sent_frames += 1

                now = time.monotonic()
                if now - last_report >= 2.0:
                    print(f"Sent frames: {sent_frames}, latest frame: {width}x{height}")
                    last_report = now
            except Exception as exc:
                print(f"Frame processing failed: {exc}", file=sys.stderr)

        if self.encoder is not None:
            for payload in self.encoder.flush():
                self.sender.send_h264_packet(payload, self.stop)
        self.sender.close()

    def _compose_for_vr(self, frame):
        if self.args.vr_layout == "passthrough":
            return frame

        import numpy as np

        return np.ascontiguousarray(np.hstack((frame, frame)))


def run_ros2(args: argparse.Namespace, stop: StopFlag) -> None:
    import rclpy
    from rclpy.node import Node
    from sensor_msgs.msg import CompressedImage, Image

    rclpy.init(args=None)
    worker = StreamWorker(args, stop)
    worker.start()

    class CameraSenderNode(Node):
        def __init__(self) -> None:
            super().__init__("pico4u_camera_sender")
            msg_type = CompressedImage if args.message_type == "compressed" else Image
            callback = worker.push_compressed if args.message_type == "compressed" else worker.push_image
            self.create_subscription(msg_type, args.topic, callback, args.qos_depth)
            self.get_logger().info(f"Subscribed {args.topic} as {args.message_type}")

    node = CameraSenderNode()
    try:
        while rclpy.ok() and not stop.is_set():
            rclpy.spin_once(node, timeout_sec=0.2)
    finally:
        stop.set()
        node.destroy_node()
        rclpy.shutdown()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Stream a ROS2 camera topic to PICO/XRoboToolkit over TCP H.264.")
    parser.add_argument("--topic", default="/camera/color/image_raw", help="ROS2 image topic name")
    parser.add_argument("--message-type", choices=("image", "compressed"), default="image")
    parser.add_argument(
        "--vr-layout",
        choices=("duplicate", "passthrough"),
        default="duplicate",
        help="duplicate sends [full image][full image] for VR side-by-side receivers; passthrough sends the topic image as-is",
    )
    parser.add_argument("--ip", required=True, help="PICO/headset IP address")
    parser.add_argument("--port", type=int, default=12345)
    parser.add_argument("--bind-ip", default="", help="Optional local interface IP to bind")
    parser.add_argument("--width", type=int, default=0, help="Optional output width; 0 keeps topic width")
    parser.add_argument("--height", type=int, default=0, help="Optional output height; 0 keeps topic height")
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--bitrate", type=int, default=4_000_000)
    parser.add_argument("--qos-depth", type=int, default=1)
    parser.add_argument("--reconnect-delay", type=float, default=2.0)
    args = parser.parse_args()

    if (args.width == 0) != (args.height == 0):
        parser.error("--width and --height must be set together, or both left as 0")
    if args.width < 0 or args.height < 0:
        parser.error("--width/--height must be non-negative")
    if args.fps <= 0:
        parser.error("--fps must be positive")
    if args.bitrate <= 0:
        parser.error("--bitrate must be positive")
    return args


def main() -> int:
    args = parse_args()
    stop = StopFlag()
    signal.signal(signal.SIGINT, stop.set)
    signal.signal(signal.SIGTERM, stop.set)

    try:
        print(
            f"Streaming ROS2 topic {args.topic} ({args.message_type}) "
            f"to {args.ip}:{args.port}, vr_layout={args.vr_layout}, fps={args.fps}, bitrate={args.bitrate}"
        )
        run_ros2(args, stop)
        return 0
    except KeyboardInterrupt:
        stop.set()
        return 0
    except Exception as exc:
        stop.set()
        print(f"Fatal error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
