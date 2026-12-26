// SPDX-License-Identifier: GPL-3.0-only
// Offline operator preflight. Never opens a server, production SQLite file,
// credentials, native adapter, or trusted evidence stream.
import { closeSync, constants, fstatSync, openSync, readSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import { createActivities, ActivityError } from './activities.mjs';

const MAX_BYTES=512*1024;
const MAX_PREVIOUS=16;
const invalid=code=>{throw new ActivityError(code);};
const safeErrors=new Set(['invalid-arguments','catalog-file-invalid','catalog-json-invalid',
  'invalid-config','invalid-route','duplicate-route','overlapping-checkpoints','route-too-long',
  'route-definition-changed']);

function argumentsFor(args){
  const previous=[];
  let catalog;
  for(let i=0;i<args.length;i+=2){
    const flag=args[i],value=args[i+1];
    if(typeof value!=='string'||value.startsWith('-')||!/\.json$/i.test(value))invalid('invalid-arguments');
    if(flag==='--catalog'&&!catalog)catalog=value;
    else if(flag==='--previous'&&previous.length<MAX_PREVIOUS)previous.push(value);
    else invalid('invalid-arguments');
  }
  if(!catalog)invalid('invalid-arguments');
  return {catalog,previous};
}
function readCatalog(path){
  // Explicit local JSON inputs only, nonblocking where available, bounded
  // reads even if the file grows. Never interpret paths as URLs.
  let fd,bytes;
  try{
    fd=openSync(path,constants.O_RDONLY|(constants.O_NONBLOCK??0));
    const info=fstatSync(fd);
    if(!info.isFile()||info.size>MAX_BYTES)invalid('catalog-file-invalid');
    const buffer=Buffer.alloc(MAX_BYTES+1);
    let total=0;
    while(total<buffer.length){
      const n=readSync(fd,buffer,total,buffer.length-total,null);
      if(n===0)break;
      total+=n;
    }
    if(total>MAX_BYTES)invalid('catalog-file-invalid');
    bytes=buffer.subarray(0,total);
  }catch{invalid('catalog-file-invalid');}
  finally{if(fd!==undefined)closeSync(fd);}
  try{return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes));}
  catch{invalid('catalog-json-invalid');}
}
function rehearse({catalog,previous}){
  // A disposable SQLite ledger exercises exactly the production validator
  // and version-pinning migration/transaction. No account or grant is seeded;
  // any attempted authority operation is forbidden. No reward is possible.
  const db=new DatabaseSync(':memory:');
  try{
    db.exec('PRAGMA foreign_keys=ON; CREATE TABLE accounts(id TEXT PRIMARY KEY); CREATE TABLE community_profiles(account_id TEXT PRIMARY KEY REFERENCES accounts(id) ON DELETE CASCADE,profile TEXT UNIQUE NOT NULL,world_state BLOB);');
    const pin=routes=>createActivities(db,{enabled:true,routes,verifyCurrent:()=>invalid('offline-authority-forbidden')});
    for(const history of previous)pin(readCatalog(history));
    const routes=readCatalog(catalog);
    pin(routes);
    const lookup=db.prepare('SELECT fingerprint FROM community_activity_route_versions WHERE route_id=? AND legacy_unknown=0');
    const summary=routes.map(route=>({
      id:route.id,kind:route.kind,checkpointCount:route.checkpoints.length,
      fingerprint:lookup.get(route.id).fingerprint
    })).sort((a,b)=>a.id<b.id?-1:a.id>b.id?1:0);
    return {status:'validated-offline',nativeGameplayVerified:false,previousCatalogs:previous.length,routes:summary};
  }finally{db.close();}
}

try{
  const args=argumentsFor(process.argv.slice(2));
  process.stdout.write(JSON.stringify(rehearse(args),null,2)+'\n');
}catch(error){
  // No paths, input fields, coordinates, exception details or environment
  // contents in output. Unknown failures are intentionally non-diagnostic.
  const code=error instanceof ActivityError&&safeErrors.has(error.code)?error.code:'catalog-preflight-failed';
  process.stderr.write(JSON.stringify({status:'rejected',code})+'\n');
  process.exitCode=1;
}
