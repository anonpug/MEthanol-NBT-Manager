/* SPDX-License-Identifier: MIT */
#include "methanol_state.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>
static int range(double v,double lo,double hi){return v>=lo && v<=hi;}
/* Used only after the physical bounds have been checked. */
static uint32_t milli(double v){return (uint32_t)(v*1000.+.5);}
int me_ethanol_percent(double value){
 int whole;if(!range(value,0,100))return -1;
 whole=(int)value;return whole+(value-whole>=.5);
}
static int can_observe(const me_state *s){return s->visible && s->focused && (s->parked || s->drive_view) && !s->blocked;}
static int can_edit(const me_state *s){return can_observe(s) && s->parked;}
void me_defaults(me_prefs *p){memset(p,0,sizeof *p);p->target=40;p->gas=10;p->flex=75;}
int me_prefs_valid(const me_prefs *p){
 unsigned i;
 if(!p || !(p->capacity==0 || range(p->capacity,1,200)) || !range(p->target,0,100) || !range(p->gas,0,100) || !range(p->flex,0,100) || !range(p->fill,0,p->capacity) || p->units>1 || p->ethanol_manual>1 || p->level_manual>1 || p->minimum>1 || p->tolerance>10 || p->profile_mask>7 || p->saved_mask>7 || p->history_count>ME_HISTORY_COUNT)return 0;
 /* The wire format uses milliliters/millipercent; never encode a positive
    partial fill as the zero/full sentinel, or accept a gap lost on reload.
    The tiny epsilon only absorbs subtraction error at exact decimal .010. */
 if(p->flex-p->gas<0.01-1e-12 || milli(p->flex)<milli(p->gas)+10 ||
    (p->fill>0 && !milli(p->fill)))return 0;
 for(i=0;i<ME_PROFILE_COUNT;i++)if((p->profile_mask&(1u<<i)) && (p->profile_flex[i]>100 || p->profile_gas[i]>=p->profile_flex[i]))return 0;
 for(i=0;i<ME_TARGET_COUNT;i++)if((p->saved_mask&(1u<<i)) && p->saved_target[i]>100)return 0;
 for(i=0;i<p->history_count;i++){
  const me_fill_record *r=&p->history[i];
  if(r->gas_ml>200000 || r->flex_ml>200000 || r->gas_ml+r->flex_ml>200001 || r->predicted_mp>100000 || r->status<ME_FILL_PLANNED || r->status>ME_FILL_UNVERIFIED || (r->status==ME_FILL_VERIFIED?r->measured_mp>100000:r->measured_mp!=0))return 0;
  if(i && (r->status==ME_FILL_PLANNED || r->status==ME_FILL_MATCHED))return 0;
 }
 return 1;
}
void me_init(me_state *s){memset(s,0,sizeof *s);me_defaults(&s->prefs);}
static void clear_trend(me_state *s){s->trend_count=s->trend_next=s->stability_count=0;}
/* Discard evidence, not producer watermarks: an old event cannot be reused. */
static void clear_capacity(me_state *s){s->capacity_count=s->capacity_pending=s->capacity_hold=0;}
void me_invalidate_live(me_state *s){
 s->ethanol.valid=s->level.valid=0;s->last_frame=0;clear_trend(s);
 clear_capacity(s);
 if(!s->prefs.ethanol_manual)s->active_confirmed=0;
 if(!s->prefs.level_manual&&!s->confirmed_idrive)s->tank_confirmed=0;
}
void me_context(me_state *s,unsigned visible,unsigned focused,unsigned parked,unsigned blocked,uint64_t now){me_context_mode(s,visible,focused,parked,0,blocked,now);}
void me_context_mode(me_state *s,unsigned visible,unsigned focused,unsigned parked,unsigned drive_view,unsigned blocked,uint64_t now){
 drive_view=!!drive_view && !parked;
 unsigned was=s->visible && s->focused && !s->blocked; unsigned next=visible && focused && !blocked;
 if(was!=next || s->parked!=!!parked || s->drive_view!=drive_view){
  me_invalidate_live(s);s->opened=now;s->idrive.valid=0;
  if(s->confirmed_idrive&&!s->prefs.level_manual)s->tank_confirmed=0;
 }
 /* Camera or external context preemption invalidates live approvals. Internal
    page switches must still allow moving from Sources to Plan. */
 if(!next){
  if(!s->prefs.ethanol_manual)s->active_confirmed=0;
  if(!s->prefs.level_manual)s->tank_confirmed=0;
 }
 /* Leaving Park ends the fueling session, including a locked plan. */
 if(s->parked && !parked){
  s->verifying=s->locked=0;memset(&s->snapshot,0,sizeof s->snapshot);
  s->active_confirmed=s->pump_confirmed=s->tank_confirmed=0;
  s->manual_ethanol_set=s->manual_remaining_set=0;
 }
 if(!next || (s->parked&&!parked) || s->drive_view!=drive_view){
  s->idrive.valid=0;
  if(s->confirmed_idrive)s->tank_confirmed=0;
 }
 s->visible=!!visible;s->focused=!!focused;s->parked=!!parked;s->drive_view=drive_view;s->blocked=!!blocked;
}
int me_update_prefs(me_state *s,const me_prefs *input){
 me_prefs canonical;const me_prefs *p=&canonical;
 if(!can_edit(s)||s->locked||!me_prefs_valid(input))return 0;
 /* Use the same precision now and on the next launch. */
 canonical=*input;
 canonical.capacity=milli(input->capacity)/1000.;canonical.target=milli(input->target)/1000.;
 canonical.gas=milli(input->gas)/1000.;canonical.flex=milli(input->flex)/1000.;
 canonical.fill=milli(input->fill)/1000.;
 if(p->gas!=s->prefs.gas||p->flex!=s->prefs.flex)s->pump_confirmed=0;
 if(p->capacity!=s->prefs.capacity){
  s->tank_confirmed=0;s->manual_remaining_set=0;clear_capacity(s);
  if(s->idrive.valid && p->capacity>0 && s->idrive.value>p->capacity)
   s->conflicting_liters=s->idrive.value;
  else if(p->capacity>=s->conflicting_liters)s->conflicting_liters=0;
 }
 if(p->ethanol_manual!=s->prefs.ethanol_manual){clear_trend(s);s->active_confirmed=0;s->manual_ethanol_set=0;}
 if(p->level_manual!=s->prefs.level_manual){s->idrive.valid=0;s->conflicting_liters=0;s->tank_confirmed=0;s->manual_remaining_set=0;clear_capacity(s);}
 s->prefs=*p;return 1;}
