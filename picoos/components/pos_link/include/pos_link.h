/*
 * pos_link: the PicoLink server (M4, docs/03_design/M4_PicoLink_设计.md §4.1,
 * protocol docs/03_design/M4_PicoLink_协议.md). Implemented by session S1.
 * CONTRACT: change only through the design owner.
 *
 * It runs by itself: after pos_link_init() it watches PosSettingLink and the Wi-Fi
 * state (pos_net_status) and starts / stops the HTTP server (TCP 7880) and the
 * discovery responder (UDP 7881).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_LINK_HTTP_PORT 7880
#define POS_LINK_DISCOVERY_PORT 7881
#define POS_LINK_PROTO 1
#define POS_LINK_HOSTS_MAX 4

/// Start the watcher thread. Called once by main after pos_services_start_runtime().
esp_err_t pos_link_init(void);

typedef struct {
    bool enabled;          ///< PosSettingLink
    bool running;          ///< server listening (enabled and Wi-Fi connected)
    char ip[16];           ///< "192.168.1.23" while running, else ""
    uint16_t port;         ///< POS_LINK_HTTP_PORT
    uint8_t paired_hosts;  ///< 0..POS_LINK_HOSTS_MAX
    bool client_active;    ///< PC connection mode: an authorised request (a /hello with a token counts) in the last 20 s
} PosLinkStatus;

/// For the desktop's "电脑连接" page. Any thread.
void pos_link_status(PosLinkStatus* out);

/// Forget every paired computer (NVS picoos_link). Any thread.
esp_err_t pos_link_unpair_all(void);

#ifdef __cplusplus
}
#endif
