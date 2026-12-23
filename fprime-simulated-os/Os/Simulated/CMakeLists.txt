####
# CMakeLists.txt:
#
# Os implementations that run a deployment in virtual time under a seeded schedule: see docs/sdd.md. They are chosen
# for the whole build with -DFPRIME_USE_SIMULATED_OS=ON and never otherwise.
#
# Derived from the build files of F Prime (https://github.com/nasa/fprime) and changed for this library.
####
restrict_platforms(Posix)
add_custom_target("${FPRIME_CURRENT_MODULE}")

# Execution model. It knows neither F Prime's Os classes nor the host.
register_fprime_module(
    Os_Simulated_Kernel
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Context.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/Kernel.cpp"
  HEADERS
    "${CMAKE_CURRENT_LIST_DIR}/Context.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/Kernel.hpp"
  DEPENDS
    Fw_Types
    ${CMAKE_THREAD_LIBS_INIT}
    "$<$<PLATFORM_ID:Linux>:-ldl>"
)

# Host functions that deployments call around the Os layer. An executable that links this module uses them.
register_fprime_module(
    Os_Simulated_Host
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Host.cpp"
  HEADERS
    "${CMAKE_CURRENT_LIST_DIR}/Host.hpp"
  DEPENDS
    Fw_Types
    Os_Simulated_Kernel
)

register_os_implementation("Task" Simulated Os_Simulated_Host Os_Simulated_Kernel Os_Posix_Models)
register_os_implementation("Mutex;ConditionVariable" Simulated Os_Simulated_Kernel)
register_os_implementation("CountingSemaphore" Simulated Os_Simulated_Kernel)

register_fprime_module(
    Os_File_Simulated_Implementation
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/Directory.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/File.cpp"
  HEADERS
    "${CMAKE_CURRENT_LIST_DIR}/Directory.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/File.hpp"
  DEPENDS
    Fw_Types
    Os_File_Posix_Implementation
    Os_Simulated_Host
    Os_Simulated_Kernel
)

####
# Supply an implementation of an Os package whose code is in another module.
#
# PACKAGE: name of the package, e.g. File
# CODE: module that holds the code of the implementation
# ARGN: headers that select the implementation
####
function(register_simulated_choice PACKAGE CODE)
    register_fprime_implementation("Os_${PACKAGE}_Simulated" IMPLEMENTS "Os_${PACKAGE}" INTERFACE
        CONFIGURATION_HEADERS ${ARGN})
    target_link_libraries("Os_${PACKAGE}_Simulated" INTERFACE "${CODE}")
    append_list_property("${CODE}" TARGET "Os_${PACKAGE}_Simulated" PROPERTY FPRIME_DEPENDENCIES)
endfunction()

# The files are those of the host, except that their free space comes from the host model
register_simulated_choice(File Os_File_Simulated_Implementation
    "${CMAKE_CURRENT_LIST_DIR}/selection/FileSelection.hpp"
    "${FPRIME_FRAMEWORK_PATH}/Os/Posix/selection/FileSystemSelection.hpp"
    "${CMAKE_CURRENT_LIST_DIR}/selection/DirectorySelection.hpp"
)
# The load of the host must not appear in telemetry
register_simulated_choice(Cpu Os_Cpu_Stub_Implementation
    "${FPRIME_FRAMEWORK_PATH}/Os/Stub/selection/CpuSelection.hpp")
register_simulated_choice(Memory Os_Memory_Stub_Implementation
    "${FPRIME_FRAMEWORK_PATH}/Os/Stub/selection/MemorySelection.hpp")

if (FPRIME_USE_SIMULATED_OS)
    # Overrides the choices of the platform, which was processed before the libraries
    register_fprime_config(
        Os_Simulated_Choice
      CHOOSES_IMPLEMENTATIONS
        Os_CountingSemaphore_Simulated
        Os_Cpu_Simulated
        Os_File_Simulated
        Os_Memory_Simulated
        Os_Mutex_Simulated
        Os_RawTime_Posix # reads the clock of the host model
        Os_Task_Simulated
      INTERFACE
    )
    # The project is processed after its libraries, so its own choices win. Tasks of one implementation that wait for
    # mutexes of another would hang.
    get_property(CHOICES GLOBAL PROPERTY FPRIME_BASE_CHOSEN_IMPLEMENTATIONS)
    foreach (CHOICE IN LISTS CHOICES)
        get_property(PACKAGE GLOBAL PROPERTY "FPRIME_${CHOICE}_IMPLEMENTS")
        if (PACKAGE MATCHES "^Os_(Task|Mutex|CountingSemaphore)$")
            set("CHOICE_${PACKAGE}" "${CHOICE}")
        endif()
    endforeach()
    foreach (PACKAGE Os_Task Os_Mutex Os_CountingSemaphore)
        if (DEFINED "CHOICE_${PACKAGE}" AND NOT "${CHOICE_${PACKAGE}}" STREQUAL "${PACKAGE}_Simulated")
            message(FATAL_ERROR "The project chooses ${CHOICE_${PACKAGE}} after this library chose ${PACKAGE}_Simulated. "
                                "Leave that choice out of the build when FPRIME_USE_SIMULATED_OS is ON.")
        endif()
    endforeach()
endif()

# -----------------------------------------
### Test Section
# -----------------------------------------
# These tests define the world outside the processor. With this option the host model does so in every executable.
if (NOT FPRIME_USE_SIMULATED_OS)
    register_fprime_ut(
        SimulatedKernelTest
      SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/KernelTests.cpp"
      DEPENDS
        Fw_Types
        Os_Simulated_Kernel
    )
endif()
if (TARGET SimulatedKernelTest)
    target_compile_definitions(SimulatedKernelTest PRIVATE "SIMULATED_TOOLS=\"${CMAKE_CURRENT_LIST_DIR}/tools\"")
endif()
register_fprime_ut(
    SimulatedHostTest
  SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/test/ut/HostTests.cpp"
  DEPENDS
    Fw_Types
    Os_File_Simulated_Implementation
    Os_Simulated_Host
    Os_Simulated_Kernel
    Os_Task_Simulated_Implementation
)
register_fprime_ut(
    SimulatedRawTimeTest
  SOURCES
    "${FPRIME_FRAMEWORK_PATH}/Os/test/ut/rawtime/CommonTests.cpp"
    "${FPRIME_FRAMEWORK_PATH}/Os/test/ut/rawtime/RawTimeRules.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/test/ut/RawTimeTests.cpp"
  DEPENDS
    Fw_Types
    Os_Simulated_Host
    Os_Simulated_Kernel
    STest
)
# The rules of the other services use several services at once, which must all be simulated. With this option the test
# executables of the platform run them on the simulated implementations: see docs/sdd.md for the list. The condition
# variable rules need an executable of their own, because PosixConditionTests uses threads besides Os::Task.
if (FPRIME_USE_SIMULATED_OS)
    register_fprime_ut(
        SimulatedConditionTest
      SOURCES
        "${FPRIME_FRAMEWORK_PATH}/Os/test/ut/condition/CommonTests.cpp"
        "${FPRIME_FRAMEWORK_PATH}/Os/test/ut/condition/ConditionRules.cpp"
      DEPENDS
        Fw_Types
        STest
    )
endif()
# The common rules convert implicitly
foreach (TEST SimulatedConditionTest SimulatedRawTimeTest)
    if (TARGET "${TEST}")
        target_compile_options("${TEST}" PRIVATE -Wno-conversion)
    endif()
endforeach()
