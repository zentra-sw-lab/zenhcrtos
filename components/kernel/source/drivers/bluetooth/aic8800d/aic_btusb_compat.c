#include <linux/errno.h>

struct ieee80211_radiotap_iterator;
struct ieee80211_radiotap_header;
struct ieee80211_radiotap_vendor_namespaces;

typedef void *hudi_handle;

__attribute__((weak))
int ieee80211_radiotap_iterator_init(struct ieee80211_radiotap_iterator *iterator,
                                     struct ieee80211_radiotap_header *radiotap_header,
                                     int max_length,
                                     const struct ieee80211_radiotap_vendor_namespaces *vns)
{
    return -EINVAL;
}

__attribute__((weak))
int ieee80211_radiotap_iterator_next(struct ieee80211_radiotap_iterator *iterator)
{
    return -ENOENT;
}

__attribute__((weak))
int hudi_flash_uid_read(hudi_handle handle, unsigned char *uid, unsigned int *len)
{
    if (len) {
        *len = 0;
    }
    return -ENOSYS;
}
