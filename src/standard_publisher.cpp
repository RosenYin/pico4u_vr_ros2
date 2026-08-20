#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

#include <nlohmann/json.hpp>

#include "geometry_msgs/msg/transform_stamped.hpp"
#include "PXREARobotSDK.h"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joy.hpp"
#include "tf2_msgs/msg/tf_message.hpp"
#include "tf2_ros/transform_broadcaster.h"

using json = nlohmann::json;

namespace {

constexpr std::array<const char*, 24> kBodyJointNames = {
    "pelvis", "left_hip", "right_hip", "spine1", "left_knee", "right_knee",
    "spine2", "left_ankle", "right_ankle", "spine3", "left_foot", "right_foot",
    "neck", "left_collar", "right_collar", "head", "left_shoulder", "right_shoulder",
    "left_elbow", "right_elbow", "left_wrist", "right_wrist", "left_hand", "right_hand"};

constexpr std::array<int, 24> kBodyJointParents = {
    -1, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8,
    9, 9, 9, 12, 13, 14, 16, 17, 18, 19, 20, 21};

struct RigidTransform {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double qx = 0.0;
  double qy = 0.0;
  double qz = 0.0;
  double qw = 1.0;
};

std::function<void(void*, PXREAClientCallbackType, int, void*)> g_callback;
std::mutex g_callback_mutex;

std::string trimSlashes(std::string value) {
  while (!value.empty() && value.front() == '/') {
    value.erase(value.begin());
  }
  while (!value.empty() && value.back() == '/') {
    value.pop_back();
  }
  return value;
}

std::string joinName(const std::string& prefix, const std::string& name) {
  return prefix.empty() ? name : prefix + "/" + name;
}

json parseValueJson(const char* state_json) {
  auto root = json::parse(state_json);
  if (root.contains("value") && root["value"].is_string()) {
    return json::parse(root["value"].get<std::string>());
  }
  return root;
}

bool parseFixedArray(const std::string& input, std::array<double, 7>& output) {
  std::stringstream ss(input);
  std::string token;
  size_t index = 0;

  while (std::getline(ss, token, ',')) {
    if (index >= output.size()) {
      return false;
    }
    try {
      output[index++] = std::stod(token);
    } catch (const std::exception&) {
      return false;
    }
  }

  return index == output.size();
}

bool parsePose(const json& object, const char* key, std::array<double, 7>& pose) {
  return object.contains(key) && object[key].is_string() &&
         parseFixedArray(object[key].get<std::string>(), pose);
}

bool isIdentityPose(const std::array<double, 7>& pose) {
  constexpr double kPoseEpsilon = 1e-9;
  return std::abs(pose[0]) < kPoseEpsilon && std::abs(pose[1]) < kPoseEpsilon &&
         std::abs(pose[2]) < kPoseEpsilon && std::abs(pose[3]) < kPoseEpsilon &&
         std::abs(pose[4]) < kPoseEpsilon && std::abs(pose[5]) < kPoseEpsilon &&
         std::abs(pose[6] - 1.0) < kPoseEpsilon;
}

void normalizeQuaternion(RigidTransform& transform) {
  const auto norm = std::sqrt(
      transform.qx * transform.qx + transform.qy * transform.qy +
      transform.qz * transform.qz + transform.qw * transform.qw);
  if (norm <= 0.0) {
    transform.qx = 0.0;
    transform.qy = 0.0;
    transform.qz = 0.0;
    transform.qw = 1.0;
    return;
  }

  transform.qx /= norm;
  transform.qy /= norm;
  transform.qz /= norm;
  transform.qw /= norm;
}

RigidTransform poseToTransform(const std::array<double, 7>& pose) {
  RigidTransform transform;
  transform.x = pose[0];
  transform.y = pose[1];
  transform.z = -pose[2];
  transform.qx = pose[3];
  transform.qy = pose[4];
  transform.qz = -pose[5];
  transform.qw = -pose[6];
  normalizeQuaternion(transform);
  return transform;
}

RigidTransform mirrorTransform(
    RigidTransform transform,
    bool mirror_x,
    bool mirror_y,
    bool mirror_z) {
  if (mirror_x) {
    transform.x = -transform.x;
    transform.qy = -transform.qy;
    transform.qz = -transform.qz;
  }
  if (mirror_y) {
    transform.y = -transform.y;
    transform.qx = -transform.qx;
    transform.qz = -transform.qz;
  }
  if (mirror_z) {
    transform.z = -transform.z;
    transform.qx = -transform.qx;
    transform.qy = -transform.qy;
  }
  normalizeQuaternion(transform);
  return transform;
}

std::array<double, 4> multiplyQuaternion(
    const std::array<double, 4>& lhs,
    const std::array<double, 4>& rhs) {
  return {
      lhs[3] * rhs[0] + lhs[0] * rhs[3] + lhs[1] * rhs[2] - lhs[2] * rhs[1],
      lhs[3] * rhs[1] - lhs[0] * rhs[2] + lhs[1] * rhs[3] + lhs[2] * rhs[0],
      lhs[3] * rhs[2] + lhs[0] * rhs[1] - lhs[1] * rhs[0] + lhs[2] * rhs[3],
      lhs[3] * rhs[3] - lhs[0] * rhs[0] - lhs[1] * rhs[1] - lhs[2] * rhs[2]};
}

std::array<double, 3> rotateVector(
    const std::array<double, 4>& quaternion,
    const std::array<double, 3>& vector) {
  const std::array<double, 4> vector_quaternion = {vector[0], vector[1], vector[2], 0.0};
  const std::array<double, 4> inverse_quaternion = {
      -quaternion[0], -quaternion[1], -quaternion[2], quaternion[3]};
  const auto rotated = multiplyQuaternion(
      multiplyQuaternion(quaternion, vector_quaternion), inverse_quaternion);
  return {rotated[0], rotated[1], rotated[2]};
}

std::array<double, 4> rpyToQuaternion(double roll, double pitch, double yaw) {
  const auto cr = std::cos(roll * 0.5);
  const auto sr = std::sin(roll * 0.5);
  const auto cp = std::cos(pitch * 0.5);
  const auto sp = std::sin(pitch * 0.5);
  const auto cy = std::cos(yaw * 0.5);
  const auto sy = std::sin(yaw * 0.5);

  return {
      sr * cp * cy - cr * sp * sy,
      cr * sp * cy + sr * cp * sy,
      cr * cp * sy - sr * sp * cy,
      cr * cp * cy + sr * sp * sy};
}

RigidTransform applyOriginRotation(
    RigidTransform transform,
    const std::array<double, 4>& origin_rotation) {
  const auto rotated_translation = rotateVector(
      origin_rotation, {transform.x, transform.y, transform.z});
  const auto rotated_orientation = multiplyQuaternion(
      origin_rotation, {transform.qx, transform.qy, transform.qz, transform.qw});

  transform.x = rotated_translation[0];
  transform.y = rotated_translation[1];
  transform.z = rotated_translation[2];
  transform.qx = rotated_orientation[0];
  transform.qy = rotated_orientation[1];
  transform.qz = rotated_orientation[2];
  transform.qw = rotated_orientation[3];
  normalizeQuaternion(transform);
  return transform;
}

RigidTransform relativeTransform(const RigidTransform& parent, const RigidTransform& child) {
  const std::array<double, 4> parent_inverse = {-parent.qx, -parent.qy, -parent.qz, parent.qw};
  const std::array<double, 4> child_rotation = {child.qx, child.qy, child.qz, child.qw};
  const std::array<double, 3> translation_delta = {
      child.x - parent.x, child.y - parent.y, child.z - parent.z};
  const auto relative_translation = rotateVector(parent_inverse, translation_delta);
  const auto relative_rotation = multiplyQuaternion(parent_inverse, child_rotation);

  RigidTransform relative;
  relative.x = relative_translation[0];
  relative.y = relative_translation[1];
  relative.z = relative_translation[2];
  relative.qx = relative_rotation[0];
  relative.qy = relative_rotation[1];
  relative.qz = relative_rotation[2];
  relative.qw = relative_rotation[3];
  normalizeQuaternion(relative);
  return relative;
}

void fillTransform(
    geometry_msgs::msg::TransformStamped& msg,
    const RigidTransform& transform,
    const rclcpp::Time& stamp,
    const std::string& frame_id,
    const std::string& child_frame_id) {
  msg.header.stamp = stamp;
  msg.header.frame_id = frame_id;
  msg.child_frame_id = child_frame_id;
  msg.transform.translation.x = transform.x;
  msg.transform.translation.y = transform.y;
  msg.transform.translation.z = transform.z;
  msg.transform.rotation.x = transform.qx;
  msg.transform.rotation.y = transform.qy;
  msg.transform.rotation.z = transform.qz;
  msg.transform.rotation.w = transform.qw;
}

void callbackForwarder(void* context, PXREAClientCallbackType type, int status, void* user_data) {
  std::lock_guard<std::mutex> lock(g_callback_mutex);
  if (g_callback) {
    g_callback(context, type, status, user_data);
  }
}

}  // namespace

