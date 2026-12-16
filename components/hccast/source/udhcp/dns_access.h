#ifndef _DNS_ACCESS_H
#define _DNS_ACCESS_H

void *dns_access_init(void);
void dns_access_deinit(void *p);
int dns_access_get_status(void *arg);
int dns_access_detect(void *arg, int overtime);
#endif
