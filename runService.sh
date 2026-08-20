#!/usr/bin/env bash

set -u

DEB_PACKAGE="roboticsservice"
SERVICE_DIR="/opt/apps/roboticsservice"
SERVICE_SCRIPT="${SERVICE_DIR}/runService.sh"
PROCESS_NAME="RoboticsServiceProcess"
PROCESS_PATTERN="(^|[[:space:]/])\\.?/?${PROCESS_NAME}([[:space:]]|$)"

get_service_pids() {
  pgrep -f "${PROCESS_PATTERN}" || true
}

is_deb_installed() {
  dpkg-query -W -f='${Status}' "${DEB_PACKAGE}" 2>/dev/null | grep -q "install ok installed"
}

if ! is_deb_installed; then
  echo "deb package '${DEB_PACKAGE}' is not installed."
  exit 1
fi

if [ ! -x "${SERVICE_SCRIPT}" ]; then
  echo "service script '${SERVICE_SCRIPT}' does not exist or is not executable."
  exit 1
fi

pids="$(get_service_pids)"
if [ -n "${pids}" ]; then
  echo "${PROCESS_NAME} already exists, PID: ${pids}. This time will not call ${SERVICE_SCRIPT}."
  exit 0
fi

"${SERVICE_SCRIPT}" >/dev/null 2>&1
sleep 1

pids="$(get_service_pids)"
if [ -n "${pids}" ]; then
  echo "${PROCESS_NAME} started successfully, PID: ${pids}."
  exit 0
fi

echo "failed to start ${PROCESS_NAME}."
exit 1