class XRStandardPublisher : public rclcpp::Node {
public:
  XRStandardPublisher() : Node("xr_standard_publisher") {
    prefix_ = trimSlashes(this->declare_parameter<std::string>("prefix", "pico"));
    use_sdk_timestamp_ = this->declare_parameter<bool>("use_sdk_timestamp", false);
    mirror_x_ = this->declare_parameter<bool>("mirror_x", false);
    mirror_y_ = this->declare_parameter<bool>("mirror_y", true);
    mirror_z_ = this->declare_parameter<bool>("mirror_z", false);
    const auto origin_roll = this->declare_parameter<double>("origin_roll", 0.0);
    const auto origin_pitch = this->declare_parameter<double>("origin_pitch", 0.0);
    const auto origin_yaw = this->declare_parameter<double>("origin_yaw", 0.0);
    origin_rotation_ = rpyToQuaternion(origin_roll, origin_pitch, origin_yaw);

    origin_frame_id_ = joinName(prefix_, "origin");
    headset_frame_id_ = joinName(prefix_, "headset");
    left_controller_frame_id_ = joinName(prefix_, "left_controller");
    right_controller_frame_id_ = joinName(prefix_, "right_controller");
    body_frame_prefix_ = joinName(prefix_, "body");

    const auto qos = rclcpp::SensorDataQoS();
    headset_transform_pub_ = this->create_publisher<geometry_msgs::msg::TransformStamped>(
        joinName(prefix_, "headset/transform"), qos);
    left_transform_pub_ = this->create_publisher<geometry_msgs::msg::TransformStamped>(
        joinName(prefix_, "left_controller/transform"), qos);
    right_transform_pub_ = this->create_publisher<geometry_msgs::msg::TransformStamped>(
        joinName(prefix_, "right_controller/transform"), qos);
    left_joy_pub_ = this->create_publisher<sensor_msgs::msg::Joy>(
        joinName(prefix_, "left_controller/buttons"), qos);
    right_joy_pub_ = this->create_publisher<sensor_msgs::msg::Joy>(
        joinName(prefix_, "right_controller/buttons"), qos);
    body_transforms_pub_ = this->create_publisher<tf2_msgs::msg::TFMessage>(
        joinName(prefix_, "body/transforms"), qos);
    tf_broadcaster_ = std::make_unique<tf2_ros::TransformBroadcaster>(*this);

    RCLCPP_INFO(
        this->get_logger(),
        "publishing XR standard topics with prefix '%s', mirror_xyz=[%s,%s,%s], "
        "origin_rpy=[%.3f,%.3f,%.3f] rad",
        prefix_.c_str(), mirror_x_ ? "true" : "false", mirror_y_ ? "true" : "false",
        mirror_z_ ? "true" : "false", origin_roll, origin_pitch, origin_yaw);
  }

