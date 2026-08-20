#!/usr/bin/env python3
"""Send two ROS2 camera topics to the XRoboToolkit/PICO TCP H.264 receiver.

Default mode is mono-left: the left topic is duplicated to both VR eyes. This is
useful when stereo calibration is not ready and the headset view feels split.
Use --view-mode stereo to send true left/right side-by-side frames.
"""

from __future__ import annotations

import argparse
import queue
import signal
import sys
import threading
import time
from typing import Optional, Tuple

import rclpy
from rclpy.node import Node
from sensor_msgs.msg import CompressedImage, Image

from pico4u_vr_ros2.scripts.pico4u_camera_send.camera_topic_to_pico import FrameConverter, H264Encoder, H264TcpSender, StopFlag


FramePair = Tuple[object, object]


class StereoComposer:
    def __init__(self, args: argparse.Namespace) -> None:
        self.view_mode = args.view_mode
        self.eye_width = args.eye_width
        self.eye_height = args.eye_height
        self.left_shift = args.left_shift
        self.right_shift = args.right_shift
        self.swap = args.swap

    def compose(self, left_frame, right_frame):
        import cv2
        import numpy as np

        if self.swap:
            left_frame, right_frame = right_frame, left_frame

        if self.view_mode == "mono-left":
            eye = self._fit_eye(left_frame)
            return np.ascontiguousarray(np.hstack((eye, eye)))
        if self.view_mode == "mono-right":
            eye = self._fit_eye(right_frame)
            return np.ascontiguousarray(np.hstack((eye, eye)))

        left_eye = self._fit_eye(left_frame)
        right_eye = self._fit_eye(right_frame)
        left_eye = self._shift_horizontal(left_eye, self.left_shift)
        right_eye = self._shift_horizontal(right_eye, self.right_shift)
        return np.ascontiguousarray(np.hstack((left_eye, right_eye)))

    def _fit_eye(self, frame):
        import cv2
        import numpy as np

        height, width = frame.shape[:2]
        if self.eye_width <= 0 or self.eye_height <= 0:
            self.eye_width = width - (width % 2)
            self.eye_height = height - (height % 2)

        if width != self.eye_width or height != self.eye_height:
            frame = cv2.resize(frame, (self.eye_width, self.eye_height), interpolation=cv2.INTER_AREA)
        return np.ascontiguousarray(frame)

    @staticmethod
    def _shift_horizontal(frame, pixels: int):
        if pixels == 0:
            return frame

        import cv2
        import numpy as np

        matrix = np.float32([[1, 0, pixels], [0, 1, 0]])
        height, width = frame.shape[:2]
        return cv2.warpAffine(frame, matrix, (width, height), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)


