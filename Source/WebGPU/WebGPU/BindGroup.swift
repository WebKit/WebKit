// Copyright (C) 2026 Apple Inc. All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
// PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
// BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

internal import Foundation
internal import WebGPU_Internal.BindableResource

private let usageInput = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.Input.rawValue)
private let usageConstant = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.Constant.rawValue)
private let usageStorage = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.Storage.rawValue)
private let usageStorageRead = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.StorageRead.rawValue)
private let usageAttachment = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.Attachment.rawValue)
private let usageAttachmentRead = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.AttachmentRead.rawValue)
private let usageConstantTexture = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.ConstantTexture.rawValue)
private let usageStorageTextureWriteOnly = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.StorageTextureWriteOnly.rawValue)
private let usageStorageTextureRead = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.StorageTextureRead.rawValue)
private let usageStorageTextureReadWrite = UInt32(bitPattern: WebGPU.Metal.BindGroupEntryUsage.StorageTextureReadWrite.rawValue)

@_expose(Cxx)
func bindGroupUsageName(_ usageRaw: UInt32) -> NSString {
    var result = ""
    if (usageRaw & usageInput) != 0 { result += "Input " }
    if (usageRaw & usageConstant) != 0 { result += "Constant " }
    if (usageRaw & usageStorage) != 0 { result += "Storage " }
    if (usageRaw & usageStorageRead) != 0 { result += "StorageRead " }
    if (usageRaw & usageAttachment) != 0 { result += "Attachment " }
    if (usageRaw & usageAttachmentRead) != 0 { result += "AttachmentRead " }
    if (usageRaw & usageConstantTexture) != 0 { result += "ConstantTexture " }
    if (usageRaw & usageStorageTextureWriteOnly) != 0 { result += "StorageTextureWriteOnly " }
    if (usageRaw & usageStorageTextureRead) != 0 { result += "StorageTextureRead " }
    if (usageRaw & usageStorageTextureReadWrite) != 0 { result += "StorageTextureReadWrite " }
    return result as NSString
}
