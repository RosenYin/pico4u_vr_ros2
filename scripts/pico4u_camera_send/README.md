# pico4u_camera_send 使用说明

这个目录里的脚本用于把 ROS2 相机 topic 编码成 H.264 视频流，并通过 TCP 发送给 PICO/VR 端的 XRoboToolkit 接收器。

目标是先跑通一条稳定链路：电脑读取 ROS2 图像 topic，电脑端完成画面布局，电脑端完成 H.264 编码，最后发送到 VR。VR 端收到后显示画面。

## 1. 文件说明

| 文件 | 作用 |
| --- | --- |
| `camera_topic_to_pico.py` | 读取一个 ROS2 相机 topic，发送到 PICO/VR。默认把同一个完整画面复制给左右眼，适合先看清一张完整画面。 |
| `stereo_topics_to_pico.py` | 读取两个 ROS2 相机 topic，支持单目复制、左右相机真实双目拼接、左右眼交换、水平偏移调节。 |
| `requirements.txt` | Python 依赖列表。 |

## 2. 传输协议

本脚本兼容当前项目 C++ 端 `VideoTransferPC` 使用的视频协议。

每个视频 packet 的发送格式是：

```text
4 字节大端长度 + H.264 packet 数据
```

也就是：

```text
[00 00 12 34][H264 bytes...]
```

编码格式是：

| 项 | 当前设置 |
| --- | --- |
| 视频编码 | H.264 |
| 像素格式 | YUV420P |
| H.264 profile | baseline |
| 延迟优化 | ultrafast + zerolatency |
| 起始码格式 | Annex-B |
| TCP 默认端口 | `12345` |

## 3. 为什么 VR 里一张图会被切成左右两半

当前 PICO/VR 接收端大概率默认认为收到的是左右拼接图：

```text
[左眼画面][右眼画面]
```

如果你只发送一张普通图：

```text
[完整画面]
```

VR 端可能会强行把它切成：

```text
[完整画面的左半边][完整画面的右半边]
```

这会导致左右眼看到同一张图片的不同部分，视觉上会非常割裂。

所以单 topic 脚本默认使用：

```text
[完整画面][完整画面]
```

这样 VR 端就算继续按左右切分，左右眼看到的也都是完整画面。

## 4. 推荐先用哪个脚本

如果你只是想在 VR 里看到一张完整画面，优先使用：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345
```

这个命令默认会做：

```text
ROS2 单相机画面 -> 复制成左右两份 -> H.264 编码 -> TCP 发送到 PICO
```

如果你有两个相机 topic，并且想先消除割裂，也可以使用双 topic 脚本，但仍然先选择单目复制模式：

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-left \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345
```

这个命令会读取两个 topic，但实际把左相机画面复制给左右眼：

```text
[左相机完整画面][左相机完整画面]
```

## 5. 环境准备

### 5.1 进入项目目录

```bash
cd /home/agilex/develop/XRoboToolkit-RobotVision-PC
```

### 5.2 激活 Python 环境

如果你使用 conda/miniforge 环境，例如环境名是 `pico`：

```bash
conda activate pico
```

如果你不用 conda，可以跳过这一步。

### 5.3 加载 ROS2 环境

ROS2 Humble 示例：

```bash
source /opt/ros/humble/setup.bash
```

如果你有自己的工作空间，还需要 source 工作空间：

```bash
source install/setup.bash
```

### 5.4 安装 Python 依赖

```bash
pip install -r pico4u_camera_send/requirements.txt
```

如果你遇到 NumPy 2 和 ROS2 二进制包不兼容问题，推荐强制降级 NumPy：

```bash
pip install "numpy<2" --force-reinstall
pip install -r pico4u_camera_send/requirements.txt
```

本脚本不使用 `cv_bridge`，就是为了避开 ROS Humble 中常见的 `cv_bridge` 和 NumPy 2 ABI 冲突。

## 6. PICO/VR 端准备

在 PICO/VR 里打开 XRoboToolkit Unity App。

选择对应设备或视频接收入口。

点击 `Listen` 或接收按钮。

确认 PICO 和电脑在同一个网络里。

确认电脑能访问 PICO IP，例如：

```bash
ping 192.168.41.21
```

默认端口是：

```text
12345
```

## 7. 查看 ROS2 topic

列出所有 topic：

```bash
ros2 topic list
```

查看 topic 类型：

```bash
ros2 topic info /camera_fisheye/color/image_raw
```

常见类型：

