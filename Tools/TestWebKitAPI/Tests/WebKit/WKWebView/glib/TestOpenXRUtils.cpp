/*
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "TestMain.h"
#include <WebKit/UIProcess/XR/openxr/OpenXRUtils.h>
#include <cmath>

static constexpr double epsilon = 1e-6;
static constexpr float halfSqrt2 = 0.70710678f; // std::sqrt(0.5f)

static XrPosef identityPose() { return { { 0, 0, 0, 1 }, { 0, 0, 0 } }; }

// Rotations of 90 degrees around the Y and X axes.
static XrQuaternionf yaw90() { return { 0, halfSqrt2, 0, halfSqrt2 }; }
static XrQuaternionf pitch90() { return { halfSqrt2, 0, 0, halfSqrt2 }; }

static void assertPoseNear(const XrPosef& actual, const XrPosef& expected)
{
    g_assert_cmpfloat_with_epsilon(actual.position.x, expected.position.x, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.position.y, expected.position.y, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.position.z, expected.position.z, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.orientation.x, expected.orientation.x, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.orientation.y, expected.orientation.y, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.orientation.z, expected.orientation.z, epsilon);
    g_assert_cmpfloat_with_epsilon(actual.orientation.w, expected.orientation.w, epsilon);
}

static void testPosefMultiplyIdentityParentReturnsChild(Test*, gconstpointer)
{
    XrPosef child = { yaw90(), { 1, 2, 3 } };
    assertPoseNear(WebKit::XrPosefMultiply(identityPose(), child), child);
}

static void testPosefMultiplyIdentityChildReturnsParent(Test*, gconstpointer)
{
    XrPosef parent = { yaw90(), { 1, 2, 3 } };
    assertPoseNear(WebKit::XrPosefMultiply(parent, identityPose()), parent);
}

static void testPosefMultiplyTranslationOnly(Test*, gconstpointer)
{
    XrPosef parent = { { 0, 0, 0, 1 }, { 1, 2, 3 } };
    XrPosef child = { { 0, 0, 0, 1 }, { 0.5f, -1, 4 } };
    assertPoseNear(WebKit::XrPosefMultiply(parent, child), { { 0, 0, 0, 1 }, { 1.5f, 1, 7 } });
}

static void testPosefMultiplyRotatesChildPositionByParentOrientation(Test*, gconstpointer)
{
    // A child one meter in front of the parent (-Z) ends up one meter to its left (-X) after a 90 degrees yaw (counter-clockwise around +Y).
    XrPosef parent = { yaw90(), { 1, 2, 3 } };
    XrPosef child = { { 0, 0, 0, 1 }, { 0, 0, -1 } };
    assertPoseNear(WebKit::XrPosefMultiply(parent, child), { yaw90(), { 0, 2, 3 } });
}

static void testPosefMultiplyComposesOrientationsInOrder(Test*, gconstpointer)
{
    // yaw * pitch is not the same as pitch * yaw, so this also checks the order of the operands.
    XrPosef yaw = { yaw90(), { 0, 0, 0 } };
    XrPosef pitch = { pitch90(), { 0, 0, 0 } };
    assertPoseNear(WebKit::XrPosefMultiply(yaw, pitch), { { 0.5f, 0.5f, -0.5f, 0.5f }, { 0, 0, 0 } });
    assertPoseNear(WebKit::XrPosefMultiply(pitch, yaw), { { 0.5f, 0.5f, 0.5f, 0.5f }, { 0, 0, 0 } });
}

static void testPosefMultiplyKeepsOrientationNormalized(Test*, gconstpointer)
{
    XrPosef parent = { yaw90(), { 1, 2, 3 } };
    XrPosef child = { pitch90(), { -1, 0.25f, 2 } };
    auto result = WebKit::XrPosefMultiply(parent, child);
    auto& q = result.orientation;
    g_assert_cmpfloat_with_epsilon(std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w), 1.0, epsilon);
}

void beforeAll()
{
    Test::add("OpenXRUtils", "posef-multiply-identity-parent", testPosefMultiplyIdentityParentReturnsChild);
    Test::add("OpenXRUtils", "posef-multiply-identity-child", testPosefMultiplyIdentityChildReturnsParent);
    Test::add("OpenXRUtils", "posef-multiply-translation-only", testPosefMultiplyTranslationOnly);
    Test::add("OpenXRUtils", "posef-multiply-rotates-child-position", testPosefMultiplyRotatesChildPositionByParentOrientation);
    Test::add("OpenXRUtils", "posef-multiply-orientation-order", testPosefMultiplyComposesOrientationsInOrder);
    Test::add("OpenXRUtils", "posef-multiply-orientation-normalized", testPosefMultiplyKeepsOrientationNormalized);
}

void afterAll()
{
}
