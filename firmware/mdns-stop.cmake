# esp-protocols mDNS 1.14.0 (ESP32) and 1.15.1 (S3) have identical mdns_service.c.
# A full queue makes service_task_stop delete a worker that may still own an RX pbuf.
# Compile a build-local copy so the component manager can still verify its download.
idf_component_get_property(_mdns_lib espressif__mdns COMPONENT_LIB)
get_target_property(_mdns_sources ${_mdns_lib} SOURCES)
set(_mdns_file "${CMAKE_CURRENT_LIST_DIR}/managed_components/espressif__mdns/mdns_service.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_mdns_file}")
file(SHA256 "${_mdns_file}" _mdns_hash)
if(NOT _mdns_file IN_LIST _mdns_sources OR
   NOT _mdns_hash STREQUAL "c58a60d91334b5989d078c349338a42fa3b483b6d54eedd9e0fb50f26ca373e9")
    message(FATAL_ERROR "Review the mDNS stop handshake against the new component")
endif()
file(READ "${_mdns_file}" _mdns)
# The caller owns the stop marker on its stack until the worker acknowledges it.
# Wait for one slot if full. The worker finishes its action before taking STOP.
string(REPLACE [=[        if (xQueueSend(s_action_queue, &a, (TickType_t)0) != pdPASS) {
            s_service_task_handle = NULL;
        }]=] [=[        while (xQueueSendToFront(s_action_queue, &a, portMAX_DELAY) != pdPASS) {
            // Never delete a worker that still owns a received packet.
        }]=] _mdns "${_mdns}")
# STOP now leaves queued actions for free_action(). TX packets belong to the TX
# list until sent. Skip 1.14.0's second free, as 1.15.1 already does internally.
string(REPLACE "        mdns_priv_send_action(action, ACTION_CLEANUP);"
               "        // mdns_priv_clear_tx_queue owns pending TX packets." _mdns "${_mdns}")
set(_mdns_output "${CMAKE_CURRENT_BINARY_DIR}/mdns_service.c")
file(WRITE "${_mdns_output}" "${_mdns}")
list(REMOVE_ITEM _mdns_sources "${_mdns_file}")
list(APPEND _mdns_sources "${_mdns_output}")
set_property(TARGET ${_mdns_lib} PROPERTY SOURCES "${_mdns_sources}")
