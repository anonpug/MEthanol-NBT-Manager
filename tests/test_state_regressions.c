/* SPDX-License-Identifier: MIT */
#include "../src/core/methanol_state.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if(!(x)){fprintf(stderr,"%s:%d: %s\n",__func__,__LINE__,#x);exit(1);} } while(0)

static const char fuel20[]="{\"fuel\":{\"tanklevel\":20,\"range\":140,\"reserve\":4}}";
static const char fuel40[]="{\"fuel\":{\"tanklevel\":40,\"range\":140,\"reserve\":4}}";
static void open_app(me_state *s){
 me_prefs p;
 me_init(s);me_context(s,1,1,0,100);
 p=s->prefs;p.capacity=60;CHECK(me_update_prefs(s,&p));
}
static void receive(me_state *s,uint64_t frame,uint64_t eat,double e,uint64_t lat,double l){
 me_sample a={e,eat,1},b={l,lat,1};me_samples(s,frame,frame,a,b);
}
static void frame(me_state *s,uint64_t time,double e){
 receive(s,time,time,e,time,40);
}
static void ready(me_state *s){
 open_app(s);frame(s,200,30);
 CHECK(me_confirm(s,1,1,1,200));CHECK(me_get(s,200).phase==ME_READY);
}
static void begin(me_state *s){
 ready(s);CHECK(me_lock(s,200));CHECK(me_begin_verify(s,201));
 CHECK(!me_get_readings(s,201).has_ethanol);
}
static void cadence(unsigned step){
 me_state s;uint64_t t;
 begin(&s);
 for(t=1000;t<11000;t+=step){
  frame(&s,t,40.625);
  if(t==1000)CHECK(me_confirm(&s,1,0,0,t));
  CHECK(!me_stable(&s,t));CHECK(!me_verify_fill(&s,t));
 }
 frame(&s,11000,40.625);CHECK(me_stable(&s,11000));CHECK(me_verify_fill(&s,11000));
 CHECK(s.prefs.history[0].status==ME_FILL_VERIFIED && s.prefs.history[0].measured_mp==40625);
}
static void sparse_samples_and_gaps(void){
 me_state s;uint64_t t,at;
 begin(&s);
 for(t=1000;t<=11000;t+=1000){
  at=1000+((t-1000)/5000)*5000;
  receive(&s,t,at,40,t,40);
  CHECK(me_stable(&s,t)==(t==11000));
 }
 CHECK(!me_stable(&s,13500)); /* Frame freshness beats a still-recent ethanol sample. */
 frame(&s,14000,40);CHECK(!me_stable(&s,14000));
 for(t=15000;t<24000;t+=1000){frame(&s,t,40);CHECK(!me_stable(&s,t));}
 frame(&s,24000,40);CHECK(me_stable(&s,24000));
}
static void high_rate_excursion(void){
 me_state s;uint64_t t;
 begin(&s);
 for(t=1000;t<=17000;t+=200){
  frame(&s,t,t==6000?48:40);
  /* The outlier has left the 12-value graph but is still in this time window. */
  if(t==11000 || t==15000)CHECK(!me_stable(&s,t));
 }
 CHECK(me_stable(&s,17000));
}
static void verification_starts_a_new_window(void){
 me_state s;uint64_t t;
 ready(&s);CHECK(me_lock(&s,200));
 for(t=1000;t<=11000;t+=1000)frame(&s,t,40);
 CHECK(me_stable(&s,11000));CHECK(me_begin_verify(&s,11000));
 receive(&s,11100,11000,40,11100,40); /* An old observation at the reset boundary. */
 CHECK(!me_stable(&s,11100));
 for(t=12000;t<=21000;t+=1000){
  frame(&s,t,40);if(t==12000)CHECK(me_confirm(&s,1,0,0,t));
  CHECK(!me_verify_fill(&s,t));
 }
 frame(&s,22000,40);CHECK(me_verify_fill(&s,22000));
}
static void changing_same_stamp(void){
 me_state s;uint64_t t,at;
 begin(&s);
 for(t=1000;t<=11000;t+=1000){
  at=1000+((t-1000)/5000)*5000;
  receive(&s,t,at,30,t,40);
 }
 CHECK(me_stable(&s,11000));CHECK(me_confirm(&s,1,0,1,11000));
 receive(&s,11100,11000,95,11000,70);
 CHECK(!me_get_readings(&s,11100).has_ethanol);CHECK(!me_get_readings(&s,11100).has_level);
 CHECK(!s.active_confirmed&&!s.tank_confirmed&&!me_stable(&s,11100));
 CHECK(!me_confirm(&s,1,0,0,11100));CHECK(!me_verify_fill(&s,11100));
 receive(&s,11200,11000,30,11000,40); /* Replaying the first value doesn't clear quarantine. */
 CHECK(!me_get_readings(&s,11200).has_ethanol&&!me_get_readings(&s,11200).has_level);
 receive(&s,11300,10999,30,10999,40);
 CHECK(!me_get_readings(&s,11300).has_ethanol&&!me_get_readings(&s,11300).has_level);
 frame(&s,11400,30);
 CHECK(me_get_readings(&s,11400).has_ethanol&&me_get_readings(&s,11400).has_level);
 CHECK(!me_stable(&s,11400));CHECK(!me_verify_fill(&s,11400));
}
static void invalid_sample_cannot_be_replayed(void){
 me_state s;me_sample e,l;uint64_t t;
 open_app(&s);frame(&s,1000,30);CHECK(me_confirm(&s,1,1,1,1000));
 /* Invalid quality and invalid numeric content both quarantine a plausible
    producer timestamp. A new frame around old bytes isn't a new observation. */
 e=(me_sample){30,1100,0};l=(me_sample){NAN,1100,1};
 me_samples(&s,1100,1100,e,l);
 CHECK(!me_get_readings(&s,1100).has_ethanol && !me_get_readings(&s,1100).has_level);
 receive(&s,1200,1100,30,1100,40);
 CHECK(!me_get_readings(&s,1200).has_ethanol && !me_get_readings(&s,1200).has_level);
 CHECK(!me_confirm(&s,1,1,1,1200));
 for(t=1300;t<1500;t+=100){ /* A far future bad timestamp must not poison recovery. */
  e=(me_sample){NAN,UINT64_MAX,0};l=(me_sample){40,UINT64_MAX,1};
  me_samples(&s,t,t,e,l);
 }
 frame(&s,1500,30);
 CHECK(me_confirm(&s,1,1,1,1500));
 receive(&s,1600,1500,INFINITY,1500,101);
 receive(&s,1700,1500,30,1500,40);
 CHECK(!me_get_readings(&s,1700).has_ethanol && !me_get_readings(&s,1700).has_level);
 frame(&s,1800,30);CHECK(me_confirm(&s,1,1,1,1800));
}
static void rolling_chart_and_stability(void){
 me_state s;unsigned i,j;uint64_t at;
 open_app(&s);
 /* Mix high-rate bursts with long runs across many ring boundaries. Graph
    remains newest twelve distinct producer samples, oldest first. */
 for(i=1;i<=240;i++){
  at=1100+137*i;frame(&s,at,30.+(i%5)*.1);
  CHECK(s.trend_count==(i<ME_TREND_COUNT?i:ME_TREND_COUNT));
  for(j=0;j<s.trend_count;j++)
   CHECK(me_trend_value(&s,j)==30.+((i-s.trend_count+1+j)%5)*.1);
  CHECK(me_trend_value(&s,s.trend_count)==-1);
  CHECK(me_stable(&s,at)==(i>=74));
 }
 me_expire_live(&s,at+2500);CHECK(!s.trend_count && !me_stable(&s,at+2500));
 CHECK(me_trend_value(&s,0)==-1 && me_trend_value(NULL,0)==-1);
 frame(&s,at+2501,35);CHECK(s.trend_count==1 && me_trend_value(&s,0)==35);
}
static void selection_and_rounding(void){
 me_state s;uint64_t t;
 CHECK(me_ethanol_percent(NAN)==-1&&me_ethanol_percent(101)==-1);
 CHECK(me_ethanol_percent(40.499)==40&&me_ethanol_percent(40.5)==41&&me_ethanol_percent(100)==100);
 open_app(&s);frame(&s,1000,40.499);CHECK(me_confirm(&s,1,1,1,1000));
 frame(&s,1200,40.5);CHECK(!s.active_confirmed);CHECK(me_confirm(&s,1,1,1,1200));
 frame(&s,1400,40.6);CHECK(s.active_confirmed); /* Same whole percent on Plan. */
 begin(&s);
 for(t=1000;t<=11000;t+=1000)frame(&s,t,40.600);
 CHECK(me_confirm(&s,1,0,0,11000));
 frame(&s,11100,40.610);CHECK(!s.active_confirmed);
 CHECK(!me_verify_fill(&s,11100)); /* Same E41, different recorded measurement. */
 CHECK(me_confirm(&s,1,0,0,11100));CHECK(me_verify_fill(&s,11100));
 CHECK(s.prefs.history[0].measured_mp==40610);
}
static void focus_and_snapshot(void){
 me_state s;me_prefs p;me_view v;
 ready(&s);me_idrive_fuel_event(&s,205,205,1,fuel20);
 CHECK(me_confirm(&s,1,1,1,205));CHECK(me_get(&s,205).from_idrive);
 me_context(&s,1,0,0,210);
 CHECK(!s.active_confirmed&&!s.tank_confirmed&&!s.idrive.valid);
 me_idrive_fuel_event(&s,400,400,2,fuel20);CHECK(!s.idrive.valid);
 me_context(&s,1,1,0,3010);CHECK(!me_confirm(&s,1,1,1,3010));
 frame(&s,3050,30);CHECK(me_get(&s,3050).phase==ME_CONFIRM_ETHANOL);
 CHECK(me_confirm(&s,1,1,1,3050));CHECK(me_lock(&s,3050));
 CHECK(!me_get_readings(&s,5550).has_ethanol);
 CHECK(me_get(&s,5550).phase==ME_LOCKED&&me_get(&s,5550).ethanol==30);
 frame(&s,5600,55);CHECK(me_get_readings(&s,5600).ethanol==55);
 CHECK(me_get(&s,5600).ethanol==30);
 me_context(&s,1,0,0,5700);v=me_get_readings(&s,5700);
 CHECK(!v.has_ethanol&&!v.has_level);
 me_context(&s,1,1,0,5800);CHECK(!me_get_readings(&s,5800).has_ethanol);
 CHECK(me_get(&s,5800).phase==ME_LOCKED);
 CHECK(me_reset(&s,5900));CHECK(!s.locked&&!s.verifying);
 me_context(&s,1,1,0,6000);p=s.prefs;p.ethanol_manual=p.level_manual=1;
 CHECK(me_update_prefs(&s,&p));CHECK(me_manual(&s,1,30));CHECK(me_manual(&s,0,20));
 CHECK(me_confirm(&s,1,1,1,6000));CHECK(s.confirmed_ethanol==30);
 me_context(&s,1,0,0,6010);me_context(&s,1,1,0,6100);
 CHECK(me_get(&s,6100).phase==ME_READY); /* Explicit manual values survive only focus loss. */
}
static void capacity_pairs(void){
 me_state s;unsigned i;uint64_t t;double liters=0;
 open_app(&s);
 for(i=1;i<=4;++i){t=i*1000;frame(&s,t,30);me_capacity_observe(&s,t,fuel20);}
 CHECK(!me_capacity_suggest(&s,4000,&liters));
 open_app(&s);
 for(i=1;i<=4;++i){t=i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t,1,fuel20);}
 CHECK(!me_capacity_suggest(&s,4000,&liters)); /* New OBD, repeated iDrive sequence. */
 open_app(&s);
 for(i=1;i<=3;++i){t=1000+(i-1)*600;frame(&s,t,30);me_capacity_observe_event(&s,t,1000,i,fuel20);}
 CHECK(s.capacity_count==1); /* New sequence alone cannot renew a producer timestamp. */
 open_app(&s);
 for(i=1;i<=3;++i){t=1000+(i-1)*600;receive(&s,t,t,30,1000,40);me_capacity_observe_event(&s,t,t,i,fuel20);}
 CHECK(s.capacity_count==1); /* New iDrive, repeated OBD timestamp. */
 open_app(&s);
 for(i=1;i<=3;++i){t=i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t,i,fuel20);}
 CHECK(me_capacity_suggest(&s,3000,&liters)&&liters==50&&s.prefs.capacity==60);
 CHECK(me_capacity_accept(&s,3000)&&s.prefs.capacity==50);
 open_app(&s);
 for(i=1;i<=3;++i){t=10000+i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t-2000,i,fuel20);}
 CHECK(!me_capacity_suggest(&s,13000,&liters));
 open_app(&s);
 for(i=1;i<=3;++i){t=i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t,i,fuel20);}
 for(t=4000;t<=18000;t+=1000)frame(&s,t,30);
 CHECK(!me_capacity_suggest(&s,18000,&liters));
}
static void pair_order(me_state *s,uint64_t start,uint64_t skew,unsigned order,unsigned seq){
 if(order){
  me_idrive_fuel_event(s,start,start,seq,fuel20);frame(s,start+skew,30);
 }else{
  frame(s,start,30);me_idrive_fuel_event(s,start+skew,start+skew,seq,fuel20);
 }
}
static void three(me_state *s){
 unsigned i;for(i=1;i<=3;i++)pair_order(s,i*1000,0,i&1,i);
 CHECK(me_capacity_progress(s,3000).status==ME_CAPACITY_READY);
}
static void ordering_and_skew(void){
 me_state s;me_capacity_report r;me_prefs p;unsigned mask,i;uint64_t t;
 /* All eight delivery-order permutations include an independently produced
    OBD percentage; sampling either stream alone cannot yield a capacity. */
 for(mask=0;mask<8;mask++){
  open_app(&s);
  for(i=0;i<3;i++){
   t=1000+i*1600;pair_order(&s,t,ME_CAPACITY_PAIR_SKEW_MS,(mask>>i)&1,i+1);
   r=me_capacity_progress(&s,t+ME_CAPACITY_PAIR_SKEW_MS);
   CHECK(r.pairs==i+1 && (r.status==(i<2?ME_CAPACITY_GATHERING:ME_CAPACITY_READY)));
  }
  CHECK(s.prefs.capacity==60 && r.liters==50);
  CHECK(!me_capacity_accept_shown(&s,4700,49));CHECK(s.prefs.capacity==60);
  CHECK(me_capacity_accept_shown(&s,4700,50));CHECK(s.prefs.capacity==50);
 }
 for(mask=0;mask<2;mask++){
  open_app(&s);
  for(i=0;i<3;i++)pair_order(&s,1000+i*1600,ME_CAPACITY_PAIR_SKEW_MS+1,mask,i+1);
  CHECK(!me_capacity_accept(&s,4701) && s.prefs.capacity==60);
 }
 open_app(&s);
 for(i=1;i<=3;i++)me_idrive_fuel_event(&s,i*1000,i*1000,i,fuel20);
 CHECK(me_capacity_progress(&s,3000).status==ME_CAPACITY_WAITING);
 open_app(&s);three(&s);
 p=s.prefs;p.fill=55;CHECK(me_update_prefs(&s,&p));
 r=me_capacity_progress(&s,3000);
 CHECK(r.status==ME_CAPACITY_FILL_CONFLICT && r.liters==0);
 CHECK(!me_capacity_accept_shown(&s,3000,50) && s.prefs.capacity==60);
 p.fill=0;p.level_manual=1;CHECK(me_update_prefs(&s,&p));
 CHECK(me_capacity_progress(&s,3000).status==ME_CAPACITY_MANUAL);
 CHECK(!me_capacity_accept(&s,3000));
 me_context(&s,1,0,0,3010);CHECK(me_capacity_progress(&s,3010).status==ME_CAPACITY_UNAVAILABLE);
}
static void revoke_and_requalify(void){
 static const char fuel32[]="{\"fuel\":{\"tanklevel\":32,\"range\":140,\"reserve\":4}}";
 me_state s;double result=0;unsigned i;uint64_t t;
 open_app(&s);three(&s);
 /* A larger volume cannot borrow the percent already used by the third pair. */
 me_capacity_observe_event(&s,3100,3100,4,fuel32);
 CHECK(!me_capacity_accept_shown(&s,3100,50));
 me_capacity_observe_event(&s,3150,3150,5,fuel20);
 CHECK(!me_capacity_suggest(&s,3150,&result));
 for(i=0;i<3;i++){t=4000+i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t,6+i,fuel20);}
 CHECK(me_capacity_suggest(&s,6000,&result)&&result==50);
 open_app(&s);three(&s);
 receive(&s,3100,3100,30,3100,75);frame(&s,3200,30);
 CHECK(!me_capacity_suggest(&s,3200,&result));
 open_app(&s);three(&s);
 me_capacity_observe_event(&s,3100,3100,4,"{}");
 me_capacity_observe_event(&s,3110,3100,4,fuel20);
 CHECK(!me_capacity_accept(&s,3110));
 open_app(&s);
 for(i=1;i<=3;i++){ /* Identical ratios but +20 L / +40 percentage points in 2 s. */
  const char *volume=i==1?fuel20:i==2?fuel32:fuel40;
  double pct=i==1?40:i==2?64:80;t=i*1000;
  receive(&s,t,t,30,t,pct);me_capacity_observe_event(&s,t,t,i,volume);
 }
 CHECK(!me_capacity_accept(&s,3000));
 open_app(&s);three(&s);
 for(t=4000;t<=18000;t+=1000)frame(&s,t,30);
 CHECK(!me_capacity_accept(&s,18000));
 me_capacity_observe_event(&s,18000,18000,4,fuel20);
 CHECK(me_capacity_progress(&s,18000).pairs==1); /* Expired offer starts over. */
}
static void nominal_conflict_and_scope(void){
 static const char fuel45[]="{\"fuel\":{\"tanklevel\":45,\"range\":140,\"reserve\":4}}";
 me_state s;me_view v;me_prefs p;uint64_t t;
 open_app(&s);CHECK(!me_capacity_select_nominal(&s,NAN));
 CHECK(!me_capacity_select_nominal(&s,0)&&!me_capacity_select_nominal(&s,201));
 CHECK(me_capacity_select_nominal(&s,40));frame(&s,1000,30);
 CHECK(me_confirm(&s,1,1,1,1000));CHECK(me_get(&s,1000).phase==ME_READY);
 me_idrive_fuel_event(&s,1100,1100,1,fuel45);v=me_get(&s,1100);
 CHECK(v.phase==ME_TANK_CAPACITY_CONFLICT && v.capacity_conflict && !v.has_level);
 CHECK(!s.tank_confirmed && !me_confirm(&s,1,1,1,1100) && !me_lock(&s,1100));
 /* A lost/expired direct reading isn't evidence the physical contradiction is gone. */
 for(t=2000;t<=17000;t+=1000)frame(&s,t,30);
 CHECK(me_get(&s,17000).capacity_conflict && !me_confirm(&s,1,1,1,17000));
 CHECK(me_capacity_select_nominal(&s,41));CHECK(me_get(&s,17000).capacity_conflict);
 CHECK(me_capacity_select_nominal(&s,45));CHECK(!me_get(&s,17000).capacity_conflict);
 CHECK(me_confirm(&s,1,1,1,17000));CHECK(me_capacity_select_nominal(&s,45));
 CHECK(!s.tank_confirmed); /* Reselecting a preset is still a new decision. */
 CHECK(me_capacity_select_nominal(&s,40));
 CHECK(me_confirm(&s,1,1,1,17000) && me_lock(&s,17000));
 {
  me_fill_record historical=s.prefs.history[0];
  me_idrive_fuel_event(&s,17100,17100,2,fuel45);v=me_get(&s,17100);
  CHECK(v.phase==ME_TANK_CAPACITY_CONFLICT && !s.locked && !s.tank_confirmed);
  CHECK(v.result.gas==0 && v.result.flex==0 && v.input.final_volume==0);
  CHECK(s.prefs.history_count==1 && !memcmp(&s.prefs.history[0],&historical,sizeof historical));
 }
 CHECK(me_get(&s,17100).capacity_conflict);me_idrive_fuel_event(&s,17200,17200,3,fuel20);
 CHECK(!me_get(&s,17200).capacity_conflict && me_get(&s,17200).from_idrive && !s.tank_confirmed);
 CHECK(!me_lock(&s,17200) && !s.locked); /* No automatic revival of the disproven plan. */
 me_idrive_fuel_event(&s,17300,17300,4,fuel45);p=s.prefs;p.level_manual=1;
 CHECK(me_update_prefs(&s,&p));CHECK(me_manual(&s,0,12));
 CHECK(!me_get(&s,17300).capacity_conflict && me_get(&s,17300).remaining==12);
 open_app(&s);p=s.prefs;p.ethanol_manual=1;CHECK(me_update_prefs(&s,&p));
 me_context(&s,1,0,0,200);me_idrive_fuel_event(&s,250,250,1,fuel20);
 me_context(&s,1,1,0,300);CHECK(me_manual(&s,1,30));
 CHECK(!me_get_readings(&s,300).has_level && !me_confirm(&s,1,1,1,300) && !me_lock(&s,300));
 me_idrive_fuel_event(&s,301,250,1,fuel20);
 CHECK(!me_get_readings(&s,301).has_level); /* Event produced before the view was active. */
 me_idrive_fuel_event(&s,302,302,2,fuel20);
 CHECK(me_get_readings(&s,302).has_level && me_confirm(&s,1,1,1,302) && me_lock(&s,302));
}
static void idrive_expiry(void){
 me_state s;me_view v;
 open_app(&s);frame(&s,1000,30);
 me_idrive_fuel(&s,1000,fuel20);CHECK(!me_get_readings(&s,1000).from_idrive);
 me_idrive_fuel_event(&s,1000,900,1,fuel20);
 CHECK(me_get_readings(&s,1000).from_idrive);CHECK(me_confirm(&s,1,1,1,1000));
 me_idrive_fuel_event(&s,15000,900,1,fuel20);CHECK(s.idrive.at==900);
 CHECK(me_get_readings(&s,15899).from_idrive);
 me_idrive_fuel_event(&s,15900,900,1,fuel20);CHECK(!s.tank_confirmed);
 v=me_get_readings(&s,15900);CHECK(!v.from_idrive && !v.has_level);
 me_idrive_fuel_event(&s,16000,16001,2,fuel20);CHECK(!s.idrive.valid);
 me_idrive_fuel_event(&s,16000,16000,0,fuel20);CHECK(!s.idrive.valid);
 me_idrive_fuel_event(&s,16000,16000,2,fuel20);CHECK(s.idrive.valid);
 me_idrive_fuel(&s,16001,fuel20);CHECK(!s.idrive.valid);
 me_idrive_fuel_event(&s,16002,16000,2,fuel20);CHECK(!s.idrive.valid);
}
static void conflicting_events_and_expired_confirmation(void){
 me_state s;unsigned i;uint64_t t;double suggested;
 ready(&s);
 CHECK(!me_confirm(&s,1,1,1,3800));
 CHECK(!s.active_confirmed&&!s.tank_confirmed);
 open_app(&s);frame(&s,1000,30);
 me_idrive_fuel_event(&s,1000,1000,1,fuel20);CHECK(me_confirm(&s,1,1,1,1000));
 me_idrive_fuel_event(&s,1010,1000,1,fuel40);
 CHECK(!me_get_readings(&s,1010).from_idrive&&!s.tank_confirmed);
 me_idrive_fuel_event(&s,1020,1000,1,fuel20);
 CHECK(!me_get_readings(&s,1020).from_idrive);
 me_idrive_fuel_event(&s,2000,2000,2,fuel20);
 CHECK(me_get_readings(&s,2000).from_idrive);
 open_app(&s);
 for(i=1;i<=3;++i){t=i*1000;frame(&s,t,30);me_capacity_observe_event(&s,t,t,i,fuel20);}
 CHECK(me_capacity_suggest(&s,3000,&suggested));
 me_capacity_observe_event(&s,3010,3000,3,fuel40);
 CHECK(!me_capacity_suggest(&s,3010,&suggested));
 me_capacity_observe_event(&s,3020,3000,3,fuel20);
 CHECK(!me_capacity_suggest(&s,3020,&suggested));
}
static void preferences_round_trip(void){
 unsigned char buf[ME_PREF_BYTES],again[ME_PREF_BYTES];unsigned i;
 me_state s;me_prefs p,q;
 open_app(&s);p=s.prefs;
 p.flex=10.01049;p.fill=.0004;CHECK(!me_prefs_valid(&p));CHECK(!me_encode_prefs(&p,buf));CHECK(!me_update_prefs(&s,&p));
 p.fill=.0005;CHECK(me_encode_prefs(&p,buf));CHECK(me_decode_prefs(buf,sizeof buf,&q));
 CHECK(q.fill==.001&&q.flex==10.010);CHECK(me_encode_prefs(&q,again));CHECK(!memcmp(buf,again,sizeof buf));
 CHECK(me_update_prefs(&s,&p));CHECK(s.prefs.fill==q.fill && s.prefs.flex==q.flex);
 for(i=0;i<=99990;i+=29){
  p.gas=i/1000.;p.flex=(i+10)/1000.;p.fill=(i%60)+.0005;
  CHECK(me_encode_prefs(&p,buf));CHECK(me_decode_prefs(buf,sizeof buf,&q));
  CHECK(q.fill>0);CHECK(me_encode_prefs(&q,again));CHECK(!memcmp(buf,again,sizeof buf));
 }
 p.gas=10;p.flex=10.009;CHECK(!me_encode_prefs(&p,buf));
 p.gas=NAN;p.flex=75;CHECK(!me_encode_prefs(&p,buf));
 p.gas=10;p.fill=0;CHECK(me_encode_prefs(&p,buf));CHECK(me_decode_prefs(buf,sizeof buf,&q)&&q.fill==0);
}
/* iDrive's sensors.fuel: {"fuel":{"range":%hu,"reserve":%d,"tanklevel":%hu}}. */
static void fuel_payloads(void){
 double l=-1;
 CHECK(me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"reserve\":0,\"tanklevel\":41}}",&l)&&l==41);
 l=-1;CHECK(me_parse_fuel_liters("{\"fuel\":{\"range\":12,\"reserve\":-1,\"tanklevel\":5}}",&l)&&l==5);
 l=-1;CHECK(me_parse_fuel_liters(" { \"fuel\" : { \"tanklevel\" : 60.5 , \"reserve\" : 1 , \"range\" : 0 } } ",&l)&&l==60.5);
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"reserve\":0,\"tanklevel\":-4}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"range\":-2,\"reserve\":0,\"tanklevel\":4}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"reserve\":-,\"tanklevel\":4}}",&l));
 /* Another iDrive build may leave out range or reserve, or add a number. */
 l=-1;CHECK(me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"tanklevel\":41}}",&l)&&l==41);
 l=-1;CHECK(me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41}}",&l)&&l==41);
 l=-1;CHECK(me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"reserve\":0,\"tanklevel\":41,\"x\":-1}}",&l)&&l==41);
 l=-1;
 CHECK(!me_parse_fuel_liters("{\"fuel\":{}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"range\":402,\"reserve\":0}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41,\"tanklevel\":42}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41,}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41,\"x\":\"y\"}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41,\"x\":{\"tanklevel\":9}}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41,\"\":1}}",&l));
 CHECK(!me_parse_fuel_liters("{\"fuel\":{\"tanklevel\":41",&l));
 CHECK(l==-1);
 CHECK(!me_parse_fuel_liters("{\"error\":1}",&l));
}
int main(void){
 fuel_payloads();
 cadence(1000);cadence(200);sparse_samples_and_gaps();high_rate_excursion();
 verification_starts_a_new_window();changing_same_stamp();selection_and_rounding();
 invalid_sample_cannot_be_replayed();rolling_chart_and_stability();
 focus_and_snapshot();capacity_pairs();idrive_expiry();
 ordering_and_skew();revoke_and_requalify();nominal_conflict_and_scope();
 conflicting_events_and_expired_confirmation();preferences_round_trip();
 puts("MEthanol state regressions passed");return 0;
}