  void onPXREAClientCallback(void* context, PXREAClientCallbackType type, int status, void* user_data) {
    (void)context;
    switch (type) {
      case PXREAServerConnect:
        RCLCPP_INFO(this->get_logger(), "server connect");
        break;
      case PXREAServerDisconnect:
        RCLCPP_INFO(this->get_logger(), "server disconnect");
        break;
      case PXREADeviceFind:
        RCLCPP_INFO(this->get_logger(), "device find: %s", static_cast<const char*>(user_data));
        break;
      case PXREADeviceMissing:
        RCLCPP_INFO(this->get_logger(), "device missing: %s", static_cast<const char*>(user_data));
        break;
      case PXREADeviceConnect:
        RCLCPP_INFO(
            this->get_logger(), "device connect: %s, status=%d",
            static_cast<const char*>(user_data), status);
        break;
      case PXREADeviceStateJson:
        publishStateJson(*static_cast<PXREADevStateJson*>(user_data));
        break;
      case PXREADeviceCustomMessage:
        RCLCPP_DEBUG(this->get_logger(), "device custom message");
        break;
      case PXREAFullMask:
        RCLCPP_DEBUG(this->get_logger(), "full mask");
        break;
    }
  }

private:
  RigidTransform transformPose(const std::array<double, 7>& pose) const {
    return applyOriginRotation(
        mirrorTransform(poseToTransform(pose), mirror_x_, mirror_y_, mirror_z_), origin_rotation_);
  }

