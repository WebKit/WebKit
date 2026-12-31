/*
 * Copyright (C) 2023 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
 * PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "WPEDRM.h"
#include "WPEDRMCursor.h"
#include "WPEDRMDevice.h"
#include "WPEDRMSeat.h"
#include "WPEDisplayDRM.h"
#include "WPEScreen.h"
#include "WPEViewDRM.h"

const WPE::DRM::Connector& wpeDisplayDRMGetConnector(WPEDisplayDRM*);
WPEDRMDevice* wpeDisplayDRMGetDisplayDevice(WPEDisplayDRM*);
WPEScreen* wpeDisplayDRMGetScreen(WPEDisplayDRM*);
const WPE::DRM::Plane& wpeDisplayDRMGetPrimaryPlane(WPEDisplayDRM*);
WPE::DRM::Cursor* wpeDisplayDRMGetCursor(WPEDisplayDRM*);
const WPE::DRM::Seat& wpeDisplayDRMGetSeat(WPEDisplayDRM*);
bool wpeDisplayDRMIsPageFlipPending(WPEDisplayDRM*);
void wpeDisplayDRMDidRequestPageFlip(WPEDisplayDRM*, WPEViewDRM*);
