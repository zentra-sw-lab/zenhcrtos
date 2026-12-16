#ifndef __UPGRADE_INNER_H__
#define __UPGRADE_INNER_H__

void *UpgradeBufferAlloc(unsigned long size);
void UpgradeBufferSync(void);
void UpgradeBufferFree(void *ptr);
#endif