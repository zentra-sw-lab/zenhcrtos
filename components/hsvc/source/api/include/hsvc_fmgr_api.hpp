#pragma once

#include <string>
#include <vector>
#include "hsvc_api.hpp"

namespace HSVC {

class FmgrApi : public BaseApi {
public:
    FmgrApi(unsigned int typeFilter = HSVC_FMGR_FILE_TYPE_ALL,
        unsigned char isRecursiveScan = 0,
        unsigned int stopCount = 0,
        unsigned int flushThreshold = 0);
    ~FmgrApi() = default;

    int OpenSession(uint32 sessionId);

    void SetParams(unsigned int typeFilter = HSVC_FMGR_FILE_TYPE_ALL,
        unsigned char isRecursiveScan = 0,
        unsigned int stopCount = 0,
        unsigned int flushThreshold = 0);

    void GetParams(unsigned int &typeFilter,
        unsigned char &isRecursiveScan,
        unsigned int &stopCount,
        unsigned int &flushThreshold) const;

    void SetFlushThreshold(unsigned int flushThreshold);

    /* return 0: success, others : fail */
    int NewFileList(const char *path, unsigned int &dirCount, unsigned int &totalCount);

    int NewMediaSnapshot(const char *path, unsigned int &dirCount, unsigned int &totalCount);
    int CloneMediaSnapshot(int32_t sourceSessionId, unsigned int typeFilter,
        unsigned int &dirCount, unsigned int &totalCount);
    void DeleteList(void);

    /* return number of items got */
    int GetItems(unsigned int startId, unsigned int num, std::vector<HsvcFmgrItem> &items);
    int GetDirectoryPaths(unsigned int startId, unsigned int num, std::vector<std::string> &paths);

    /* return 0: success, others : fail */
    int GetItemFullPath(unsigned int itemId, unsigned int &numSubtt, char *fullPath);

    /* return number of subtitle items got */
    int GetSubttItems(unsigned int itemId, unsigned int startSubttId, unsigned int numSubtt, std::vector<HsvcFmgrItem> &items);

    /* return 0: success, others : fail */
    int GetSubttItemFullPath(unsigned int itemId, unsigned int subttId, char *fullPath);

    int GetListInfo(unsigned int &dirCount, unsigned int &totalCount);

    int GetStorageCount(unsigned int &usbCount, unsigned int &sdCount);

private:
    unsigned int mTypeFilter = HSVC_FMGR_FILE_TYPE_ALL;
    unsigned int mStopCount = 0;
    unsigned int mFlushThreshold = 0;
    unsigned char mIsRecursiveScan = 0;
};

}  // namespace HSVC
