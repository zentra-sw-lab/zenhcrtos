#include <kernel/hexport.h>

#include <curl/curl.h>

HEXPORT_SYMBOL(curl_global_init);
HEXPORT_SYMBOL(curl_global_cleanup);
HEXPORT_SYMBOL(curl_easy_init);
HEXPORT_SYMBOL(curl_easy_setopt);
HEXPORT_SYMBOL(curl_easy_perform);
HEXPORT_SYMBOL(curl_easy_cleanup);
HEXPORT_SYMBOL(curl_easy_getinfo);
HEXPORT_SYMBOL(curl_easy_strerror);
HEXPORT_SYMBOL(curl_easy_pause);
HEXPORT_SYMBOL(curl_share_init);
HEXPORT_SYMBOL(curl_share_setopt);
HEXPORT_SYMBOL(curl_share_cleanup);
HEXPORT_SYMBOL(curl_slist_append);
HEXPORT_SYMBOL(curl_slist_free_all);
HEXPORT_SYMBOL(curl_mime_addpart);
HEXPORT_SYMBOL(curl_mime_name);
HEXPORT_SYMBOL(curl_mime_data);
HEXPORT_SYMBOL(curl_mime_data_cb);
HEXPORT_SYMBOL(curl_mime_filedata);
HEXPORT_SYMBOL(curl_mime_type);
HEXPORT_SYMBOL(curl_mime_subparts);
HEXPORT_SYMBOL(curl_mime_encoder);
HEXPORT_SYMBOL(curl_mime_headers);
HEXPORT_SYMBOL(curl_mime_init);
HEXPORT_SYMBOL(curl_mime_free);
HEXPORT_SYMBOL(curl_multi_init);
HEXPORT_SYMBOL(curl_multi_add_handle);
HEXPORT_SYMBOL(curl_multi_remove_handle);
HEXPORT_SYMBOL(curl_multi_fdset);
HEXPORT_SYMBOL(curl_multi_wait);
HEXPORT_SYMBOL(curl_multi_poll);
HEXPORT_SYMBOL(curl_multi_wakeup);
HEXPORT_SYMBOL(curl_multi_perform);
HEXPORT_SYMBOL(curl_multi_cleanup);
HEXPORT_SYMBOL(curl_multi_info_read);
HEXPORT_SYMBOL(curl_multi_strerror);
HEXPORT_SYMBOL(curl_multi_socket);
HEXPORT_SYMBOL(curl_multi_socket_action);
HEXPORT_SYMBOL(curl_multi_socket_all);
HEXPORT_SYMBOL(curl_multi_timeout);
HEXPORT_SYMBOL(curl_multi_setopt);
HEXPORT_SYMBOL(curl_multi_assign);
HEXPORT_SYMBOL(curl_pushheader_bynum);
HEXPORT_SYMBOL(curl_pushheader_byname);
