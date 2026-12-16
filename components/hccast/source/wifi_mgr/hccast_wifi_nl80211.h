#ifndef _HCCAST_WIFI_NL80211_H_
#define _HCCAST_WIFI_NL80211_H_

/**
 * @brief Set wireless interface to monitor mode using nl80211
 * 
 * @param ifname Interface name (e.g., "wlan0")
 * @return 0 on success, negative value on failure
 */
int hccast_nl80211_set_monitor_mode(const char *ifname);

/**
 * @brief Set wireless interface to managed (infrastructure) mode using nl80211
 * 
 * @param ifname Interface name (e.g., "wlan0")
 * @return 0 on success, negative value on failure
 */
int hccast_nl80211_set_managed_mode(const char *ifname);

/**
 * @brief Set wireless channel using nl80211
 * 
 * @param ifname Interface name (e.g., "wlan0")
 * @param channel Channel number (1-14 for 2.4GHz, 36-165 for 5GHz)
 * @return 0 on success, negative value on failure
 */
int hccast_nl80211_set_channel(const char *ifname, int channel);

/**
 * @brief Convert frequency to channel number
 * 
 * @param freq Frequency in MHz
 * @return Channel number, or 0 if invalid frequency
 */
int hccast_nl80211_freq_to_channel(int freq);

/**
 * @brief Initialize netlink socket
 * Must be called once before using set_monitor_mode or set_channel
 * @return 0 on success, -1 on failure
 */
int hccast_nl80211_socket_init(void);

/**
 * @brief Cleanup netlink socket
 * Should be called at shutdown
 */
void hccast_nl80211_socket_cleanup(void);

#endif /* _HCCAST_WIFI_NL80211_H_ */