  void fillTransform(
      geometry_msgs::msg::TransformStamped& msg,
      const std::array<double, 7>& pose,
      const rclcpp::Time& stamp,
      const std::string& frame_id,
      const std::string& child_frame_id) const {
    ::fillTransform(msg, transformPose(pose), stamp, frame_id, child_frame_id);
  }

  rclcpp::Time stampFromJson(const json& value, const json* body = nullptr) const {
    if (use_sdk_timestamp_) {
      int64_t timestamp_ns = 0;
      if (body != nullptr && body->contains("timeStampNs")) {
        timestamp_ns = (*body)["timeStampNs"].get<int64_t>();
      } else if (value.contains("timeStampNs")) {
        timestamp_ns = value["timeStampNs"].get<int64_t>();
      }

      if (timestamp_ns > 0) {
        return rclcpp::Time(timestamp_ns, RCL_SYSTEM_TIME);
      }
    }

    return this->now();
  }

  void publishStateJson(const PXREADevStateJson& dsj) {
    try {
      const auto value = parseValueJson(dsj.stateJson);
      const auto stamp = stampFromJson(value);

      publishHead(value, stamp);
      publishControllers(value, stamp);
      publishBody(value);
    } catch (const std::exception& e) {
      RCLCPP_WARN(this->get_logger(), "failed to parse XR state JSON: %s", e.what());
    }
  }

  void publishHead(const json& value, const rclcpp::Time& stamp) {
    if (!value.contains("Head")) {
      return;
    }

    std::array<double, 7> pose{};
    if (!parsePose(value["Head"], "pose", pose)) {
      RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 2000, "invalid Head.pose");
      return;
    }

