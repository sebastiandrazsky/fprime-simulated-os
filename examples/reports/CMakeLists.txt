####
# CMakeLists.txt:
#
# One executable for each report. run.py builds and runs them.
####
function(add_report REPORT TEST)
    register_fprime_executable(
        "${TEST}"
      SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/${REPORT}/${TEST}.cpp"
      DEPENDS
        Os
        ${ARGN}
    )
endfunction()

add_report(3888 SendClosedRace Drv_TcpClient)
add_report(3993 ReconnectRace Drv_TcpClient)
add_report(4513 DirectoryRace)
add_report(5198 RemoveRace Svc_FileWorker)
add_report(5435 RecvOnReused Drv_Ip)
add_report(5564 BlockingSendRace Os_Generic_PriorityMemQueue_Implementation)
add_report(5569 HashRace)
add_report(5651-open OpenCloseRace Drv_TcpClient)
add_report(5651-tlm GetRace Svc_TlmPacketizer)
add_report(5906 CancelRace Svc_WasmSequencer)
add_report(6057 SendClosesNew Drv_Ip)
add_report(6295 EnableWakes Os_Generic_PriorityMemQueue_Implementation)
