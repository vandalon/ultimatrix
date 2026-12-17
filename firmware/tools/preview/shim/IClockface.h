#pragma once
#include "ClockTime.h"
class IClockface { public: virtual ~IClockface() {} virtual void setup(ClockTime *) {} virtual void update() {} virtual int ditherPolicy() const { return 1; } };
