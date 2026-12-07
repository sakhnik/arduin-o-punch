/* In C because Zephyr's GATT macros rely on compound literals */
#include "ShellService.h"
#include <zephyr/bluetooth/gatt.h>

struct bt_uuid_128 shell_svc_uuid = { .uuid = { BT_UUID_TYPE_128 } };
struct bt_uuid_128 shell_stdin_uuid = { .uuid = { BT_UUID_TYPE_128 } };
struct bt_uuid_128 shell_stdout_uuid = { .uuid = { BT_UUID_TYPE_128 } };

static ssize_t on_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                        const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
    if (flags & BT_GATT_WRITE_FLAG_PREPARE) {
        return 0;
    }
    if (len) {
        shell_svc_on_stdin(buf, len);
    }
    return len;
}

BT_GATT_SERVICE_DEFINE(shell_svc,
    BT_GATT_PRIMARY_SERVICE(&shell_svc_uuid),
    BT_GATT_CHARACTERISTIC(&shell_stdin_uuid.uuid, BT_GATT_CHRC_WRITE,
                           BT_GATT_PERM_WRITE, NULL, on_write, NULL),
    BT_GATT_CUD("stdin", BT_GATT_PERM_READ),
    BT_GATT_CHARACTERISTIC(&shell_stdout_uuid.uuid, BT_GATT_CHRC_NOTIFY,
                           BT_GATT_PERM_NONE, NULL, NULL, NULL),
    BT_GATT_CCC(NULL, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
    BT_GATT_CUD("stdout", BT_GATT_PERM_READ),
);

int shell_svc_notify(struct bt_conn *conn, const void *data, uint16_t len)
{
    /* attrs[5] is the stdout characteristic value */
    const struct bt_gatt_attr *attr = &shell_svc.attrs[5];

    if (!bt_gatt_is_subscribed(conn, attr, BT_GATT_CCC_NOTIFY)) {
        return -EACCES;
    }
    return bt_gatt_notify(conn, attr, data, len);
}
