#include <algorithm>
#include <array>
#include <cctype>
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

using json = nlohmann::json;

namespace {

constexpr std::array<const char*, 24> kBodyJointNames = {
    "pelvis", "left_hip", "right_hip", "spine1", "left_knee", "right_knee",
    "spine2", "left_ankle", "right_ankle", "spine3", "left_foot", "right_foot",
    "neck", "left_collar", "right_collar", "head", "left_shoulder", "right_shoulder",
    "left_elbow", "right_elbow", "left_wrist", "right_wrist", "left_hand", "right_hand"};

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

void fillTransform(
    geometry_msgs::msg::TransformStamped& msg,
    const std::array<double, 7>& pose,
    const rclcpp::Time& stamp,
    const std::string& frame_id,
    const std::string& child_frame_id) {
  msg.header.stamp = stamp;
  msg.header.frame_id = frame_id;
  msg.child_frame_id = child_frame_id;
  msg.transform.translation.x = pose[0];
  msg.transform.translation.y = pose[1];
  msg.transform.translation.z = pose[2];
  msg.transform.rotation.x = pose[3];
  msg.transform.rotation.y = pose[4];
  msg.transform.rotation.z = pose[5];
  msg.transform.rotation.w = pose[6];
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

    RCLCPP_INFO(this->get_logger(), "publishing XR standard topics with prefix '%s'", prefix_.c_str());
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
      geometry_msgs::msg::TransformStamped transform_msg;
      fillTransform(transform_msg, pose, stamp, origin_frame_id_, child_frame_id);
      transform_pub->publish(transform_msg);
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

    for (size_t i = 0; i < joint_count; ++i) {
      std::array<double, 7> pose{};
      const auto& joint = body["joints"][i];
      if (!parsePose(joint, "p", pose)) {
        continue;
      }

      geometry_msgs::msg::TransformStamped transform_msg;
      fillTransform(
          transform_msg, pose, stamp, origin_frame_id_,
          joinName(body_frame_prefix_, kBodyJointNames[i]));
      body_msg.transforms.push_back(transform_msg);
    }

    if (!body_msg.transforms.empty()) {
      body_transforms_pub_->publish(body_msg);
    }
  }

  std::string prefix_;
  bool use_sdk_timestamp_ = false;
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