int me_manual(me_state *s,unsigned ethanol,double v){if(!can_edit(s)||s->locked)return 0;
 if(ethanol){if(!s->prefs.ethanol_manual||!range(v,0,100))return 0;s->manual_ethanol=v;s->manual_ethanol_set=1;s->active_confirmed=0;}
 else {if(!s->prefs.level_manual||s->prefs.capacity==0||!range(v,0,s->prefs.capacity))return 0;s->manual_remaining=v;s->manual_remaining_set=1;s->tank_confirmed=0;}return 1;}
int me_confirm(me_state *s,unsigned active,unsigned pump,unsigned tank,uint64_t now){
 me_view v;
 if(!can_edit(s)||s->locked)return 0;
 me_expire_live(s,now);v=me_get_readings(s,now);
 /* A new confirmation must refer to a present reading, never a blank or stale screen. */
 if((active&&!v.has_ethanol)||(tank&&!v.has_level))return 0;
 if(active&&!s->active_confirmed)s->confirmed_ethanol=v.ethanol;
 if(tank&&!s->tank_confirmed){
  s->confirmed_idrive=v.from_idrive;
  s->confirmed_level=v.remaining;
 }
 s->active_confirmed=!!active;s->pump_confirmed=!!pump;s->tank_confirmed=!!tank;return 1;
}
static int fresh(const me_sample *x,uint64_t now,uint64_t opened,unsigned max_age){
 return x->valid && x->at>=opened && x->at<=now && now-x->at<max_age && range(x->value,0,100);
}
/* Strict, bounded decoder for the documented sensors.fuel object. Unknown
 * fields, duplicate fields, error responses and non-JSON values fail closed. */
