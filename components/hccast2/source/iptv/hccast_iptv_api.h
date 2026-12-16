#ifndef __HCCAST_IPTV_API_H__
#define __HCCAST_IPTV_API_H__

int hccast_iptv_api_init(int app_id);
int hccast_iptv_api_deinit(int app_id);
int hccast_iptv_api_attach(int app_id);
int hccast_iptv_updated_flag_get(int app_id);
int hccast_iptv_update_load_set(int app_id, hccast_iptv_update_st *st);

#endif