    geometry_msgs::msg::TransformStamped msg;
    fillTransform(msg, pose, stamp, origin_frame_id_, headset_frame_id_);
    headset_transform_pub_->publish(msg);
    tf_broadcaster_->sendTransform(msg);
  }

  void publishControllers(const json& value, const rclcpp::Time& stamp) {
    if (!value.contains("Controller")) {
      return;
    }

    const auto& controller = value["Controller"];
    if (controller.contains("left")) {
      publishController(
          controller["left"], stamp, left_controller_frame_id_, left_transform_pub_, left_joy_pub_);
    }
    if (controller.contains("right")) {
      publishController(
          controller["right"], stamp, right_controller_frame_id_, right_transform_pub_, right_joy_pub_);
    }
  }

  void publishController(
      const json& controller,
      const rclcpp::Time& stamp,
      const std::string& child_frame_id,
      const rclcpp::Publisher<geometry_msgs::msg::TransformStamped>::SharedPtr& transform_pub,
      const rclcpp::Publisher<sensor_msgs::msg::Joy>::SharedPtr& joy_pub) {
    std::array<double, 7> pose{};
    if (parsePose(controller, "pose", pose)) {
      if (isIdentityPose(pose)) {
        RCLCPP_WARN_THROTTLE(
            this->get_logger(), *this->get_clock(), 2000,
            "skip identity controller pose for %s", child_frame_id.c_str());
      } else {
        geometry_msgs::msg::TransformStamped transform_msg;
        fillTransform(transform_msg, pose, stamp, origin_frame_id_, child_frame_id);
        transform_pub->publish(transform_msg);
        tf_broadcaster_->sendTransform(transform_msg);
      }
    } else {
      RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 2000, "invalid controller pose");
    }

    sensor_msgs::msg::Joy joy_msg;
    joy_msg.header.stamp = stamp;
    joy_msg.header.frame_id = child_frame_id;
    joy_msg.axes = {
        static_cast<float>(controller.value("axisX", 0.0)),
        static_cast<float>(controller.value("axisY", 0.0)),
        static_cast<float>(controller.value("grip", 0.0)),
        static_cast<float>(controller.value("trigger", 0.0))};
    joy_msg.buttons = {
        controller.value("axisClick", false) ? 1 : 0,
        controller.value("primaryButton", false) ? 1 : 0,
        controller.value("secondaryButton", false) ? 1 : 0,
        controller.value("menuButton", false) ? 1 : 0};
    joy_pub->publish(joy_msg);
  }

  void publishBody(const json& value) {
    if (!value.contains("Body")) {
      return;
    }

    const auto& body = value["Body"];
    if (!body.contains("joints") || !body["joints"].is_array()) {
      return;
    }

    const auto stamp = stampFromJson(value, &body);
    tf2_msgs::msg::TFMessage body_msg;
    const auto joint_count = std::min(body["joints"].size(), kBodyJointNames.size());
    body_msg.transforms.reserve(joint_count);

    std::array<RigidTransform, kBodyJointNames.size()> joint_transforms{};
    std::array<bool, kBodyJointNames.size()> joint_valid{};
    for (size_t i = 0; i < joint_count; ++i) {
      std::array<double, 7> pose{};
      const auto& joint = body["joints"][i];
      if (!parsePose(joint, "p", pose)) {
        continue;
      }

      joint_transforms[i] = transformPose(pose);
      joint_valid[i] = true;
    }

    if (!joint_valid[0]) {
      return;
    }

    geometry_msgs::msg::TransformStamped pelvis_transform_msg;
    ::fillTransform(
        pelvis_transform_msg, joint_transforms[0], stamp, origin_frame_id_,
        joinName(body_frame_prefix_, kBodyJointNames[0]));
    body_msg.transforms.push_back(pelvis_transform_msg);

    for (size_t i = 1; i < joint_count; ++i) {
      if (!joint_valid[i]) {
        continue;
      }

      const auto parent_index = kBodyJointParents[i];
      if (parent_index < 0 || !joint_valid[static_cast<size_t>(parent_index)]) {
        continue;
      }

      geometry_msgs::msg::TransformStamped transform_msg;
      ::fillTransform(
          transform_msg,
          relativeTransform(joint_transforms[static_cast<size_t>(parent_index)], joint_transforms[i]),
          stamp, joinName(body_frame_prefix_, kBodyJointNames[static_cast<size_t>(parent_index)]),
          joinName(body_frame_prefix_, kBodyJointNames[i]));
      body_msg.transforms.push_back(transform_msg);
    }

    if (!body_msg.transforms.empty()) {
      body_transforms_pub_->publish(body_msg);
      tf_broadcaster_->sendTransform(body_msg.transforms);
    }
  }

  std::string prefix_;
  bool use_sdk_timestamp_ = false;
  bool mirror_x_ = false;
  bool mirror_y_ = true;
  bool mirror_z_ = false;
  std::array<double, 4> origin_rotation_ = {0.0, 0.0, 0.0, 1.0};
  std::string origin_frame_id_;
  std::string headset_frame_id_;
  std::string left_controller_frame_id_;
  std::string right_controller_frame_id_;
  std::string body_frame_prefix_;

  rclcpp::Publisher<geometry_msgs::msg::TransformStamped>::SharedPtr headset_transform_pub_;
  rclcpp::Publisher<geometry_msgs::msg::TransformStamped>::SharedPtr left_transform_pub_;
  rclcpp::Publisher<geometry_msgs::msg::TransformStamped>::SharedPtr right_transform_pub_;
  rclcpp::Publisher<sensor_msgs::msg::Joy>::SharedPtr left_joy_pub_;
  rclcpp::Publisher<sensor_msgs::msg::Joy>::SharedPtr right_joy_pub_;
  rclcpp::Publisher<tf2_msgs::msg::TFMessage>::SharedPtr body_transforms_pub_;
  std::unique_ptr<tf2_ros::TransformBroadcaster> tf_broadcaster_;
};

int main(int argc, char* argv[]) {
  rclcpp::init(argc, argv);

  auto node = std::make_shared<XRStandardPublisher>();
  g_callback = [&node](void* context, PXREAClientCallbackType type, int status, void* user_data) {
    node->onPXREAClientCallback(context, type, status, user_data);
  };

  if (PXREAInit(nullptr, callbackForwarder, PXREAFullMask) != 0) {
    RCLCPP_ERROR(node->get_logger(), "PXREAInit failed");
    rclcpp::shutdown();
    return 1;
  }

  rclcpp::spin(node);

  {
    std::lock_guard<std::mutex> lock(g_callback_mutex);
    g_callback = nullptr;
  }
  PXREADeinit();

  rclcpp::shutdown();
  return 0;
}