static const char *skip_ws(const char *p){while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')++p;return p;}
static int token(const char **p,const char *s){size_t n=strlen(s);*p=skip_ws(*p);if(strncmp(*p,s,n))return 0;*p+=n;return 1;}
/* iDrive declares reserve as a signed int (%d); the volumes are unsigned. */
static int fuel_number(const char **p,double *value,int signed_ok){
 const char *a=skip_ws(*p),*b=a;char *end;double n;
 if(signed_ok&&*b=='-')++b;
 if(*b<'0'||*b>'9')return 0;
 if(*b=='0')++b;else while(*b>='0'&&*b<='9')++b;
 if(*b=='.'){++b;if(*b<'0'||*b>'9')return 0;while(*b>='0'&&*b<='9')++b;}
 n=strtod(a,&end);if(end!=b||!range(n<0?-n:n,0,100000))return 0;*p=b;*value=n;return 1;
}
int me_parse_fuel_liters(const char *payload,double *liters){
 const char *p=payload;unsigned i,seen=0,bit;double v,l=0;
 if(!p||!liters)return 0;
 for(i=0;i<256 && p[i];++i){}
 if(i==256||!token(&p,"{")||!token(&p,"\"fuel\"")||!token(&p,":")||!token(&p,"{"))return 0;
 for(i=0;i<3;i++){
  if(token(&p,"\"tanklevel\""))bit=1;else if(token(&p,"\"range\""))bit=2;else if(token(&p,"\"reserve\""))bit=4;else return 0;
  if((seen&bit)||!token(&p,":")||!fuel_number(&p,&v,bit==4))return 0;
  seen|=bit;if(bit==1)l=v;
  if(i<2&&!token(&p,","))return 0;
 }
 if(!token(&p,"}")||!token(&p,"}")||*skip_ws(p)||!range(l,0,200))return 0;
 *liters=l;return 1;
}
/* iDrive and the collector have separate lifetimes. Never refresh the
 * iDrive timestamp with an OBD frame, or treat zero as an empty tank. */
static int idrive_present(const me_state *s,uint64_t now){
 const me_sample x=s->idrive;
 return !s->prefs.level_manual && x.valid && x.at>=s->opened && x.at<=now && now-x.at<15000 && x.value>0;
}
static int idrive_fresh(const me_state *s,uint64_t now){
 return idrive_present(s,now) && s->idrive.value<=s->prefs.capacity;
}
/* The caller must pass producer evidence, never a synthetic poll sequence.
   Forgetting a reading must not forget its watermark: replay remains stale. */
static int new_event(me_event_stamp *stamp,uint64_t at,uint64_t sequence,int valid,double value){
 if(stamp->sequence && (sequence<=stamp->sequence || at<=stamp->at)){
  /* A duplicate is harmless only if its measurement agrees. A conflict
     cannot be repaired by replaying the first payload again. */
  if((sequence==stamp->sequence || at==stamp->at) &&
     (!valid || !stamp->valid || value!=stamp->value)){stamp->valid=0;return -1;}
  return 0;
 }
 stamp->at=at;stamp->sequence=sequence;stamp->valid=valid;stamp->value=value;
 return valid?1:-1;
}
static void drop_idrive(me_state *s){
 s->idrive.valid=0;
 if(s->confirmed_idrive&&!s->prefs.level_manual)s->tank_confirmed=0;
}
void me_idrive_fuel(me_state *s,uint64_t now,const char *payload){
 me_capacity_observe(s,now,payload);drop_idrive(s);
}
/* Conservative collection thresholds, not a calibration of BMW senders. */
enum { CAP_SAMPLE_MS=2000, CAP_FRAME_MS=2500, CAP_STEP_MS=1000,
       CAP_WINDOW_MS=30000, CAP_OFFER_MS=15000 };
static void collect_liters(me_state *s,uint64_t now,uint64_t at,uint64_t sequence,double liters);
static void fuel_event(me_state *s,uint64_t now,uint64_t at,uint64_t sequence,
                       const char *payload,int direct){
 double liters=-1;int status,stamped,collect;
 if(!can_observe(s)||s->prefs.level_manual){clear_capacity(s);return;}
 stamped=sequence && at && at>=s->opened && at<=now;
 collect=stamped && s->parked && !s->locked && now-at<CAP_SAMPLE_MS;
 /* Both consumers share the bounded parse, not their producer watermarks,
    age budgets or lower-volume thresholds. Out-of-scope data isn't parsed. */
 if(collect || (direct && stamped && now-at<15000))(void)me_parse_fuel_liters(payload,&liters);
 if(collect)collect_liters(s,now,at,sequence,liters);
 else clear_capacity(s);
 if(!direct)return;
 if(!stamped || now-at>=15000){drop_idrive(s);return;}
 status=new_event(&s->idrive_event,at,sequence,liters>0&&liters<=150,liters);
 if(status<0){drop_idrive(s);return;}
 if(!status)return;
 /* A fresh volume above configured capacity is a contradiction, not a
    license to approve an OBD-percent calculation using that capacity. */
 if(s->tank_confirmed && (!s->confirmed_idrive || !idrive_fresh(s,now) ||
    s->confirmed_level!=liters || liters>s->prefs.capacity))s->tank_confirmed=0;
 /* Dropping/aging out the evidence cannot cure a bad tank specification.
    Only new compatible volume, a sufficient capacity correction, or an
    explicitly selected manual source clears the conflict this session. */
 s->conflicting_liters=s->prefs.capacity>0 && liters>s->prefs.capacity?liters:0;
 if(s->conflicting_liters && s->locked){
  /* Preserve the historical pre-fill record, not operational quantities
     based on a contradicted tank size. Never resume this snapshot on expiry. */
  s->locked=0;memset(&s->snapshot,0,sizeof s->snapshot);s->tank_confirmed=0;
 }
 s->idrive.valid=1;s->idrive.at=at;s->idrive.value=liters;
}
void me_idrive_fuel_event(me_state *s,uint64_t now,uint64_t at,uint64_t sequence,const char *payload){
 fuel_event(s,now,at,sequence,payload,1);
}
void me_capacity_observe_event(me_state *s,uint64_t now,uint64_t at,uint64_t sequence,const char *payload){
 fuel_event(s,now,at,sequence,payload,0);
}
static int recent(uint64_t at,uint64_t now,unsigned limit){
 return at!=0 && at<=now && now-at<limit;
}
static int capacity_level_ok(const me_state *s,uint64_t now){
 return recent(s->last_frame,now,CAP_FRAME_MS) && s->level.at &&
        fresh(&s->level,now,s->opened,CAP_SAMPLE_MS) && range(s->level.value,25,85);
}
static int agrees(const double *window,unsigned n,double observed,double spread){
 unsigned i;for(i=0;i<n;i++)if(fabs(window[i]-observed)>spread)return 0;
 return 1;
}
/* Consume each stream once, even when samples arrive too close to increase
 * confidence. Never replace a producer's clock or identity with a UI tick. */
static void pair_capacity(me_state *s,uint64_t now){
 const me_event_stamp *volume=&s->capacity_event;
 uint64_t older,skew;unsigned n=s->capacity_count;double pct,ratio;
 if(!s->capacity_pending)return;
 if(!volume->valid || !recent(volume->at,now,CAP_SAMPLE_MS)){
  s->capacity_pending=0;return;
 }
 if(!capacity_level_ok(s,now)||s->level.at<=s->capacity_level_at)return;
 older=volume->at<s->level.at?volume->at:s->level.at;
 skew=(volume->at<s->level.at?s->level.at:volume->at)-older;
 if(skew>ME_CAPACITY_PAIR_SKEW_MS){
  /* If % is older the next % can still complete this pending liters event.
     If % is newer the liters event can no longer receive a matching %. */
  if(s->level.at>volume->at)s->capacity_pending=0;
  return;
 }
 s->capacity_pending=s->capacity_hold=0;s->capacity_level_at=s->level.at;
 pct=s->level.value;ratio=100.*volume->value/pct;
 if(!range(ratio,20,150)){s->capacity_count=0;return;}
 if(n && (older<=s->capacity_at[n-1] || older-s->capacity_at[n-1]>=CAP_OFFER_MS ||
          older-s->capacity_at[0]>CAP_WINDOW_MS ||
          !agrees(s->capacity_pairs,n,ratio,2.) ||
          !agrees(s->capacity_liters,n,volume->value,1.) ||
          !agrees(s->capacity_pct,n,pct,2.)))n=0;
 if(n && older-s->capacity_at[n-1]<CAP_STEP_MS)return;
 if(n==ME_CAPACITY_REQUIRED_PAIRS){
  --n;
  memmove(s->capacity_at,s->capacity_at+1,n*sizeof *s->capacity_at);
  memmove(s->capacity_pairs,s->capacity_pairs+1,n*sizeof *s->capacity_pairs);
  memmove(s->capacity_liters,s->capacity_liters+1,n*sizeof *s->capacity_liters);
  memmove(s->capacity_pct,s->capacity_pct+1,n*sizeof *s->capacity_pct);
 }
 s->capacity_at[n]=older;s->capacity_pairs[n]=ratio;
 s->capacity_liters[n]=volume->value;s->capacity_pct[n]=pct;
 s->capacity_count=n+1;
}
static void observe_capacity_level(me_state *s,uint64_t now){
 const unsigned n=s->capacity_count;
 if(!can_edit(s)||s->locked||s->prefs.level_manual){clear_capacity(s);return;}
 if(!s->level.valid||!s->level.at||!range(s->level.value,25,85)){
  /* A malformed/invalid producer reading does not become good by replay. */
  if(s->level.at<=s->last_frame && s->level.at>s->capacity_level_at)
   s->capacity_level_at=s->level.at;
  clear_capacity(s);return;
 }
 /* Seeing a conflicting level invalidates the whole window, even if the next
    percent returns to the old value without a corresponding new liters event. */
 if(n && s->level.value!=s->capacity_pct[n-1])s->capacity_hold=1;
 if(n && (!agrees(s->capacity_pct,n,s->level.value,2.) ||
    (!s->capacity_pending &&
     !agrees(s->capacity_pairs,n,100.*s->capacity_liters[n-1]/s->level.value,2.))))
  s->capacity_count=0;
 pair_capacity(s,now);
}
void me_capacity_observe(me_state *s,uint64_t now,const char *payload){
 (void)now;(void)payload;clear_capacity(s);
}
static void collect_liters(me_state *s,uint64_t now,uint64_t at,uint64_t sequence,double liters){
 const unsigned n=s->capacity_count;
 int status=new_event(&s->capacity_event,at,sequence,range(liters,5,150),liters);
 if(status<0){clear_capacity(s);return;}
 if(!status)return;
 /* A contradictory new liters reading must revoke a previous offer even
    before the next independent OBD percent arrives. */
 if(n && (!agrees(s->capacity_liters,n,liters,1.) ||
    (s->level.at<=s->capacity_level_at &&
     !agrees(s->capacity_pairs,n,100.*liters/s->capacity_pct[n-1],2.))))
  s->capacity_count=0;
 s->capacity_pending=s->capacity_hold=1;pair_capacity(s,now);
}
me_capacity_report me_capacity_progress(const me_state *s,uint64_t now){
 me_capacity_report r={ME_CAPACITY_UNAVAILABLE,0,0};unsigned n,i;double sum=0,estimate;
 if(!can_edit(s)||s->locked)return r;
 if(s->prefs.level_manual){r.status=ME_CAPACITY_MANUAL;return r;}
 r.status=ME_CAPACITY_WAITING;n=s->capacity_count;
 if(!n || n>ME_CAPACITY_REQUIRED_PAIRS || !capacity_level_ok(s,now) ||
    !recent(s->capacity_at[n-1],now,CAP_OFFER_MS) || now<s->capacity_at[0] ||
    now-s->capacity_at[0]>CAP_WINDOW_MS)return r;
 if(n<ME_CAPACITY_REQUIRED_PAIRS){r.pairs=n;r.status=ME_CAPACITY_GATHERING;return r;}
 /* Never accept the displayed ratio over newer unmatched contradictory data. */
 if(s->capacity_hold || s->level.value!=s->capacity_pct[n-1])return r;
 for(i=0;i<n;i++)sum+=s->capacity_pairs[i];
 estimate=floor(sum/n+.5);r.pairs=n;
 if(s->prefs.fill>estimate){r.status=ME_CAPACITY_FILL_CONFLICT;return r;}
 r.liters=estimate;r.status=ME_CAPACITY_READY;return r;
}
int me_capacity_suggest(const me_state *s,uint64_t now,double *liters){
 me_capacity_report r=me_capacity_progress(s,now);
 if(!liters||r.status!=ME_CAPACITY_READY)return 0;
 *liters=r.liters;return 1;
}
int me_capacity_select_nominal(me_state *s,double nominal_liters){
 me_prefs p=s->prefs;
 if(!range(nominal_liters,1.,200.) || p.fill>nominal_liters)return 0;
 p.capacity=nominal_liters;if(!me_update_prefs(s,&p))return 0;
 /* Even reselecting the same stored number is a new fueling decision. */
 s->tank_confirmed=0;s->manual_remaining_set=0;clear_capacity(s);return 1;
}
int me_capacity_accept_shown(me_state *s,uint64_t now,double shown_liters){
 me_capacity_report r=me_capacity_progress(s,now);
 return r.status==ME_CAPACITY_READY && shown_liters==r.liters && me_capacity_select_nominal(s,r.liters);
}
int me_capacity_accept(me_state *s,uint64_t now){
 me_capacity_report r=me_capacity_progress(s,now);
 return r.status==ME_CAPACITY_READY && me_capacity_select_nominal(s,r.liters);
}
/* Expire observations independently of a locked plan snapshot. */
void me_expire_live(me_state *s,uint64_t now){
 int gap=s->last_frame && (now<s->last_frame || now-s->last_frame>=2500);
 if(gap || now<s->ethanol.at || now-s->ethanol.at>=6500){
  if(!s->prefs.ethanol_manual)s->active_confirmed=0;
  if(s->ethanol.valid||gap)s->stability_floor=now;
  s->ethanol.valid=0;clear_trend(s);
 }
 if(s->idrive.valid && (now<s->idrive.at || now-s->idrive.at>=15000)){
  s->idrive.valid=0;
  if(s->confirmed_idrive&&!s->prefs.level_manual)s->tank_confirmed=0;
 }
 if(s->capacity_pending && !recent(s->capacity_event.at,now,CAP_SAMPLE_MS))s->capacity_pending=0;
 if(gap || now<s->level.at || now-s->level.at>=3500){
  if(!s->prefs.level_manual&&!s->confirmed_idrive)s->tank_confirmed=0;
  s->level.valid=0;s->capacity_count=0;
 }
}
/* A physically plausible producer timestamp establishes a watermark even
   when its quality or measurement is bad. A later frame cannot rehabilitate
   that timestamp; a future/bogus clock must not poison the watermark. */
static int accept_sample(me_obd_stamp *stamp,const me_sample *x,uint64_t opened,uint64_t frame,
                         uint64_t now,unsigned max_age){
 int valid;
 if(x->at<opened || x->at>frame || now-x->at>=max_age || (stamp->seen && x->at<stamp->at))return 0;
 valid=x->valid && range(x->value,0,100);
 if(!stamp->seen || x->at>stamp->at){
  stamp->seen=1;stamp->at=x->at;stamp->value=x->value;stamp->conflict=!valid;
 }else if(!valid || x->value!=stamp->value)stamp->conflict=1;
 return !stamp->conflict;
}
static void add_stability(me_state *s,me_sample x){
 me_stability_bucket *b;unsigned n=s->stability_count,i=s->stability_newest;
 if(x.at<s->stability_floor || (s->verifying && x.at<=s->verify_started))return;
 if(n){
  b=&s->stability[i];if(x.at<=s->stability_last_at)return;
  if(x.at-s->stability_last_at>=6500)n=0;
  else if(x.at/1000==b->first/1000){
   s->stability_last_at=x.at;if(x.value<b->low)b->low=x.value;if(x.value>b->high)b->high=x.value;
   return;
  }
 }
 /* A new second overwrites only the oldest slot, never moves the window. */
 i=n && i+1<ME_STABILITY_BUCKETS?i+1:0;
 b=&s->stability[i];b->first=x.at;b->low=b->high=x.value;
 s->stability_last_at=x.at;s->stability_newest=i;
 s->stability_count=n<ME_STABILITY_BUCKETS?n+1:n;
}
void me_samples(me_state *s,uint64_t now,uint64_t at,me_sample e,me_sample l){
 if(!can_observe(s)||at<s->opened||at>now||now-at>=2500||(s->last_frame && at<=s->last_frame))return;
 me_expire_live(s,now);
 s->last_frame=at;s->ethanol=e;s->level=l;
 s->ethanol.valid=accept_sample(&s->ethanol_stamp,&e,s->opened,at,now,6500);
 s->level.valid=accept_sample(&s->level_stamp,&l,s->opened,at,now,3500);
 observe_capacity_level(s,now);
 if(!s->prefs.level_manual&&!s->confirmed_idrive&&(!s->level.valid||s->level.value*s->prefs.capacity/100.!=s->confirmed_level))
  s->tank_confirmed=0;
 if(!s->prefs.ethanol_manual && s->ethanol.valid &&
    (me_ethanol_percent(e.value)!=me_ethanol_percent(s->confirmed_ethanol) ||
     (s->verifying && milli(e.value)!=milli(s->confirmed_ethanol))))
  s->active_confirmed=0;
 if(!s->ethanol.valid){
  if(!s->prefs.ethanol_manual)s->active_confirmed=0;
  clear_trend(s);s->stability_floor=now;return;
 }
 if(!s->trend_count || e.at>s->trend_last_at){
  if(s->trend_count && e.at-s->trend_last_at>=6500)clear_trend(s);
  s->trend_slots[s->trend_next]=e.value;
  if(++s->trend_next==ME_TREND_COUNT)s->trend_next=0;
  if(s->trend_count<ME_TREND_COUNT)++s->trend_count;
  s->trend_last_at=e.at;
  add_stability(s,e);
 }
}
double me_trend_value(const me_state *s,unsigned i){
 if(!s || i>=s->trend_count)return -1;
 if(s->trend_count==ME_TREND_COUNT && (i+=s->trend_next)>=ME_TREND_COUNT)i-=ME_TREND_COUNT;
 return s->trend_slots[i];
}
me_view me_get_readings(const me_state *s,uint64_t now){
 me_view v;int frame_ok,direct;memset(&v,0,sizeof v);v.phase=ME_WAITING;
 if(!can_observe(s)){v.phase=ME_NOT_PARKED;return v;}
 frame_ok=recent(s->last_frame,now,2500);direct=idrive_present(s,now);
 v.has_ethanol=s->prefs.ethanol_manual?(s->parked && s->manual_ethanol_set):
                 frame_ok && fresh(&s->ethanol,now,s->opened,6500);
 v.from_idrive=direct && s->idrive.value<=s->prefs.capacity;
 v.capacity_conflict=!s->prefs.level_manual && s->prefs.capacity>0 &&
                   (s->conflicting_liters>s->prefs.capacity || (direct && !v.from_idrive));
 v.has_level=!v.capacity_conflict && (v.from_idrive || (s->prefs.capacity>0 &&
   (s->prefs.level_manual?(s->parked && s->manual_remaining_set):
    frame_ok && fresh(&s->level,now,s->opened,3500))));
 if(v.has_ethanol)v.ethanol=s->prefs.ethanol_manual?s->manual_ethanol:s->ethanol.value;
 if(v.has_level)v.remaining=v.from_idrive?s->idrive.value:s->prefs.level_manual?s->manual_remaining:s->level.value*s->prefs.capacity/100.;
 return v;
}
me_view me_get(const me_state *s,uint64_t now){
 me_view v=me_get_readings(s,now);me_status st;me_input planned;
 if(!can_edit(s)){v.phase=ME_NOT_PARKED;return v;}
 if(v.capacity_conflict){v.phase=ME_TANK_CAPACITY_CONFLICT;return v;}
 if(s->locked){v=s->snapshot;v.phase=ME_LOCKED;return v;}
 if(s->prefs.capacity==0){v.phase=ME_SET_CAPACITY;return v;}
 if(!v.has_ethanol||!v.has_level)return v;
 if(!s->active_confirmed){v.phase=ME_CONFIRM_ETHANOL;return v;}
 if(!s->pump_confirmed){v.phase=ME_CONFIRM_PUMP;return v;}
 if(!s->tank_confirmed||(!s->prefs.level_manual&&(v.from_idrive!=s->confirmed_idrive||v.remaining!=s->confirmed_level))){v.phase=ME_CONFIRM_TANK;return v;}
 v.input.capacity=s->prefs.capacity;v.input.remaining=v.remaining;v.input.current_pct=v.ethanol;v.input.target_pct=s->prefs.target;v.input.gas_pct=s->prefs.gas;v.input.flex_pct=s->prefs.flex;
 v.input.final_volume=!s->prefs.minimum&&s->prefs.fill>0?v.remaining+s->prefs.fill:s->prefs.capacity;
 /* Do not silently reduce the user's requested partial fill. */
 if(v.input.final_volume>s->prefs.capacity+1e-8){v.phase=ME_FULL;return v;}
 if(v.input.final_volume>s->prefs.capacity)v.input.final_volume=s->prefs.capacity;
 if(s->prefs.minimum)st=me_minimum(&v.input,s->prefs.tolerance,&planned,&v.result);
 else st=me_within(&v.input,s->prefs.tolerance,&planned,&v.result);
 if(st==ME_OK||st==ME_ALREADY)v.input=planned;
 v.phase=st==ME_OK?ME_READY:st==ME_UNREACHABLE?ME_IMPOSSIBLE:st==ME_NO_ROOM?ME_FULL:st==ME_ALREADY?ME_ALREADY_IN_BAND:st==ME_NEED_AMOUNT?ME_CHOOSE_AMOUNT:ME_BAD_INPUT;return v;
}
int me_lock(me_state *s,uint64_t now){
 me_view v=me_get(s,now);me_fill_record r;unsigned n;
 if(v.phase!=ME_READY || s->verifying)return 0;
 memset(&r,0,sizeof r);r.gas_ml=(uint32_t)(v.result.gas*1000+.5);r.flex_ml=(uint32_t)(v.result.flex*1000+.5);r.predicted_mp=(uint32_t)(v.input.target_pct*1000+.5);r.status=ME_FILL_PLANNED;
 n=s->prefs.history_count;if(n && s->prefs.history[0].status<=ME_FILL_MATCHED)s->prefs.history[0].status=ME_FILL_UNVERIFIED;
 if(n>=ME_HISTORY_COUNT)n=ME_HISTORY_COUNT-1;
 memmove(s->prefs.history+1,s->prefs.history,n*sizeof r);s->prefs.history[0]=r;s->prefs.history_count=n+1;
 s->snapshot=v;s->locked=1;return 1;
}
int me_reset(me_state *s,uint64_t now){if(!can_edit(s))return 0;s->locked=0;s->verifying=0;memset(&s->snapshot,0,sizeof s->snapshot);s->active_confirmed=s->pump_confirmed=s->tank_confirmed=0;s->manual_ethanol_set=s->manual_remaining_set=0;me_invalidate_live(s);s->idrive.valid=0;s->opened=now;return 1;}
int me_smart_target(me_state *s,uint64_t now){
 me_view v=me_get(s,now);me_prefs p=s->prefs;double lo,hi;
 if(v.phase!=ME_IMPOSSIBLE)return 0;
 lo=ceil(v.result.min_pct-1e-8);hi=floor(v.result.max_pct+1e-8);if(lo>hi)return 0;
 p.target=p.target<lo?lo:p.target>hi?hi:p.target;return me_update_prefs(s,&p);
}
int me_profile(me_state *s,unsigned slot,unsigned save){
 me_prefs p=s->prefs;unsigned g,f;if(slot>=ME_PROFILE_COUNT||!can_edit(s)||s->locked)return 0;
 if(save){g=(unsigned)(p.gas+.5);f=(unsigned)(p.flex+.5);if(g>=f||f>100)return 0;p.profile_gas[slot]=g;p.profile_flex[slot]=f;p.profile_mask|=1u<<slot;}
 else{if(!(p.profile_mask&(1u<<slot)))return 0;p.gas=p.profile_gas[slot];p.flex=p.profile_flex[slot];}
 if(!me_update_prefs(s,&p))return 0;
 if(!save)s->pump_confirmed=0;
 return 1;
}
int me_saved_target(me_state *s,unsigned slot,unsigned save){
 me_prefs p=s->prefs;if(slot>=ME_TARGET_COUNT||!can_edit(s)||s->locked)return 0;
 if(save){p.saved_target[slot]=(unsigned)(p.target+.5);p.saved_mask|=1u<<slot;}
 else{if(!(p.saved_mask&(1u<<slot)))return 0;p.target=p.saved_target[slot];}
 return me_update_prefs(s,&p);
}
int me_stable(const me_state *s,uint64_t now){
 unsigned n=s->stability_count,i=s->stability_newest;double lo,hi;uint64_t last;
 /* A continuous 10s span with every gap <6.5s necessarily has at least
    three distinct samples across at least three one-second buckets. */
 if(!can_observe(s)||n<3||s->prefs.ethanol_manual||!fresh(&s->ethanol,now,s->opened,6500)||
    !s->last_frame||now<s->last_frame||now-s->last_frame>=2500)return 0;
 last=s->stability_last_at;if(last!=s->ethanol.at)return 0;
 lo=hi=s->ethanol.value;
 /* Walk backwards only to the bucket containing the ten-second boundary.
    Including its entire range can conservatively delay approval, but cannot
    hide a short excursion or mistake repeated frames for new samples. */
 while(n--){
  const me_stability_bucket *b=&s->stability[i];
  i=i?i-1:ME_STABILITY_BUCKETS-1;
  if(s->verifying&&b->first<=s->verify_started)return 0;
  if(b->low<lo)lo=b->low;
  if(b->high>hi)hi=b->high;
  if(hi-lo>1.)return 0;
  if(last-b->first>=10000)return 1;
 }
 return 0;
}
int me_begin_verify(me_state *s,uint64_t now){
 if(!can_edit(s)||!s->prefs.history_count||s->prefs.history[0].status>ME_FILL_MATCHED)return 0;
 if(!me_reset(s,now))return 0;
 s->prefs.history[0].status=ME_FILL_MATCHED;s->verifying=1;s->verify_started=now;return 1;
}
int me_verify_fill(me_state *s,uint64_t now){
 me_view v;me_fill_record *r=&s->prefs.history[0];
 if(!can_edit(s)||!s->verifying||!s->prefs.history_count||r->status!=ME_FILL_MATCHED||!s->active_confirmed)return 0;
 v=me_get_readings(s,now);if(!v.has_ethanol)return 0;
 if(!s->prefs.ethanol_manual && !me_stable(s,now))return 0;
 r->measured_mp=milli(v.ethanol);r->status=ME_FILL_VERIFIED;s->verifying=0;return 1;
}
int me_discard_fill(me_state *s,uint64_t now){
 if(!can_edit(s)||!s->prefs.history_count||s->prefs.history[0].status>ME_FILL_MATCHED)return 0;
 if(!me_reset(s,now))return 0;
 s->prefs.history[0].status=ME_FILL_UNVERIFIED;return 1;
}
static void put(unsigned char *p,uint32_t n){unsigned i;for(i=0;i<4;i++)p[i]=(unsigned char)(n>>(i*8));}
static uint32_t get(const unsigned char *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static uint32_t checksum(const unsigned char *p,unsigned n){uint32_t h=2166136261u;unsigned i;for(i=0;i<n;i++){h^=p[i];h*=16777619u;}return h;}
int me_encode_prefs(const me_prefs *p,unsigned char out[ME_PREF_BYTES]){
 unsigned i;unsigned char *d;
 if(!out||!me_prefs_valid(p))return 0;
 memset(out,0,ME_PREF_BYTES);memcpy(out,"MEP2",4);put(out+4,milli(p->capacity));put(out+8,milli(p->target));put(out+12,milli(p->gas));put(out+16,milli(p->flex));put(out+20,milli(p->fill));out[24]=(unsigned char)p->units;out[25]=(unsigned char)p->ethanol_manual;out[26]=(unsigned char)p->level_manual;out[27]=(unsigned char)p->minimum;out[28]=(unsigned char)p->tolerance;out[29]=(unsigned char)p->profile_mask;out[30]=(unsigned char)p->saved_mask;out[31]=(unsigned char)p->history_count;
 for(i=0;i<ME_PROFILE_COUNT;i++)if(p->profile_mask&(1u<<i)){out[32+i*2]=(unsigned char)p->profile_gas[i];out[33+i*2]=(unsigned char)p->profile_flex[i];}
 for(i=0;i<ME_TARGET_COUNT;i++)if(p->saved_mask&(1u<<i))out[38+i]=(unsigned char)p->saved_target[i];
 for(i=0;i<p->history_count;i++){const me_fill_record *r=&p->history[i];d=out+44+i*20;put(d,r->gas_ml);put(d+4,r->flex_ml);put(d+8,r->predicted_mp);put(d+12,r->measured_mp);put(d+16,r->status);}
 put(out+ME_PREF_BYTES-4,checksum(out,ME_PREF_BYTES-4));return 1;
}
int me_decode_prefs(const unsigned char *d,unsigned n,me_prefs *p){
 me_prefs x;unsigned i;const unsigned char *r;int legacy;
 if(!d||!p||(n!=ME_PREF_BYTES&&n!=ME_PREF_V1_BYTES))return 0;
 legacy=n==ME_PREF_V1_BYTES;
 if(memcmp(d,legacy?"MEP1":"MEP2",4)||get(d+n-4)!=checksum(d,n-4))return 0;
 memset(&x,0,sizeof x);x.capacity=get(d+4)/1000.;x.target=get(d+8)/1000.;x.gas=get(d+12)/1000.;x.flex=get(d+16)/1000.;x.fill=get(d+20)/1000.;x.units=d[24];x.ethanol_manual=d[25];x.level_manual=d[26];
 if(legacy){for(i=27;i<32;i++)if(d[i])return 0;}
 else {
  x.minimum=d[27];x.tolerance=d[28];x.profile_mask=d[29];x.saved_mask=d[30];x.history_count=d[31];if(x.history_count>ME_HISTORY_COUNT)return 0;
  for(i=0;i<ME_PROFILE_COUNT;i++){x.profile_gas[i]=d[32+i*2];x.profile_flex[i]=d[33+i*2];}
  for(i=0;i<ME_TARGET_COUNT;i++)x.saved_target[i]=d[38+i];
  for(i=0;i<x.history_count;i++){me_fill_record *f=&x.history[i];r=d+44+i*20;f->gas_ml=get(r);f->flex_ml=get(r+4);f->predicted_mp=get(r+8);f->measured_mp=get(r+12);f->status=get(r+16);}
  for(i=41;i<44;i++)if(d[i])return 0;
  for(i=44+x.history_count*20;i<n-4;i++)if(d[i])return 0;
 }
 if(!me_prefs_valid(&x))return 0;
 *p=x;return 1;
}