| topic 类型 | 脚本参数 |
| --- | --- |
| `sensor_msgs/msg/Image` | `--message-type image` |
| `sensor_msgs/msg/CompressedImage` | `--message-type compressed` |

查看图像宽度：

```bash
ros2 topic echo --once /camera_fisheye/color/image_raw --field width
```

查看图像高度：

```bash
ros2 topic echo --once /camera_fisheye/color/image_raw --field height
```

查看图像编码：

```bash
ros2 topic echo --once /camera_fisheye/color/image_raw --field encoding
```

## 8. 单 topic 脚本完整说明

脚本路径：

```bash
pico4u_camera_send/camera_topic_to_pico.py
```

用途：

```text
读取一个 ROS2 相机 topic，把画面发送到 PICO/VR。
```

默认行为：

```text
输入一张完整图 -> 复制成 [完整图][完整图] -> 发送给 VR
```

这适合你当前需求：在 VR 里看到完整画面，而不是左眼左半张、右眼右半张。

### 8.1 最推荐命令

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345
```

### 8.2 压缩图像 topic 命令

如果 topic 是 `sensor_msgs/msg/CompressedImage`：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera/color/image_raw/compressed \
  --message-type compressed \
  --ip 192.168.41.21 \
  --port 12345
```

### 8.3 保持原图不复制

只有在你确认 VR 端能自己处理单画面，或者你的 topic 已经是左右拼接图时才使用：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --vr-layout passthrough \
  --ip 192.168.41.21
