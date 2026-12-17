#ifndef __HCCAST_SERVICE_H__
#define __HCCAST_SERVICE_H__

#ifdef __cplusplus
extern "C" {
#endif

#define HCCAST_HCDROP_COUNTRY_CODE_LEN (5)

typedef enum
{
    HCCAST_HCDROP_EVENT_UPLOAD_FILE_DONE = 1,       /* arg: hccast_hcdrop_event_args_u.upload_file */
    HCCAST_HCDROP_EVENT_UPLOAD_STORAGE_LOW,         /* arg: hccast_hcdrop_event_args_u.storage */
    HCCAST_HCDROP_EVENT_ASK_PERMISSION,             /* arg: hccast_hcdrop_event_args_u.upload_file */
    HCCAST_HCDROP_EVENT_CLIENT_CONNECTED,           /* arg: null */
    HCCAST_HCDROP_EVENT_CLIENT_DISCONNECTED,        /* arg: null */
    HCCAST_HCDROP_EVENT_SESSION_START,              /* upload session began (arg: null) */
    HCCAST_HCDROP_EVENT_SESSION_END,                /* upload session ended (arg: null) */
    HCCAST_HCDROP_EVENT_CERT_INVALID,               /* arg: null */
    HCCAST_HCDROP_EVENT_UPLOAD_PROGRESS,            /* receive progress tick (arg: hccast_hcdrop_event_args_u.progress) */
    HCCAST_HCDROP_EVENT_UPLOAD_EXTRACTING,          /* transfer done, extraction started (arg: null) */
    HCCAST_HCDROP_EVENT_UPLOAD_EXTRACTING_PROGRESS, /* extract progress tick (arg: hccast_hcdrop_event_args_u.progress) */
    HCCAST_HCDROP_EVENT_STORAGE_NOT_READY,          /* U-disk not inserted (arg: null) */
} hccast_hcdrop_event_e;

typedef struct
{
    unsigned long long required_bytes;
    unsigned long long free_bytes;
} hccast_hcdrop_storage_info_t;

typedef struct
{
    char service_name[64];
    char ifname[32];
} hccast_hcdrop_config_t;

/* File info carried by upload/permission events */
typedef struct
{
    char uti_type_str[64];
    char file_name[256];
    char file_path[512];
} hccast_hcdrop_file_info_t;

typedef struct
{
    hccast_hcdrop_file_info_t *file_list;
    int num_file_list;
    char sender_name[128];  /* sender device name */
} hccast_hcdrop_file_list_t;

/* Progress tick carried by UPLOAD_PROGRESS / UPLOAD_EXTRACTING_PROGRESS */
typedef struct
{
    int percent;   /* 0..100 */
} hccast_hcdrop_progress_t;

/* Type-safe event arguments: pick the member documented by each event */
typedef union
{
    hccast_hcdrop_file_list_t    upload_file;  /* UPLOAD_FILE_DONE / ASK_PERMISSION */
    hccast_hcdrop_storage_info_t storage;      /* UPLOAD_STORAGE_LOW */
    hccast_hcdrop_progress_t     progress;     /* UPLOAD_PROGRESS / UPLOAD_EXTRACTING_PROGRESS */
} hccast_hcdrop_event_args_u;

typedef int (*hccast_hcdrop_evt_notifer)(hccast_hcdrop_event_e evt, hccast_hcdrop_event_args_u *arg);

int hccast_hcdrop_service_init(hccast_hcdrop_evt_notifer notifier);
int hccast_hcdrop_service_start(hccast_hcdrop_config_t *config);
int hccast_hcdrop_service_stop(void);
int hccast_hcdrop_storage_path_set(const char *path);
int hccast_hcdrop_sfaddr_set(unsigned int addr);
int hccast_hcdrop_sftype_set(unsigned int type);
int hccast_hcdrop_transfer_abort(void);

int hccast_hcdrop_p2p_start(char *if_name, int ch);
int hccast_hcdrop_p2p_stop(void);
int hccast_hcdrop_p2p_channel_set(int channel);
int hccast_hcdrop_p2p_country_code_get(char *ifname, char *code_str, int en_bc_req);

#ifdef __cplusplus
}
#endif

#endif
