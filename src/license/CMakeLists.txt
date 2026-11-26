# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 Shin-plaster

# ScoreSyncLicense: the platform side of the trial and the license (OS encryption of the stored records, where they
# are stored, the identity of the computer, and the manager that ties them to the logic in src/core/license).
#
# Kept out of ScoreSyncCore because it calls the operating system directly (DPAPI on Windows; the Keychain on macOS
# later): an exception to the "no platform API" rule that the owner approved on 2026-11-26, confined to this folder.
#
# Like the core, this is an INTERFACE library that carries sources. It does not link the core itself (that would add
# the core's sources twice to a consumer that also links the core); consumers call tss_link_license() AFTER
# tss_link_core().

add_library(ScoreSyncLicense INTERFACE)

target_sources(ScoreSyncLicense INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseClient.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseClient.h
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseManager.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseManager.h
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseStorage.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseStorage.h
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseSync.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/LicenseSync.h
    ${CMAKE_CURRENT_SOURCE_DIR}/MachineIdentity.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MachineIdentity.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ProtectedData.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ProtectedData.h
    ${CMAKE_CURRENT_SOURCE_DIR}/ServerConfig.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ServerConfig.h
)

if(WIN32)
    target_link_libraries(ScoreSyncLicense INTERFACE crypt32)
endif()

# Development builds: a local license server (dev: wrangler dev on 127.0.0.1:8787) or the staging server (staging:
# api-staging, Polar sandbox). Both trust the development key only and keep their records apart. Never for a release.
if(TSS_LICENSE_SERVER STREQUAL "dev")
    message(WARNING "TSS_LICENSE_SERVER=dev: this build talks to a local license server and trusts the development key only")
    target_compile_definitions(ScoreSyncLicense INTERFACE TSS_LICENSE_DEV_SERVER=1)
elseif(TSS_LICENSE_SERVER STREQUAL "staging")
    message(WARNING "TSS_LICENSE_SERVER=staging: this build talks to the staging license server and trusts the development key only")
    target_compile_definitions(ScoreSyncLicense INTERFACE TSS_LICENSE_DEV_SERVER=1 TSS_LICENSE_STAGING_SERVER=1)
elseif(NOT TSS_LICENSE_SERVER STREQUAL "production")
    message(FATAL_ERROR "TSS_LICENSE_SERVER must be production, staging or dev")
endif()

function(tss_link_license target)
    target_link_libraries(${target} PRIVATE ScoreSyncLicense)
endfunction()