```

## 9. 单 topic 脚本参数详解

### 9.1 `--topic`

作用：指定要读取的 ROS2 图像 topic。

默认值：

```text
/camera/color/image_raw
```

常见取值：

```text
/camera_fisheye/color/image_raw
/camera/color/image_raw
/zed/zed_node/left/image_rect_color
/camera/image_raw
/camera/color/image_raw/compressed
```

效果：换成哪个 topic，脚本就读取哪个相机画面。

### 9.2 `--message-type`

作用：指定 topic 消息类型。

可选值：

| 值 | 对应 ROS2 类型 | 效果 |
| --- | --- | --- |
| `image` | `sensor_msgs/msg/Image` | 原始图像，延迟低，带宽占用大。 |
| `compressed` | `sensor_msgs/msg/CompressedImage` | 压缩图像，ROS 传输带宽较低，但电脑端需要先解码。 |

默认值：

```text
image
```

如果 topic 类型是 `sensor_msgs/msg/Image`，必须用：

```bash
--message-type image
```

如果 topic 类型是 `sensor_msgs/msg/CompressedImage`，必须用：

```bash
--message-type compressed
```

### 9.3 `--vr-layout`

作用：控制发送给 VR 前的画面布局。

可选值：

| 值 | 输出布局 | 什么时候用 | 视觉效果 |
| --- | --- | --- | --- |
| `duplicate` | `[完整图][完整图]` | 推荐默认。VR 接收端按左右眼切分时使用。 | 左右眼都看到完整图，不割裂。 |
| `passthrough` | `[原始图]` | topic 已经是左右拼接图，或 VR 端自己能处理单图时使用。 | 原样发送，不额外复制。 |

默认值：

```text
duplicate
```

你的当前需求建议保持默认，不要加这个参数。

### 9.4 `--ip`

作用：PICO/VR 设备 IP 地址。

是否必填：必填。

示例：

```bash
--ip 192.168.41.21
```

效果：脚本会连接这个 IP 的 TCP 服务。

如果 IP 写错，会不断看到类似信息：

```text
Connect failed: ... retrying in 2.0s
```

### 9.5 `--port`

作用：PICO/VR 接收端 TCP 端口。

默认值：

```text
12345
```

常见取值：

```text
12345
```

只有 VR 端改了端口，电脑端才需要改。

### 9.6 `--bind-ip`

作用：指定电脑使用哪个本地网卡 IP 发起连接。

默认值：空字符串，表示系统自动选择网卡。

一般不用设置。

适合场景：电脑有多张网卡，例如一个有线网、一个 Wi-Fi、一个 USB 网卡，系统选错了出口网卡。

示例：

```bash
--bind-ip 192.168.41.10
```

效果：强制从 `192.168.41.10` 这块本地网卡连接 PICO。

### 9.7 `--width`

作用：发送前把单眼输入图像缩放到指定宽度。

默认值：

```text
0
```

`0` 的意思是保持 topic 原始宽度。

注意：`--width` 和 `--height` 必须同时设置，不能只设置一个。

示例：

```bash
--width 1280 --height 720
```

在默认 `--vr-layout duplicate` 下，如果输入缩放到 `1280x720`，最终发送给 VR 的视频尺寸是：

```text
2560x720
```

因为画面会被复制成左右两份。

### 9.8 `--height`

作用：发送前把单眼输入图像缩放到指定高度。

默认值：

```text
0
```

`0` 的意思是保持 topic 原始高度。

示例：

```bash
--width 960 --height 540
```

效果：降低分辨率，降低带宽和编码压力，但画面变糊。

### 9.9 `--fps`

作用：设置 H.264 编码器帧率参数。

默认值：

```text
30
```

常见取值：

| 值 | 效果 |
| --- | --- |
| `15` | 更省带宽、更省 CPU，但画面不够流畅。 |
| `30` | 推荐默认，稳定性和流畅度平衡。 |
| `60` | 更流畅，但编码压力和网络压力更大。 |

注意：这个参数不会凭空让低帧率 topic 变成高帧率。如果 topic 本身只有 15 FPS，设置 `--fps 60` 也不会产生真实 60 FPS。

### 9.10 `--bitrate`

作用：设置 H.264 目标码率，单位是 bit/s。

默认值：

```text
4000000
```

也就是 4 Mbps。

常见取值：

| 值 | 含义 | 效果 |
| --- | --- | --- |
| `1000000` | 1 Mbps | 画质低，网络压力小。 |
| `2000000` | 2 Mbps | 可用于低分辨率测试。 |
| `4000000` | 4 Mbps | 默认推荐。 |
| `8000000` | 8 Mbps | 画质更好，但网络压力更大。 |
| `12000000` | 12 Mbps | 高分辨率时可尝试，但 Wi-Fi 不稳时会卡。 |

调参建议：

| 现象 | 建议 |
| --- | --- |
| 画面马赛克明显 | 增大 `--bitrate`。 |
| 画面卡顿、延迟越来越大 | 降低 `--bitrate` 或降低分辨率。 |
| CPU 占用高 | 降低分辨率或帧率。 |

### 9.11 `--qos-depth`

作用：ROS2 subscription 的队列深度。

默认值：

```text
1
```

推荐保持 `1`。

效果：

| 值 | 效果 |
| --- | --- |
| `1` | 低延迟，处理不过来时丢旧帧。推荐。 |
| `2` 到 `5` | 稍微缓冲，可能增加延迟。 |
| `10` 或更大 | 不推荐，视频可能越来越滞后。 |

### 9.12 `--reconnect-delay`

作用：连接失败或发送失败后，等待多久再重连，单位秒。

默认值：

```text
2.0
```

示例：

```bash
--reconnect-delay 1.0
```

效果：PICO 端还没点 Listen 时，脚本会每隔指定时间重试连接。

## 10. 双 topic 脚本完整说明

脚本路径：

```bash
pico4u_camera_send/stereo_topics_to_pico.py
```

用途：

```text
读取两个 ROS2 相机 topic，合成一个左右拼接视频后发送到 PICO/VR。
```

支持三种模式：

| 模式 | 输出布局 | 使用场景 |
| --- | --- | --- |
| `mono-left` | `[左相机完整图][左相机完整图]` | 默认推荐，先消除割裂。 |
| `mono-right` | `[右相机完整图][右相机完整图]` | 想用右相机作为单目视角时。 |
| `stereo` | `[左相机图][右相机图]` | 使用真实双目时。 |

## 11. 双 topic 常用命令

### 11.1 推荐起步：左相机复制给双眼

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-left \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345
```

效果：

```text
[左相机完整画面][左相机完整画面]
```

### 11.2 右相机复制给双眼

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-right \
  --message-type image \
  --ip 192.168.41.21
```

效果：

```text
[右相机完整画面][右相机完整画面]
```

### 11.3 真实双目左右拼接

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode stereo \
  --message-type image \
  --ip 192.168.41.21
```

效果：

```text
[左相机画面][右相机画面]
```

### 11.4 左右眼反了

如果戴上 VR 后明显感觉左右眼反了，加：

```bash
--swap
```

完整示例：

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode stereo \
  --swap \
  --ip 192.168.41.21
```

### 11.5 双目画面需要水平对齐

如果真实双目有重影，可以试：

```bash
--left-shift 20 --right-shift -20
```

或者反方向：

```bash
--left-shift -20 --right-shift 20
```

完整示例：

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode stereo \
  --left-shift 20 \
  --right-shift -20 \
  --ip 192.168.41.21
```

