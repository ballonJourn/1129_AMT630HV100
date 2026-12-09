cmake_minimum_required(VERSION 3.10)
cmake_policy(VERSION 3.10)

# Set up the project
project (d211adasweb VERSION 1.16.0)

# Detect the platform reliably
if(ZEPHYR_BASE)
    if (NOT CONFIG_D211ADASWEB)
      return()
    endif()
    SET(ZEPHYR YES)
elseif(NOT MACOSX AND ${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
    SET(DARWIN YES)
elseif(NOT BSD AND ${CMAKE_SYSTEM_NAME} MATCHES "FreeBSD")
    SET(FREEBSD YES)
elseif(NOT LINUX AND ${CMAKE_SYSTEM_NAME} MATCHES "Linux")
    SET(LINUX YES)
endif()

# Do not allow in source builds
set(CMAKE_DISABLE_SOURCE_CHANGES ON)
set(CMAKE_DISABLE_IN_SOURCE_BUILD ON)

# Make sure we can import out CMake functions
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# Load in the needed CMake modules
include(CheckIncludeFiles)
include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(AddCCompilerFlag)
include(AddCXXCompilerFlag)
include(DetermineTargetArchitecture)
include(CMakeDependentOption)

set(D211ADASWEB_VERSION "1.16.0" CACHE STRING "The version of the d211adasweb library")
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" D211ADASWEB_VERSION_MATCH "${D211ADASWEB_VERSION}")
if ("${D211ADASWEB_VERSION_MATCH}" STREQUAL "")
  message(FATAL_ERROR "Must specify a semantic version: major.minor.patch")
endif()
set(D211ADASWEB_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(D211ADASWEB_VERSION_MINOR "${CMAKE_MATCH_2}")
set(D211ADASWEB_VERSION_PATCH "${CMAKE_MATCH_3}")
determine_target_architecture(D211ADASWEB_ARCHITECTURE)
include(GNUInstallDirs)

# CTest automation
option(D211ADASWEB_BUILD_TESTING "Enable automated testing of d211adasweb" ON)
message(STATUS "Enabling tests in the build - ${D211ADASWEB_BUILD_TESTING}")

# C++ wrappers
option(D211ADASWEB_ENABLE_THIRD_PARTY_OUTPUT "Shows the output of third party dependency processing" OFF)

# Thread Stack Size
set(D211ADASWEB_THREAD_STACK_SIZE 102400 CACHE STRING
  "The stack size in bytes for each thread created")
set_property(CACHE D211ADASWEB_THREAD_STACK_SIZE PROPERTY VALUE ${D211ADASWEB_THREAD_STACK_SIZE})
message(STATUS "Thread Stack Size - ${D211ADASWEB_THREAD_STACK_SIZE}")

option(D211ADASWEB_ENABLE_SERVER_EXECUTABLE "Enable building of the server executable" ON)
message(STATUS "Enabling server executable - ${D211ADASWEB_ENABLE_SERVER_EXECUTABLE}")

# Serve no files from the web server
option(D211ADASWEB_SERVE_NO_FILES "Configures the server to serve no static files" OFF)
message(STATUS "Serve no static files - ${D211ADASWEB_SERVE_NO_FILES}")

# Serve no files from the web server
option(D211ADASWEB_DISABLE_CGI "Disables CGI, so theserver will not execute CGI scripts" OFF)
message(STATUS "Disable CGI support - ${D211ADASWEB_DISABLE_CGI}")

# Disable caching
option(D211ADASWEB_DISABLE_CACHING "Disables caching, so that no timegm is used." OFF)
message(STATUS "Disable caching support - ${D211ADASWEB_DISABLE_CACHING}")

# C++ wrappers
option(D211ADASWEB_ENABLE_CXX "Enables the C++ wrapper library" OFF)
message(STATUS "C++ wrappers - ${D211ADASWEB_ENABLE_CXX}")

# HTTP2 Support
option(D211ADASWEB_ENABLE_HTTP2 "Enables HTTP2 support" OFF)
message(STATUS "Use HTPP2 - ${D211ADASWEB_ENABLE_HTTP2}")

# IP Version 6
option(D211ADASWEB_ENABLE_IPV6 "Enables the IP version 6 support" ON)
message(STATUS "IP Version 6 - ${D211ADASWEB_ENABLE_IPV6}")

# Websocket support
option(D211ADASWEB_ENABLE_WEBSOCKETS "Enable websockets connections" OFF)
message(STATUS "Websockets support - ${D211ADASWEB_ENABLE_WEBSOCKETS}")

# X DOM sockets support
option(D211ADASWEB_ENABLE_X_DOM_SOCKET "Enable X DOM sockets support" OFF)
message(STATUS "X DOM sockets support - ${D211ADASWEB_ENABLE_X_DOM_SOCKET}")


# Server statistics support
option(D211ADASWEB_ENABLE_SERVER_STATS "Enable server statistics" OFF)
message(STATUS "Server statistics support - ${D211ADASWEB_ENABLE_SERVER_STATS}")

# Memory debugging
option(D211ADASWEB_ENABLE_MEMORY_DEBUGGING "Enable the memory debugging features" OFF)
message(STATUS "Memory Debugging - ${D211ADASWEB_ENABLE_MEMORY_DEBUGGING}")

# ASAN in debug mode (-fsanitize=address, etc)
option(D211ADASWEB_ENABLE_ASAN "Enable ASAN in debug mode" ON)
message(STATUS "ASAN in debug mode - ${D211ADASWEB_ENABLE_ASAN}")

# ARCH flag
option(D211ADASWEB_ARCH "Force 32/64 bit architecture" OFF)
message(STATUS "Force x32 / x64 architecture - ${D211ADASWEB_ARCH}")

# LUA CGI support
option(D211ADASWEB_ENABLE_LUA "Enable Lua CGIs" OFF)
message(STATUS "Lua CGI support - ${D211ADASWEB_ENABLE_LUA}")

# zlib compression support
option(D211ADASWEB_ENABLE_ZLIB "Enables zlib compression support" OFF)
message(STATUS "zlib support - ${D211ADASWEB_ENABLE_ZLIB}")

# Enable installing D211adasWeb executables
option(D211ADASWEB_INSTALL_EXECUTABLE "Enable installing D211adasWeb executable" ON)
mark_as_advanced(FORCE D211ADASWEB_INSTALL_EXECUTABLE) # Advanced users can disable
message(STATUS "Executable installation - ${D211ADASWEB_INSTALL_EXECUTABLE}")

# Allow builds to complete with warnings (do not set -Werror)
# D211adasWeb Linux support is stable:
# Builds for GCC 4.6 and clang 3.4 are free from warnings.
# However, GCC introduced a couple of new, partially idiotic warnings,
# that can not be disabled using a #pragma directive.
# It seems unreasonable to have all GCC versions warning free, but only
# some selected ones.
option(D211ADASWEB_ALLOW_WARNINGS "Do not stop build if there are warnings" ON)
message(STATUS "Build if there are warnings - ${D211ADASWEB_ALLOW_WARNINGS}")

if (NOT D211ADASWEB_ALLOW_WARNINGS)
  if ("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
    message(FATAL_ERROR "Cannot compile with warning as errors, until this GCC bug is solved: https://gcc.gnu.org/bugzilla/show_bug.cgi?id=53431")
  endif()
endif()

# Link to the shared LUA library
cmake_dependent_option(
  D211ADASWEB_ENABLE_LUA_SHARED  "Link to the shared LUA system library" OFF
 D211ADASWEB_ENABLE_LUA OFF)
if (D211ADASWEB_ENABLE_LUA)
  message(STATUS "Linking shared Lua library - ${D211ADASWEB_ENABLE_LUA_SHARED}")
endif()

# Lua Third Party Settings
if (D211ADASWEB_ENABLE_LUA)
  if (NOT D211ADASWEB_ENABLE_LUA_SHARED)
    # Lua Version
    set(D211ADASWEB_LUA_VERSION 5.2.4 CACHE STRING
      "The version of Lua to build and include statically")
    set_property(CACHE D211ADASWEB_LUA_VERSION PROPERTY VALUE ${D211ADASWEB_LUA_VERSION})
    message(STATUS "Lua Version - ${D211ADASWEB_LUA_VERSION}")
    mark_as_advanced(D211ADASWEB_LUA_VERSION)

    # Lua Verification Hash
    set(D211ADASWEB_LUA_MD5_HASH 913fdb32207046b273fdb17aad70be13 CACHE STRING
      "The hash of Lua archive to be downloaded")
    set_property(CACHE D211ADASWEB_LUA_MD5_HASH PROPERTY VALUE ${D211ADASWEB_LUA_MD5_HASH})
    mark_as_advanced(D211ADASWEB_LUA_MD5_HASH)
  endif()

  # Lua Filesystem Version
  set(D211ADASWEB_LUA_FILESYSTEM_VERSION 1.6.3 CACHE STRING
    "The version of Lua Filesystem to build and include statically")
  set_property(CACHE D211ADASWEB_LUA_FILESYSTEM_VERSION PROPERTY VALUE ${D211ADASWEB_LUA_FILESYSTEM_VERSION})
  message(STATUS "Lua Filesystem Version - ${D211ADASWEB_LUA_FILESYSTEM_VERSION}")
  mark_as_advanced(D211ADASWEB_LUA_FILESYSTEM_VERSION)

  # Lua Filesystem Verification Hash
  set(D211ADASWEB_LUA_FILESYSTEM_MD5_HASH d0552c7e5a082f5bb2865af63fb9dc95 CACHE STRING
    "The hash of Lua Filesystem archive to be downloaded")
  set_property(CACHE D211ADASWEB_LUA_FILESYSTEM_MD5_HASH PROPERTY VALUE ${D211ADASWEB_LUA_FILESYSTEM_MD5_HASH})
  mark_as_advanced(D211ADASWEB_LUA_FILESYSTEM_MD5_HASH)

  # Lua SQLite Version
  set(D211ADASWEB_LUA_SQLITE_VERSION 0.9.3 CACHE STRING
    "The version of Lua SQLite to build and include statically")
  set_property(CACHE D211ADASWEB_LUA_SQLITE_VERSION PROPERTY VALUE ${D211ADASWEB_LUA_SQLITE_VERSION})
  message(STATUS "Lua SQLite Version - ${D211ADASWEB_LUA_SQLITE_VERSION}")
  mark_as_advanced(D211ADASWEB_LUA_SQLITE_VERSION)

  # Lua SQLite Verification Hash
  set(D211ADASWEB_LUA_SQLITE_MD5_HASH ff7abd4aa8bd549eb18298fb954612f8 CACHE STRING
    "The hash of Lua SQLite archive to be downloaded")
  set_property(CACHE D211ADASWEB_LUA_SQLITE_MD5_HASH PROPERTY VALUE ${D211ADASWEB_LUA_SQLITE_MD5_HASH})
  mark_as_advanced(D211ADASWEB_LUA_SQLITE_MD5_HASH)

  # Lua XML Version
  set(D211ADASWEB_LUA_XML_VERSION 1.8.0 CACHE STRING
    "The version of Lua XML to build and include statically")
  set_property(CACHE D211ADASWEB_LUA_XML_VERSION PROPERTY VALUE ${D211ADASWEB_LUA_XML_VERSION})
  message(STATUS "Lua XML Version - ${D211ADASWEB_LUA_XML_VERSION}")
  mark_as_advanced(D211ADASWEB_LUA_XML_VERSION)

  # Lua XML Verification Hash
  set(D211ADASWEB_LUA_XML_MD5_HASH 25e4c276c5d8716af1de0c7853aec2b4 CACHE STRING
    "The hash of Lua XML archive to be downloaded")
  set_property(CACHE D211ADASWEB_LUA_XML_MD5_HASH PROPERTY VALUE ${D211ADASWEB_LUA_XML_MD5_HASH})
  mark_as_advanced(D211ADASWEB_LUA_XML_MD5_HASH)

  # SQLite Version
  set(D211ADASWEB_SQLITE_VERSION 3.8.9 CACHE STRING
    "The version of SQLite to build and include statically")
  set_property(CACHE D211ADASWEB_SQLITE_VERSION PROPERTY VALUE ${D211ADASWEB_SQLITE_VERSION})
  message(STATUS "SQLite Version - ${D211ADASWEB_SQLITE_VERSION}")
  mark_as_advanced(D211ADASWEB_SQLITE_VERSION)

  # SQLite Verification Hash
  set(D211ADASWEB_SQLITE_MD5_HASH 02e9c3a6daa8b8587cf6bef828c2e33f CACHE STRING
    "The hash of SQLite archive to be downloaded")
  set_property(CACHE D211ADASWEB_SQLITE_MD5_HASH PROPERTY VALUE ${D211ADASWEB_SQLITE_MD5_HASH})
  mark_as_advanced(D211ADASWEB_SQLITE_MD5_HASH)
endif()

# Duktape CGI support
option(D211ADASWEB_ENABLE_DUKTAPE "Enable Duktape CGIs" OFF)
message(STATUS "Duktape CGI support - ${D211ADASWEB_ENABLE_DUKTAPE}")

# SSL support
option(D211ADASWEB_ENABLE_SSL "Enables the secure socket layer" ON)
message(STATUS "SSL support - ${D211ADASWEB_ENABLE_SSL}")

# OpenSSL 1.0 API
option(D211ADASWEB_SSL_OPENSSL_API_1_0 "Use the OpenSSL 1.0 API" OFF)
message(STATUS "Compile for OpenSSL 1.0 API - ${D211ADASWEB_SSL_OPENSSL_API_1_0}")

# OpenSSL 1.1 API
option(D211ADASWEB_SSL_OPENSSL_API_1_1 "Use the OpenSSL 1.1 API" ON)
message(STATUS "Compile for OpenSSL 1.1 API - ${D211ADASWEB_SSL_OPENSSL_API_1_1}")

# OpenSSL 3.0 API
option(D211ADASWEB_SSL_OPENSSL_API_3_0 "Use the OpenSSL 3.0 API" OFF)
message(STATUS "Compile for OpenSSL 3.0 API - ${D211ADASWEB_SSL_OPENSSL_API_3_0}")

option(D211ADASWEB_ENABLE_GNUTLS "Use the GnuTls" OFF)
message(STATUS "SSL support (GnuTLS)  - ${D211ADASWEB_ENABLE_GNUTLS}")

option(D211ADASWEB_ENABLE_MBEDTLS "Use the MbedTls" OFF)
message(STATUS "SSL support (MbedTLS) - ${D211ADASWEB_ENABLE_MBEDTLS}")

# Dynamically load or link the SSL libraries
cmake_dependent_option(
  D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING "Dynamically loads the SSL library rather than linking it" ON
  D211ADASWEB_ENABLE_SSL OFF)
if (D211ADASWEB_ENABLE_SSL)
  message(STATUS "Dynamically load SSL libraries - ${D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING}")
endif()

# Link time optimization
option(D211ADASWEB_ENABLE_LTO "Enable link time optimization" OFF)
if (NOT "${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang" OR
    "${BUILD_SHARED_LIBS}" STREQUAL "SHARED" OR
    ${CMAKE_CXX_COMPILER_VERSION} GREATER 5)
  option(D211ADASWEB_CXX_ENABLE_LTO "Enable link time optimization for the C++ wrapper library" ON)
else()
  option(D211ADASWEB_CXX_ENABLE_LTO "Enable link time optimization for the C++ wrapper library" OFF)
endif()

# Third Party Download location
set(D211ADASWEB_THIRD_PARTY_DIR "${CMAKE_BINARY_DIR}/third_party" CACHE STRING
  "The location that third party code is downloaded, built and installed")
set_property(CACHE D211ADASWEB_THIRD_PARTY_DIR PROPERTY VALUE ${D211ADASWEB_THIRD_PARTY_DIR})

# Unix systems can define the dynamic library names to load
if (D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING AND NOT DARWIN AND UNIX)
  # SSL library name
  set(D211ADASWEB_SSL_SSL_LIB "libssl.so" CACHE STRING
    "The name of the SSL library to load")
  set_property(CACHE D211ADASWEB_SSL_SSL_LIB PROPERTY VALUE ${D211ADASWEB_SSL_SSL_LIB})
  message(STATUS "SSL Library Name - ${D211ADASWEB_SSL_SSL_LIB}")

  # Crytography library name
  set(D211ADASWEB_SSL_CRYPTO_LIB "libcrypto.so" CACHE STRING
    "The name of the SSL Cryptography library to load")
  set_property(CACHE D211ADASWEB_SSL_CRYPTO_LIB PROPERTY VALUE ${D211ADASWEB_SSL_CRYPTO_LIB})
  message(STATUS "SSL Cryptography Library Name - ${D211ADASWEB_SSL_CRYPTO_LIB}")
endif()

# Allow warnings in 3rd party components
if (D211ADASWEB_ENABLE_LUA OR D211ADASWEB_ENABLE_DUKTAPE)
SET(D211ADASWEB_ALLOW_WARNINGS YES)
endif()

# The C and C++ standards to use
set(D211ADASWEB_C_STANDARD auto CACHE STRING
  "The C standard to use; auto determines the latest supported by the compiler")
set_property(CACHE D211ADASWEB_C_STANDARD PROPERTY STRINGS auto c11 c99 c89)
set(D211ADASWEB_CXX_STANDARD auto CACHE STRING
  "The C++ standard to use; auto determines the latest supported by the compiler")
set_property(CACHE D211ADASWEB_CXX_STANDARD PROPERTY STRINGS auto c++14 c++11 c++98)

# Configure the linker
if ("${CMAKE_C_COMPILER_ID}" STREQUAL "GNU")
  find_program(GCC_AR gcc-ar)
  if (GCC_AR)
    set(CMAKE_AR ${GCC_AR})
  endif()
  find_program(GCC_RANLIB gcc-ranlib)
  if (GCC_RANLIB)
    set(CMAKE_RANLIB ${GCC_RANLIB})
  endif()
endif()

# Configure the C compiler
message(STATUS "Configuring C Compiler")
if ("${D211ADASWEB_C_STANDARD}" STREQUAL "auto")
  add_c_compiler_flag(-std=c11)
  if (NOT HAVE_C_FLAG_STD_C11)
    add_c_compiler_flag(-std=c99)
    if (NOT HAVE_C_FLAG_STD_C99)
      add_c_compiler_flag(-std=c89)
    endif()
  endif()
else()
  add_c_compiler_flag(-std=${D211ADASWEB_C_STANDARD})
endif()

if (MINGW)
  add_c_compiler_flag(-Wno-format)
endif()
if (NOT D211ADASWEB_ALLOW_WARNINGS)
  add_c_compiler_flag(-Werror)
  add_c_compiler_flag(/WX)
endif()
if (${D211ADASWEB_ENABLE_LTO})
  add_c_compiler_flag(-flto RELEASE)
endif()
if (${D211ADASWEB_ENABLE_ASAN})
add_c_compiler_flag(-fsanitize=undefined DEBUG)
add_c_compiler_flag(-fsanitize=address DEBUG)
if (HAVE_C_FLAG_FSANITIZE_ADDRESS)
  add_c_compiler_flag(-static-asan DEBUG)
endif()
endif()
if (MINGW)
  add_c_compiler_flag(-mwindows)
endif()

# Coverage build type
set(CMAKE_C_FLAGS_COVERAGE "${CMAKE_C_FLAGS_DEBUG}" CACHE STRING
    "Flags used by the C compiler during coverage builds."
    FORCE)
set(CMAKE_EXE_LINKER_FLAGS_COVERAGE
    "${CMAKE_EXE_LINKER_FLAGS_DEBUG}" CACHE STRING
    "Flags used for linking binaries during coverage builds."
    FORCE)
set(CMAKE_SHARED_LINKER_FLAGS_COVERAGE
    "${CMAKE_SHARED_LINKER_FLAGS_DEBUG}" CACHE STRING
    "Flags used by the shared libraries linker during coverage builds."
    FORCE)
mark_as_advanced(
    CMAKE_CXX_FLAGS_COVERAGE
    CMAKE_C_FLAGS_COVERAGE
    CMAKE_EXE_LINKER_FLAGS_COVERAGE
    CMAKE_SHARED_LINKER_FLAGS_COVERAGE)
set(CMAKE_BUILD_TYPE "${CMAKE_BUILD_TYPE}" CACHE STRING
    "Choose the type of build, options are: None Debug Release RelWithDebInfo MinSizeRel Coverage."
    FORCE)
add_c_compiler_flag(--coverage COVERAGE)

# Configure the C++ compiler
if (D211ADASWEB_ENABLE_CXX)
  message(STATUS "Configuring C++ Compiler")
  if ("${D211ADASWEB_CXX_STANDARD}" STREQUAL "auto")
    add_cxx_compiler_flag(-std=c++14)
    if (NOT HAVE_CXX_FLAG_STD_CXX14)
      add_cxx_compiler_flag(-std=c++11)
      if (NOT HAVE_CXX_FLAG_STD_CXX11)
        add_cxx_compiler_flag(-std=c++98)
      endif()
    endif()
  else()
    add_cxx_compiler_flag(-std=${D211ADASWEB_CXX_STANDARD})
  endif()
  add_cxx_compiler_flag(-Wall)
  add_cxx_compiler_flag(-Wextra)
  add_cxx_compiler_flag(-Wshadow)
  add_cxx_compiler_flag(-Wmissing-prototypes)
  add_cxx_compiler_flag(-Weverything)
  add_cxx_compiler_flag(/W4)
  add_cxx_compiler_flag(-Wno-padded)
  add_cxx_compiler_flag(/Wd4820) # padding
  add_cxx_compiler_flag(-Wno-unused-macros)
  add_cxx_compiler_flag(-Wno-format-nonliteral)
  if (MINGW)
    add_cxx_compiler_flag(-Wno-format)
  endif()
  if (NOT D211ADASWEB_ALLOW_WARNINGS)
    add_cxx_compiler_flag(-Werror)
    add_cxx_compiler_flag(/WX)
  endif()
  add_cxx_compiler_flag(-pedantic-errors)
  add_cxx_compiler_flag(-fvisibility=hidden)
  add_cxx_compiler_flag(-fstack-protector-strong RELEASE)

  if (${D211ADASWEB_CXX_ENABLE_LTO})
    add_cxx_compiler_flag(-flto RELEASE)
  endif()
  if (${D211ADASWEB_ENABLE_ASAN})
  add_cxx_compiler_flag(-fsanitize=undefined DEBUG)
  add_cxx_compiler_flag(-fsanitize=address DEBUG)
  if (HAVE_CXX_FLAG_FSANITIZE_ADDRESS)
    add_cxx_compiler_flag(-static-asan DEBUG)
  endif()
  endif()
  add_cxx_compiler_flag(-fstack-protector-all DEBUG)
  if (MINGW)
    add_cxx_compiler_flag(-mwindows)
  endif()
  set(CMAKE_CXX_FLAGS_COVERAGE "${CMAKE_CXX_FLAGS_DEBUG}" CACHE STRING
      "Flags used by the C++ compiler during coverage builds."
      FORCE)
  add_cxx_compiler_flag(--coverage COVERAGE)
endif()

if (NOT ZEPHYR)
  #Warnings: enable everything
  add_c_compiler_flag(-Wall)
  add_c_compiler_flag(-Wextra)
  add_c_compiler_flag(-Wshadow)
  add_c_compiler_flag(-Wconversion)
  add_c_compiler_flag(-Wmissing-prototypes)
  add_c_compiler_flag(-Weverything)
  add_c_compiler_flag(-Wparentheses)
  add_c_compiler_flag(/W4) # VisualStudio highest warning level

  #Warnings: Disable some warnings
  add_c_compiler_flag(-Wno-padded) # padding in structures by compiler
  add_c_compiler_flag(-Wno-unused-macros) # so what?
  Check_C_Compiler_Flag( HAVE_NO_RESERVED_ID_MACROS -Wno-reserved-id-macros)
  if (HAVE_NO_RESERVED_ID_MACROS)
  add_c_compiler_flag(-Wno-reserved-id-macros) # for system headers
  endif (HAVE_NO_RESERVED_ID_MACROS)
  add_c_compiler_flag(-Wno-format-nonliteral) # printf(myFormatStringVar, ...)
  add_c_compiler_flag(-Wno-cast-qual) # const cast
  add_c_compiler_flag(/Wd4820) # padding

  add_c_compiler_flag(-pedantic-errors)
  add_c_compiler_flag(-fvisibility=hidden)
  add_c_compiler_flag(-fstack-protector-strong RELEASE)
  add_c_compiler_flag(-fstack-protector-all DEBUG)
else()
  # This policy is needed to override options with variables
  cmake_policy(SET CMP0077 NEW)

  # Configure what you need/support in Zephyr
  set(D211ADASWEB_SERVE_NO_FILES ON)
  set(D211ADASWEB_SERVE_NO_FILESYSTEMS ON)
  set(D211ADASWEB_DISABLE_CGI ON)
  set(D211ADASWEB_DISABLE_CACHING ON)
  set(D211ADASWEB_ENABLE_SSL OFF)
  set(D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING OFF)

  set(D211ADASWEB_ENABLE_LUA OFF)
  set(D211ADASWEB_ENABLE_DUKTAPE OFF)
  set(D211ADASWEB_ENABLE_MEMORY_DEBUGGING OFF)
  set(D211ADASWEB_ENABLE_SERVER_EXECUTABLE OFF)
  set(D211ADASWEB_ENABLE_ASAN OFF)
  set(D211ADASWEB_INSTALL_EXECUTABLE OFF)

  set(D211ADASWEB_THREAD_STACK_SIZE 0)

  set(BUILD_SHARED_LIBS OFF)

  add_definitions(-DMG_EXTERNAL_FUNCTION_mg_cry_internal_impl)
  add_definitions(-DMG_EXTERNAL_FUNCTION_log_access)

  add_definitions(-DNO_ALTERNATIVE_QUEUE)
  add_definitions(-DZEPHYR_VERSION=${KERNEL_VERSION_STRING})

  zephyr_interface_library_named(D211ADASWEB)

  target_include_directories(D211ADASWEB INTERFACE src)
  target_include_directories(D211ADASWEB INTERFACE include)
  target_include_directories(D211ADASWEB INTERFACE ${CMAKE_SOURCE_DIR}/src)

  zephyr_include_directories(include)

  zephyr_library()
  zephyr_library_sources(
    src/d211adasweb.c
  )

  zephyr_library_link_libraries(D211ADASWEB)
  target_link_libraries(D211ADASWEB INTERFACE zephyr_interface)
endif()


# Set up the definitions
option(D211ADASWEB_ENABLE_DEBUG_TOOLS "For Debug builds enable verbose logging and assertions" ON)
if (${CMAKE_BUILD_TYPE} MATCHES "[Dd]ebug")
  if(D211ADASWEB_ENABLE_DEBUG_TOOLS)
    add_definitions(-DDEBUG)
  endif()
  add_definitions(-O0)
  add_definitions(-g)
endif()
if (D211ADASWEB_ENABLE_HTTP2)
  add_definitions(-DUSE_HTTP2)
endif()
if (D211ADASWEB_ENABLE_IPV6)
  add_definitions(-DUSE_IPV6)
endif()
if (D211ADASWEB_ENABLE_WEBSOCKETS)
  add_definitions(-DUSE_WEBSOCKET)
endif()
if (D211ADASWEB_ENABLE_X_DOM_SOCKET)
   add_definitions(-DUSE_X_DOM_SOCKET)
endif()
if (D211ADASWEB_ENABLE_SERVER_STATS)
  add_definitions(-DUSE_SERVER_STATS)
endif()
if (D211ADASWEB_SERVE_NO_FILES)
  add_definitions(-DNO_FILES)
endif()
if (D211ADASWEB_SERVE_NO_FILESYSTEMS)
  add_definitions(-DNO_FILESYSTEMS)
endif()
if (D211ADASWEB_DISABLE_CGI)
  add_definitions(-DNO_CGI)
endif()
if (D211ADASWEB_DISABLE_CACHING)
  add_definitions(-DNO_CACHING)
endif()
if (D211ADASWEB_ENABLE_LUA)
  add_definitions(-DUSE_LUA)
endif()
if (D211ADASWEB_ENABLE_ZLIB)
  add_definitions(-DUSE_ZLIB)
endif()
if (D211ADASWEB_ENABLE_DUKTAPE)
  add_definitions(-DUSE_DUKTAPE)
endif()
if (D211ADASWEB_ENABLE_MEMORY_DEBUGGING)
  add_definitions(-DMEMORY_DEBUGGING)
endif()
if (NOT D211ADASWEB_ENABLE_SSL)
  add_definitions(-DNO_SSL)
elseif (D211ADASWEB_ENABLE_GNUTLS)
  add_definitions(-DUSE_GNUTLS)
elseif (D211ADASWEB_ENABLE_MBEDTLS)
  add_definitions(-DUSE_MBEDTLS)
elseif (NOT D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING)
  add_definitions(-DNO_SSL_DL)
else()
  if(D211ADASWEB_SSL_SSL_LIB)
    add_definitions(-DSSL_LIB="${D211ADASWEB_SSL_SSL_LIB}")
  endif()
  if(D211ADASWEB_SSL_CRYPTO_LIB)
    add_definitions(-DCRYPTO_LIB="${D211ADASWEB_SSL_CRYPTO_LIB}")
  endif()
endif()

if(D211ADASWEB_SSL_OPENSSL_API_1_0)
  add_definitions(-DOPENSSL_API_1_0)
endif()
if(D211ADASWEB_SSL_OPENSSL_API_1_1)
  add_definitions(-DOPENSSL_API_1_1)
endif()
if(D211ADASWEB_SSL_OPENSSL_API_3_0)
  add_definitions(-DOPENSSL_API_3_0)
endif()
if(D211ADASWEB_SSL_OPENSSL_API_1_0 AND D211ADASWEB_SSL_OPENSSL_API_1_1)
  message(FATAL_ERROR "Multiple SSL API versions defined")
endif()
if(D211ADASWEB_SSL_OPENSSL_API_1_0 AND D211ADASWEB_SSL_OPENSSL_API_3_0)
  message(FATAL_ERROR "Multiple SSL API versions defined")
endif()
if(D211ADASWEB_SSL_OPENSSL_API_1_1 AND D211ADASWEB_SSL_OPENSSL_API_3_0)
  message(FATAL_ERROR "Multiple SSL API versions defined")
endif()


add_definitions(-DUSE_STACK_SIZE=${D211ADASWEB_THREAD_STACK_SIZE})

# Set 32 or 64 bit environment
if (${CMAKE_ARCH} MATCHES "[Xx]86")
add_c_compiler_flag(-m32)
endif()
if (${CMAKE_ARCH} MATCHES "[Xx]64")
add_c_compiler_flag(-m64)
endif()
# TODO: add support for -march

if (ZEPHYR)
  return()
endif()

# Build the targets
add_subdirectory(src)

# Enable the testing of the library/executable
include(CTest)
if (D211ADASWEB_BUILD_TESTING)
  # Check unit testing framework Version
  set(D211ADASWEB_CHECK_VERSION 0.11.0 CACHE STRING
    "The version of Check unit testing framework to build and include statically")
  set_property(CACHE D211ADASWEB_CHECK_VERSION PROPERTY VALUE ${D211ADASWEB_CHECK_VERSION})
  message(STATUS "Check Unit Testing Framework Version - ${D211ADASWEB_CHECK_VERSION}")
  mark_as_advanced(D211ADASWEB_CHECK_VERSION)

  # Check unit testing framework Verification Hash
  # Hash for Check 0.10.0: 67a34c40b5bc888737f4e5ae82e9939f
  # Hash for Check 0.11.0: 1b14ee307dca8e954a8219c34484d7c4
  set(D211ADASWEB_CHECK_MD5_HASH 1b14ee307dca8e954a8219c34484d7c4 CACHE STRING
    "The hash of Check unit testing framework archive to be downloaded")
  set_property(CACHE D211ADASWEB_CHECK_MD5_HASH PROPERTY VALUE ${D211ADASWEB_CHECK_MD5_HASH})
  mark_as_advanced(D211ADASWEB_CHECK_MD5_HASH)

  # Build the testing
  add_subdirectory(unittest)
endif()

# cmake config file

include(CMakePackageConfigHelpers)

install(
  EXPORT ${PROJECT_NAME}-targets
  NAMESPACE ${PROJECT_NAME}::
  FILE ${PROJECT_NAME}-targets.cmake
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
  COMPONENT d211adasweb-cmake-config
)

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/${PROJECT_NAME}-config.cmake.in"
  ${PROJECT_NAME}-config.cmake
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
  NO_CHECK_REQUIRED_COMPONENTS_MACRO
  PATH_VARS CMAKE_INSTALL_INCLUDEDIR CMAKE_INSTALL_LIBDIR D211ADASWEB_ENABLE_CXX
)

configure_file(
  cmake/${PROJECT_NAME}.pc.in
  ${PROJECT_BINARY_DIR}/${PROJECT_NAME}.pc
  @ONLY
)

configure_file(
  cmake/${PROJECT_NAME}-cpp.pc.in
  ${PROJECT_BINARY_DIR}/${PROJECT_NAME}-cpp.pc
  @ONLY
)

install(
  FILES
    "${PROJECT_BINARY_DIR}/${PROJECT_NAME}.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
)

install(
  FILES
    "${PROJECT_BINARY_DIR}/${PROJECT_NAME}-cpp.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
)

write_basic_package_version_file(${PROJECT_NAME}-config-version.cmake
  VERSION ${D211ADASWEB_VERSION}
  COMPATIBILITY AnyNewerVersion
)

install(
  FILES
    "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config-version.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindLibDl.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindLibRt.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindWinSock.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
  COMPONENT d211adasweb-cmake-config
)

# Set up CPack
include(InstallRequiredSystemLibraries)
set(CPACK_PACKAGE_VENDOR "d211adasweb Contributors")
set(CPACK_PACKAGE_CONTACT "d211adasweb@users.noreply.github.com")
set(CPACK_PACKAGE_VERSION_MAJOR "${D211ADASWEB_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${D211ADASWEB_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${D211ADASWEB_VERSION_PATCH}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A HTTP library and server")
set(CPACK_PACKAGE_DESCRIPTION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.md")
set(CPACK_STRIP_FILES TRUE)
set(CPACK_PACKAGE_DEPENDS "openssl")
if (D211ADASWEB_ENABLE_LUA_SHARED)
  set(CPACK_PACKAGE_DEPENDS "lua, ${CPACK_PACKAGE_DEPENDS}")
endif()

# RPM Packaging
set(CPACK_RPM_PACKAGE_GROUP "Development/Libraries")
set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_ARCHITECTURE "${D211ADASWEB_ARCHITECTURE}")
set(CPACK_RPM_PACKAGE_REQUIRES "${CPACK_PACKAGE_DEPENDS}")

# Debian Packaging
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${D211ADASWEB_ARCHITECTURE}")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/d211adasweb/d211adasweb")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "${CPACK_PACKAGE_DEPENDS}")

# WiX Packaging
# TODO: www.cmake.org/cmake/help/v3.0/module/CPackWIX.html

# Finalize CPack settings
include(CPack)
