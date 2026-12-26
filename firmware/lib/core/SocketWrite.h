// Project-authored portions: SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright 2026 Joris Vandalon (https://github.com/vandalon/clockwizer)
// See LICENSE_SCOPE.md; upstream and third-party portions retain their licences.
#pragma once
#include <errno.h>
#include <lwip/sockets.h>

// Keep the cursor on backpressure. A negative result means the connection cannot be used.
inline int trySocketWrite(int fd, const void *data, size_t size) {
  if (fd < 0) return -1;
  const int written = ::send(fd, data, size, MSG_DONTWAIT);
  return written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : written;
}
