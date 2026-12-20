/*
 * FangCunOS kernel primitives (L2). Umbrella header.
 *
 * Services and, later, apps use these instead of FreeRTOS. Everything is built on
 * the small port layer in src/fc_port.h, which has two back ends: FreeRTOS on the
 * device and pthreads on the host, so the same logic is unit-tested on a PC.
 * Contract: docs/03_design/M1_实施规格.md §6. Do not change these headers without
 * updating the spec.
 *
 * None of these functions may be called from an interrupt handler.
 */
#pragma once

#include "fc_check.h"
#include "fc_log.h"
#include "fc_mq.h"
#include "fc_mutex.h"
#include "fc_pubsub.h"
#include "fc_record.h"
#include "fc_status.h"
#include "fc_thread.h"
#include "fc_timer.h"
