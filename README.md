<a id="pico4u_vr_ros2-pico-4-ultra-xr-data-ros2-bridge"></a>

# pico4u_vr_ros2 PICO 4 Ultra XR Data ROS2 Bridge

| ROS | Status |
| --- | --- |
| ![humble](https://img.shields.io/badge/ros-humble-blue.svg) | Supported |
| ![jazzy](https://img.shields.io/badge/ros-jazzy-blue.svg) | Build verified |

## Overview

`pico4u_vr_ros2` is a ROS2 integration package for PICO 4 Ultra and XRoboToolkit. It receives headset, controller, and body-tracking data from `PXREARobotSDK`, which is provided by the PICO/XRoboToolkit PC Service, and converts the data into standard ROS2 messages and TF.

This package provides:

- PICO 4 Ultra headset-side XRoboToolkit APK installation instructions.
- PC-side XRoboToolkit-PC-Service deb installation instructions.
- ROS2 node `standard_publisher`, which publishes XR data as `geometry_msgs/msg/TransformStamped`, `sensor_msgs/msg/Joy`, `tf2_msgs/msg/TFMessage`, and `/tf`.
- Debug tool `body_debug_printer`, which prints raw SDK JSON fields for headset, controllers, and body tracking.
- Service management scripts `runService.sh` and `killService.sh` for starting and stopping the PC-side `RoboticsServiceProcess`.

## Table of Contents

- [Switch to 中文](#pico4u_vr_ros2-pico-4-ultra-xr-数据-ros2-接入包)
- [Overview](#overview)
- [References](#references)
- [Requirements](#requirements)
- [Package Structure](#package-structure)
- [Install APK](#install-apk)
- [Install PC Service Deb](#install-pc-service-deb)
- [Build](#build)
- [Runtime Flow](#runtime-flow)
- [Run Service](#run-service)
- [Run ROS2 Node](#run-ros2-node)
- [Node Parameters](#node-parameters)
- [Published Topics and TF](#published-topics-and-tf)
- [Joy Message Fields](#joy-message-fields)
- [Body Tracking Joints](#body-tracking-joints)
- [Coordinate Processing](#coordinate-processing)
- [FAQ](#faq)
- [Maintenance Notes](#maintenance-notes)

## References

This package is adapted for the local ROS2 integration workflow and refers to the XR-Robotics projects below:

| Project | Description |
| --- | --- |
| [XR-Robotics Profile](https://github.com/XR-Robotics/.github/blob/main/profile/README.md) | XR-Robotics project overview, ecosystem, and related repositories |
| [XRoboToolkit-PC-Service](https://github.com/XR-Robotics/XRoboToolkit-PC-Service) | PC-side service and native SDK used by this ROS2 package |
| [XRoboToolkit-Teleop-ROS](https://github.com/XR-Robotics/XRoboToolkit-Teleop-ROS) | Official ROS teleoperation reference implementation |
| [XRoboToolkit-PC-Service-Pybind](https://github.com/XR-Robotics/XRoboToolkit-PC-Service-Pybind) | Python binding for the PC Service SDK; use this if Python integration is required |

## Requirements

- Ubuntu 22.04 or Ubuntu 24.04 x86_64 PC.
- ROS2 Humble or Jazzy.
- PICO 4 Ultra headset.
- PICO 4 Ultra User OS higher than `5.12` is recommended.
- The headset and robot PC must be on the same network.
- Android `adb` is required for installing the APK to the headset.
- PICO Enterprise permission and corresponding system authorization are required for headset camera access or other enterprise-only capabilities.

ROS2 dependencies are declared in `package.xml`:

| Dependency | Usage |
| --- | --- |
| `ament_cmake` | ROS2 CMake build system |
| `rclcpp` | C++ ROS2 node |
| `geometry_msgs` | Headset and controller Transform messages |
| `sensor_msgs` | Controller Joy input messages |
| `tf2_msgs` | Body skeleton TFMessage |
| `tf2_ros` | `/tf` broadcasting |
| `std_msgs` | Standard message dependency |

`nlohmann/json` is included by `CMakeLists.txt` through `FetchContent`. If `3rdparty/json.tar.xz` exists in this repository, the local archive is used first. Otherwise, `v3.11.3` is downloaded from the network.

## Package Structure

```text
pico4u_vr_ros2/
├── 3rdparty/
│   └── json.tar.xz
├── app/
│   └── XRoboToolkit-PICO-1.1.1.apk
├── assets/
│   └── COLCON_IGNORE
├── src/
│   ├── body_debug_printer.cpp
│   └── standard_publisher.cpp
├── CMakeLists.txt
├── package.xml
├── runService.sh
├── killService.sh
└── README.md
```

## Install APK

### 1. Enable Headset Developer Mode

Enable developer mode on the PICO 4 Ultra headset first, then confirm that the PC can connect to the headset through `adb`.

```bash
adb devices
```

If this is the first connection, confirm the USB debugging authorization inside the headset.

### 2. Install the Bundled APK

Run from the workspace root:

```bash
adb install -g src/pico4u_vr_ros2/app/XRoboToolkit-PICO-1.1.1.apk
```

Notes:

- `-g` grants the runtime permissions declared by the APK during installation.
- If an older version is already installed, use `adb install -r -g ...` to reinstall it.
- After installation, open the `XRoboToolkit` app on the headset.

## Install PC Service Deb

XRoboToolkit-PC-Service is the PC-side service used by this package. It is built from the `RoboticsServiceProcess` service process and related SDK modules described in `README_xrservice.md`. Only one `RoboticsServiceProcess` instance should run at a time.

The deb package installs the PC service, launch scripts, runtime dependencies, and SDK files required by this ROS2 package. The SDK provides `PXREARobotSDK`, including public headers and the Linux x86_64 shared library used by `standard_publisher` and `body_debug_printer`.

The Linux x86_64 deb is generated by the PC Service packaging script `RoboticsService/Package/debPack/setup.sh`. This repository does not include the PC Service deb package. Download the matching deb from the XRoboToolkit-PC-Service release page:

| Download | Target System |
| --- | --- |
| [XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/download/v1.0.0/XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb) | Ubuntu 22.04 x86_64 |
| [XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/download/v1.0.0/XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb) | Ubuntu 24.04 x86_64 |

Install the deb before building this ROS2 package. `CMakeLists.txt` searches this SDK path first:

```text
/opt/apps/roboticsservice/SDK
```

The service start script installed by the deb is expected at:

```text
/opt/apps/roboticsservice/runService.sh
```

If the PC Service SDK path does not exist, this fallback path is searched:

```text
/opt/apps/picobusinesssuite/SDK/clientso/64
```

### Ubuntu 22.04

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

### Ubuntu 24.04

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb
```

### Fix Deb Dependencies

If `dpkg` reports missing dependencies, run:

```bash
sudo apt -f install
```

### Check Installation Status

```bash
dpkg-query -W -f='${Status}\n' roboticsservice
```

The expected output should contain:

```text
install ok installed
```

## Build

Install the PC Service deb before building. Otherwise, `CMakeLists.txt` will fail while searching for `PXREARobotSDK` and report `robot sdk not found`.

Run from the ROS2 workspace root. For the current project, the workspace is `pico4u_vr_ws`:

```bash
source /opt/ros/humble/setup.bash
colcon build --packages-select pico4u_vr_ros2
source install/setup.bash
```

For Jazzy:

```bash
source /opt/ros/jazzy/setup.bash
colcon build --packages-select pico4u_vr_ros2
source install/setup.bash
```

The build creates two executables:

| Executable | Description |
| --- | --- |
| `standard_publisher` | Main ROS2 publishing node |
| `body_debug_printer` | SDK data debug printer |

## Runtime Flow

Recommended startup sequence:

1. Connect the PC and PICO 4 Ultra to the same network.
2. Install the `roboticsservice` deb on the PC.
3. Install and open the `XRoboToolkit` APK on the headset.
4. Start `RoboticsServiceProcess` on the PC.
5. Start the ROS2 node `standard_publisher` on the PC.
6. Check data with `ros2 topic list`, `ros2 topic echo`, or `rviz2`.

## Run Service

### Start with the Package Script

After building and sourcing `install/setup.bash`:

```bash
ros2 run pico4u_vr_ros2 runService.sh
```

The script will:

- Check whether the deb package `roboticsservice` is installed.
- Check whether `/opt/apps/roboticsservice/runService.sh` exists and is executable.
- Check whether `RoboticsServiceProcess` is already running.
- Exit directly if the process already exists, without starting a duplicate service process.

### Start Directly from Source

```bash
bash src/pico4u_vr_ros2/runService.sh
```

### Stop Service

After building and sourcing `install/setup.bash`:

```bash
ros2 run pico4u_vr_ros2 killService.sh
```

Or run directly from source:

```bash
bash src/pico4u_vr_ros2/killService.sh
```

## Run ROS2 Node

### Start the Standard Publisher

```bash
ros2 run pico4u_vr_ros2 standard_publisher
```

Example with parameters:

```bash
ros2 run pico4u_vr_ros2 standard_publisher --ros-args \
  -p prefix:=pico \
  -p mirror_x:=false \
  -p mirror_y:=true \
  -p mirror_z:=false \
  -p origin_roll:=0.0 \
  -p origin_pitch:=0.0 \
  -p origin_yaw:=0.0 \
  -p use_sdk_timestamp:=false
```

### Start the Body Tracking Debug Printer

```bash
ros2 run pico4u_vr_ros2 body_debug_printer
```

`body_debug_printer` does not publish ROS topics. It is used to confirm whether SDK callbacks are received and whether the raw JSON contains `Head`, `Controller`, and `Body` fields.

## Node Parameters

`standard_publisher` supports the following ROS2 parameters:

| Parameter | Default | Description |
| --- | --- | --- |
| `prefix` | `pico` | Topic and frame prefix; leading and trailing `/` are removed automatically |
| `use_sdk_timestamp` | `false` | Use ROS current time when `false`; prefer SDK JSON `timeStampNs` when `true` |
| `mirror_x` | `false` | Mirror the X axis |
| `mirror_y` | `true` | Mirror the Y axis; enabled by default |
| `mirror_z` | `false` | Mirror the Z axis |
| `origin_roll` | `0.0` | Additional origin roll rotation in radians |
| `origin_pitch` | `0.0` | Additional origin pitch rotation in radians |
| `origin_yaw` | `0.0` | Additional origin yaw rotation in radians |

## Published Topics and TF

With the default `prefix:=pico`, `standard_publisher` publishes:

| Topic | Message Type | Description |
| --- | --- | --- |
| `/pico/headset/transform` | `geometry_msgs/msg/TransformStamped` | Headset pose relative to `/pico/origin` |
| `/pico/left_controller/transform` | `geometry_msgs/msg/TransformStamped` | Left controller pose relative to `/pico/origin` |
| `/pico/right_controller/transform` | `geometry_msgs/msg/TransformStamped` | Right controller pose relative to `/pico/origin` |
| `/pico/left_controller/buttons` | `sensor_msgs/msg/Joy` | Left controller joystick, trigger, grip, and button states |
| `/pico/right_controller/buttons` | `sensor_msgs/msg/Joy` | Right controller joystick, trigger, grip, and button states |
| `/pico/body/transforms` | `tf2_msgs/msg/TFMessage` | Body-tracking skeleton TF list |
| `/tf` | `tf2_msgs/msg/TFMessage` | Standard ROS dynamic TF broadcast by `tf2_ros::TransformBroadcaster` |

Default TF frames:

| Parent Frame | Child Frame | Source |
| --- | --- | --- |
| `pico/origin` | `pico/headset` | `Head.pose` |
| `pico/origin` | `pico/left_controller` | `Controller.left.pose` |
| `pico/origin` | `pico/right_controller` | `Controller.right.pose` |
| `pico/origin` | `pico/body/pelvis` | `Body.joints[0]` |
| `pico/body/<parent_joint>` | `pico/body/<child_joint>` | Body joint hierarchy from `Body.joints` |

Useful check commands:

```bash
ros2 topic list | grep pico
ros2 topic echo /pico/headset/transform
ros2 topic echo /pico/left_controller/buttons
ros2 run tf2_ros tf2_echo pico/origin pico/headset
```

## Joy Message Fields

Controller topics use `sensor_msgs/msg/Joy` with the following field order.

`axes`:

| Index | SDK Field | Description |
| --- | --- | --- |
| `0` | `axisX` | Joystick X axis |
| `1` | `axisY` | Joystick Y axis |
| `2` | `grip` | Grip value |
| `3` | `trigger` | Trigger value |

`buttons`:

| Index | SDK Field | Description |
| --- | --- | --- |
| `0` | `axisClick` | Joystick click |
| `1` | `primaryButton` | Primary button |
| `2` | `secondaryButton` | Secondary button |
| `3` | `menuButton` | Menu button |

## Body Tracking Joints

`/pico/body/transforms` and `/tf` use the following body-tracking joint names and hierarchy:

| Index | Frame Name | Parent |
| --- | --- | --- |
| `0` | `pelvis` | `pico/origin` |
| `1` | `left_hip` | `pelvis` |
| `2` | `right_hip` | `pelvis` |
| `3` | `spine1` | `pelvis` |
| `4` | `left_knee` | `left_hip` |
| `5` | `right_knee` | `right_hip` |
| `6` | `spine2` | `spine1` |
| `7` | `left_ankle` | `left_knee` |
| `8` | `right_ankle` | `right_knee` |
| `9` | `spine3` | `spine2` |
| `10` | `left_foot` | `left_ankle` |
| `11` | `right_foot` | `right_ankle` |
| `12` | `neck` | `spine3` |
| `13` | `left_collar` | `spine3` |
| `14` | `right_collar` | `spine3` |
| `15` | `head` | `neck` |
| `16` | `left_shoulder` | `left_collar` |
| `17` | `right_shoulder` | `right_collar` |
| `18` | `left_elbow` | `left_shoulder` |
| `19` | `right_elbow` | `right_shoulder` |
| `20` | `left_wrist` | `left_elbow` |
| `21` | `right_wrist` | `right_elbow` |
| `22` | `left_hand` | `left_wrist` |
| `23` | `right_hand` | `right_wrist` |

## Coordinate Processing

SDK pose fields are 7D arrays encoded as strings:

```text
x,y,z,qx,qy,qz,qw
```

`standard_publisher` processes poses before publishing ROS messages:

- Parses `Head.pose`, `Controller.left.pose`, `Controller.right.pose`, and `Body.joints[*].p`.
- Converts SDK poses to internal transforms and adapts the Z axis and part of the quaternion components.
- Applies mirroring according to `mirror_x`, `mirror_y`, and `mirror_z`.
- Applies additional origin rotation from `origin_roll`, `origin_pitch`, and `origin_yaw`.
- Normalizes quaternions.
- Skips controller transform publishing when a controller pose is the identity origin pose, avoiding invalid data in TF.

## FAQ

### Build Fails with `robot sdk not found`

The PC Service deb or PICO Business Suite SDK is not installed in the expected path. Download the matching deb from [XRoboToolkit-PC-Service releases](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/tag/v1.0.0), then install it first:

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

Then build again:

```bash
colcon build --packages-select pico4u_vr_ros2
```

### `standard_publisher` Starts but No Data Is Published

Check:

- Whether `RoboticsServiceProcess` is running.
- Whether the headset and PC are on the same network.
- Whether the `XRoboToolkit` app is open on the headset.
- Whether the headset has connected to the PC Service.
- Whether `source install/setup.bash` has been executed.

Run the debug tool first to check whether SDK callbacks are received:

```bash
ros2 run pico4u_vr_ros2 body_debug_printer
```

### `runService.sh` Reports That Deb Is Not Installed

The script uses `dpkg-query` to check the deb package name `roboticsservice`. Install the PC Service deb first:

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

### `runService.sh` Reports That the Service Already Exists

This means `RoboticsServiceProcess` is already running. The script exits directly, which is expected behavior. To restart the service, stop it first:

```bash
ros2 run pico4u_vr_ros2 killService.sh
ros2 run pico4u_vr_ros2 runService.sh
```

### Can the Scripts Run Without `ros2 run`

Yes. Before building or before sourcing the workspace, run them directly from the source directory:

```bash
bash src/pico4u_vr_ros2/runService.sh
bash src/pico4u_vr_ros2/killService.sh
```

### How to Change the Topic Prefix

Use the `prefix` parameter. For example, change the default `/pico/...` to `/xr/...`:

```bash
ros2 run pico4u_vr_ros2 standard_publisher --ros-args -p prefix:=xr
```

Published topics become:

```text
/xr/headset/transform
/xr/left_controller/transform
/xr/right_controller/transform
/xr/left_controller/buttons
/xr/right_controller/buttons
/xr/body/transforms
```

### How to Confirm TF Is Published

```bash
ros2 topic echo /tf
ros2 run tf2_ros tf2_echo pico/origin pico/headset
```

You can also use `rviz2` and add a `TF` display.

## Maintenance Notes

- Update this README after changing topics, frames, parameters, or Joy field order in `standard_publisher.cpp`.
- Update installation and build instructions after changing executables, install paths, or SDK search paths in `CMakeLists.txt`.
- Update APK or deb filenames in installation commands after replacing files in `app/`.

---

<a id="pico4u_vr_ros2-pico-4-ultra-xr-数据-ros2-接入包"></a>

# pico4u_vr_ros2 PICO 4 Ultra XR 数据 ROS2 接入包

| ROS | 状态 |
| --- | --- |
| ![humble](https://img.shields.io/badge/ros-humble-blue.svg) | 已适配 |
| ![jazzy](https://img.shields.io/badge/ros-jazzy-blue.svg) | 可编译验证 |

## 概述

`pico4u_vr_ros2` 是一个面向 PICO 4 Ultra 和 XRoboToolkit 的 ROS2 接入包。它通过 PICO/XRoboToolkit PC Service 提供的 `PXREARobotSDK` 接收头显、手柄和人体追踪数据，并转换为 ROS2 标准消息与 TF。

本项目主要提供：

- PICO 4 Ultra 头显端 XRoboToolkit APK 安装说明。
- PC 端 XRoboToolkit-PC-Service deb 安装说明。
- ROS2 节点 `standard_publisher`，将 XR 数据发布为 `geometry_msgs/msg/TransformStamped`、`sensor_msgs/msg/Joy`、`tf2_msgs/msg/TFMessage` 和 `/tf`。
- 调试工具 `body_debug_printer`，用于直接打印 SDK 原始 JSON 中的头显、手柄和人体追踪字段。
- 服务管理脚本 `runService.sh`、`killService.sh`，用于启动和停止 PC 端 `RoboticsServiceProcess`。

## 目录

- [切换到 English](#pico4u_vr_ros2-pico-4-ultra-xr-data-ros2-bridge)
- [概述](#概述)
- [相关引用](#相关引用)
- [环境要求](#环境要求)
- [包结构](#包结构)
- [安装 APK](#安装-apk)
- [安装 PC Service Deb](#安装-pc-service-deb)
- [编译](#编译)
- [运行流程](#运行流程)
- [运行 Service](#运行-service)
- [运行 ROS2 Node](#运行-ros2-node)
- [节点参数](#节点参数)
- [发布 Topic 和 TF](#发布-topic-和-tf)
- [Joy 消息字段](#joy-消息字段)
- [人体追踪关节](#人体追踪关节)
- [数据坐标处理](#数据坐标处理)
- [常见问题](#常见问题)
- [维护说明](#维护说明)

## 相关引用

本包针对当前本地 ROS2 接入流程做了适配，相关 XR-Robotics 项目可参考：

| 项目 | 说明 |
| --- | --- |
| [XR-Robotics Profile](https://github.com/XR-Robotics/.github/blob/main/profile/README.md) | XR-Robotics 项目概览、生态和相关仓库 |
| [XRoboToolkit-PC-Service](https://github.com/XR-Robotics/XRoboToolkit-PC-Service) | PC 端服务和原生 SDK，本 ROS2 包依赖该服务与 SDK |
| [XRoboToolkit-Teleop-ROS](https://github.com/XR-Robotics/XRoboToolkit-Teleop-ROS) | 官方 ROS 遥操作参考实现 |
| [XRoboToolkit-PC-Service-Pybind](https://github.com/XR-Robotics/XRoboToolkit-PC-Service-Pybind) | PC Service SDK 的 Python 绑定；如需要 Python 接入可参考该仓库 |

## 环境要求

- Ubuntu 22.04 或 Ubuntu 24.04 x86_64 PC。
- ROS2 Humble 或 Jazzy。
- PICO 4 Ultra 头显。
- PICO 4 Ultra User OS 建议高于 `5.12`。
- 头显和机器人 PC 需要在同一网络下。
- 安装 Android `adb`，用于向头显安装 APK。
- 如需访问头显相机或特定企业能力，需要 PICO 企业版权限和对应系统授权。

ROS2 依赖由 `package.xml` 声明：

| 依赖 | 用途 |
| --- | --- |
| `ament_cmake` | ROS2 CMake 构建系统 |
| `rclcpp` | C++ ROS2 节点 |
| `geometry_msgs` | 发布头显和手柄 Transform |
| `sensor_msgs` | 发布手柄 Joy 输入 |
| `tf2_msgs` | 发布人体骨架 TFMessage |
| `tf2_ros` | 广播 `/tf` |
| `std_msgs` | 标准消息依赖 |

`nlohmann/json` 由 `CMakeLists.txt` 通过 `FetchContent` 引入。仓库内存在 `3rdparty/json.tar.xz` 时优先使用本地压缩包，否则会从网络下载 `v3.11.3`。

## 包结构

```text
pico4u_vr_ros2/
├── 3rdparty/
│   └── json.tar.xz
├── app/
│   └── XRoboToolkit-PICO-1.1.1.apk
├── assets/
│   └── COLCON_IGNORE
├── src/
│   ├── body_debug_printer.cpp
│   └── standard_publisher.cpp
├── CMakeLists.txt
├── package.xml
├── runService.sh
├── killService.sh
└── README.md
```

## 安装 APK

### 1. 开启头显开发者模式

先在 PICO 4 Ultra 上开启开发者模式，并确认 PC 端可以使用 `adb` 连接头显。

```bash
adb devices
```

如果设备第一次连接，头显内需要确认 USB 调试授权。

### 2. 安装本项目自带 APK

在工作空间根目录执行：

```bash
adb install -g src/pico4u_vr_ros2/app/XRoboToolkit-PICO-1.1.1.apk
```

说明：

- `-g` 会在安装时授予 APK 声明的运行时权限。
- 如果已经安装旧版本，可使用 `adb install -r -g ...` 覆盖安装。
- 安装完成后，在头显中打开 `XRoboToolkit` 应用。

## 安装 PC Service Deb

XRoboToolkit-PC-Service 是本包使用的 PC 端服务。根据 `README_xrservice.md` 的说明，它由 `RoboticsServiceProcess` 服务进程和相关 SDK 模块组成，同一时间只应运行一个 `RoboticsServiceProcess` 实例。

deb 包会安装 PC 端服务、启动脚本、运行依赖和本 ROS2 包所需的 SDK 文件。SDK 提供 `PXREARobotSDK`，包含公共头文件和 Linux x86_64 动态库，供 `standard_publisher` 和 `body_debug_printer` 链接使用。

Linux x86_64 deb 由 PC Service 的打包脚本 `RoboticsService/Package/debPack/setup.sh` 生成。本仓库不再内置 PC Service deb，请从 XRoboToolkit-PC-Service release 页面下载匹配系统版本的 deb：

| 下载 | 目标系统 |
| --- | --- |
| [XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/download/v1.0.0/XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb) | Ubuntu 22.04 x86_64 |
| [XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/download/v1.0.0/XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb) | Ubuntu 24.04 x86_64 |

请先安装 deb，再编译本 ROS2 包。`CMakeLists.txt` 会优先查找 SDK 路径：

```text
/opt/apps/roboticsservice/SDK
```

deb 安装后的服务启动脚本预期位于：

```text
/opt/apps/roboticsservice/runService.sh
```

如果 PC Service SDK 路径不存在，会继续查找兼容路径：

```text
/opt/apps/picobusinesssuite/SDK/clientso/64
```

### Ubuntu 22.04

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

### Ubuntu 24.04

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_24.04_amd64.deb
```

### 修复 deb 依赖

如果 `dpkg` 提示依赖未满足，执行：

```bash
sudo apt -f install
```

### 确认安装状态

```bash
dpkg-query -W -f='${Status}\n' roboticsservice
```

正常输出应包含：

```text
install ok installed
```

## 编译

编译前请先安装 PC Service deb。否则 `CMakeLists.txt` 在查找 `PXREARobotSDK` 时会报 `robot sdk not found`。

在 ROS2 工作空间根目录执行，例如本项目当前工作空间是 `pico4u_vr_ws`：

```bash
source /opt/ros/humble/setup.bash
colcon build --packages-select pico4u_vr_ros2
source install/setup.bash
```

如果使用 Jazzy：

```bash
source /opt/ros/jazzy/setup.bash
colcon build --packages-select pico4u_vr_ros2
source install/setup.bash
```

编译会生成两个可执行文件：

| 可执行文件 | 说明 |
| --- | --- |
| `standard_publisher` | 正式 ROS2 发布节点 |
| `body_debug_printer` | SDK 数据调试打印工具 |

## 运行流程

推荐按以下顺序启动：

1. PC 和 PICO 4 Ultra 连接到同一网络。
2. PC 安装 `roboticsservice` deb。
3. 头显安装并打开 `XRoboToolkit` APK。
4. PC 启动 `RoboticsServiceProcess`。
5. PC 启动 ROS2 节点 `standard_publisher`。
6. 使用 `ros2 topic list`、`ros2 topic echo` 或 `rviz2` 检查数据。

## 运行 Service

### 使用本包脚本启动

编译并 `source install/setup.bash` 后：

```bash
ros2 run pico4u_vr_ros2 runService.sh
```

该脚本会：

- 检查 deb 包 `roboticsservice` 是否已安装。
- 检查 `/opt/apps/roboticsservice/runService.sh` 是否存在且可执行。
- 检查 `RoboticsServiceProcess` 是否已经运行。
- 已运行时直接退出，不会重复拉起第二个服务进程。

### 从源码目录直接启动

```bash
bash src/pico4u_vr_ros2/runService.sh
```

### 停止 Service

编译并 `source install/setup.bash` 后：

```bash
ros2 run pico4u_vr_ros2 killService.sh
```

或者从源码目录直接执行：

```bash
bash src/pico4u_vr_ros2/killService.sh
```

## 运行 ROS2 Node

### 启动标准发布节点

```bash
ros2 run pico4u_vr_ros2 standard_publisher
```

带参数示例：

```bash
ros2 run pico4u_vr_ros2 standard_publisher --ros-args \
  -p prefix:=pico \
  -p mirror_x:=false \
  -p mirror_y:=true \
  -p mirror_z:=false \
  -p origin_roll:=0.0 \
  -p origin_pitch:=0.0 \
  -p origin_yaw:=0.0 \
  -p use_sdk_timestamp:=false
```

### 启动人体追踪调试打印

```bash
ros2 run pico4u_vr_ros2 body_debug_printer
```

`body_debug_printer` 不发布 ROS topic，主要用于确认 SDK 回调是否收到数据，以及原始 JSON 中是否包含 `Head`、`Controller`、`Body` 字段。

## 节点参数

`standard_publisher` 支持以下 ROS2 参数：

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `prefix` | `pico` | topic 和 frame 前缀；首尾 `/` 会被自动去掉 |
| `use_sdk_timestamp` | `false` | `false` 使用 ROS 当前时间；`true` 时优先使用 SDK JSON 中的 `timeStampNs` |
| `mirror_x` | `false` | 是否对 X 轴做镜像 |
| `mirror_y` | `true` | 是否对 Y 轴做镜像，默认开启 |
| `mirror_z` | `false` | 是否对 Z 轴做镜像 |
| `origin_roll` | `0.0` | 原点坐标系额外 roll 旋转，单位 rad |
| `origin_pitch` | `0.0` | 原点坐标系额外 pitch 旋转，单位 rad |
| `origin_yaw` | `0.0` | 原点坐标系额外 yaw 旋转，单位 rad |

## 发布 Topic 和 TF

默认 `prefix:=pico` 时，`standard_publisher` 发布以下 topic：

| Topic | 消息类型 | 说明 |
| --- | --- | --- |
| `/pico/headset/transform` | `geometry_msgs/msg/TransformStamped` | 头显相对 `/pico/origin` 的位姿 |
| `/pico/left_controller/transform` | `geometry_msgs/msg/TransformStamped` | 左手柄相对 `/pico/origin` 的位姿 |
| `/pico/right_controller/transform` | `geometry_msgs/msg/TransformStamped` | 右手柄相对 `/pico/origin` 的位姿 |
| `/pico/left_controller/buttons` | `sensor_msgs/msg/Joy` | 左手柄摇杆、扳机、握持和按键状态 |
| `/pico/right_controller/buttons` | `sensor_msgs/msg/Joy` | 右手柄摇杆、扳机、握持和按键状态 |
| `/pico/body/transforms` | `tf2_msgs/msg/TFMessage` | 人体追踪骨架 TF 列表 |
| `/tf` | `tf2_msgs/msg/TFMessage` | ROS 标准动态 TF，由 `tf2_ros::TransformBroadcaster` 广播 |

默认 TF frame：

| Parent Frame | Child Frame | 来源 |
| --- | --- | --- |
| `pico/origin` | `pico/headset` | `Head.pose` |
| `pico/origin` | `pico/left_controller` | `Controller.left.pose` |
| `pico/origin` | `pico/right_controller` | `Controller.right.pose` |
| `pico/origin` | `pico/body/pelvis` | `Body.joints[0]` |
| `pico/body/<parent_joint>` | `pico/body/<child_joint>` | `Body.joints` 中的人体关节层级 |

常用检查命令：

```bash
ros2 topic list | grep pico
ros2 topic echo /pico/headset/transform
ros2 topic echo /pico/left_controller/buttons
ros2 run tf2_ros tf2_echo pico/origin pico/headset
```

## Joy 消息字段

手柄 topic 使用 `sensor_msgs/msg/Joy`，字段顺序如下。

`axes`：

| Index | SDK 字段 | 说明 |
| --- | --- | --- |
| `0` | `axisX` | 摇杆 X 轴 |
| `1` | `axisY` | 摇杆 Y 轴 |
| `2` | `grip` | 握持值 |
| `3` | `trigger` | 扳机值 |

`buttons`：

| Index | SDK 字段 | 说明 |
| --- | --- | --- |
| `0` | `axisClick` | 摇杆按下 |
| `1` | `primaryButton` | 主按键 |
| `2` | `secondaryButton` | 副按键 |
| `3` | `menuButton` | 菜单键 |

## 人体追踪关节

`/pico/body/transforms` 和 `/tf` 中的人体追踪关节使用以下名称和层级：

| Index | Frame 名称 | Parent |
| --- | --- | --- |
| `0` | `pelvis` | `pico/origin` |
| `1` | `left_hip` | `pelvis` |
| `2` | `right_hip` | `pelvis` |
| `3` | `spine1` | `pelvis` |
| `4` | `left_knee` | `left_hip` |
| `5` | `right_knee` | `right_hip` |
| `6` | `spine2` | `spine1` |
| `7` | `left_ankle` | `left_knee` |
| `8` | `right_ankle` | `right_knee` |
| `9` | `spine3` | `spine2` |
| `10` | `left_foot` | `left_ankle` |
| `11` | `right_foot` | `right_ankle` |
| `12` | `neck` | `spine3` |
| `13` | `left_collar` | `spine3` |
| `14` | `right_collar` | `spine3` |
| `15` | `head` | `neck` |
| `16` | `left_shoulder` | `left_collar` |
| `17` | `right_shoulder` | `right_collar` |
| `18` | `left_elbow` | `left_shoulder` |
| `19` | `right_elbow` | `right_shoulder` |
| `20` | `left_wrist` | `left_elbow` |
| `21` | `right_wrist` | `right_elbow` |
| `22` | `left_hand` | `left_wrist` |
| `23` | `right_hand` | `right_wrist` |

## 数据坐标处理

SDK 中的位姿字段为字符串形式的 7 维数组：

```text
x,y,z,qx,qy,qz,qw
```

`standard_publisher` 会进行以下处理后再发布 ROS 消息：

- 解析 `Head.pose`、`Controller.left.pose`、`Controller.right.pose` 和 `Body.joints[*].p`。
- 将 SDK pose 转为内部 transform，并对 Z 轴和四元数部分分量做适配。
- 根据 `mirror_x`、`mirror_y`、`mirror_z` 参数做镜像处理。
- 根据 `origin_roll`、`origin_pitch`、`origin_yaw` 做原点坐标系附加旋转。
- 对四元数做归一化。
- 手柄 pose 如果是单位原点位姿，会跳过该手柄 transform 发布，避免无效数据污染 TF。

## 常见问题

### 编译时报 `robot sdk not found`

说明 PC Service deb 或 PICO Business Suite SDK 未安装到预期路径。请先从 [XRoboToolkit-PC-Service releases](https://github.com/XR-Robotics/XRoboToolkit-PC-Service/releases/tag/v1.0.0) 下载匹配系统版本的 deb 并安装：

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

然后重新编译：

```bash
colcon build --packages-select pico4u_vr_ros2
```

### `standard_publisher` 启动后没有数据

检查：

- `RoboticsServiceProcess` 是否已经运行。
- 头显和 PC 是否在同一网络下。
- 头显中的 `XRoboToolkit` 应用是否已经打开。
- 头显是否已经连接到 PC Service。
- 是否已经 `source install/setup.bash`。

可先运行调试工具观察 SDK 是否有回调：

```bash
ros2 run pico4u_vr_ros2 body_debug_printer
```

### `runService.sh` 提示 deb 未安装

脚本通过 `dpkg-query` 检查 deb 包名 `roboticsservice`。需要先安装 PC Service deb：

```bash
sudo dpkg -i XRoboToolkit_PC_Service_1.0.0_ubuntu_22.04_amd64.deb
```

### `runService.sh` 提示服务已存在

说明 `RoboticsServiceProcess` 已经在运行，脚本会直接退出，这是正常行为。需要重启服务时先停止：

```bash
ros2 run pico4u_vr_ros2 killService.sh
ros2 run pico4u_vr_ros2 runService.sh
```

### 可以不使用 `ros2 run` 启动脚本吗

可以。编译前或未 source 工作空间时，可从源码目录直接执行：

```bash
bash src/pico4u_vr_ros2/runService.sh
bash src/pico4u_vr_ros2/killService.sh
```

### 如何修改 topic 前缀

通过 `prefix` 参数修改。例如将默认 `/pico/...` 改为 `/xr/...`：

```bash
ros2 run pico4u_vr_ros2 standard_publisher --ros-args -p prefix:=xr
```

发布 topic 将变为：

```text
/xr/headset/transform
/xr/left_controller/transform
/xr/right_controller/transform
/xr/left_controller/buttons
/xr/right_controller/buttons
/xr/body/transforms
```

### 如何确认 TF 已发布

```bash
ros2 topic echo /tf
ros2 run tf2_ros tf2_echo pico/origin pico/headset
```

也可以使用 `rviz2` 查看 `TF` 显示项。

## 维护说明

- 修改 `standard_publisher.cpp` 中的 topic、frame、参数或 Joy 字段顺序后，应同步更新本 README。
- 修改 `CMakeLists.txt` 中的可执行文件、安装路径或 SDK 查找路径后，应同步更新安装和编译说明。
- 更新 `app/` 目录内 APK 或 deb 版本后，应同步更新安装命令中的文件名。
