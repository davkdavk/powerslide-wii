// Strings of odd characters, which libc++ no longer makes by itself.
#pragma once
#ifdef __cplusplus
#include <string>
#include <string.h>
#if defined(_LIBCPP_VERSION)
#define ODD_TRAITS(T) namespace std { template <> struct char_traits<T> { \
    typedef T char_type; typedef unsigned int int_type; typedef streamoff off_type; typedef streampos pos_type; typedef mbstate_t state_type; \
    static void assign(T& a, const T& b) { a = b; } static bool eq(T a, T b) { return a == b; } static bool lt(T a, T b) { return a < b; } \
    static int compare(const T* a, const T* b, size_t n) { for(; n; --n, ++a, ++b) { if(*a < *b) return -1; if(*b < *a) return 1; } return 0; } \
    static size_t length(const T* s) { size_t n = 0; while(s[n] != static_cast<T>(0)) ++n; return n; } \
    static const T* find(const T* s, size_t n, const T& a) { for(; n; --n, ++s) if(*s == a) return s; return 0; } \
    static T* move(T* a, const T* b, size_t n) { return static_cast<T*>(memmove(a, b, n * sizeof(T))); } \
    static T* copy(T* a, const T* b, size_t n) { return static_cast<T*>(memmove(a, b, n * sizeof(T))); } \
    static T* assign(T* s, size_t n, T a) { for(size_t i = 0; i < n; ++i) s[i] = a; return s; } \
    static int_type not_eof(int_type c) { return c == eof() ? 0 : c; } static T to_char_type(int_type c) { return static_cast<T>(c); } \
    static int_type to_int_type(T c) { return int_type(c); } static bool eq_int_type(int_type a, int_type b) { return a == b; } \
    static int_type eof() { return int_type(~0u); } }; }
ODD_TRAITS(unsigned char)
ODD_TRAITS(unsigned short)
ODD_TRAITS(unsigned int)
#endif
#endif
