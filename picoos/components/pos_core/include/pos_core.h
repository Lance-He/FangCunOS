/*
 * PicoOS kernel primitives (L2). Umbrella header.
 *
 * Services and, later, apps use these instead of FreeRTOS. Everything is built on
 * the small port layer in src/pos_port.h, which has two back ends: FreeRTOS on the
 * device and pthreads on the host, so the same logic is unit-tested on a PC.
 * Contract: docs/03_design/M1_实施规格.md §6. Do not change these headers without
 * updating the spec.
 *
 * None of these functions may be called from an interrupt handler.
 */
#pragma once

#include "pos_check.h"
#include "pos_log.h"
#include "pos_mq.h"
#include "pos_mutex.h"
#include "pos_pubsub.h"
#include "pos_record.h"
#include "pos_status.h"
#include "pos_thread.h"
#include "pos_timer.h"
