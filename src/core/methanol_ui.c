/* SPDX-License-Identifier: MIT */
#include "methanol_ui.h"
#include <stdio.h>
#include <string.h>
static void vol(char *out,double l,unsigned units){snprintf(out,96,"%.1f %s",units?l:l/3.785411784,units?"L":"gal");}
void me_render(const me_state *s,uint64_t now,me_ui *u){
 static const char *const msg[]={"Waiting for valid fuel readings","Waiting for Park and zero speed","Confirm ethanol value is measured","Confirm pump fuel composition","Confirm estimated remaining fuel / tank capacity","Estimate only - stop at pump shutoff","Target unreachable with selected fuels","Insufficient tank space","Invalid fuel settings","Saved pre-refueling estimate - reset after fueling","Set your vehicle tank capacity in OPTION","Already within target band - no fuel needed","Empty tank - choose full or partial fill"};
 static const unsigned preset[]={30,40,50,60,85};unsigned i;me_view v=me_get(s,now);memset(u,0,sizeof *u);u->preset=5;
 for(i=0;i<5;i++)if(s->prefs.target==preset[i])u->preset=i;
 if(v.has_ethanol){snprintf(u->label[ME_UI_ETHANOL],96,"E%.0f",v.ethanol);u->gauge=(unsigned)(v.ethanol*42/100+.5)+1;}else strcpy(u->label[ME_UI_ETHANOL],"--");
 if(v.has_level)vol(u->label[ME_UI_REMAINING],v.remaining,s->prefs.units);else strcpy(u->label[ME_UI_REMAINING],"--");
 snprintf(u->label[ME_UI_TARGET],96,"E%.0f",s->prefs.target);snprintf(u->label[ME_UI_PUMPS],96,"PUMP E%.0f / GAS E%.0f",s->prefs.flex,s->prefs.gas);if(s->prefs.capacity>0)vol(u->label[ME_UI_CAPACITY],s->prefs.capacity,s->prefs.units);else strcpy(u->label[ME_UI_CAPACITY],"NOT SET");
 strcpy(u->label[ME_UI_FLEX],"--");strcpy(u->label[ME_UI_GAS],"--");strcpy(u->label[ME_UI_TOTAL],"--");
 if(v.phase==ME_READY||v.phase==ME_LOCKED||v.phase==ME_ALREADY_IN_BAND){vol(u->label[ME_UI_FLEX],v.result.flex,s->prefs.units);vol(u->label[ME_UI_GAS],v.result.gas,s->prefs.units);vol(u->label[ME_UI_TOTAL],v.result.flex+v.result.gas,s->prefs.units);}
 if(v.phase==ME_LOCKED)snprintf(u->label[ME_UI_STATUS],96,"Locked estimate E%.1f - stop at pump shutoff",v.input.target_pct);else if(v.phase==ME_READY && (s->prefs.minimum||v.input.target_pct!=s->prefs.target))snprintf(u->label[ME_UI_STATUS],96,"%s - estimated E%.1f",s->prefs.minimum?"Minimum fill":"Within tolerance",v.input.target_pct);else if(v.phase==ME_NOT_PARKED && s->drive_view && s->visible && s->focused && !s->blocked)snprintf(u->label[ME_UI_STATUS],96,"Drive: live readings only - park to edit");else if(v.phase==ME_IMPOSSIBLE)snprintf(u->label[ME_UI_STATUS],96,"Reachable range E%.1f - E%.1f",v.result.min_pct,v.result.max_pct);else snprintf(u->label[ME_UI_STATUS],96,"%s",msg[v.phase]);
 snprintf(u->label[ME_UI_SOURCE],96,"%s / %s",s->prefs.ethanol_manual?"MANUAL ETHANOL":"LIVE ETHANOL",s->prefs.level_manual?"MANUAL LEVEL":v.from_idrive?"iDRIVE FUEL":v.has_level?"OBD ESTIMATE":"WAITING");
}
