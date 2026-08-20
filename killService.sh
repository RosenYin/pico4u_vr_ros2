#!/usr/bin/env bash

set -u

DEB_PACKAGE="roboticsservice"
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

pids="$(get_service_pids)"
if [ -z "${pids}" ]; then
  echo "${PROCESS_NAME} is not running."
  exit 0
fi

kill ${pids}
sleep 1

remaining_pids="$(get_service_pids)"
if [ -z "${remaining_pids}" ]; then
  echo "${PROCESS_NAME} stopped successfully, PID: ${pids}."
  exit 0
fi

echo "failed to stop ${PROCESS_NAME}, still running PID: ${remaining_pids}."
exit 1
