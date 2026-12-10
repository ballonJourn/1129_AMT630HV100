
#ifndef TEST_D211ADASWEB_CHECK_H_
#define TEST_D211ADASWEB_CHECK_H_

#ifdef __clang__
#pragma clang diagnostic push
// FIXME: check uses GCC specific variadic macros that are non-standard
#pragma clang diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#endif

#if defined(__MINGW__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
/* Disable warnings for defining _CRT_SECURE_NO_* (here) and
 * _CHECK_CHECK_STDINT_H (in check.h)
 */
/* Disable until Warning returns to Travis CI or AppVeyor
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#pragma GCC diagnostic ignored "-Wno-variadic-macros"
#pragma GCC diagnostic ignored "-Wreserved-id-macro"
*/
#endif

#ifdef _MSC_VER
#undef pid_t
#define pid_t int
/* Unreferenced formal parameter. START_TEST has _i */
#pragma warning(disable : 4100)
/* conditional expression is constant . asserts use while(0) */
#pragma warning(disable : 4127)
#endif
#include <stdint.h>

/* All unit tests use the "check" unit test framework. */
#include "check.h"

#if (CHECK_MINOR_VERSION < 11)
#ifndef LOCAL_TEST
#error "D211adasWeb unit tests require at least check 0.11.0"
#endif
#endif

#ifdef __clang__
#pragma clang diagnostic pop
#endif

#if !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif
#if !defined(_CRT_SECURE_NO_DEPRECATE)
#define _CRT_SECURE_NO_DEPRECATE
#endif

#if defined(__MINGW__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#ifdef __clang__
/* When using -Weverything, clang does not accept it's own headers
 * in a release build configuration. Disable what is too much in
 * -Weverything. */
#pragma clang diagnostic ignored "-Wdisabled-macro-expansion"
#endif

/* A minimal timeout used for all tests with the "check" framework. */
#define d211adasweb_min_test_timeout (60)

/* A minimal timeout for all tests starting a server. */
#define d211adasweb_min_server_test_timeout (90)

/* A default timeout for all tests running multiple requests to a server. */
#define d211adasweb_mid_server_test_timeout (240)

#endif /* TEST_D211ADASWEB_CHECK_H_ */
