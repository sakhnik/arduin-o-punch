#pragma once

#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Filled at runtime, before bt_enable() */
extern struct bt_uuid_128 shell_svc_uuid;
extern struct bt_uuid_128 shell_stdin_uuid;
extern struct bt_uuid_128 shell_stdout_uuid;

int shell_svc_notify(struct bt_conn *conn, const void *data, uint16_t len);

/* Implemented in Bluetooth.cpp */
void shell_svc_on_stdin(const uint8_t *data, uint16_t len);

#ifdef __cplusplus
}
#endif