## 12. 双 topic 脚本参数详解

### 12.1 `--left-topic`

作用：左相机 ROS2 图像 topic。

是否必填：必填。

示例：

```bash
--left-topic /left_camera/image_raw
```

### 12.2 `--right-topic`

作用：右相机 ROS2 图像 topic。

是否必填：必填。

示例：

```bash
--right-topic /right_camera/image_raw
```

### 12.3 `--message-type`

作用：指定左右两个 topic 的消息类型。

可选值：

| 值 | 类型 |
| --- | --- |
| `image` | `sensor_msgs/msg/Image` |
| `compressed` | `sensor_msgs/msg/CompressedImage` |

默认值：

```text
image
```

注意：当前脚本假设左右两个 topic 类型相同。如果一个是 raw image，一个是 compressed image，需要先统一 topic 类型。

### 12.4 `--view-mode`

作用：选择 VR 画面合成模式。

可选值：

| 值 | 输出布局 | 视觉效果 |
| --- | --- | --- |
| `mono-left` | `[左图][左图]` | 左右眼都看左相机，最不容易割裂。默认推荐。 |
| `mono-right` | `[右图][右图]` | 左右眼都看右相机。 |
| `stereo` | `[左图][右图]` | 真实双目，但需要相机标定和对齐。 |

默认值：

```text
mono-left
```

如果目标只是“VR 里看起来像电脑上的一张普通画面”，用 `mono-left` 或 `mono-right`。

如果目标是“VR 里有真实立体感”，用 `stereo`，但需要后续标定。

### 12.5 `--ip`

作用：PICO/VR 设备 IP。

是否必填：必填。

示例：

```bash
--ip 192.168.41.21
```

### 12.6 `--port`

作用：PICO/VR 接收端 TCP 端口。

默认值：

```text
12345
```

### 12.7 `--bind-ip`

作用：指定电脑本地发包网卡 IP。

默认值：空字符串，系统自动选择。

示例：

```bash
--bind-ip 192.168.41.10
```

### 12.8 `--eye-width`

作用：设置每只眼睛看到的单眼画面宽度。

默认值：

```text
0
```

`0` 表示使用第一帧输入图像的宽度。

注意：必须和 `--eye-height` 同时设置。

示例：

```bash
--eye-width 1280 --eye-height 720
```

最终发送尺寸会是：

```text
2560x720
```

因为左右眼横向拼接。

### 12.9 `--eye-height`

作用：设置每只眼睛看到的单眼画面高度。

默认值：

```text
0
```

示例：

```bash
--eye-width 960 --eye-height 540
```

最终发送尺寸：

```text
1920x540
```

### 12.10 `--left-shift`

作用：真实双目 `stereo` 模式下，水平移动左眼画面。

默认值：

```text
0
```

单位：像素。

取值：可以是负数、0、正数。

效果：

| 值 | 效果 |
| --- | --- |
| `0` | 不移动。 |
| `20` | 左眼画面向右移动 20 像素。 |
| `-20` | 左眼画面向左移动 20 像素。 |

只在 `--view-mode stereo` 下有意义。

### 12.11 `--right-shift`

作用：真实双目 `stereo` 模式下，水平移动右眼画面。

默认值：

```text
0
```

单位：像素。

取值：可以是负数、0、正数。

常用组合：

```bash
--left-shift 20 --right-shift -20
```

或者：

```bash
--left-shift -20 --right-shift 20
```

如果一种方向让重影更严重，就换另一种方向。

### 12.12 `--swap`

作用：交换左右 topic。

默认值：不交换。

使用方式：

```bash
--swap
```

适合场景：真实双目时，VR 里深度感觉反了、左右眼明显不舒服。

### 12.13 `--max-stamp-diff`

作用：限制左右两帧 header 时间戳最大差值，单位秒。

默认值：

```text
0.1
```

可选取值：

| 值 | 效果 |
| --- | --- |
| `0` | 不检查时间戳，左右帧来什么用什么。 |
| `0.03` | 只接受 30 ms 内的左右帧，更严格。 |
| `0.1` | 默认值，比较宽松。 |
| `0.2` | 更宽松，左右帧不同步风险更高。 |

如果日志一直没有发送帧，可能是左右 topic 时间戳差距太大，可以先用：

```bash
--max-stamp-diff 0
```

### 12.14 `--fps`

