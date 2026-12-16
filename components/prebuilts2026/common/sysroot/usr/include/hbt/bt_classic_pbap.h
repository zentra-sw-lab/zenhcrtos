/**
 * @file bt_classic_pbap.h
 * @brief Classic Bluetooth PBAP client interface.
 */

#ifndef BT_CLASSIC_PBAP_H
#define BT_CLASSIC_PBAP_H

#include "bt_api_types.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BT_PBAP_ITEM_TYPE_NAME = 0,
    BT_PBAP_ITEM_TYPE_DIAL = 1,
    BT_PBAP_ITEM_TYPE_ANSWERED = 2,
    BT_PBAP_ITEM_TYPE_MISSED = 3,
} bt_pbap_item_type_t;

typedef struct {
    bt_pbap_item_type_t type;
    const char *name;
    size_t name_len;
    const char *phone_num;
    size_t phone_num_len;
    const char *date;
    size_t date_len;
} bt_pbap_item_t;

typedef void (*bt_pbap_item_callback_t)(const bt_addr_t *addr,
                                        const bt_pbap_item_t *item,
                                        void *user_data);

int bt_pbap_pull_phonebook(const bt_addr_t *addr,
                           bt_pbap_item_callback_t callback,
                           void *user_data,
                           uint32_t timeout_ms);

int bt_pbap_pull_call_history(const bt_addr_t *addr,
                              bt_pbap_item_callback_t callback,
                              void *user_data,
                              uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* BT_CLASSIC_PBAP_H */
