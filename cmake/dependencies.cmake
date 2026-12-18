include(FetchContent)

set(FETCHCONTENT_QUIET ON)
set(BMS_DEP_BASE "https://github.com")

function(bms_force name value)
  set(${name} ${value} CACHE INTERNAL "")
endfunction()

set(BMS_SAVED_BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)
bms_force(BUILD_TESTING OFF)
bms_force(SKIP_INSTALL_ALL ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

bms_force(ZLIB_COMPAT ON)
bms_force(ZLIBNG_ENABLE_TESTS OFF)
bms_force(WITH_GTEST OFF)
bms_force(WITH_GZFILEOP OFF)
bms_force(WITH_FUZZERS OFF)
bms_force(WITH_BENCHMARKS OFF)
bms_force(WITH_BENCHMARK_APPS OFF)
bms_force(WITH_AVX512 OFF)
bms_force(WITH_AVX512VNNI OFF)
bms_force(WITH_VPCLMULQDQ OFF)
bms_force(WITH_CRC32_CHORBA OFF)
bms_force(INSTALL_UTILS OFF)

FetchContent_Declare(zlib
  URL ${BMS_DEP_BASE}/zlib-ng/zlib-ng/archive/refs/tags/2.3.3.tar.gz
  URL_HASH SHA256=f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1
  OVERRIDE_FIND_PACKAGE
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(zlib)
if(TARGET zlibstatic)
  set(BMS_ZLIB_TARGET zlibstatic)
elseif(TARGET zlib-ng)
  set(BMS_ZLIB_TARGET zlib-ng)
else()
  set(BMS_ZLIB_TARGET zlib)
endif()
get_target_property(BMS_ZLIB_REAL ${BMS_ZLIB_TARGET} ALIASED_TARGET)
if(NOT BMS_ZLIB_REAL)
  set(BMS_ZLIB_REAL ${BMS_ZLIB_TARGET})
endif()
if(MSVC)
  target_compile_options(${BMS_ZLIB_REAL} PRIVATE $<$<CONFIG:Release>:/O2>)
endif()
if(NOT TARGET ZLIB::ZLIB)
  add_library(ZLIB::ZLIB ALIAS ${BMS_ZLIB_REAL})
endif()
set(BMS_ZLIB_INCLUDE_DIRS ${zlib_BINARY_DIR} ${zlib_SOURCE_DIR})
bms_force(ZLIB_INCLUDE_DIR "${zlib_BINARY_DIR};${zlib_SOURCE_DIR}")
bms_force(ZLIB_INCLUDE_DIRS "${zlib_BINARY_DIR};${zlib_SOURCE_DIR}")
bms_force(ZLIB_LIBRARY ${BMS_ZLIB_TARGET})
bms_force(ZLIB_LIBRARIES ${BMS_ZLIB_TARGET})

bms_force(BUILD_CURL_EXE OFF)
bms_force(BUILD_STATIC_LIBS ON)
bms_force(BUILD_LIBCURL_DOCS OFF)
bms_force(BUILD_MISC_DOCS OFF)
bms_force(ENABLE_CURL_MANUAL OFF)
bms_force(BUILD_EXAMPLES OFF)
bms_force(CURL_DISABLE_INSTALL ON)
bms_force(CURL_ENABLE_EXPORT_TARGET OFF)
bms_force(PICKY_COMPILER OFF)
bms_force(CURL_DROP_UNUSED ON)
bms_force(CURL_USE_PKGCONFIG OFF)
bms_force(CURL_USE_LIBPSL OFF)
bms_force(CURL_USE_LIBSSH2 OFF)
bms_force(CURL_USE_LIBSSH OFF)
bms_force(CURL_USE_GSSAPI OFF)
bms_force(USE_LIBIDN2 OFF)
bms_force(USE_WIN32_IDN OFF)
bms_force(USE_NGTCP2 OFF)
bms_force(USE_NGHTTP2 OFF)
bms_force(CURL_BROTLI OFF)
bms_force(CURL_ZSTD OFF)
bms_force(CURL_ZLIB ON)
bms_force(ENABLE_ARES OFF)
bms_force(ENABLE_UNIX_SOCKETS OFF)
bms_force(USE_WIN32_LDAP OFF)
foreach(feature
    ALTSVC AWS DICT DOH FILE FTP GOPHER IMAP LDAP LDAPS MQTT POP3 RTSP SMTP
    TELNET TFTP IPFS WEBSOCKETS MIME FORM_API NETRC HSTS KERBEROS_AUTH
    NEGOTIATE_AUTH DIGEST_AUTH GETOPTIONS LIBCURL_OPTION PROGRESS_METER
    SHA512_256 BINDLOCAL HEADERS_API COOKIES HTTPSIG)
  bms_force(CURL_DISABLE_${feature} ON)
endforeach()
if(WIN32)
  bms_force(CURL_USE_SCHANNEL ON)
  bms_force(CURL_USE_OPENSSL OFF)
  bms_force(CURL_WINDOWS_SSPI ON)
elseif(NOT APPLE)
  add_compile_definitions(MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD)
  bms_force(ENABLE_PROGRAMS OFF)
  bms_force(ENABLE_TESTING OFF)
  bms_force(GEN_FILES OFF)
  bms_force(MBEDTLS_FATAL_WARNINGS OFF)
  bms_force(USE_STATIC_MBEDTLS_LIBRARY ON)
  bms_force(USE_SHARED_MBEDTLS_LIBRARY OFF)
  bms_force(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON)

  FetchContent_Declare(mbedtls
    URL ${BMS_DEP_BASE}/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2
    URL_HASH SHA256=a7e8bcbec0e6f761b4af24f25677626b35f762f68eef79c08677a363212d11f6
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(mbedtls)

  bms_force(CURL_USE_OPENSSL OFF)
  bms_force(CURL_USE_MBEDTLS ON)
  bms_force(CURL_CA_BUNDLE none)
  bms_force(CURL_CA_PATH none)
  bms_force(HAVE_MBEDTLS_DES_CRYPT_ECB 0)
  bms_force(MBEDTLS_INCLUDE_DIR "${mbedtls_SOURCE_DIR}/include")
  bms_force(MBEDTLS_LIBRARY mbedtls)
  bms_force(MBEDX509_LIBRARY mbedx509)
  bms_force(MBEDCRYPTO_LIBRARY mbedcrypto)
endif()

if(APPLE)
  find_package(CURL REQUIRED)
else()
  FetchContent_Declare(curl
    URL ${BMS_DEP_BASE}/curl/curl/releases/download/curl-8_23_0/curl-8.23.0.tar.xz
    URL_HASH SHA256=8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(curl)
endif()

bms_force(JSON_BuildTests OFF)
bms_force(JSON_Install OFF)
bms_force(JSON_ImplicitConversions OFF)

FetchContent_Declare(nlohmann_json
  URL ${BMS_DEP_BASE}/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(nlohmann_json)

if(NOT WIN32)
  bms_force(SDL_SHARED OFF)
  bms_force(SDL_STATIC ON)
  bms_force(SDL_TEST_LIBRARY OFF)
  bms_force(SDL_EXAMPLES OFF)
  bms_force(SDL_INSTALL OFF)
  foreach(subsystem CAMERA JOYSTICK HAPTIC HIDAPI SENSOR POWER GPU RENDER VULKAN METAL)
    bms_force(SDL_${subsystem} OFF)
  endforeach()

  FetchContent_Declare(sdl3
    URL ${BMS_DEP_BASE}/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
    URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(sdl3)
endif()

FetchContent_Declare(miniaudio
  URL ${BMS_DEP_BASE}/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz
  URL_HASH SHA256=838ba55a21c9142adf7b76bdc4351e5cd8b7ae128f46b25ec25f94ae9969c600
  SOURCE_SUBDIR bms-none
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(miniaudio)
add_library(miniaudio STATIC ${miniaudio_SOURCE_DIR}/miniaudio.c)
target_include_directories(miniaudio PUBLIC ${miniaudio_SOURCE_DIR})
target_compile_definitions(miniaudio PUBLIC MA_NO_DECODING MA_NO_ENCODING MA_NO_GENERATION MA_NO_RESOURCE_MANAGER
                                            MA_NO_NODE_GRAPH MA_NO_ENGINE)
if(MSVC)
  target_compile_options(miniaudio PRIVATE /W0)
else()
  target_compile_options(miniaudio PRIVATE -w)
endif()
if(APPLE)
  target_link_libraries(miniaudio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(miniaudio PUBLIC ${CMAKE_DL_LIBS} Threads::Threads m)
endif()

FetchContent_Declare(ffmpeg
  URL ${BMS_DEP_BASE}/FFmpeg/FFmpeg/archive/refs/tags/n9.1.tar.gz
  URL_HASH SHA256=0ac7c9b9806b58eda00a528dcba316a2f33d291d949438900efa811d04b051bd
  SOURCE_SUBDIR bms-none
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(ffmpeg)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/ffmpeg ${CMAKE_BINARY_DIR}/bms-ffmpeg EXCLUDE_FROM_ALL)

set(BUILD_SHARED_LIBS ${BMS_SAVED_BUILD_SHARED_LIBS})

set(BMS_CURL_TARGET CURL::libcurl_static)
if(NOT TARGET ${BMS_CURL_TARGET})
  set(BMS_CURL_TARGET CURL::libcurl)
endif()

set(BMS_SDL3_TARGET SDL3::SDL3-static)
if(NOT TARGET ${BMS_SDL3_TARGET})
  set(BMS_SDL3_TARGET SDL3::SDL3)
endif()
