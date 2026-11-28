/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#ifndef MANGROVE_WCHAR_TYPE
#define MANGROVE_WCHAR_TYPE __WCHAR_TYPE__
#define MANGROVE_WCHAR_TYPE_NATIVE 1
#else
#define MANGROVE_WCHAR_TYPE_OVERRIDE 1
#endif
typedef MANGROVE_WCHAR_TYPE wchar_t;
typedef struct { long long __ll; long double __ld; } max_align_t;

#ifndef NULL
#define NULL ((void *)0)
#endif

#define offsetof(type, member) __builtin_offsetof(type, member)
