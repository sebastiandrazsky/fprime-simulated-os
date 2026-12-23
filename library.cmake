####
# library.cmake:
#
# F Prime library that runs a deployment on the development host in virtual time under a seeded schedule. A build that
# is generated with -DFPRIME_USE_SIMULATED_OS=ON uses it. In any other build it only adds its unit tests.
####
option(FPRIME_USE_SIMULATED_OS "Run deployments in virtual time under a seeded schedule" OFF)
if (FPRIME_USE_SIMULATED_OS AND NOT FPRIME_USE_POSIX)
    message(FATAL_ERROR "FPRIME_USE_SIMULATED_OS needs a build for the development host, not for ${FPRIME_PLATFORM}")
endif()
if (FPRIME_USE_SIMULATED_OS OR BUILD_TESTING)
    if (NOT IS_DIRECTORY "${FPRIME_FRAMEWORK_PATH}/Os/Posix/selection")
        message(FATAL_ERROR "fprime-simulated-os needs an F Prime that has https://github.com/nasa/fprime/pull/6456")
    endif()
    add_fprime_subdirectory("${CMAKE_CURRENT_LIST_DIR}/fprime-simulated-os/Os/Simulated")
endif()
