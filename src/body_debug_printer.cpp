#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <functional>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "PXREARobotSDK.h"

using json = nlohmann::json;

namespace {

constexpr std::array<const char*, 24> kBodyJointNames = {
    "Pelvis", "Left_Hip", "Right_Hip", "Spine1", "Left_Knee", "Right_Knee",
    "Spine2", "Left_Ankle", "Right_Ankle", "Spine3", "Left_Foot", "Right_Foot",
    "Neck", "Left_Collar", "Right_Collar", "Head", "Left_Shoulder", "Right_Shoulder",
    "Left_Elbow", "Right_Elbow", "Left_Wrist", "Right_Wrist", "Left_Hand", "Right_Hand"};

std::function<void(void*, PXREAClientCallbackType, int, void*)> g_callback;
std::mutex g_callback_mutex;
std::atomic_bool g_running{true};

void handleSignal(int) {
  g_running = false;
}

std::vector<double> stringToDoubleVector(const std::string& input) {
  std::vector<double> result;
  std::stringstream ss(input);
  std::string token;

  while (std::getline(ss, token, ',')) {
    try {
      result.push_back(std::stod(token));
    } catch (const std::exception& e) {
      std::cerr << "parse number failed: " << token << " -> " << e.what() << std::endl;
    }
  }

  return result;
}

std::string vectorToString(const std::vector<double>& values) {
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(6) << "[";
  for (size_t i = 0; i < values.size(); ++i) {
    if (i != 0) {
      oss << ", ";
    }
    oss << values[i];
  }
  oss << "]";
  return oss.str();
}

json parseValueJson(const char* state_json) {
  auto root = json::parse(state_json);
  if (root.contains("value") && root["value"].is_string()) {
    return json::parse(root["value"].get<std::string>());
  }
  return root;
}

void printPoseField(const char* label, const json& object, const char* key) {
  if (!object.contains(key) || !object[key].is_string()) {
    std::cout << label << ": <missing>" << std::endl;
    return;
  }

  const auto values = stringToDoubleVector(object[key].get<std::string>());
  std::cout << label << ": " << vectorToString(values) << std::endl;
}

void printController(const char* side, const json& controller) {
  std::cout << side << " controller:" << std::endl;
  printPoseField("  pose", controller, "pose");
  std::cout << "  axis: [" << controller.value("axisX", 0.0) << ", "
            << controller.value("axisY", 0.0) << "]" << std::endl;
  std::cout << "  trigger: " << controller.value("trigger", 0.0)
            << ", grip: " << controller.value("grip", 0.0) << std::endl;
  std::cout << "  buttons: axisClick=" << controller.value("axisClick", false)
            << ", primary=" << controller.value("primaryButton", false)
            << ", secondary=" << controller.value("secondaryButton", false)
            << ", menu=" << controller.value("menuButton", false) << std::endl;
}

void printBody(const json& body) {
  const auto body_timestamp = body.value("timeStampNs", int64_t{0});
  const auto has_joints = body.contains("joints") && body["joints"].is_array();
  const auto joint_count = has_joints ? body["joints"].size() : 0;

  std::cout << "body_tracking.active: " << std::boolalpha << has_joints << std::endl;
  std::cout << "body_tracking.timestamp_ns: " << body_timestamp << std::endl;
  std::cout << "body_tracking.joint_count: " << joint_count << std::endl;

  if (!has_joints) {
    return;
  }

  for (size_t i = 0; i < body["joints"].size(); ++i) {
    const auto& joint = body["joints"][i];
    const auto name = i < kBodyJointNames.size() ? kBodyJointNames[i] : "Unknown";

    std::cout << "  [" << std::setw(2) << i << " " << name << "]" << std::endl;
    printPoseField("    p", joint, "p");

    if (joint.contains("va") && joint["va"].is_string()) {
      const auto velocity = stringToDoubleVector(joint["va"].get<std::string>());
      std::cout << "    va: " << vectorToString(velocity) << std::endl;
    }

    if (joint.contains("wva") && joint["wva"].is_string()) {
      const auto acceleration = stringToDoubleVector(joint["wva"].get<std::string>());
      std::cout << "    wva: " << vectorToString(acceleration) << std::endl;
    }

    if (joint.contains("t")) {
      std::cout << "    t: " << joint["t"] << std::endl;
    }
  }
}

void onPXREAClientCallback(void* context, PXREAClientCallbackType type, int status, void* user_data) {
  (void)context;

  switch (type) {
    case PXREAServerConnect:
      std::cout << "server connect" << std::endl;
      break;
    case PXREAServerDisconnect:
      std::cout << "server disconnect" << std::endl;
      break;
    case PXREADeviceFind:
      std::cout << "device find: " << static_cast<const char*>(user_data) << std::endl;
      break;
    case PXREADeviceMissing:
      std::cout << "device missing: " << static_cast<const char*>(user_data) << std::endl;
      break;
    case PXREADeviceConnect:
      std::cout << "device connect: " << static_cast<const char*>(user_data)
                << ", status=" << status << std::endl;
      break;
    case PXREADeviceStateJson: {
      static auto last_print = std::chrono::steady_clock::time_point{};
      const auto now = std::chrono::steady_clock::now();
      if (now - last_print < std::chrono::milliseconds(100)) {
        break;
      }
      last_print = now;

      const auto& dsj = *static_cast<PXREADevStateJson*>(user_data);
      try {
        const auto value = parseValueJson(dsj.stateJson);

        std::cout << "\n========== XR frame ==========" << std::endl;
        std::cout << "dev_id: " << dsj.devID << std::endl;
        std::cout << "timestamp_ns: " << value.value("timeStampNs", int64_t{0}) << std::endl;
        std::cout << "input: " << value.value("Input", 0) << std::endl;
        std::cout << "keys:";
        for (const auto& item : value.items()) {
          std::cout << " " << item.key();
        }
        std::cout << std::endl;

        if (value.contains("Head")) {
          printPoseField("head.pose", value["Head"], "pose");
          std::cout << "head.status: " << value["Head"].value("status", -1) << std::endl;
        }

        if (value.contains("Controller")) {
          const auto& controller = value["Controller"];
          if (controller.contains("left")) {
            printController("left", controller["left"]);
          }
          if (controller.contains("right")) {
            printController("right", controller["right"]);
          }
        }

        if (value.contains("Body")) {
          printBody(value["Body"]);
        } else {
          std::cout << "body_tracking.active: false" << std::endl;
        }
      } catch (const std::exception& e) {
        std::cerr << "Parse failed: " << e.what() << std::endl;
        std::cerr << "Raw stateJson: " << dsj.stateJson << std::endl;
      }
      break;
    }
    case PXREADeviceCustomMessage:
      std::cout << "device custom message" << std::endl;
      break;
    case PXREAFullMask:
      std::cout << "full mask" << std::endl;
      break;
  }
}

void callbackForwarder(void* context, PXREAClientCallbackType type, int status, void* user_data) {
  std::lock_guard<std::mutex> lock(g_callback_mutex);
  if (g_callback) {
    g_callback(context, type, status, user_data);
  }
}

}  // namespace

int main() {
  std::signal(SIGINT, handleSignal);
  std::signal(SIGTERM, handleSignal);

  g_callback = onPXREAClientCallback;

  if (PXREAInit(nullptr, callbackForwarder, PXREAFullMask) != 0) {
    std::cerr << "PXREAInit failed" << std::endl;
    return 1;
  }

  std::cout << "body_debug_printer started. Press Ctrl-C to stop." << std::endl;
  while (g_running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }

  PXREADeinit();
  std::cout << "body_debug_printer stopped." << std::endl;
  return 0;
}