作用：H.264 编码器帧率参数。

默认值：

```text
30
```

常见取值：`15`、`30`、`60`。

### 12.15 `--bitrate`

作用：H.264 目标码率，单位 bit/s。

默认值：

```text
4000000
```

常见取值：`2000000`、`4000000`、`8000000`、`12000000`。

### 12.16 `--qos-depth`

作用：ROS2 subscription 队列深度。

默认值：

```text
1
```

推荐保持 `1`，降低延迟。

### 12.17 `--reconnect-delay`

作用：TCP 重连间隔，单位秒。

默认值：

```text
2.0
```

## 13. 图像编码支持

对于 `--message-type image`，当前脚本支持以下 `encoding`：

| encoding | 说明 |
| --- | --- |
| `bgr8` | OpenCV 常见 BGR 彩色图。 |
| `8UC3` | 3 通道 8 位图，按 BGR 处理。 |
| `rgb8` | RGB 彩色图，会转换成 BGR。 |
| `bgra8` | BGRA 四通道图，会去掉 alpha。 |
| `rgba8` | RGBA 四通道图，会转换成 BGR。 |
| `mono8` | 8 位灰度图，会转成 BGR。 |
| `mono16` | 16 位灰度图，会缩放到 8 位后转成 BGR。 |
| `16UC1` | 16 位单通道图，会缩放到 8 位后转成 BGR。 |
| `yuv422` | YUV422 图，会转成 BGR。 |
| `yuyv` | YUYV 图，会转成 BGR。 |
| `yuyv422` | YUYV422 图，会转成 BGR。 |

如果出现：

```text
Unsupported image encoding without cv_bridge: xxx
```

说明当前 topic 的 `encoding` 还没有支持，需要在脚本里增加转换逻辑。

## 14. 分辨率怎么选

### 14.1 推荐起步

先用原始分辨率：

```bash
不设置 --width/--height 或 --eye-width/--eye-height
```

如果卡顿，再降分辨率。

### 14.2 常见分辨率

| 单眼分辨率 | 发送到 VR 的左右拼接分辨率 | 适合情况 |
| --- | --- | --- |
| `640x480` | `1280x480` | 最低压力测试。 |
| `960x540` | `1920x540` | 低带宽、低延迟优先。 |
| `1280x720` | `2560x720` | 推荐起步。 |
| `1920x1080` | `3840x1080` | 画质更好，但压力大。 |

### 14.3 判断分辨率是否太高

如果出现以下现象，说明可能太高：

| 现象 | 处理 |
| --- | --- |
| 延迟越来越大 | 降低分辨率或 `--bitrate`。 |
| 画面卡顿 | 降低 `--fps` 或分辨率。 |
| CPU 占用过高 | 降低分辨率。 |
| Wi-Fi 不稳定 | 降低 `--bitrate`。 |

## 15. 码率怎么选

推荐从 4 Mbps 开始：

```bash
--bitrate 4000000
```

如果画面糊：

```bash
--bitrate 8000000
```

如果卡顿或延迟大：

```bash
--bitrate 2000000
```

如果是 `2560x720` 或更高分辨率，可以尝试：

```bash
--bitrate 8000000
```

如果是 `3840x1080`，可以尝试：

```bash
--bitrate 12000000
```

## 16. 调试顺序

推荐按这个顺序调，不要一开始就上真实双目。

### 16.1 第一步：确认 VR 能收到完整画面

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --ip 192.168.41.21
```

预期效果：左右眼都看到完整画面。

### 16.2 第二步：如果卡顿，降低分辨率

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --ip 192.168.41.21 \
  --width 960 \
  --height 540 \
  --bitrate 3000000
```

### 16.3 第三步：如果要用两个 topic，先单目复制

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-left \
  --ip 192.168.41.21
```

### 16.4 第四步：再试真实双目

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode stereo \
  --ip 192.168.41.21
```

### 16.5 第五步：真实双目不舒服再调左右

左右反了：

```bash
--swap
```

有重影：

```bash
--left-shift 20 --right-shift -20
```

或者：

```bash
--left-shift -20 --right-shift 20
```

## 17. 常见问题

### 17.1 连接失败

日志：

```text
Connect failed: ... retrying in 2.0s
```

原因：PICO 端没有点击 Listen，IP 错误，端口错误，电脑和 PICO 不在同一网络。

处理：确认 PICO 端已进入接收状态，确认 `--ip` 是 PICO 当前 IP，确认 `--port 12345`，确认能 `ping` 通。

