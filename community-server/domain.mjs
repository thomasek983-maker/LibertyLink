// SPDX-License-Identifier: GPL-3.0-only
// Internal, explicitly configured game-service adapter. No player HTTP route.
import { createActivities, ActivityError } from './activities.mjs';
import { createProperties } from './properties.mjs';

const exact=(v,k)=>v!==null&&typeof v==='object'&&!Array.isArray(v)&&
  Object.keys(v).length===k.length&&k.every(x=>Object.hasOwn(v,x));
const scopeKeys=['version','server','context','mode','accountId','binding'];
const empty=value=>exact(value,[]);
export function createDomain(db,entry,config,{now,elapsed,reject}){
  if(!entry||!exact(config,['key','routes','catalog','verifiedNativeAdapter'])||
     typeof config.verifiedNativeAdapter!=='boolean')throw new Error('Invalid internal domain configuration');
  // Domain commands and maintenance must not extend a transport lease.
  const authorize=actor=>entry.inspect(actor);
  const props=createProperties(db,{authorize,catalog:config.catalog,reject});
  const activities=createActivities(db,{enabled:config.verifiedNativeAdapter,routes:config.routes,
    verifyCurrent:authorize,clock:elapsed,wallClock:now});
  return ({actor,action,payload})=>{
    if(!exact(actor,scopeKeys)||typeof action!=='string'||!payload||typeof payload!=='object'||Array.isArray(payload))
      reject(400,'Invalid domain command');
    // The local service has already authenticated as the trusted adapter.
    // It must obtain actor from its own bound connection, not a player packet.
    const grant=authorize(actor);
    try {
      if(action==='properties.view'&&empty(payload))return props.view(actor);
      if(action==='properties.catalog'&&empty(payload))return props.catalog(actor);
      if(['properties.claimApartment','properties.claimGarage','properties.releaseApartment','properties.releaseGarage','properties.transferGarage'].includes(action))
        return props.command(actor,action.split('.')[1],payload);
      if(action==='activities.list'&&empty(payload))return activities.list(grant);
      if(action==='activities.status'&&empty(payload))return activities.status(grant);
      if(action==='activities.profile'&&empty(payload))return activities.profile(grant);
      if(action==='activities.start'&&exact(payload,['routeId']))return activities.start(grant,payload.routeId);
      if(action==='activities.abort'&&empty(payload))return activities.abort(grant);
      if(action==='activities.observe'&&exact(payload,['sequence','position','freeRoam','role','vehicleId','vehicleKind'])){
        // Only the configured authoritative relay may submit evidence; timestamp
        // belongs to this server's monotonic clock, never a client timestamp.
        return activities.observe(grant,{...payload,observedAtMs:elapsed()});
      }
      if(action==='activities.invalidate'&&empty(payload)){activities.invalidate(grant);return {ok:true};}
      if(action==='activities.disconnect'&&empty(payload)){activities.disconnect(grant);return {ok:true};}
      // No client completion, points, vehicle award or native effect verbs exist.
      reject(400,'Invalid domain command');
    }catch(error){
      if(!(error instanceof ActivityError))throw error;
      const code=error.code;
      if(code==='activities-disabled')reject(503,code);
      if(['invalid-grant','binding-disconnected','binding-not-current'].includes(code))reject(403,code);
      if(['unknown-route','invalid-config','unsafe-evidence'].includes(code))reject(400,code);
      reject(409,code);
    }
  };
}
