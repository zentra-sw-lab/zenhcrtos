#include "hsvc_mp5_input.h"
#include <string.h>
void hsvc_mp5_hold_reset(HsvcMp5Hold *h) { if (h) memset(h,0,sizeof(*h)); }
int hsvc_mp5_hold_feed(HsvcMp5Hold *h,const HsvcMp5HoldPolicy *p,
    uint32_t target,uint32_t contact,int phase,uint32_t now)
{
    uint32_t elapsed;
    if (!h) return MP5_HOLD_NONE;
    if (phase==MP5_HOLD_CANCEL) { hsvc_mp5_hold_reset(h); return MP5_HOLD_NONE; }
    if (!p || !target) return MP5_HOLD_NONE;
    if (phase==MP5_HOLD_DOWN) {
        if (h->active && h->target==target && h->contact==contact) {
            if (!h->lost) return MP5_HOLD_NONE; /* PRESSED + PRESSING duplicate */
            if ((uint32_t)(now-h->lost_at)<=h->policy.lost_ms) {
                h->lost=0; h->start=now; return MP5_HOLD_NONE;
            }
        }
        hsvc_mp5_hold_reset(h); h->target=target; h->contact=contact;
        h->start=now; h->active=1; h->policy=*p; return MP5_HOLD_NONE;
    }
    if (!h->active || h->target!=target || h->contact!=contact) return MP5_HOLD_NONE;
    if (h->lost) {
        if (phase==MP5_HOLD_UP || (uint32_t)(now-h->lost_at)>h->policy.lost_ms)
            hsvc_mp5_hold_reset(h);
        return MP5_HOLD_NONE; /* never fire while target is lost */
    }
    elapsed=h->accum+(uint32_t)(now-h->start);
    if (phase==MP5_HOLD_LOST) {
        if (!h->policy.lost_ms) hsvc_mp5_hold_reset(h);
        else { h->accum=elapsed; h->lost_at=now; h->lost=1; }
        return MP5_HOLD_NONE;
    }
    if (phase==MP5_HOLD_UP) {
        int result=h->fired ? MP5_HOLD_NONE :
            (((h->policy.long_ms && elapsed>=h->policy.long_ms) || (h->policy.release_ms && elapsed>=h->policy.release_ms)) ? MP5_HOLD_LONG : MP5_HOLD_SHORT);
        hsvc_mp5_hold_reset(h); return result;
    }
    if (phase==MP5_HOLD_TICK && !h->fired && h->policy.long_ms && elapsed>=h->policy.long_ms) {
        h->fired=1; return MP5_HOLD_LONG;
    }
    return MP5_HOLD_NONE;
}
int hsvc_mp5_panel_code(uint16_t mv)
{
    if (mv>900) return 0;
    if (mv<=150) return 116;
    if (mv<=300) return 105;
    if (mv<=490) return 106;
    if (mv<=800) return 113;
    return -1; /* dead band cancels; never interpreted as release */
}
int hsvc_mp5_wheel_match(const HsvcMp5WheelEntry *map,unsigned count,uint16_t mv,uint16_t dts)
{
    unsigned i; int best=1080,match=0,learned=0;
    if (!map || mv<50 || mv>900 || !dts) return 0;
    for (i=1;i<count;i++) {
        int diff,score;
        if (!map[i].mv) continue;
        learned=1; diff=(int)mv-map[i].mv; if (diff<0) diff=-diff;
        if (diff>80) continue;
        score=diff+((map[i].dts && map[i].dts!=dts)?200:0);
        if (score<best) { best=score; match=(int)i; }
    }
    if (!match && !learned && dts<count) match=dts;
    return match;
}
