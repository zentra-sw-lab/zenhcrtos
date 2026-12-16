#include <samgr/init.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <sched.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif
#include "hsvc_mp5_input.h"
#include "hsvc_bt.h"
#include "mp5_input_internal.h"
#define QSIZE 128
#define DEVICES 10
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t lifecycle=PTHREAD_MUTEX_INITIALIZER;
static HsvcMp5InputEvent queue[QSIZE];
static unsigned rd,count;
static uint32_t sequence,generation=1;
static int running,stopping;
static pthread_t worker;
typedef struct { uint16_t code; uint32_t tick; int first; } RepeatState;
static RepeatState repeat[DEVICES+2];
/* Independent physical devices, BT and injected keys; canceled releases stay silent. */
static uint16_t held[DEVICES+2];
static uint8_t suppressed[DEVICES+2];
static pthread_mutex_t sink_lock=PTHREAD_MUTEX_INITIALIZER;
static HsvcMp5RawSink raw_sink;
void mp5_raw_feed(uint16_t source,uint16_t type,uint16_t code,int32_t value)
{
    pthread_mutex_lock(&sink_lock);
    if(raw_sink) raw_sink(source,type,code,value);
    pthread_mutex_unlock(&sink_lock);
}
static void raw_release_locked(void)
{
    if(raw_sink) {
        raw_sink(MP5_SOURCE_TOUCH,EV_KEY,BTN_TOUCH,0);
        raw_sink(MP5_SOURCE_TOUCH,EV_ABS,ABS_MT_TRACKING_ID,-1);
        raw_sink(MP5_SOURCE_TOUCH,EV_SYN,SYN_REPORT,0);
    }
}
void mp5_raw_touch_cancel(void)
{ pthread_mutex_lock(&sink_lock); raw_release_locked(); pthread_mutex_unlock(&sink_lock); }
void hsvc_mp5_input_set_raw_sink(HsvcMp5RawSink sink)
{
    pthread_mutex_lock(&sink_lock); raw_release_locked(); raw_sink=sink;
    /* Start the new route with a released contact, never mid-gesture. */
    raw_release_locked(); pthread_mutex_unlock(&sink_lock);
    hsvc_mp5_touch_cancel();
}
static void suppress_held(void)
{
    unsigned i;
    for(i=0;i<DEVICES+2;i++) if(held[i]) suppressed[i]=1;
    memset(repeat,0,sizeof(repeat));
}
static Consumer bt_consumer;
static int subscribed;
uint32_t hsvc_mp5_input_clock(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint32_t)((uint64_t)ts.tv_sec*1000+ts.tv_nsec/1000000);
}
static void enqueue(HsvcMp5InputEvent e)
{
    pthread_mutex_lock(&lock);
    if (count==QSIZE) {
        rd=count=0; ++generation; suppress_held();
        memset(&queue[0],0,sizeof(queue[0])); queue[0].kind=MP5_EVENT_CANCEL;
        queue[0].generation=generation; queue[0].sequence=++sequence;
        queue[0].timestamp_ms=e.timestamp_ms; count=1;
        /* Drop the overflowing edge: replaying it after CANCEL may create a click. */
        pthread_mutex_unlock(&lock); return;
    }
    e.sequence=++sequence; e.generation=generation;
    queue[(rd+count)%QSIZE]=e; ++count;
    pthread_mutex_unlock(&lock);
}
int hsvc_mp5_input_poll(HsvcMp5InputEvent *e)
{
    int ok=0; if (!e) return 0; pthread_mutex_lock(&lock);
    if (count) { *e=queue[rd]; rd=(rd+1)%QSIZE; --count; ok=1; }
    pthread_mutex_unlock(&lock); return ok;
}
int hsvc_mp5_input_peek(HsvcMp5InputEvent *e)
{
    int ok=0; if (!e) return 0; pthread_mutex_lock(&lock);
    if (count) { *e=queue[rd]; ok=1; } pthread_mutex_unlock(&lock); return ok;
}
void hsvc_mp5_input_cancel(void)
{
    HsvcMp5InputEvent e={0}; pthread_mutex_lock(&lock); rd=count=0; ++generation;
    suppress_held(); pthread_mutex_unlock(&lock);
    e.kind=MP5_EVENT_CANCEL; e.timestamp_ms=hsvc_mp5_input_clock(); enqueue(e);
    hsvc_mp5_touch_cancel();
}
static int preprocess(RepeatState *s,struct input_event *e,uint32_t now)
{
    if (e->type==EV_KEY && e->value==1) { s->code=e->code; s->tick=now; s->first=1; return 1; }
    if (e->type==EV_KEY && e->value==0) {
        if (!s->code) return 0;
        e->code=s->code; s->code=0; s->first=0; return 1;
    }
    if (e->type==EV_MSC && s->code && (uint32_t)(now-s->tick)>(s->first?350u:150u)) {
        e->code=s->code; e->value=1; e->type=EV_KEY; s->first=0; s->tick=now; return 1;
    }
    return 0;
}
static void feed_key(int source,unsigned device,struct input_event e,int forwarded)
{
    HsvcMp5InputEvent out={0}; uint32_t now=hsvc_mp5_input_clock();
    out.source=source; out.device=device; out.timestamp_ms=now;
    if (source==MP5_SOURCE_ENCODER) {
        if (e.type!=EV_KEY || e.value!=1 || (e.code!=105 && e.code!=106)) return;
        out.kind=MP5_EVENT_STEPS; out.code=e.code; out.value=e.code==106?1:-1;
    } else {
        int accept=1;
        if (device>=DEVICES+2) return;
        pthread_mutex_lock(&lock);
        if(suppressed[device]) {
            if(e.type==EV_KEY && e.value==0) { suppressed[device]=0; held[device]=0; }
            pthread_mutex_unlock(&lock); return;
        }
        if (forwarded) {
            if(e.type!=EV_KEY || (e.value!=0 && e.value!=1)) accept=0;
            else if(!e.value && !held[device]) accept=0;
            else if(!e.value) e.code=held[device];
        } else {
            accept=preprocess(&repeat[device],&e,now);
        }
        if(accept) held[device]=e.value?e.code:0;
        pthread_mutex_unlock(&lock);
        if(!accept) return;
        if(device<DEVICES && (source==MP5_SOURCE_IR || source==MP5_SOURCE_GPIO))
            mp5_raw_feed(source,e.type,e.code,e.value);
        out.kind=MP5_EVENT_KEY; out.code=e.code; out.value=e.value;
    }
    enqueue(out);
}
int hsvc_mp5_input_submit_key(uint16_t code,int pressed)
{
    struct input_event e={0}; e.type=EV_KEY; e.code=code; e.value=!!pressed;
    feed_key(MP5_SOURCE_IR,DEVICES+1,e,1); return 0;
}
static void bt_notify(Consumer *c,const Topic *t,const Request *r)
{
    const HsvcBtNotifyTopic *n=(const HsvcBtNotifyTopic *)r->data;
    (void)c; (void)t;
    if (!n) return;
    if (n->notifyType==HSVC_BT_NOTIFY_INPUT_EVENT) {
        struct input_event e={0}; e.type=n->inputEvent.type; e.code=n->inputEvent.code; e.value=n->inputEvent.value;
        feed_key(MP5_SOURCE_BT,DEVICES,e,1);
    } else if (n->notifyType==HSVC_BT_NOTIFY_BT_ADC_VOLTAGE) {
        HsvcMp5InputEvent e={0}; e.kind=MP5_EVENT_ADC;
        e.source=n->btAdcVoltage.adc_pin==0x16?MP5_SOURCE_WHEEL:MP5_SOURCE_PANEL;
        e.code=n->btAdcVoltage.adc_pin; e.mv=n->btAdcVoltage.voltage_mv; e.dts=n->btAdcVoltage.dts_map_code;
        e.timestamp_ms=hsvc_mp5_input_clock(); enqueue(e);
    }
}
static void subscribe_bt(void)
{
    if(!subscribed) {
        Topic topic=TOPIC_HSVC_BT_NOTIFY;
        bt_consumer.identity=(Identity)INVALID_IDENTITY; bt_consumer.Notify=bt_notify;
        subscribed=(SAMGR_SubscribeTopic(&topic,&bt_consumer)==0);
    }
}
static void *input_worker(void *unused)
{
    struct pollfd fds[DEVICES]; int sources[DEVICES],n=0,i,night=-1;
    uint32_t night_at=0,retry_at=0;
    (void)unused;
    for (i=0;i<DEVICES;i++) fds[i].fd=-1;
    for (;;) {
        uint32_t now=hsvc_mp5_input_clock(); int stop;
        pthread_mutex_lock(&lock); stop=stopping; pthread_mutex_unlock(&lock);
        if (stop) break;
        if (!retry_at || (uint32_t)(now-retry_at)>=1000) {
            retry_at=now;
            /* stop holds lifecycle while joining, so retries must never block it. */
            if(!pthread_mutex_trylock(&lifecycle)) { subscribe_bt(); pthread_mutex_unlock(&lifecycle); }
            for (i=0;i<DEVICES;i++) {
                char path[32],name[128]={0}; int fd,source=-1,j,exists=0;
                for(j=0;j<n;j++) if (fds[j].fd>=0 && sources[j]/16==i+1) exists=1;
                if (exists) continue;
                snprintf(path,sizeof(path),"/dev/input/event%d",i);
                fd=open(path,O_RDONLY|O_NONBLOCK); if (fd<0) continue;
                if (ioctl(fd,EVIOCGNAME(sizeof(name)),name)<0) { close(fd); continue; }
                if (!strcmp(name,"adc_key")) source=MP5_SOURCE_NIGHT;
                else if (strstr(name,"tp")) source=MP5_SOURCE_TOUCH;
                else if (strstr(name,"ec1106s")) source=MP5_SOURCE_ENCODER;
                else if (!strcmp(name,"rc_key")) source=MP5_SOURCE_IR;
                else if (strstr(name,"key")) source=MP5_SOURCE_GPIO;
                if (source<0) { close(fd); continue; }
                for(j=0;j<n;j++) if(fds[j].fd<0) break;
                if(j==n) ++n;
                fds[j].fd=fd; fds[j].events=POLLIN; sources[j]=(i+1)*16+source;
            }
        }
        if (poll(fds,n,20)<0 && errno!=EINTR) usleep(20000);
        for(i=0;i<n;i++) {
            struct input_event e; int source=sources[i]%16;
            if(fds[i].fd<0) continue;
            if(fds[i].revents&(POLLERR|POLLHUP|POLLNVAL)) {
                close(fds[i].fd); fds[i].fd=-1; hsvc_mp5_input_cancel(); continue;
            }
            if(!(fds[i].revents&POLLIN)) continue;
            if(source==MP5_SOURCE_NIGHT) {
                unsigned char bytes[256];
                while(read(fds[i].fd,bytes,sizeof(bytes))>0) night_at=now;
                continue;
            }
            while(read(fds[i].fd,&e,sizeof(e))==(ssize_t)sizeof(e)) {
                now=hsvc_mp5_input_clock();
                if(source==MP5_SOURCE_TOUCH) mp5_touch_feed(e.type,e.code,e.value,now);
                else feed_key(source,(unsigned)(sources[i]/16-1),e,0);
            }
        }
        now=hsvc_mp5_input_clock(); mp5_touch_tick(now);
        { int value=night_at && (uint32_t)(now-night_at)<100;
          if(value!=night) { HsvcMp5InputEvent e={0}; night=value; e.source=MP5_SOURCE_NIGHT;
            e.kind=MP5_EVENT_KEY; e.value=value; e.timestamp_ms=now; enqueue(e); } }
    }
    for(i=0;i<n;i++) if(fds[i].fd>=0) close(fds[i].fd);
    return NULL;
}
int hsvc_mp5_input_start(void)
{
    int ret=0; pthread_mutex_lock(&lifecycle);
    if (!running) {
        mp5_touch_init(); pthread_mutex_lock(&lock); stopping=0; pthread_mutex_unlock(&lock);
        pthread_attr_t attr;
        pthread_attr_init(&attr); pthread_attr_setstacksize(&attr,0x4000);
#ifdef __HCRTOS__
        { struct sched_param param={.sched_priority=15}; pthread_attr_setschedparam(&attr,&param); }
#endif
        ret=pthread_create(&worker,&attr,input_worker,NULL); pthread_attr_destroy(&attr);
        if(!ret) running=1;
    }
    if(!ret) subscribe_bt();
    pthread_mutex_unlock(&lifecycle); return ret ? -ret:0;
}
void hsvc_mp5_input_stop(void)
{
    pthread_mutex_lock(&lifecycle);
    pthread_mutex_lock(&lock); stopping=1; pthread_mutex_unlock(&lock);
    if (subscribed) { Topic topic=TOPIC_HSVC_BT_NOTIFY; SAMGR_UnsubscribeTopic(&topic,&bt_consumer); subscribed=0; }
    if(running) {
        pthread_mutex_lock(&lock); stopping=1; pthread_mutex_unlock(&lock);
        pthread_join(worker,NULL); running=0; hsvc_mp5_input_cancel();
    }
    pthread_mutex_unlock(&lifecycle);
}
static const char *GetName(Service *s) { (void)s; return HSVC_MP5_INPUT_SERVICE; }
static BOOL Initialize(Service *s,Identity id) { (void)s; (void)id; return TRUE; }
static BOOL MessageHandle(Service *s,Request *r) { (void)s; (void)r; return TRUE; }
static TaskConfig GetTaskConfig(Service *s) { TaskConfig c={LEVEL_HIGH,PRI_NORMAL,0x800,8,SHARED_TASK}; (void)s; return c; }
static Service service={GetName,Initialize,MessageHandle,GetTaskConfig};
static void Init(void) { SAMGR_GetInstance()->RegisterService(&service); }
SYSEX_SERVICE_INIT(Init);
