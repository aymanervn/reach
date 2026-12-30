#ifndef REACH_SERVICE_CLIENT_WIN32_H
#define REACH_SERVICE_CLIENT_WIN32_H

#include "reach/protocol/reach_service_protocol.h"

reach_result reach_service_send_request(const reach_service_request *request,
                                        reach_service_response *out_response,
                                        const uint64_t *targets = nullptr);

#endif
