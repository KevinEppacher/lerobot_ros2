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

#include <gtest/gtest.h>

#include "hiwonder_servo_driver/motor.hpp"

TEST(MotorTest, DecodeVelocityZero)
{
  EXPECT_EQ(
    hiwonder::Motor::decodeVelocity(0x0000),
    0);
}

TEST(MotorTest, DecodeVelocityPositive)
{
  EXPECT_EQ(
    hiwonder::Motor::decodeVelocity(0x0064),
    100);
}

TEST(MotorTest, DecodeVelocityNegative)
{
  EXPECT_EQ(
    hiwonder::Motor::decodeVelocity(0x8064),
    -100);
}

TEST(MotorTest, DecodeLoadZero)
{
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0000), 0);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0400), 0);
}

TEST(MotorTest, DecodeLoadPositiveAndNegative)
{
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0064), 100);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0464), -100);
}

TEST(MotorTest, DecodeLoadMagnitudeBoundaries)
{
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0001), 1);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x0401), -1);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x03FF), 1023);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0x07FF), -1023);
}

TEST(MotorTest, DecodeLoadIgnoresUnusedBits)
{
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0xF864), 100);
  EXPECT_EQ(hiwonder::Motor::decodeLoad(0xFC64), -100);
}
