/*
 * wMntA3100 - common definitions for apps-wmnt
 *
 * Version:  V0.01
 * Date:     2026-12-11
 * ChangeLog:
 *   V0.01 (2026-12-11): Temporary minimal build. Removed all BLE/key features
 *                       and their source files; removed the two bluetooth/
 *                       includes below so main.h only provides the version
 *                       macro (the sole shared definition).
 *   V3.13 (2026-12-11): App version bumped for test_key V1.3 (500ms global
 *                       scan freeze after a click; fixes over-sensitive keys).
 *   V3.12 (2026-12-11): App version bumped for wmnt_thread V3.12 (BLE sources
 *                       moved to bluetooth/ + UP/DOWN TXPOWER increment logic).
 *   V3.11 (2026-12-11): App version bumped for wmnt_thread V3.11 (click
 *                       display names now "UP"/"DOWN", business semantics).
 *   V3.10 (2026-12-11): App version bumped for wmnt_thread V3.10 (key-id
 *                       macros renamed to TEST_KEY_UP/DOWN).
 *   V3.9 (2026-12-10): App version bumped for wmnt_thread V3.9 (test_key click
 *                      queue + 10ms loop, ble_at V3.9 SRDATA in configure).
 *   V3.8 (2026-12-10): App version bumped for wmnt_thread V3.8 (L2/L5 key
 *                      polling thread added via new wmnt_key module).
 *   V3.7 (2026-12-09): App version bumped for wmnt_thread V3.7 (startup local-
 *                      name print + periodic TXPOWER refresh every 15s).
 *   V3.6 (2026-12-09): App version bumped for ble_at V3.6 (GVER query API +
 *                      update_txpower into AdvData last byte).
 *   V3.5 (2026-12-08): App version bumped for ble_at V3.5 (TXPOWER +
 *                      advertising APIs, MAC first-3-bytes reversed).
 *   V3.2 (2026-12-07): App version bumped for local-name auto-config.
 *   V1.5 (2026-12-02): Created. WMNT_APP_VERSION moved here from wmnt_thread.c
 *                      so all source files share one version definition.
 */

#ifndef __WMNT_MAIN_H__
#define __WMNT_MAIN_H__

/* Application version string, shared by all source files. */
#define WMNT_APP_VERSION "V0.01"

#endif /* __WMNT_MAIN_H__ */
