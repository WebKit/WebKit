#ifndef _DEMEMORY_H
#define _DEMEMORY_H
/*-------------------------------------------------------------------------
 * drawElements Base Portability Library
 * -------------------------------------
 *
 * Copyright 2014 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 *//*!
 * \file
 * \brief Memory management.
 *//*--------------------------------------------------------------------*/

#include "deDefs.h"

#include <string.h>

DE_BEGIN_EXTERN_C

#define DE_NEW(TYPE) ((TYPE *)deMalloc(sizeof(TYPE)))
#define DE_DELETE(TYPE, PTR) deFree(PTR)

void *deMalloc(size_t numBytes);
void *deCalloc(size_t numBytes);
void *deRealloc(void *ptr, size_t numBytes);
void deFree(void *ptr);

void *deAlignedMalloc(size_t numBytes, size_t alignBytes);
void *deAlignedRealloc(void *ptr, size_t numBytes, size_t alignBytes);
void deAlignedFree(void *ptr);

char *deStrdup(const char *str);

void deMemory_selfTest(void);

DE_END_EXTERN_C

#endif /* _DEMEMORY_H */
