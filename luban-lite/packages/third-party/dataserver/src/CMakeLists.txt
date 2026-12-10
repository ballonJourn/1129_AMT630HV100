cmake_minimum_required(VERSION 3.10)
cmake_policy(VERSION 3.10)

# The C API library
set( LIB_TYPE "STATIC" )
if (BUILD_SHARED_LIBS)
  set( LIB_TYPE "SHARED" )
endif()
add_library(d211adasweb-c-library ${LIB_TYPE} d211adasweb.c)
set_target_properties(d211adasweb-c-library PROPERTIES
  OUTPUT_NAME "d211adasweb"
  EXPORT_NAME "d211adasweb"
  VERSION ${D211ADASWEB_VERSION}
  SOVERSION ${D211ADASWEB_VERSION}
)
if (BUILD_SHARED_LIBS)
  target_compile_definitions(d211adasweb-c-library PRIVATE D211ADASWEB_DLL_EXPORTS INTERFACE D211ADASWEB_DLL_IMPORTS)
endif()
target_include_directories(
  d211adasweb-c-library PUBLIC
  $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
install(
  TARGETS d211adasweb-c-library
  EXPORT ${PROJECT_NAME}-targets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  COMPONENT d211adasweb-c-library
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES
  ${PROJECT_SOURCE_DIR}/include/d211adasweb.h
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
  COMPONENT d211adasweb-c-library)

# Need Windows sockets if available
find_package(WinSock)
if (WINSOCK_FOUND)
  target_link_libraries(d211adasweb-c-library WINSOCK::WINSOCK)
endif()

# We need threading
find_package(Threads)
target_link_libraries(d211adasweb-c-library ${CMAKE_THREAD_LIBS_INIT})

# Need the realtime library if we're using timers
find_package(LibRt)
if (D211ADASWEB_ENABLE_WEBSOCKETS AND D211ADASWEB_ENABLE_LUA AND LIBRT_FOUND)
  target_link_libraries(d211adasweb-c-library LIBRT::LIBRT)
endif()

# We need to link OpenSSL if not dynamically loading
if (D211ADASWEB_ENABLE_SSL)
  if (D211ADASWEB_ENABLE_GNUTLS)
    find_package(GnuTLS)
    include_directories(${GNUTLS_INCLUDE_DIR})
    message(STATUS "GnuTLS include directory: ${GNUTLS_INCLUDE_DIR}")
    target_link_libraries(d211adasweb-c-library ${GNUTLS_LIBRARIES})
  elseif (D211ADASWEB_ENABLE_MBEDTLS)
    find_package(MbedTLS)
    include_directories(${MbedTLS_INCLUDE_DIR})
    message(STATUS "MbedTLS include directory: ${MbedTLS_INCLUDE_DIR}")
    target_link_libraries(d211adasweb-c-library ${MbedTLS_LIBRARIES})
  else()
    if (D211ADASWEB_ENABLE_SSL_DYNAMIC_LOADING)
      find_package(LibDl)
      if (LIBDL_FOUND)
        target_link_libraries(d211adasweb-c-library -ldl)
      endif()
    else()
      find_package(OpenSSL)
      include_directories(${OPENSSL_INCLUDE_DIR})
      message(STATUS "OpenSSL include directory: ${OPENSSL_INCLUDE_DIR}")
      target_link_libraries(d211adasweb-c-library ${OPENSSL_LIBRARIES})
    endif()
  endif()
endif()

# If Lua support is needed we build some extra Lua libraries
if (D211ADASWEB_ENABLE_LUA)
  include(ExternalProject)

  # Determine if we should print to the output
  if (D211ADASWEB_ENABLE_THIRD_PARTY_OUTPUT)
    set(THIRD_PARTY_LOGGING 0)
  else()
    set(THIRD_PARTY_LOGGING 1)
  endif()

  # If Lua is static we must build it from source
  if (NOT D211ADASWEB_ENABLE_LUA_SHARED)
    if (LINUX)
      set(LUA_MAKE_TARGET linux)
    elseif(DARWIN)
      set(LUA_MAKE_TARGET macosx)
    elseif(FREEBSD)
      set(LUA_MAKE_TARGET freebsd)
    elseif(WINDOWS)
      set(LUA_MAKE_TARGET mingw)
    elseif(UNIX)
      set(LUA_MAKE_TARGET posix)
    else()
      set(LUA_MAKE_TARGET generic)
    endif()
    set(LUA_BUILD_COMMAND "${CMAKE_MAKE_PROGRAM};${LUA_MAKE_TARGET}")
    if (BUILD_SHARED_LIBS)
      set(LUA_BUILD_COMMAND "${LUA_BUILD_COMMAND};MYCFLAGS=-fPIC")
    endif()
    ExternalProject_Add(lua
      URL "http://www.lua.org/ftp/lua-${D211ADASWEB_LUA_VERSION}.tar.gz"
      URL_MD5 ${D211ADASWEB_LUA_MD5_HASH}
      PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
      CONFIGURE_COMMAND ""
      BUILD_COMMAND ${LUA_BUILD_COMMAND}
      BUILD_IN_SOURCE 1
      INSTALL_COMMAND make install "INSTALL_TOP=<INSTALL_DIR>"
      LOG_DOWNLOAD ${THIRD_PARTY_LOGGING}
      LOG_UPDATE ${THIRD_PARTY_LOGGING}
      LOG_CONFIGURE ${THIRD_PARTY_LOGGING}
      LOG_BUILD ${THIRD_PARTY_LOGGING}
      LOG_TEST ${THIRD_PARTY_LOGGING}
      LOG_INSTALL ${THIRD_PARTY_LOGGING})
    ExternalProject_Get_Property(lua INSTALL_DIR)
    set(LUA_INSTALL_DIR ${INSTALL_DIR})
    unset(INSTALL_DIR)
    link_directories("${LUA_INSTALL_DIR}/lib")
    include_directories("${LUA_INSTALL_DIR}/include")
    set(LUA_LIBRARIES "${LUA_INSTALL_DIR}/lib/liblua.a")
    add_dependencies(d211adasweb-c-library lua)
  else()
    find_package(Lua)
  endif()

  # Lua Filesystem Support
  string(REPLACE "." "_" LUA_FILESYSTEM_VERSION_UNDERSCORE ${D211ADASWEB_LUA_FILESYSTEM_VERSION})
  ExternalProject_Add(luafilesystem
    URL "https://github.com/keplerproject/luafilesystem/archive/v_${LUA_FILESYSTEM_VERSION_UNDERSCORE}.tar.gz"
    URL_MD5 ${D211ADASWEB_LUA_FILESYSTEM_MD5_HASH}
    PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
    PATCH_COMMAND ${CMAKE_COMMAND} -E copy
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/luafilesystem/CMakeLists.txt" <SOURCE_DIR>/CMakeLists.txt
    CMAKE_ARGS
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
      "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
    LOG_DOWNLOAD ${THIRD_PARTY_LOGGING}
    LOG_UPDATE ${THIRD_PARTY_LOGGING}
    LOG_CONFIGURE ${THIRD_PARTY_LOGGING}
    LOG_BUILD ${THIRD_PARTY_LOGGING}
    LOG_TEST ${THIRD_PARTY_LOGGING}
    LOG_INSTALL ${THIRD_PARTY_LOGGING})
  ExternalProject_Get_Property(luafilesystem INSTALL_DIR)
  set(LUA_FILESYSTEM_INSTALL_DIR ${INSTALL_DIR})
  unset(INSTALL_DIR)
  link_directories("${LUA_FILESYSTEM_INSTALL_DIR}/lib")
  include_directories("${LUA_FILESYSTEM_INSTALL_DIR}/include")
  set(LUA_LIBRARIES "${LUA_LIBRARIES};${LUA_FILESYSTEM_INSTALL_DIR}/lib/libluafilesystem.a")
  add_dependencies(d211adasweb-c-library luafilesystem)

  # Lua SQLite Support
  if (${D211ADASWEB_LUA_SQLITE_VERSION} VERSION_EQUAL "0.9.3")
    set(LUA_SQLITE_FILENAME lsqlite3_fsl09w.zip)
  elseif (${D211ADASWEB_LUA_SQLITE_VERSION} VERSION_EQUAL "0.9.2")
    set(LUA_SQLITE_FILENAME lsqlite3_fsl09v.zip)
  elseif (${D211ADASWEB_LUA_SQLITE_VERSION} VERSION_EQUAL "0.9.1")
    set(LUA_SQLITE_FILENAME lsqlite3_fsl09t.zip)
  else()
    message(FATAL_ERROR "The Lua SQLite archive filename is unknown for version ${D211ADASWEB_LUA_SQLITE_VERSION}")
  endif()
  ExternalProject_Add(luasqlite
    URL "http://lua.sqlite.org/index.cgi/zip/${LUA_SQLITE_FILENAME}"
    URL_MD5 ${D211ADASWEB_LUA_SQLITE_MD5_HASH}
    PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
    PATCH_COMMAND ${CMAKE_COMMAND} -E copy
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/luasqlite/CMakeLists.txt" <SOURCE_DIR>/CMakeLists.txt
    CMAKE_ARGS
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
      "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
    LOG_DOWNLOAD ${THIRD_PARTY_LOGGING}
    LOG_UPDATE ${THIRD_PARTY_LOGGING}
    LOG_CONFIGURE ${THIRD_PARTY_LOGGING}
    LOG_BUILD ${THIRD_PARTY_LOGGING}
    LOG_TEST ${THIRD_PARTY_LOGGING}
    LOG_INSTALL ${THIRD_PARTY_LOGGING})
  ExternalProject_Get_Property(luasqlite INSTALL_DIR)
  set(LUA_SQLITE_INSTALL_DIR ${INSTALL_DIR})
  unset(INSTALL_DIR)
  link_directories("${LUA_SQLITE_INSTALL_DIR}/lib")
  set(LUA_LIBRARIES "${LUA_LIBRARIES};${LUA_SQLITE_INSTALL_DIR}/lib/libluasqlite.a")
  add_dependencies(d211adasweb-c-library luasqlite)

  # Lua XML Support
  if (${D211ADASWEB_LUA_XML_VERSION} VERSION_EQUAL "1.8.0")
    set(LUA_XML_FILENAME LuaXML_130610.zip)
  elseif (${D211ADASWEB_LUA_XML_VERSION} VERSION_EQUAL "1.7.4")
    set(LUA_XML_FILENAME LuaXML_101012.zip)
  else()
    message(FATAL_ERROR "The Lua XML archive filename is unknown for version ${D211ADASWEB_LUA_XML_VERSION}")
  endif()
  ExternalProject_Add(luaxml
# Old:
#    URL "http://viremo.eludi.net/LuaXML/${LUA_XML_FILENAME}"
#    URL_MD5 ${D211ADASWEB_LUA_XML_MD5_HASH}
#    PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
#
# TODO: find current sourde
# viremo.eludi.net does no longer exist
# An extended version is available at https://github.com/n1tehawk/LuaXML
# but the last commit there was in 2015
#
    URL "https://github.com/n1tehawk/LuaXML/archive/v1.8.0.zip"
    PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
#
# TODO: fix this patch command (needs someone with deeper CMake know how)
    PATCH_COMMAND ${CMAKE_COMMAND} -E copy
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/luaxml/CMakeLists.txt" <SOURCE_DIR>/CMakeLists.txt
    CMAKE_ARGS
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
      "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
    LOG_DOWNLOAD ${THIRD_PARTY_LOGGING}
    LOG_UPDATE ${THIRD_PARTY_LOGGING}
    LOG_CONFIGURE ${THIRD_PARTY_LOGGING}
    LOG_BUILD ${THIRD_PARTY_LOGGING}
    LOG_TEST ${THIRD_PARTY_LOGGING}
    LOG_INSTALL ${THIRD_PARTY_LOGGING})
  ExternalProject_Get_Property(luaxml INSTALL_DIR)
  set(LUA_XML_INSTALL_DIR ${INSTALL_DIR})
  unset(INSTALL_DIR)
  link_directories("${LUA_XML_INSTALL_DIR}/lib")
  set(LUA_LIBRARIES "${LUA_LIBRARIES};${LUA_XML_INSTALL_DIR}/lib/libluaxml.a")
  add_dependencies(d211adasweb-c-library luaxml)

  # SQLite Support
  string (REGEX MATCHALL "[0-9]+" SQLITE_VERSION_MATCHES ${D211ADASWEB_SQLITE_VERSION})
  list(GET SQLITE_VERSION_MATCHES 0 SQLITE_VERSION_MAJOR)
  list(GET SQLITE_VERSION_MATCHES 1 SQLITE_VERSION_MINOR)
  list(GET SQLITE_VERSION_MATCHES 2 SQLITE_VERSION_PATCH)
  set(SQLITE_FILE_VERSION ${SQLITE_VERSION_MAJOR}0${SQLITE_VERSION_MINOR}0${SQLITE_VERSION_PATCH}00)
  ExternalProject_Add(sqlite
    URL "http://www.sqlite.org/2015/sqlite-amalgamation-${SQLITE_FILE_VERSION}.zip"
    URL_MD5 ${D211ADASWEB_SQLITE_MD5_HASH}
    PREFIX "${D211ADASWEB_THIRD_PARTY_DIR}"
    PATCH_COMMAND ${CMAKE_COMMAND} -E copy
      "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sqlite/CMakeLists.txt" <SOURCE_DIR>/CMakeLists.txt
    CMAKE_ARGS
      "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
      "-DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>"
    LOG_DOWNLOAD ${THIRD_PARTY_LOGGING}
    LOG_UPDATE ${THIRD_PARTY_LOGGING}
    LOG_CONFIGURE ${THIRD_PARTY_LOGGING}
    LOG_BUILD ${THIRD_PARTY_LOGGING}
    LOG_TEST ${THIRD_PARTY_LOGGING}
    LOG_INSTALL ${THIRD_PARTY_LOGGING})
  ExternalProject_Get_Property(sqlite INSTALL_DIR)
  set(SQLITE_INSTALL_DIR ${INSTALL_DIR})
  unset(INSTALL_DIR)
  link_directories("${SQLITE_INSTALL_DIR}/lib")
  include_directories("${SQLITE_INSTALL_DIR}/include")
  set(LUA_LIBRARIES "${LUA_LIBRARIES};${SQLITE_INSTALL_DIR}/lib/libsqlite.a")
  add_dependencies(d211adasweb-c-library sqlite)

  # Link all the Lua libraries
  target_link_libraries(d211adasweb-c-library ${LUA_LIBRARIES})
endif()

if (D211ADASWEB_ENABLE_ZLIB)
  find_package(ZLIB)
  include_directories(${ZLIB_INCLUDE_DIRS})
  target_link_libraries(d211adasweb-c-library ${ZLIB_LIBRARIES})
endif()

# The web server executable
if (D211ADASWEB_ENABLE_SERVER_EXECUTABLE)
    add_executable(d211adasweb-c-executable main.c)
    set_target_properties(d211adasweb-c-executable PROPERTIES
        EXPORT_NAME "server"
        OUTPUT_NAME "d211adasweb"
    )
    if (D211ADASWEB_INSTALL_EXECUTABLE)
        install(
            TARGETS d211adasweb-c-executable
            EXPORT ${PROJECT_NAME}-targets
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            COMPONENT server)
    endif()
    target_include_directories(
        d211adasweb-c-executable PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
    target_link_libraries(d211adasweb-c-executable d211adasweb-c-library)
    if (LIBRT_FOUND)
        target_link_libraries(d211adasweb-c-executable LIBRT::LIBRT)
    endif()
endif()

if (D211ADASWEB_ENABLE_LUA)
  add_library(lua-library third_party/lfs.c third_party/lsqlite3.c third_party/LuaXML_lib.c third_party/sqlite3.c)
  set_target_properties(lua-library PROPERTIES
    OUTPUT_NAME "lua-library"
    VERSION ${D211ADASWEB_VERSION}
    SOVERSION ${D211ADASWEB_VERSION}
  )
  target_include_directories(
    lua-library PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src/third_party/lua-5.2.4>)
  install(
    TARGETS lua-library
    EXPORT ${PROJECT_NAME}-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    COMPONENT lua-library
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()

# The C++ API library
if (D211ADASWEB_ENABLE_CXX)
  add_library(d211adasweb-cpp ${LIB_TYPE} D211adasServer.cpp)
  set_target_properties(d211adasweb-cpp PROPERTIES
    EXPORT_NAME "d211adasweb-cpp"
    OUTPUT_NAME "d211adasweb-cpp"
    VERSION ${D211ADASWEB_VERSION}
    SOVERSION ${D211ADASWEB_VERSION}
  )
  if (BUILD_SHARED_LIBS)
    target_compile_definitions(d211adasweb-cpp PRIVATE D211ADASWEB_CXX_DLL_EXPORTS INTERFACE D211ADASWEB_CXX_DLL_IMPORTS)
  endif()
  target_link_libraries(
    d211adasweb-cpp PUBLIC
	d211adasweb-c-library)
  target_include_directories(
    d211adasweb-cpp PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>)
  install(
    TARGETS d211adasweb-cpp
    EXPORT ${PROJECT_NAME}-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    COMPONENT d211adasweb-cpp
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES
    ${PROJECT_SOURCE_DIR}/include/D211adasServer.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    COMPONENT d211adasweb-cpp)
endif()

# Configure lookup behavior in d211adasweb config

if(LIBDL_FOUND)
  set(LOOKUP_LIBDL TRUE PARENT_SCOPE)
else()
  set(LOOKUP_LIBDL FALSE PARENT_SCOPE)
endif()

if(LIBRT_FOUND)
  set(LOOKUP_LIBRT TRUE PARENT_SCOPE)
else()
  set(LOOKUP_LIBRT FALSE PARENT_SCOPE)
endif()

if(WINSOCK_FOUND)
  set(LOOKUP_WINSOCK TRUE PARENT_SCOPE)
else()
  set(LOOKUP_WINSOCK FALSE PARENT_SCOPE)
endif()