### 17.2 显示 `Connected` 但 VR 没画面

可能原因：topic 没有数据，topic 类型和 `--message-type` 不匹配，VR 端解码器不接受当前分辨率或码率。

检查 topic 是否有帧：

```bash
ros2 topic hz /camera_fisheye/color/image_raw
```

检查 topic 类型：

```bash
ros2 topic info /camera_fisheye/color/image_raw
```

尝试降低分辨率：

```bash
--width 960 --height 540
```

尝试降低码率：

```bash
--bitrate 2000000
```

### 17.3 左右眼分别看到半张图

原因：使用了 `--vr-layout passthrough`，或者发送的不是 `[完整图][完整图]`。

处理：单 topic 脚本不要加 `--vr-layout passthrough`，保持默认 `duplicate`。

推荐命令：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --ip 192.168.41.21
```

### 17.4 画面割裂、重影、眼睛不舒服

如果你在真实双目 `--view-mode stereo` 下看到这个现象，说明左右相机没有完成双目标定、畸变矫正或对齐。

临时解决：改用单目复制。

```bash
--view-mode mono-left
```

或者：

```bash
--view-mode mono-right
```

真实解决：需要相机内参、外参、畸变矫正、双目 rectification。

### 17.5 NumPy 2 报错或段错误

可能日志：

```text
A module that was compiled using NumPy 1.x cannot be run in NumPy 2.x
AttributeError: _ARRAY_API not found
Segmentation fault
```

处理：

```bash
pip install "numpy<2" --force-reinstall
pip install -r pico4u_camera_send/requirements.txt
```

当前脚本已经不使用 `cv_bridge`，但你的环境里其他 ROS Python 扩展仍可能受 NumPy 2 影响。

### 17.6 提示不支持某种 image encoding

日志：

```text
Unsupported image encoding without cv_bridge: xxx
```

处理：先查看 encoding：

```bash
ros2 topic echo --once /your/topic --field encoding
```

如果不是第 13 节列出的编码，需要给脚本增加转换逻辑。

### 17.7 双 topic 脚本一直不发送帧

可能原因：左右 topic 时间戳差异超过 `--max-stamp-diff`。

处理：先关闭时间戳检查：

```bash
--max-stamp-diff 0
```

完整示例：

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-left \
  --max-stamp-diff 0 \
  --ip 192.168.41.21
```

### 17.8 画面延迟越来越大

处理顺序：

1. 保持 `--qos-depth 1`。
2. 降低分辨率，例如 `--width 960 --height 540`。
3. 降低码率，例如 `--bitrate 2000000`。
4. 降低帧率，例如 `--fps 15`。
5. 确认电脑和 PICO 使用稳定 Wi-Fi 或同一高速局域网。

## 18. 命令模板

### 18.1 单 topic，最推荐

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345 \
  --fps 30 \
  --bitrate 4000000
```

### 18.2 单 topic，降低压力

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --width 960 \
  --height 540 \
  --fps 30 \
  --bitrate 3000000
```

### 18.3 单 topic，topic 已经是左右拼接

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera/side_by_side/image_raw \
  --message-type image \
  --vr-layout passthrough \
  --ip 192.168.41.21
```

### 18.4 双 topic，左相机复制给双眼

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode mono-left \
  --message-type image \
  --ip 192.168.41.21
```

### 18.5 双 topic，真实双目

```bash
python3 pico4u_camera_send/stereo_topics_to_pico.py \
  --left-topic /left_camera/image_raw \
  --right-topic /right_camera/image_raw \
  --view-mode stereo \
  --message-type image \
  --ip 192.168.41.21 \
  --eye-width 1280 \
  --eye-height 720 \
  --bitrate 8000000
```

## 19. 当前最建议你的运行方式

你现在的目标是：在 VR 里看到完整画面，不要左右眼各看半张，也不要画面割裂。

所以先使用单 topic 脚本，保持默认 `duplicate`：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345 \
  --fps 30 \
  --bitrate 4000000
```

如果画面卡，再用：

```bash
python3 pico4u_camera_send/camera_topic_to_pico.py \
  --topic /camera_fisheye/color/image_raw \
  --message-type image \
  --ip 192.168.41.21 \
  --port 12345 \
  --width 960 \
  --height 540 \
  --fps 30 \
  --bitrate 3000000
```

如果以后要真实双目，再切到 `stereo_topics_to_pico.py` 的 `--view-mode stereo`。