class StereoStreamWorker:
    def __init__(self, args: argparse.Namespace, stop: StopFlag) -> None:
        self.args = args
        self.stop = stop
        self.converter = FrameConverter(0, 0)
        self.composer = StereoComposer(args)
        self.sender = H264TcpSender(args.ip, args.port, args.bind_ip, args.reconnect_delay)
        self.pairs: "queue.Queue[FramePair]" = queue.Queue(maxsize=1)
        self.lock = threading.Lock()
        self.latest_left: Optional[object] = None
        self.latest_right: Optional[object] = None
        self.encoder: Optional[H264Encoder] = None
        self.thread = threading.Thread(target=self._run, daemon=True)

    def start(self) -> None:
        self.sender.connect(self.stop)
        self.thread.start()

    def push_left(self, msg) -> None:
        self._push("left", msg)

    def push_right(self, msg) -> None:
        self._push("right", msg)

    def _push(self, side: str, msg) -> None:
        with self.lock:
            if side == "left":
                self.latest_left = msg
            else:
                self.latest_right = msg

            if self.latest_left is None or self.latest_right is None:
                return
            if not self._timestamps_close(self.latest_left, self.latest_right):
                return

            pair = (self.latest_left, self.latest_right)

        if self.pairs.full():
            try:
                self.pairs.get_nowait()
            except queue.Empty:
                pass
        try:
            self.pairs.put_nowait(pair)
        except queue.Full:
            pass

    def _timestamps_close(self, left, right) -> bool:
        if self.args.max_stamp_diff <= 0:
            return True

        left_time = self._stamp_to_seconds(left)
        right_time = self._stamp_to_seconds(right)
        if left_time is None or right_time is None:
            return True
        return abs(left_time - right_time) <= self.args.max_stamp_diff

    @staticmethod
    def _stamp_to_seconds(msg) -> Optional[float]:
        stamp = getattr(getattr(msg, "header", None), "stamp", None)
        if stamp is None:
            return None
        return float(stamp.sec) + float(stamp.nanosec) * 1e-9

    def _run(self) -> None:
        sent_frames = 0
        last_report = time.monotonic()
        while not self.stop.is_set():
            try:
                left_msg, right_msg = self.pairs.get(timeout=0.2)
            except queue.Empty:
                continue

            try:
                left_frame = self._message_to_bgr(left_msg)
                right_frame = self._message_to_bgr(right_msg)
                composed = self.composer.compose(left_frame, right_frame)
                height, width = composed.shape[:2]

                if self.encoder is None:
                    self.encoder = H264Encoder(width, height, self.args.fps, self.args.bitrate)

                for payload in self.encoder.encode_bgr(composed):
                    self.sender.send_h264_packet(payload, self.stop)
                sent_frames += 1

                now = time.monotonic()
                if now - last_report >= 2.0:
                    print(
                        f"Sent frames: {sent_frames}, mode={self.args.view_mode}, "
                        f"stream={width}x{height}, eye={self.composer.eye_width}x{self.composer.eye_height}"
                    )
                    last_report = now
            except Exception as exc:
                print(f"Frame processing failed: {exc}", file=sys.stderr)

        if self.encoder is not None:
            for payload in self.encoder.flush():
                self.sender.send_h264_packet(payload, self.stop)
        self.sender.close()

    def _message_to_bgr(self, msg):
        if self.args.message_type == "compressed":
            return self.converter.from_compressed_msg(msg)
        return self.converter.from_image_msg(msg)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Stream two ROS2 camera topics to PICO/XRoboToolkit over TCP H.264.")
    parser.add_argument("--left-topic", required=True, help="ROS2 left camera topic")
    parser.add_argument("--right-topic", required=True, help="ROS2 right camera topic")
    parser.add_argument("--message-type", choices=("image", "compressed"), default="image")
    parser.add_argument("--view-mode", choices=("mono-left", "mono-right", "stereo"), default="mono-left")
    parser.add_argument("--ip", required=True, help="PICO/headset IP address")
    parser.add_argument("--port", type=int, default=12345)
    parser.add_argument("--bind-ip", default="", help="Optional local interface IP to bind")
    parser.add_argument("--eye-width", type=int, default=0, help="Per-eye output width; 0 keeps first input width")
    parser.add_argument("--eye-height", type=int, default=0, help="Per-eye output height; 0 keeps first input height")
    parser.add_argument("--left-shift", type=int, default=0, help="Stereo mode: move left eye image horizontally in pixels")
    parser.add_argument("--right-shift", type=int, default=0, help="Stereo mode: move right eye image horizontally in pixels")
    parser.add_argument("--swap", action="store_true", help="Swap left and right topics before composing")
    parser.add_argument("--max-stamp-diff", type=float, default=0.1, help="Max allowed header timestamp gap in seconds; 0 disables")
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--bitrate", type=int, default=4_000_000)
    parser.add_argument("--qos-depth", type=int, default=1)
    parser.add_argument("--reconnect-delay", type=float, default=2.0)
    args = parser.parse_args()

    if (args.eye_width == 0) != (args.eye_height == 0):
        parser.error("--eye-width and --eye-height must be set together, or both left as 0")
    if args.eye_width < 0 or args.eye_height < 0:
        parser.error("--eye-width/--eye-height must be non-negative")
    if args.fps <= 0:
        parser.error("--fps must be positive")
    if args.bitrate <= 0:
        parser.error("--bitrate must be positive")
    if args.max_stamp_diff < 0:
        parser.error("--max-stamp-diff must be non-negative")
    return args


def main() -> int:
    args = parse_args()
    stop = StopFlag()
    signal.signal(signal.SIGINT, stop.set)
    signal.signal(signal.SIGTERM, stop.set)

    try:
        rclpy.init(args=None)
        worker = StereoStreamWorker(args, stop)
        worker.start()

        class StereoCameraSenderNode(Node):
            def __init__(self) -> None:
                super().__init__("pico4u_stereo_camera_sender")
                msg_type = CompressedImage if args.message_type == "compressed" else Image
                self.create_subscription(msg_type, args.left_topic, worker.push_left, args.qos_depth)
                self.create_subscription(msg_type, args.right_topic, worker.push_right, args.qos_depth)
                self.get_logger().info(
                    f"Subscribed left={args.left_topic}, right={args.right_topic}, "
                    f"type={args.message_type}, mode={args.view_mode}"
                )

        print(
            f"Streaming ROS2 stereo topics to {args.ip}:{args.port}, "
            f"mode={args.view_mode}, fps={args.fps}, bitrate={args.bitrate}"
        )
        node = StereoCameraSenderNode()
        try:
            while rclpy.ok() and not stop.is_set():
                rclpy.spin_once(node, timeout_sec=0.2)
        finally:
            stop.set()
            node.destroy_node()
            rclpy.shutdown()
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
