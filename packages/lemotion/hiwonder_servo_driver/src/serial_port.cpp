// Copyright 2026 Kevin Eppacher
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "hiwonder_servo_driver/serial_port.hpp"

#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <string_view>
#include <utility>

#include "hiwonder_servo_driver/error.hpp"

namespace hiwonder
{

namespace
{

/**
 * @brief Throws a classified transport error using the saved OS error number.
 *
 * @param code Native error classification.
 * @param operation Description of the failed operation.
 * @param error Saved `errno` value from the failed system call.
 * @throws SerialError Always, with the operation and OS error text.
 */
[[noreturn]] void throwSerialError(ErrorCode code, std::string_view operation, int error)
{
  throw SerialError(code, std::string(operation) + ": " + std::strerror(error));
}

speed_t toTermiosBaudRate(uint32_t baud_rate)
{
  switch (baud_rate) {
    case 9600:
      return B9600;
    case 19200:
      return B19200;
    case 38400:
      return B38400;
    case 57600:
      return B57600;
    case 115200:
      return B115200;
    case 1000000:
      return B1000000;
    default:
      throw SerialError(
        ErrorCode::PORT_CONFIGURATION_FAILED,
        "Unsupported baud rate: " + std::to_string(baud_rate));
  }
}
}  // namespace

SerialPort::SerialPort(std::string device, uint32_t baud_rate)
: device_(std::move(device)),
  baud_rate_(baud_rate)
{
}

SerialPort::~SerialPort()
{
  close();
}

void SerialPort::open()
{
  if (isOpen()) {
    return;
  }

  fd_ = ::open(device_.c_str(), O_RDWR | O_NOCTTY | O_CLOEXEC);
  if (fd_ < 0) {
    const int error = errno;
    throwSerialError(ErrorCode::PORT_OPEN_FAILED, "Failed to open " + device_, error);
  }

  try {
    configure();
  } catch (...) {
    close();
    throw;
  }
}

void SerialPort::configure()
{
  termios tty{};
  if (tcgetattr(fd_, &tty) != 0) {
    throwSerialError(ErrorCode::PORT_CONFIGURATION_FAILED, "tcgetattr failed", errno);
  }

  cfmakeraw(&tty);
  const speed_t speed = toTermiosBaudRate(baud_rate_);
  if (cfsetispeed(&tty, speed) != 0 || cfsetospeed(&tty, speed) != 0) {
    throwSerialError(ErrorCode::PORT_CONFIGURATION_FAILED, "Failed to set serial baud rate", errno);
  }

  tty.c_cflag |= CLOCAL | CREAD;
  tty.c_cflag &= ~CSTOPB;
  tty.c_cflag &= ~CRTSCTS;
  tty.c_cflag &= ~PARENB;
  tty.c_cflag &= ~CSIZE;
  tty.c_cflag |= CS8;
  tty.c_cc[VMIN] = 0;
  tty.c_cc[VTIME] = 0;

  if (tcsetattr(fd_, TCSANOW, &tty) != 0) {
    throwSerialError(ErrorCode::PORT_CONFIGURATION_FAILED, "tcsetattr failed", errno);
  }
  if (tcflush(fd_, TCIOFLUSH) != 0) {
    throwSerialError(ErrorCode::PORT_CONFIGURATION_FAILED, "Failed to flush serial buffers", errno);
  }
}

void SerialPort::close()
{
  if (!isOpen()) {
    return;
  }

  ::close(fd_);
  fd_ = -1;
}

bool SerialPort::isOpen() const noexcept
{
  return fd_ >= 0;
}

void SerialPort::flushInput()
{
  if (!isOpen()) {
    throw SerialError(ErrorCode::SERIAL_IO_ERROR, "Serial port is not open");
  }

  if (tcflush(fd_, TCIFLUSH) != 0) {
    throwSerialError(ErrorCode::SERIAL_IO_ERROR, "Failed to flush serial input", errno);
  }
}

void SerialPort::write(const uint8_t * data, std::size_t size)
{
  if (!isOpen()) {
    throw SerialError(ErrorCode::SERIAL_IO_ERROR, "Serial port is not open");
  }

  std::size_t written = 0;

  while (written < size) {
    const ssize_t result = ::write(
            fd_,
            data + written,
            size - written);

    if (result < 0) {
      if (errno == EINTR) {
        continue;
      }

      throwSerialError(ErrorCode::SERIAL_IO_ERROR, "Serial write failed", errno);
    }

    written += static_cast<std::size_t>(result);
  }

  if (tcdrain(fd_) != 0) {
    throwSerialError(ErrorCode::SERIAL_IO_ERROR, "tcdrain failed", errno);
  }
}

std::size_t SerialPort::read(
  uint8_t * data,
  std::size_t size,
  uint32_t timeout_ms)
{
  if (!isOpen()) {
    throw SerialError(ErrorCode::SERIAL_IO_ERROR, "Serial port is not open");
  }

  pollfd descriptor{};
  descriptor.fd = fd_;
  descriptor.events = POLLIN;

  const int result = ::poll(
        &descriptor,
        1,
        static_cast<int>(timeout_ms));

  if (result < 0) {
    if (errno == EINTR) {
      return 0;
    }

    throwSerialError(ErrorCode::SERIAL_IO_ERROR, "Serial poll failed", errno);
  }

  if (result == 0) {
    return 0;
  }

  if ((descriptor.revents & POLLHUP) != 0) {
    throw SerialError(ErrorCode::SERIAL_DISCONNECTED, "Serial device disconnected.");
  }
  if ((descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
    throw SerialError(
      ErrorCode::SERIAL_IO_ERROR, "Serial poll reported an error or invalid descriptor.");
  }

  const ssize_t bytes_read = ::read(fd_, data, size);

  if (bytes_read < 0) {
    if (errno == EINTR || errno == EAGAIN) {
      return 0;
    }

    throwSerialError(ErrorCode::SERIAL_IO_ERROR, "Serial read failed", errno);
  }

  return static_cast<std::size_t>(bytes_read);
}

}  // namespace hiwonder
